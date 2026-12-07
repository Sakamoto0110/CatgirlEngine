#include "CalibratedConnections.hpp"

#include "Catalog.hpp"
#include "WeightedSelectionInternals.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <set>
#include <tuple>

namespace catgirl::engine {
namespace {
using namespace weighted;
using namespace std::string_view_literals;
constexpr auto Preference = "preference"sv;

struct Link {
    Vertex from, to;
    std::optional<Scope> scope;
};

struct Row {
    Link link;
    Vertex destination;
    std::optional<Vertex> axis;
    std::string_view direction, type;
    const Review* review = nullptr;
};

J Reason(std::string_view code, std::string_view state, std::string_view owner, std::string_view field) {
    return {{"code", code}, {"state", state}, {"owner", owner}, {"field", field}};
}

J Envelope(const Catalog& catalog, std::string_view operation) {
    return {{"schemaVersion", "catgirl.scene-connections/1"}, {"catalogRef", catalog.Reference()},
            {"operation", operation}, {"status", "ok"}, {"revision", nullptr}, {"reasons", J::array()}};
}

std::string_view OptionalText(const J& object, const char* key, std::string_view fallback = {}) {
    return object.contains(key) ? Text(object, key) : fallback;
}

bool IsScope(std::string_view scope) {
    return scope == "actor" || scope == "actor-scene" || scope == "scene";
}

Vertex Resolve(const Graph& graph, const std::string& id) {
    const auto found = graph.ids.find(id);
    Require(found != graph.ids.end(), "Connection vertex does not exist in the loaded graph");
    return found->second;
}

bool Active(const J& draft, std::string_view owner) {
    return std::ranges::any_of(draft.at("activeCharacterIds"), [&](const J& actor) {
        return actor.get_ref<const std::string&>() == owner;
    });
}

void CheckOwner(const Endpoint& endpoint, std::string_view owner) {
    Require(endpoint.field->sceneField.scene ? owner == SceneOwner : !owner.empty() && owner != SceneOwner,
            "Connection owner is outside the source endpoint scope");
}

Link Endpoints(const Fields& fields, Vertex from, Vertex to) {
    const auto a = fields.FindEndpoint(fields.graph.At(from).id), b = fields.FindEndpoint(fields.graph.At(to).id);
    return {from, to, a && b ? DirectionScope(*a, *b) : std::nullopt};
}

std::optional<Vertex> Axis(const Fields& fields, Vertex value) {
    const auto endpoint = fields.FindEndpoint(fields.graph.At(value).id);
    return endpoint ? std::optional{endpoint->field->axis->axis} : std::nullopt;
}

const Review* FindReview(const Graph& graph, const Preferences& preferences, const Link& link) {
    if (!link.scope) return nullptr;
    const auto& from = graph.At(link.from).id;
    const auto& to = graph.At(link.to).id;
    const auto found = std::ranges::find_if(preferences.reviews, [&](const Review& review) {
        return review.scope == *link.scope && review.from.id == from && review.to.id == to;
    });
    return found == preferences.reviews.end() ? nullptr : &*found;
}

std::set<std::string_view> ImportedTypes(const Graph& graph, const Link& link) {
    std::set<std::string_view> types;
    if (graph.At(link.to).parent == link.from) types.insert("contains");
    for (const auto index : graph.At(link.from).relations) {
        const auto& edge = graph.edges.at(index);
        if ((edge.from == link.from && edge.to == link.to) ||
            (!edge.directed && edge.from == link.to && edge.to == link.from))
            types.insert(edge.type);
    }
    return types;
}

bool Protected(const std::set<std::string_view>& types) {
    return std::ranges::any_of(types, [](std::string_view type) {
        const auto role = RelationRole(type);
        return role != RuleRole::DefaultValue && role != RuleRole::Association;
    });
}

J Probe(const Fields& fields, const SceneModel& model, const J& draft, const Preferences& preferences,
        const Link& link, std::string_view actor) {
    const auto& graph = fields.graph;
    const auto from = fields.FindEndpoint(graph.At(link.from).id), to = fields.FindEndpoint(graph.At(link.to).id);
    const auto unavailable = [&](std::string_view status, std::string_view code) {
        return J{{"status", status}, {"reasons", J::array({Reason(code, status, actor, "link")})},
                 {"breakdown", nullptr}};
    };
    if (!link.scope || !from || !to) return unavailable("blocked", "unsupported-preference-direction-or-scope");
    if (!CanCoOccur(*from, *to)) return unavailable("blocked", "choices-cannot-co-occur");
    if (Protected(ImportedTypes(graph, link))) return unavailable("read-only", "protected-catalog-relation");
    if (*link.scope != Scope::Scene && !Active(draft, actor))
        return unavailable("unknown", "actor-context-required");
    Assignments assignments;
    std::vector<FixedEndpoint> fixed;
    for (const auto& endpoint : {*from, *to}) {
        const auto owner = endpoint.field->sceneField.scene ? SceneOwner : actor;
        const auto& axis = *endpoint.field->axis;
        if (axis.multiple) fixed.push_back({owner, endpoint});
        else assignments.emplace(Slot{std::string(owner), graph.At(axis.axis).id},
                                 graph.ids.at(std::string(endpoint.id)));
    }
    auto result = Candidate(fields, model, draft, preferences, "connection", assignments, fixed);
    if (result.at("status") != "eligible") {
        const auto& diagnostics = result.at("diagnostics");
        for (auto& reason : result.at("reasons")) {
            if (reason.at("code") != "declarative-scene-rule") continue;
            const auto specific = std::ranges::find_if(diagnostics, [&](const J& diagnostic) {
                return diagnostic.at("state") == "inapplicable" && diagnostic.at("owner") == reason.at("owner") &&
                    diagnostic.at("field") == reason.at("field");
            });
            if (specific != diagnostics.end()) reason = *specific;
        }
    }
    return result;
}

J FormatRow(const Fields& fields, const Row& row, std::string_view eligibility, const J& reasons) {
    const auto& graph = fields.graph;
    const auto types = ImportedTypes(graph, row.link);
    const auto origin = row.review ? "override" : row.type != Preference || !types.empty() ? "imported" : "available";
    return {{"from", graph.At(row.link.from).id}, {"to", graph.At(row.link.to).id},
            {"destination", graph.At(row.destination).id}, {"label", graph.At(row.destination).label},
            {"axis", row.axis ? J(graph.At(*row.axis).id) : J{}},
            {"direction", row.direction}, {"scope", row.link.scope ? J(ScopeName(*row.link.scope)) : J{}},
            {"type", row.type}, {"origin", origin}, {"eligibility", eligibility},
            {"canAuthor", row.type == Preference && !row.review && eligibility == "eligible"},
            {"weight", row.review ? J(row.review->weight) : J{}}, {"importedTypes", types}, {"reasons", reasons}};
}

std::vector<Row> Incident(const Fields& fields, const Preferences& preferences, Vertex source) {
    const auto& graph = fields.graph;
    std::vector<Row> rows;
    const auto add = [&](Vertex from, Vertex to, bool directed, std::string_view type, const Review* review) {
        const auto other = from == source ? to : from;
        auto link = Endpoints(fields, from, to);
        if (!directed) link.scope.reset();
        rows.push_back({link, other, Axis(fields, other),
                        !directed ? "undirected"sv : from == source ? "outgoing"sv : "incoming"sv, type, review});
    };
    for (const auto index : graph.At(source).relations) {
        const auto& edge = graph.edges.at(index);
        add(edge.from, edge.to, edge.directed, edge.type, nullptr);
    }
    if (const auto parent = graph.At(source).parent) add(*parent, source, true, "contains", nullptr);
    for (const auto child : graph.At(source).children) add(source, child, true, "contains", nullptr);
    const auto& id = graph.At(source).id;
    for (const auto& review : preferences.reviews)
        if (review.from.id == id || review.to.id == id)
            add(graph.ids.at(std::string(review.from.id)), graph.ids.at(std::string(review.to.id)),
                true, Preference, &review);
    return rows;
}

std::vector<Row> Destinations(const Fields& fields, const Preferences& preferences,
                              Vertex source, std::string_view direction) {
    const auto& graph = fields.graph;
    if (!fields.FindEndpoint(graph.At(source).id) || direction == "undirected") return {};
    std::vector<Row> rows;
    for (const auto& axis : graph.dimensions) for (const auto target : axis.choices) {
        if (source == target || !fields.FindEndpoint(graph.At(target).id)) continue;
        const auto add = [&](Vertex from, Vertex to, std::string_view orientation) {
            const auto link = Endpoints(fields, from, to);
            if (link.scope) rows.push_back({link, target, axis.axis, orientation, Preference,
                                           FindReview(graph, preferences, link)});
        };
        if (direction != "incoming") add(source, target, "outgoing");
        if (direction != "outgoing") add(target, source, "incoming");
    }
    return rows;
}

std::string Fold(std::string_view text) {
    std::string lower(text);
    for (auto& ch : lower) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + ('a' - 'A'));
    return lower;
}

std::size_t PageNumber(const J& request, const char* key, std::size_t fallback, std::size_t maximum) {
    if (!request.contains(key)) return fallback;
    const auto& value = request.at(key);
    Require(value.is_number_unsigned() && value.get<std::uint64_t>() <= maximum, "Invalid connection page offset or limit");
    return value.get<std::size_t>();
}

void Browse(const Fields& fields, const SceneModel& model, const J& draft, const J& request,
            const Preferences& preferences, J& result) {
    const auto& graph = fields.graph;
    const auto source = Resolve(graph, request.at("source").get<std::string>());
    const auto owner = Text(request, "owner");
    Require(owner == SceneOwner || Active(draft, owner), "Connection browse owner must be scene or an active actor");
    if (const auto endpoint = fields.FindEndpoint(graph.At(source).id)) CheckOwner(*endpoint, owner);
    auto actor = owner == SceneOwner ? OptionalText(request, "actor") : owner;
    Require(!request.contains("actor") || (owner == SceneOwner && Active(draft, actor)),
            "A counterpart actor must be active and requires a scene source");
    if (actor.empty() && draft.at("activeCharacterIds").size() == 1)
        actor = draft.at("activeCharacterIds").front().get_ref<const std::string&>();
    const auto view = OptionalText(request, "view", "destinations");
    Require(view == "destinations" || view == "relations", "Unknown connection browse view");
    const auto direction = OptionalText(request, "direction", view == "destinations" ? "outgoing" : "all");
    Require(direction == "outgoing" || direction == "incoming" || direction == "undirected" || direction == "all",
            "Invalid connection browse direction");
    const auto type = OptionalText(request, "type"), scope = OptionalText(request, "scope");
    Require(scope.empty() || IsScope(scope), "Invalid connection scope");
    const auto query = Fold(OptionalText(request, "query"));
    Require(query.size() <= 256, "Connection query is too long");
    const auto offset = PageNumber(request, "offset", 0, UINT32_MAX);
    const auto limit = PageNumber(request, "limit", 16, 32);
    Require(limit > 0, "Connection page limit must be positive");
    std::optional<Vertex> axis;
    if (request.contains("axis")) axis = Resolve(graph, request.at("axis").get<std::string>());
    auto rows = view == "relations" ? Incident(fields, preferences, source) :
        Destinations(fields, preferences, source, direction);
    std::erase_if(rows, [&](const Row& row) {
        if ((direction != "all" && row.direction != direction) || (axis && row.axis != axis) ||
            (!scope.empty() && (!row.link.scope || scope != ScopeName(*row.link.scope))) ||
            (!type.empty() && row.type != type)) return true;
        const auto& node = graph.At(row.destination);
        return !query.empty() && Fold(node.id).find(query) == std::string::npos &&
            Fold(node.label).find(query) == std::string::npos;
    });
    const auto axisId = [&](const Row& row) -> std::string_view { return row.axis ? graph.At(*row.axis).id : ""sv; };
    std::ranges::stable_sort(rows, {}, [&](const Row& row) {
        const auto& node = graph.At(row.destination);
        return std::tuple<std::string_view, std::string_view, std::string_view, std::string_view, std::string_view>
            {axisId(row), node.label, node.id, row.direction, row.type};
    });
    std::map<std::string_view, std::size_t> counts;
    for (const auto& row : rows) ++counts[axisId(row)];
    J groups = J::array(), page = J::array();
    for (const auto& [id, count] : counts)
        groups.push_back({{"axis", id.empty() ? J{} : J(id)},
            {"label", id.empty() ? "Other relations" : graph.At(graph.ids.at(std::string(id))).label}, {"count", count}});
    const auto begin = std::min(offset, rows.size()), end = begin + std::min(limit, rows.size() - begin);
    for (auto index = begin; index < end; ++index) {
        const auto& row = rows[index];
        if (view == "relations") {
            const auto code = row.review ? "saved-preference" : "catalog-relation-read-only";
            page.push_back(FormatRow(fields, row, "read-only", J::array({Reason(code, "read-only", owner, "link")})));
        } else {
            const auto evaluated = Probe(fields, model, draft, preferences, row.link, actor);
            page.push_back(FormatRow(fields, row, Text(evaluated, "status"), evaluated.at("reasons")));
        }
    }
    result["groups"] = std::move(groups);
    result["rows"] = std::move(page);
    result["total"] = rows.size();
    result["offset"] = offset;
    result["nextOffset"] = end < rows.size() ? J(end) : J{};
}

J Document(const Catalog& catalog, const Preferences& preferences) {
    if (preferences.revision.is_null()) return {};
    J edges = J::array();
    for (const auto& review : preferences.reviews)
        edges.push_back({{"from", review.from.id}, {"to", review.to.id},
                         {"scope", review.scopeName}, {"weight", review.weight}});
    return {{"schemaVersion", "catgirl.scene-preferences/1"}, {"catalogRef", catalog.Reference()},
            {"revision", preferences.revision}, {"edges", std::move(edges)}};
}

void Saved(J& result, const J& document) {
    result["serialized"] = document.is_null() ? J{} : J(document.dump());
    result["preferences"] = document;
}

J Options(const J& document) {
    if (document.is_null()) return J::object();
    return {{"preferences", document}, {"preferenceRevision", document.at("revision")}};
}

void Stale(J& result, std::string_view code, std::string_view field) {
    result["status"] = "stale";
    result["reasons"].push_back(Reason(code, "stale", SceneOwner, field));
}

bool CheckSaved(const Catalog& catalog, const J& document, J& result) {
    if (document.is_null()) return true;
    Keys(document, {"schemaVersion", "catalogRef", "revision", "edges"});
    Require(document.at("schemaVersion") == "catgirl.scene-preferences/1", "Unsupported preference schema revision");
    result["revision"] = Token(document, "revision");
    if (Text(document, "catalogRef") != catalog.Reference()) Stale(result, "catalog-revision-mismatch", "catalogRef");
    const auto& rows = document.at("edges");
    Require(rows.is_array() && rows.size() <= MaxReviews, "Preference edge limit exceeded or invalid edge list");
    std::set<std::string_view> missing;
    const auto& ids = catalog.ModelGraph().ids;
    for (const auto& row : rows) {
        Keys(row, {"from", "to", "scope", "weight"});
        for (const auto* endpoint : {"from", "to"}) {
            const auto& id = row.at(endpoint).get_ref<const std::string&>();
            if (!ids.contains(id)) missing.insert(id);
        }
    }
    for (const auto id : missing) Stale(result, "missing-preference-endpoint", id);
    return result.at("status") == "ok";
}

void Edit(const Catalog& catalog, const Fields& fields, const SceneModel& model, const J& draft,
          const J& request, std::string_view operation, Preferences preferences, J& result) {
    const auto& expected = request.at("expectedRevision");
    if (!expected.is_null()) Token(request, "expectedRevision");
    if (expected != preferences.revision) {
        Stale(result, "preference-revision-mismatch", "expectedRevision");
        return;
    }
    const auto removing = operation == "remove";
    const auto replacing = operation == "preview-update" || operation == "update";
    const auto committing = operation != "preview" && operation != "preview-update";
    const J next = committing ? J(Token(request, "nextRevision")) : J{};
    if (committing) Require(next != preferences.revision, "Connection edit requires a distinct next revision");
    const auto& input = request.at("link");
    if (removing) Keys(input, {"from", "to", "type", "direction", "scope"});
    else Keys(input, {"from", "to", "type", "direction", "scope", "weight"});
    Require(Text(input, "type") == Preference && Text(input, "direction") == "directed",
            "Only directed preference links can be edited");
    const auto scope = Text(input, "scope");
    Require(IsScope(scope), "Invalid connection scope");
    const auto& graph = fields.graph;
    const auto from = Resolve(graph, input.at("from").get<std::string>());
    const auto to = Resolve(graph, input.at("to").get<std::string>());
    auto pair = Endpoints(fields, from, to);
    const auto owner = Text(request, "owner");
    const auto endpoint = fields.FindEndpoint(graph.At(from).id);
    if (endpoint) CheckOwner(*endpoint, owner);
    if (pair.scope && ScopeName(*pair.scope) != scope) pair.scope.reset();
    auto row = Row{pair, to, Axis(fields, to), "outgoing", Preference, FindReview(graph, preferences, pair)};
    J beforeBreakdown;

    if ((removing || replacing) && !row.review) {
        result["status"] = "missing";
        result["reasons"].push_back(Reason("missing-authored-preference", "missing", owner, "link"));
        return;
    }
    if (removing) {
        const auto match = row.review - preferences.reviews.data();
        preferences.reviews.erase(preferences.reviews.begin() + match);
        row.review = nullptr;
    } else {
        const auto& value = input.at("weight");
        Require(value.is_number(), "A preference weight must be numeric");
        const auto weight = value.get<double>();
        Require(std::isfinite(weight) && weight >= -1 && weight <= 1, "A preference weight must be in [-1, 1]");
        if (!replacing && (row.review || preferences.reviews.size() == MaxReviews)) {
            const auto code = row.review ? "duplicate-authored-preference" : "preference-edge-limit";
            const auto status = row.review ? "duplicate" : "blocked";
            result["status"] = status;
            result["reasons"].push_back(Reason(code, status, owner, "link"));
            return;
        }
        const auto before = Probe(fields, model, draft, preferences, pair, owner);
        const auto status = Text(before, "status");
        result["link"] = FormatRow(fields, row, status, before.at("reasons"));
        if (status != "eligible") {
            result["status"] = status == "unknown" ? "unknown" : "blocked";
            result["reasons"] = before.at("reasons");
            return;
        }
        if (!committing || replacing) beforeBreakdown = before.at("breakdown");
        if (replacing) {
            const auto match = row.review - preferences.reviews.data();
            preferences.reviews[match].weight = weight;
        } else {
            preferences.reviews.push_back({fields.ResolveEndpoint(graph.At(from).id), fields.ResolveEndpoint(graph.At(to).id),
                                          ScopeName(*pair.scope), *pair.scope, weight});
            SortReviews(preferences);
        }
        if (!committing) {
            result["link"]["weight"] = weight;
        } else {
            row.review = FindReview(graph, preferences, pair);
        }
    }
    const auto evaluated = Probe(fields, model, draft, preferences, pair, owner);
    if (!committing || replacing)
        result["preview"] = {{"before", std::move(beforeBreakdown)}, {"after", evaluated.at("breakdown")}};
    if (!committing) return;

    preferences.revision = next;
    result["link"] = FormatRow(fields, row, Text(evaluated, "status"), evaluated.at("reasons"));
    result["revision"] = preferences.revision;
    Saved(result, Document(catalog, preferences));
}
} // namespace

SceneJson CalibratedConnections(const Catalog& catalog, const SceneModel& model,
                                const SceneJson& draft, const SceneJson& request) {
    Require(request.is_object(), "Expected a connection request object");
    const auto operation = Text(request, "operation");
    if (operation == "browse")
        Keys(request, {"operation", "preferences", "source", "owner", "actor", "view", "axis",
                       "direction", "scope", "type", "query", "offset", "limit"});
    else if (operation == "preview" || operation == "preview-update")
        Keys(request, {"operation", "preferences", "owner", "expectedRevision", "link"});
    else if (operation == "save" || operation == "update" || operation == "remove")
        Keys(request, {"operation", "preferences", "owner", "expectedRevision", "nextRevision", "link"});
    else {
        Require(operation == "validate" || operation == "apply" || operation == "cancel", "Unknown connection operation");
        Keys(request, {"operation", "preferences"});
    }
    Require(draft.at("catalogRef") == catalog.Reference(), "Connections require the loaded catalog revision");
    Require(draft.at("activeCharacterIds").is_array() && draft.at("activeCharacterIds").size() <= MaxActors,
            "Connections permit at most eight active actors");
    model.Evaluate(draft);
    J result = Envelope(catalog, operation);
    const auto supplied = request.value("preferences", J{});
    if (!CheckSaved(catalog, supplied, result)) return result;
    const Fields fields(catalog.ModelGraph(), model);
    auto preferences = ReadPreferences(catalog, fields, Options(supplied));
    if (operation == "browse") Browse(fields, model, draft, request, preferences, result);
    else if (operation == "preview" || operation == "preview-update" || operation == "save" ||
             operation == "update" || operation == "remove")
        Edit(catalog, fields, model, draft, request, operation, std::move(preferences), result);
    else {
        const auto document = operation == "cancel" ? supplied : Document(catalog, preferences);
        if (operation == "cancel") result["status"] = "cancelled";
        Saved(result, document);
        if (operation == "apply") result["weightedOptions"] = Options(document);
    }
    return result;
}
} // namespace catgirl::engine
