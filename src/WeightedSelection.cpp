#include "WeightedSelectionInternals.hpp"

#include "Catalog.hpp"

#include <algorithm>
#include <cmath>
#include <compare>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>

namespace catgirl::engine {
namespace weighted {
using namespace std::string_view_literals;
constexpr std::size_t MaxAlternatives = 64, MaxAssignments = 16, MaxSeeds = 50000;

void Require(bool valid, const char* message) {
    if (!valid) throw std::invalid_argument(message);
}

void Keys(const J& object, std::initializer_list<std::string_view> allowed) {
    Require(object.is_object(), "Expected a weighted selection object");
    for (const auto& row : object.items())
        Require(std::ranges::find(allowed, row.key()) != allowed.end(), "Unknown weighted selection member");
}

std::string Token(const J& object, const char* field) {
    const auto token = object.at(field).get<std::string>();
    Require(!token.empty() && token.size() <= 128 &&
        token.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.:") == std::string::npos,
        "Invalid weighted selection ID or revision");
    return token;
}

Fields::Fields(const Graph& graph, const SceneModel& model) : graph(graph) {
    for (const auto& dimension : graph.dimensions) {
        auto field = model.WeightedField(dimension);
        if (!field) continue;
        const auto inserted = axes.emplace(graph.At(dimension.axis).id, Field{&dimension, std::move(*field)});
        for (const auto choice : dimension.choices) {
            const auto [it, unique] = endpoints.emplace(graph.At(choice).id, &inserted.first->second);
            if (!unique && it->second != &inserted.first->second) it->second = nullptr;
        }
    }
}

std::optional<Endpoint> Fields::FindEndpoint(std::string_view id) const {
    const auto it = endpoints.find(id);
    if (it == endpoints.end() || !it->second) return {};
    return Endpoint{it->second, it->first};
}

Endpoint Fields::ResolveEndpoint(std::string_view id) const {
    const auto found = FindEndpoint(id);
    Require(found.has_value(), "Preference endpoint is outside the weighted choice domain");
    return *found;
}

const Field& Fields::Axis(std::string_view id) const {
    const auto it = axes.find(id);
    Require(it != axes.end() && !it->second.axis->multiple, "Assignment requires a supported scalar axis");
    return it->second;
}

std::optional<Scope> DirectionScope(const Endpoint& from, const Endpoint& to) {
    const auto sourceScene = from.field->sceneField.scene, targetScene = to.field->sceneField.scene;
    if (sourceScene && !targetScene) return {};
    return sourceScene ? Scope::Scene : targetScene ? Scope::ActorScene : Scope::Actor;
}

std::string_view ScopeName(Scope scope) {
    return scope == Scope::Scene ? "scene"sv : scope == Scope::ActorScene ? "actor-scene"sv : "actor"sv;
}

bool CanCoOccur(const Endpoint& from, const Endpoint& to) {
    return from.id != to.id && (from.field != to.field || from.field->axis->multiple);
}

void SortReviews(Preferences& preferences) {
    std::ranges::sort(preferences.reviews, {}, [](const Review& review) {
        return std::tuple{review.scope, review.from.id, review.to.id};
    });
}

Preferences ReadPreferences(const Catalog& catalog, const Fields& fields, const J& request) {
    if (!request.contains("preferences")) {
        Require(!request.contains("preferenceRevision"), "A preference revision requires a preference set");
        return {};
    }
    const auto& document = request.at("preferences");
    Keys(document, {"schemaVersion", "catalogRef", "revision", "edges"});
    Require(document.at("schemaVersion") == "catgirl.scene-preferences/1", "Unsupported preference schema revision");
    Require(document.at("catalogRef") == catalog.Reference(), "Preference catalog revision mismatch");
    const auto revision = Token(document, "revision");
    Require(Token(request, "preferenceRevision") == revision, "Preference revision mismatch");
    const auto& rows = document.at("edges");
    Require(rows.is_array() && rows.size() <= MaxReviews, "Preference edge limit exceeded or invalid edge list");
    Preferences result{revision, {}};
    std::set<std::tuple<Scope, std::string_view, std::string_view>> seen;
    for (const auto& row : rows) {
        Keys(row, {"from", "to", "scope", "weight"});
        const auto from = fields.ResolveEndpoint(row.at("from").get_ref<const std::string&>());
        const auto to = fields.ResolveEndpoint(row.at("to").get_ref<const std::string&>());
        const auto scopeName = std::string_view(row.at("scope").get_ref<const std::string&>());
        const auto scope = DirectionScope(from, to);
        Require(scope && scopeName == ScopeName(*scope), "Preference scope or endpoint direction is invalid");
        Require(CanCoOccur(from, to),
                "Preference endpoints cannot co-occur in the same scope");
        Require(seen.emplace(*scope, from.id, to.id).second, "Duplicate scoped preference edge");
        const auto& value = row.at("weight");
        Require(value.is_number(), "A preference weight must be numeric");
        const auto weight = value.get<double>();
        Require(std::isfinite(weight) && weight >= -1 && weight <= 1, "A preference weight must be in [-1, 1]");
        result.reviews.push_back({from, to, ScopeName(*scope), *scope, weight});
    }
    SortReviews(result);
    return result;
}

using Alternatives = std::map<std::string, Assignments>;

Alternatives ReadAlternatives(const Fields& fields, const J& draft, const J& rows) {
    Require(rows.is_array() && !rows.empty() && rows.size() <= MaxAlternatives, "Expected 1 to 64 alternatives");
    Alternatives result;
    std::optional<std::set<Slot>> slotDomain;
    std::set<Assignments> combinations;
    const auto& actors = draft.at("activeCharacterIds");
    for (const auto& alternative : rows) {
        Keys(alternative, {"id", "assignments"});
        const auto id = Token(alternative, "id");
        const auto& values = alternative.at("assignments");
        Require(values.is_array() && values.size() <= MaxAssignments, "Assignment limit exceeded or invalid list");
        Assignments assignments;
        std::set<Slot> slots;
        for (const auto& row : values) {
            Keys(row, {"owner", "axis", "value"});
            const Slot slot{row.at("owner").get<std::string>(), row.at("axis").get<std::string>()};
            const auto& field = fields.Axis(slot.axis);
            Require(field.sceneField.scene ? slot.owner == SceneOwner :
                    std::ranges::any_of(actors, [&](const J& actor) { return actor == slot.owner; }),
                    "Assignment owner is outside the axis scope");
            std::optional<Vertex> value;
            const auto& selected = row.at("value");
            if (selected.is_null()) Require(field.sceneField.nullable, "This assignment does not admit null");
            else {
                const auto endpoint = fields.ResolveEndpoint(selected.get_ref<const std::string&>());
                Require(endpoint.field == &field, "Assignment value belongs to another axis");
                value = fields.graph.ids.at(std::string(endpoint.id));
            }
            Require(slots.insert(slot).second, "Duplicate assignment slot");
            assignments.emplace(slot, value);
        }
        if (!slotDomain) slotDomain = std::move(slots);
        else Require(slots == *slotDomain, "Alternatives must cover the same assignment slots");
        Require(combinations.insert(assignments).second, "Duplicate canonical alternative");
        Require(result.emplace(id, std::move(assignments)).second, "Duplicate alternative ID");
    }
    return result;
}

using FieldIndex = std::map<std::pair<std::string_view, std::string_view>, const J*>;

std::string_view Text(const J& row, const char* key) {
    return row.at(key).get_ref<const std::string&>();
}

bool ContainsChoice(const J& field, std::string_view id) {
    return std::ranges::any_of(field.at("canonicalValues"),
                              [&](const J& canonical) { return canonical.get_ref<const std::string&>() == id; });
}

bool Effective(const FieldIndex& fields, std::string_view owner, const Endpoint& value) {
    const auto field = fields.find({owner, value.field->sceneField.path});
    return field != fields.end() && field->second->at("state") == "effective" && ContainsChoice(*field->second, value.id);
}

J Score(const Fields& fields, const Preferences& preferences, const J& activeActors, const FieldIndex& effective) {
    struct Mean {
        double sum = 0;
        std::size_t count = 0;
    };
    std::map<std::pair<std::string_view, Vertex>, std::map<std::string_view, Mean>> dimensions;
    J contributions = J::array(), groups = J::array();
    double maximum = 0, remainder = 0;
    const auto add = [&](const Review& review, std::string_view fromOwner, std::string_view toOwner) {
        if (!Effective(effective, fromOwner, review.from) || !Effective(effective, toOwner, review.to)) return;
        const auto dimension = review.to.field->axis->axis;
        auto& choice = dimensions[{toOwner, dimension}][review.to.id];
        choice.sum += std::max(0.0, review.weight);
        ++choice.count;
        const auto negative = std::max(0.0, -review.weight);
        if (negative > maximum) {
            remainder += maximum * maximum;
            maximum = negative;
        } else {
            remainder += negative * negative;
        }
        contributions.push_back({{"scope", review.scopeName}, {"from", review.from.id}, {"to", review.to.id},
            {"fromOwner", fromOwner}, {"toOwner", toOwner}, {"dimension", fields.graph.At(dimension).id},
            {"weight", review.weight}});
    };
    for (const auto& review : preferences.reviews) {
        if (review.scope == Scope::Scene) add(review, SceneOwner, SceneOwner);
        else for (const auto& actor : activeActors) {
            const auto& owner = actor.get_ref<const std::string&>();
            add(review, owner, review.scope == Scope::ActorScene ? SceneOwner : std::string_view(owner));
        }
    }
    double positive = 0;
    for (const auto& [dimension, choices] : dimensions) {
        double sum = 0;
        J choiceMeans = J::array();
        for (const auto& [id, choice] : choices) {
            const auto mean = choice.sum / static_cast<double>(choice.count);
            sum += mean;
            choiceMeans.push_back({{"choice", id}, {"positiveMean", mean}, {"edgeCount", choice.count}});
        }
        const auto mean = sum / static_cast<double>(choices.size());
        positive += mean;
        groups.push_back({{"owner", dimension.first}, {"axis", fields.graph.At(dimension.second).id},
                          {"positiveMean", mean}, {"choices", std::move(choiceMeans)}});
    }
    if (!dimensions.empty()) positive /= static_cast<double>(dimensions.size());
    const auto headroom = 2.0 - maximum;
    const auto penalty = maximum + headroom * remainder / (headroom + remainder);
    return {{"positiveAffinity", positive}, {"maximumNegative", maximum}, {"remainingSquares", remainder},
            {"penalty", penalty}, {"score", positive - penalty}, {"contributionCount", contributions.size()},
            {"contributions", std::move(contributions)}, {"dimensions", std::move(groups)}};
}

bool HardField(std::string_view field) {
    return field.starts_with("action.") || field == "typeId" || field == "response.typeId" || field == "attributes.camera";
}

J Candidate(const Fields& fields, const SceneModel& model, const J& draft,
            const Preferences& preferences, const std::string& id, const Assignments& assignments,
            std::span<const FixedEndpoint> fixed) {
    J proposed = draft, reasons = J::array(), values = J::array(), diagnostics = J::array();
    bool blocked = false, unknown = false;
    std::set<std::tuple<std::string, std::string, std::string, std::string>> reasonKeys;
    const auto reason = [&](std::string_view state, std::string_view owner,
                            std::string_view field, std::string_view code) {
        if (reasonKeys.emplace(state, owner, field, code).second)
            reasons.push_back({{"state", state}, {"owner", owner}, {"field", field}, {"code", code}});
    };
    for (const auto& [slot, value] : assignments) {
        const auto& field = fields.Axis(slot.axis);
        auto& owner = field.sceneField.scene ? proposed.at("scene") : proposed.at("characters").at(slot.owner);
        values.push_back({{"owner", slot.owner}, {"axis", slot.axis},
                          {"value", value ? J(fields.graph.At(*value).id) : J{}}});
        if (!model.AssignWeightedChoice(owner, field.sceneField, *field.axis, value)) {
            blocked = true;
            reason("conflict", slot.owner, field.sceneField.path, "locked-choice");
        }
    }
    J breakdown;
    if (!blocked) {
        const auto evaluation = model.Evaluate(proposed);
        diagnostics = evaluation.at("diagnostics");
        if (evaluation.at("legacyCompatibility") == true) {
            unknown = true;
            reason("unknown", SceneOwner, "legacy", "legacy-context-outside-weighted-domain");
        }
        for (const auto& diagnostic : diagnostics) {
            if (diagnostic.at("state") == "conflict") blocked = true;
            else if (diagnostic.at("state") == "unknown") unknown = true;
            else continue;
            reason(Text(diagnostic, "state"), Text(diagnostic, "owner"),
                   Text(diagnostic, "field"), Text(diagnostic, "code"));
        }
        FieldIndex index;
        for (const auto& row : evaluation.at("fields")) {
            index.emplace(std::pair{Text(row, "owner"), Text(row, "field")}, &row);
            if (row.at("state") == "inapplicable" && HardField(Text(row, "field"))) {
                blocked = true;
                reason("inapplicable", Text(row, "owner"), Text(row, "field"), Text(row, "rule"));
            }
        }
        for (const auto& [slot, value] : assignments) {
            const auto& field = fields.Axis(slot.axis);
            if (!value || Effective(index, slot.owner, {&field, fields.graph.At(*value).id})) continue;
            const auto found = index.find({slot.owner, field.sceneField.path});
            if (found != index.end() && found->second->at("state") == "unknown") continue;
            blocked = true;
            reason("inapplicable", slot.owner, field.sceneField.path,
                   found == index.end() ? "missing-effective-assignment"sv : Text(*found->second, "rule"));
        }
        for (const auto& required : fixed) {
            const auto& path = required.choice.field->sceneField.path;
            if (Effective(index, required.owner, required.choice)) continue;
            const auto found = index.find({required.owner, path});
            if (found != index.end() && found->second->at("state") == "inapplicable" &&
                ContainsChoice(*found->second, required.choice.id)) {
                blocked = true;
                reason("inapplicable", required.owner, path, Text(*found->second, "rule"));
            } else {
                unknown = true;
                reason("unknown", required.owner, path, "multiselect-assignment-outside-domain");
            }
        }
        if (!blocked && !unknown) breakdown = Score(fields, preferences, draft.at("activeCharacterIds"), index);
    }
    return {{"id", id}, {"assignments", std::move(values)}, {"status", blocked ? "blocked" : unknown ? "unknown" : "eligible"},
            {"reasons", std::move(reasons)}, {"diagnostics", std::move(diagnostics)},
            {"breakdown", std::move(breakdown)}};
}

struct Sampling {
    std::string mode;
    std::optional<double> temperature;
    std::vector<std::uint64_t> seeds;
};

Sampling ReadSampling(const J& request) {
    const auto mode = request.value("temperature", std::string{"normal"});
    std::optional<double> target;
    if (mode == "low") target = 0.98;
    else if (mode == "normal") target = 0.85;
    else if (mode == "high") target = 0.65;
    else Require(mode == "chaos", "Unknown weighted sampling temperature");
    Sampling result{mode, target ? std::optional{1.0 / (std::log(*target) - std::log1p(-*target))} : std::nullopt, {0}};
    if (!request.contains("seeds")) return result;
    const auto& seeds = request.at("seeds");
    Require(seeds.is_array() && !seeds.empty() && seeds.size() <= MaxSeeds, "Expected 1 to 50000 seeds");
    result.seeds.clear();
    for (const auto& seed : seeds) {
        Require(seed.is_number_unsigned(), "Each seed must be an unsigned 64-bit integer");
        result.seeds.push_back(seed.get<std::uint64_t>());
    }
    return result;
}

double UnitDraw(std::uint64_t seed) {
    // SplitMix64's first output, converted using its top 53 bits.
    seed += UINT64_C(0x9e3779b97f4a7c15);
    seed = (seed ^ (seed >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    seed = (seed ^ (seed >> 27)) * UINT64_C(0x94d049bb133111eb);
    seed ^= seed >> 31;
    return static_cast<double>(seed >> 11) * 0x1.0p-53;
}

void Sample(J& result, const Sampling& sampling, const std::vector<std::size_t>& eligible, double maximum) {
    result["sampling"] = {{"mode", sampling.mode},
        {"temperature", sampling.temperature ? J(*sampling.temperature) : J{}}, {"draws", J::array()}};
    if (!result.at("complete").get<bool>() || eligible.empty()) return;
    auto& candidates = result.at("candidates");
    std::vector<double> intervals;
    double total = 0;
    for (const auto index : eligible) {
        const auto score = candidates.at(index).at("breakdown").at("score").get<double>();
        const auto relative = sampling.temperature ? std::exp((score - maximum) / *sampling.temperature) : 1.0;
        candidates.at(index)["probability"] = relative;
        total += relative;
        intervals.push_back(total);
    }
    for (const auto index : eligible) {
        auto& probability = candidates.at(index).at("probability");
        probability = probability.get<double>() / total;
    }
    auto& draws = result.at("sampling").at("draws");
    for (const auto seed : sampling.seeds) {
        const auto draw = UnitDraw(seed) * total;
        const auto upper = std::ranges::upper_bound(intervals, draw);
        const auto index = upper == intervals.end() ? eligible.back() : eligible[upper - intervals.begin()];
        draws.push_back({{"seed", seed}, {"id", candidates.at(index).at("id")}});
    }
}
}  // namespace weighted

SceneJson WeightedSelection(const Catalog& catalog, const SceneModel& model,
                            const SceneJson& draft, const SceneJson& request, bool sample) {
    using namespace weighted;
    if (sample) Keys(request, {"alternatives", "preferences", "preferenceRevision", "temperature", "seeds"});
    else Keys(request, {"alternatives", "preferences", "preferenceRevision"});
    Require(draft.at("catalogRef") == catalog.Reference(), "Weighted selection requires the loaded catalog revision");
    Require(draft.at("activeCharacterIds").is_array() && draft.at("activeCharacterIds").size() <= MaxActors,
            "Weighted selection permits at most eight active actors");
    model.Evaluate(draft);  // Validate even when every alternative is stopped by a lock.
    const Fields fields(catalog.ModelGraph(), model);
    const auto preferences = ReadPreferences(catalog, fields, request);
    const auto alternatives = ReadAlternatives(fields, draft, request.at("alternatives"));
    const auto sampling = sample ? std::optional{ReadSampling(request)} : std::nullopt;
    J candidates = J::array(), ranking = J::array();
    std::vector<std::size_t> eligible;
    bool complete = true;
    for (const auto& [id, assignments] : alternatives) {
        auto candidate = Candidate(fields, model, draft, preferences, id, assignments);
        if (candidate.at("status") == "eligible") eligible.push_back(candidates.size());
        if (candidate.at("status") == "unknown") complete = false;
        if (sample) candidate["probability"] = nullptr;
        candidates.push_back(std::move(candidate));
    }
    const auto score = [&](std::size_t index) { return candidates.at(index).at("breakdown").at("score").get<double>(); };
    auto ranked = eligible;
    std::ranges::stable_sort(ranked, std::greater{}, score);
    const auto maximum = ranked.empty() ? 0.0 : score(ranked.front());
    for (const auto index : ranked) ranking.push_back(candidates.at(index).at("id"));
    J best = complete && !ranking.empty() ? ranking.front() : J{};
    J result = {{"schemaVersion", "catgirl.scene-weighted-selection/1"}, {"catalogRef", catalog.Reference()},
        {"preferenceRevision", preferences.revision}, {"status", !complete ? "UNKNOWN" : ranked.empty() ? "UNSAT" : "SAT"},
        {"complete", complete}, {"best", std::move(best)}, {"ranking", std::move(ranking)}, {"candidates", std::move(candidates)}};
    if (sampling) Sample(result, *sampling, eligible, maximum);
    return result;
}
}  // namespace catgirl::engine
