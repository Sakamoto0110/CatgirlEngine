#include <CatgirlGraphEngine/CatgirlGraphEngine.h>

#include "CalibratedConnections.hpp"
#include "Catalog.hpp"
#include "JsonInput.hpp"
#include "OverlayRules.hpp"
#include "StudioNpcRules.hpp"
#include "StudioSceneEdit.hpp"
#include "StudioSceneRules.hpp"
#include "StudioSelectionRules.hpp"
#include "WeightedSelection.hpp"

#include <algorithm>
#include <limits>
#include <memory>
#include <stdexcept>
#include <variant>

using namespace catgirl::engine;

struct cge_buffer { std::string bytes; };
struct cge_catalog { std::shared_ptr<const Catalog> data; };
struct cge_constraints {
    std::shared_ptr<const Catalog> catalog;
    ConstraintSession session;
    explicit cge_constraints(std::shared_ptr<const Catalog> owner) : catalog(std::move(owner)), session(catalog->ModelGraph()) {}
};
struct cge_search {
    std::shared_ptr<const Catalog> catalog;
    std::variant<std::unique_ptr<ConfigurationSearch>, SceneSearch> worker;
};

namespace {
using J = SceneJson;
using namespace std::string_view_literals;

class ApiError : public std::runtime_error {
public:
    ApiError(cge_status status, const char* message) : std::runtime_error(message), status(status) {}
    cge_status status;
};

template<class Function>
cge_status Call(cge_buffer** error, Function&& function) noexcept {
    if (error) *error = nullptr;
    const auto fail = [&](cge_status status, const char* message) {
        if (error) {
            try { *error = new cge_buffer{message}; }
            catch (...) {}
        }
        return status;
    };
    try { function(); }
    catch (const ApiError& failure) { return fail(failure.status, failure.what()); }
    catch (const J::parse_error& failure) { return fail(CGE_INVALID_JSON, failure.what()); }
    catch (const J::exception& failure) { return fail(CGE_INVALID_ARGUMENT, failure.what()); }
    catch (const std::invalid_argument& failure) { return fail(CGE_INVALID_ARGUMENT, failure.what()); }
    catch (const std::bad_alloc&) { return fail(CGE_OUT_OF_MEMORY, "Insufficient memory"); }
    catch (...) { return fail(CGE_INTERNAL_ERROR, "Unexpected engine error"); }
    return CGE_OK;
}

template<class T>
const T& Checked(const T* pointer) {
    if (!pointer) throw std::invalid_argument("A required pointer was null");
    return *pointer;
}

template<class T, class Function>
cge_status Output(T** out, cge_buffer** error, Function&& function) noexcept {
    if (out) *out = nullptr;
    return Call(error, [&] {
        Checked(out);
        if (static_cast<const void*>(out) == static_cast<const void*>(error))
            throw std::invalid_argument("Use separate result and error slots");
        *out = function().release();
    });
}

std::string_view View(cge_utf8 text) {
    if (text.size == 0) return {};
    Checked(text.data);
    if (text.size > std::numeric_limits<std::size_t>::max()) throw std::invalid_argument("Input view is too large");
    return {text.data, static_cast<std::size_t>(text.size)};
}

cge_utf8 View(std::string_view value) {
    return {value.data(), value.size()};
}

template<class Json>
std::unique_ptr<cge_buffer> Encode(const Json& json) {
    return std::make_unique<cge_buffer>(cge_buffer{json.dump()});
}

J OptionalJson(cge_utf8 text) {
    const auto bytes = View(text);
    return bytes.empty() ? J::object() : ParseJson(bytes);
}

StudioSelectionOutfit StudioOutfit(const Catalog& catalog, const StudioJson& request) {
    const auto& outfits = catalog.StudioOutfits();
    const auto provided = StudioField(request, "model");
    const auto model = provided.is_null() ? catalog.DefaultOutfitModel() : provided.get<std::string>();
    return {
        [&outfits, model] { return StudioJson(outfits.Defaults(model)); },
        [&outfits, model](std::string_view field, std::string_view value) {
            return StudioJson(outfits.Normalize(model, field, value));
        },
        [&outfits, model](const StudioJson& values) {
            return StudioJson(outfits.Execute({{"values", J(values)}}, {{"operation", "inspect"}, {"model", model}}));
        }
    };
}

const SceneModel& Scene(const Catalog& catalog) {
    const auto* model = catalog.Scene();
    if (!model) throw ApiError(CGE_INVALID_CATALOG, "Scene operations require manifest and rules");
    return *model;
}

template<class Function>
void Batch(std::size_t size, uint64_t first, uint64_t count, Function&& row) {
    if (first > size) throw std::invalid_argument("Batch starts past the end of the collection");
    const auto end = first + std::min<uint64_t>(count, size - first);
    for (auto index = static_cast<std::size_t>(first); index < end; ++index) row(index);
}

Vertex Resolve(const Graph& graph, std::string_view id) {
    const auto found = graph.ids.find(std::string(id));
    if (found == graph.ids.end()) throw ApiError(CGE_NOT_FOUND, "Canonical graph ID was not found");
    return found->second;
}

J Id(const Graph& graph, Vertex vertex) {
    return vertex == NoConstraintVertex ? J{} : J(graph.At(vertex).id);
}

J Reason(const Graph& graph, const std::optional<ConstraintReason>& reason) {
    if (!reason) return {};
    J values = J::array();
    for (const auto vertex : reason->values) values.push_back(Id(graph, vertex));
    return {{"role", RuleRoleName(reason->role)}, {"declaration", Id(graph, reason->declaration)},
        {"values", std::move(values)}, {"explanation", reason->explanation}};
}

std::string_view KindName(ConstraintKind kind) {
    switch (kind) {
    case ConstraintKind::Independent: return "independent";
    case ConstraintKind::Theme: return "theme";
    case ConstraintKind::Mode: return "mode";
    case ConstraintKind::Piece: return "piece";
    case ConstraintKind::Property: return "property";
    case ConstraintKind::Action: return "action";
    }
    return {};
}

J Domains(const cge_constraints& handle, uint64_t first, uint64_t count) {
    const auto& graph = handle.catalog->ModelGraph();
    const auto& session = handle.session;
    const auto domains = session.Domains();
    J result = J::array();
    Batch(domains.size(), first, count, [&](std::size_t index) {
        const auto& domain = domains[index];
        J options = J::array();
        for (const auto& option : domain.options) {
            const auto exclusion = session.ExclusionSlot(index, option.value);
            options.push_back({{"value", Id(graph, option.value)}, {"state", OptionStateName(option.state)},
                {"selected", option.selected}, {"reason", Reason(graph, option.reason)},
                {"exclusionSlot", exclusion ? J(*exclusion) : J{}}});
        }
        result.push_back({{"index", index}, {"axis", Id(graph, domain.scope.axis)}, {"slot", Id(graph, domain.scope.slot)},
            {"kind", KindName(session.Kind(index))}, {"multiple", session.Multiple(index)},
            {"applicability", OptionStateName(domain.applicability)}, {"options", std::move(options)},
            {"context", Reason(graph, domain.context)}, {"suggestion", Reason(graph, domain.suggestion)}});
    });
    J changes = J::array();
    for (const auto& change : session.Changes())
        changes.push_back({{"domain", change.domain}, {"value", Id(graph, change.value)}, {"state", OptionStateName(change.state)}});
    const auto profiles = session.Profiles();
    J garments = J::array();
    for (const auto& profile : profiles.garments)
        garments.push_back({{"slot", Id(graph, profile.slot)}, {"piece", Id(graph, profile.piece)},
            {"declaration", Id(graph, profile.declaration)}, {"profile", Id(graph, profile.profile)}});
    return {{"domainCount", domains.size()}, {"revision", session.Revision()}, {"conflictCount", session.ConflictCount()},
        {"lastPasses", session.LastPasses()}, {"lastDomains", session.LastDomains()}, {"domains", std::move(result)},
        {"changes", std::move(changes)}, {"profiles", {{"complete", profiles.complete},
            {"legacy", Id(graph, profiles.legacy.value_or(NoConstraintVertex))}, {"garments", std::move(garments)}}}};
}

ConstraintScope Scope(const Graph& graph, const J& row) {
    const auto& axis = row.at("axis").get_ref<const std::string&>();
    const auto slot = row.find("slot");
    return {Resolve(graph, axis),
        slot == row.end() || slot->is_null() ? NoConstraintVertex : Resolve(graph, slot->get_ref<const std::string&>())};
}

std::vector<ScopedValue> ScopedValues(const Graph& graph, const J& query, const char* key) {
    std::vector<ScopedValue> values;
    if (const auto entries = query.find(key); entries != query.end()) {
        if (!entries->is_array()) throw std::invalid_argument("Expected an array of scoped choices");
        for (const auto& row : *entries)
            values.push_back({Scope(graph, row), Resolve(graph, row.at("value").get_ref<const std::string&>())});
    }
    return values;
}

uint64_t Unsigned(const J& query, const char* key, uint64_t fallback) {
    const auto value = query.find(key);
    if (value == query.end()) return fallback;
    if (value->is_number_unsigned()) return value->get<uint64_t>();
    throw std::invalid_argument("Search limits and seed must be unsigned integers");
}

SearchQuery ConfigurationQuery(const Graph& graph, const J& request) {
    if (!request.is_object()) throw std::invalid_argument("Expected a configuration query object");
    SearchQuery query;
    const auto mode = request.value("mode", std::string("find"));
    if (mode == "find") query.mode = SearchMode::Find;
    else if (mode == "enumerate") query.mode = SearchMode::Enumerate;
    else if (mode == "count") query.mode = SearchMode::Count;
    else if (mode == "sample") query.mode = SearchMode::Sample;
    else throw std::invalid_argument("Unsupported search mode");
    query.maxStates = static_cast<std::size_t>(std::min<uint64_t>(Unsigned(request, "maxStates", query.maxStates), 10'000'000));
    query.maxResults = static_cast<std::size_t>(std::min<uint64_t>(Unsigned(request, "maxResults", query.maxResults), 50'000));
    query.maxTime = std::chrono::milliseconds(std::min<uint64_t>(Unsigned(request, "milliseconds", query.maxTime.count()), 60'000));
    query.seed = Unsigned(request, "seed", query.seed);
    if (const auto scopes = request.find("scopes"); scopes != request.end()) {
        if (!scopes->is_array()) throw std::invalid_argument("Expected a search scope array");
        for (const auto& row : *scopes) {
            SearchScope scope{Scope(graph, row), {}};
            if (const auto values = row.find("values"); values != row.end()) {
                if (!values->is_array()) throw std::invalid_argument("Expected a canonical option pool");
                auto& pool = scope.allowed.emplace();
                for (const auto& choice : *values) pool.push_back(Resolve(graph, choice.get_ref<const std::string&>()));
            }
            query.scopes.push_back(std::move(scope));
        }
    }
    query.locks = ScopedValues(graph, request, "locks");
    query.contains = ScopedValues(graph, request, "contains");
    query.neutral = ScopedValues(graph, request, "neutral");
    return query;
}

std::string_view UseName(ValueUse use) {
    switch (use) {
    case ValueUse::Effective: return "effective";
    case ValueUse::Hidden: return "hidden";
    case ValueUse::Inapplicable: return "inapplicable";
    case ValueUse::Neutral: return "neutral";
    }
    return {};
}

J ConfigurationReport(const Graph& graph, const SearchReport& report) {
    J witnesses = J::array();
    for (const auto& witness : report.witnesses) {
        J raw = J::array();
        for (const auto& row : witness.raw)
            raw.push_back({{"axis", Id(graph, row.choice.scope.axis)}, {"slot", Id(graph, row.choice.scope.slot)},
                {"value", Id(graph, row.choice.value)}, {"use", UseName(row.use)}, {"locked", row.locked}});
        witnesses.push_back(std::move(raw));
    }
    return {{"status", SearchStatusName(report.status)}, {"stop", SearchStopName(report.stop)},
        {"states", report.states}, {"pruned", report.pruned}, {"conflicts", report.conflicts},
        {"unresolved", report.unresolved}, {"propagationPasses", report.propagationPasses}, {"elapsedMs", report.elapsedMs},
        {"countExact", report.countExact}, {"rawCount", report.rawCount}, {"effectiveCount", report.effectiveCount},
        {"independentCardinality", report.independentCardinality ? J(*report.independentCardinality) : J{}},
        {"firstConflict", Reason(graph, report.firstConflict)}, {"witnesses", std::move(witnesses)}};
}

J Edit(const Catalog& catalog, J draft, const J& request) {
    const auto& model = Scene(catalog);
    draft = model.Rebase(draft);
    if (draft.at("catalogRef") != catalog.Reference())
        throw ApiError(CGE_CATALOG_MISMATCH, "Catalog revision mismatch");
    J report;
    const auto op = request.at("operation").get<std::string>();
    if (op == "copyTraits")
        report = model.CopyTraits(draft, request.at("sourceId"), request.at("targetId"), request.at("fields"));
    else if (op == "action") model.ChangeAction(draft, request.at("characterId"), request.at("actionId"));
    else if (op == "interactionType") model.ChangeInteractionType(draft, request.at("interactionId"), request.at("typeId"));
    else if (op == "activate") {
        draft["activeCharacterIds"] = request.at("activeCharacterIds");
        if (draft.contains("legacy") && draft.at("activeCharacterIds").size() != 1)
            draft["legacy"]["compatibility"] = false;
    } else if (op == "rename") {
        draft.at("characters").at(request.at("characterId").get<std::string>())["alias"] = request.at("alias");
    } else if (op == "createCharacter") report = model.NewCharacter(draft, request.at("id"), request.value("alias", ""));
    else if (op == "removeCharacter") report = model.RemoveCharacter(draft, request.at("id"));
    else if (op == "preset") draft = model.ApplyPreset(draft, request.at("presetId"), request.at("roles"), request.at("instanceId"));
    else if (op == "promote" && draft.contains("legacy")) draft["legacy"]["compatibility"] = false;
    else throw std::invalid_argument("Unsupported scene edit");
    auto evaluation = model.Evaluate(draft);
    return {{"draft", std::move(draft)}, {"report", std::move(report)}, {"evaluation", std::move(evaluation)}};
}
}  // namespace

extern "C" {
uint32_t CGE_CALL cge_v1_abi_version(void) { return CGE_ABI_VERSION; }
cge_utf8 CGE_CALL cge_v1_version(void) { return View(CGE_PRODUCT_VERSION); }
cge_utf8 CGE_CALL cge_v1_buffer_view(const cge_buffer* buffer) { return buffer ? View(buffer->bytes) : cge_utf8{}; }
void CGE_CALL cge_v1_buffer_release(cge_buffer* buffer) { delete buffer; }

cge_status CGE_CALL cge_v1_catalog_open(cge_utf8 manifest, cge_utf8 graph, cge_utf8 rules, cge_catalog** out, cge_buffer** error) {
    return Output(out, error, [&] {
        const auto manifestBytes = View(manifest), graphBytes = View(graph), rulesBytes = View(rules);
        try {
            return std::make_unique<cge_catalog>(cge_catalog{std::make_shared<const Catalog>(manifestBytes, graphBytes, rulesBytes)});
        } catch (const std::bad_alloc&) { throw; }
        catch (const J::parse_error&) { throw; }
        catch (const std::exception& failure) { throw ApiError(CGE_INVALID_CATALOG, failure.what()); }
    });
}

void CGE_CALL cge_v1_catalog_release(cge_catalog* catalog) { delete catalog; }

cge_status CGE_CALL cge_v1_graph_read(const cge_catalog* catalog, cge_graph_section section,
                                      uint64_t first, uint64_t count, cge_buffer** out, cge_buffer** error) {
    return Output(out, error, [&] {
        const auto& data = *Checked(catalog).data;
        if (section == CGE_GRAPH_METADATA || section == CGE_GRAPH_LAYOUT || section == CGE_GRAPH_RELATION_ROLES) {
            if (first || count) throw std::invalid_argument("Object sections require first=count=0");
            if (section == CGE_GRAPH_LAYOUT) return Encode(data.Layout());
            if (section == CGE_GRAPH_RELATION_ROLES) {
                J roles = J::object();
                for (const auto& edge : data.ModelGraph().edges)
                    if (!roles.contains(edge.type)) roles[edge.type] = RuleRoleName(RelationRole(edge.type));
                return Encode(roles);
            }
            auto metadata = data.Metadata();
            metadata["catalogRef"] = data.Scene() ? J(data.Reference()) : J{};
            return Encode(metadata);
        }
        const J* rows = nullptr;
        switch (section) {
        case CGE_GRAPH_VERTICES: rows = &data.Vertices(); break;
        case CGE_GRAPH_EDGES: rows = &data.Edges(); break;
        case CGE_GRAPH_DIMENSIONS: rows = &data.Dimensions(); break;
        default: throw std::invalid_argument("Unknown graph section");
        }
        J result = J::array();
        Batch(rows->size(), first, count, [&](std::size_t i) { result.push_back((*rows)[i]); });
        return Encode(result);
    });
}

cge_status CGE_CALL cge_v1_constraints_open(const cge_catalog* catalog, cge_constraints** out, cge_buffer** error) {
    return Output(out, error, [&] { return std::make_unique<cge_constraints>(Checked(catalog).data); });
}

void CGE_CALL cge_v1_constraints_release(cge_constraints* session) { delete session; }

cge_status CGE_CALL cge_v1_constraints_read(const cge_constraints* session, uint64_t first, uint64_t count,
                                            cge_buffer** out, cge_buffer** error) {
    return Output(out, error, [&] { return Encode(Domains(Checked(session), first, count)); });
}

cge_status CGE_CALL cge_v1_constraints_toggle(cge_constraints* session, cge_utf8 axis, cge_utf8 slot,
                                              cge_utf8 value, uint32_t* changed, cge_buffer** error) {
    if (changed) *changed = 0;
    return Call(error, [&] {
        Checked(changed);
        const auto& graph = Checked(session).catalog->ModelGraph();
        auto& model = session->session;
        const auto scope = model.Find({Resolve(graph, View(axis)), slot.size ? Resolve(graph, View(slot)) : NoConstraintVertex});
        if (!scope) throw ApiError(CGE_NOT_FOUND, "Constraint scope was not found");
        *changed = model.Toggle(*scope, Resolve(graph, View(value)));
    });
}

cge_status CGE_CALL cge_v1_search_open(const cge_catalog* catalog, const cge_constraints* session,
                                       cge_utf8 query, cge_search** out, cge_buffer** error) {
    return Output(out, error, [&] {
        const auto owner = Checked(catalog).data;
        if (session && session->catalog != owner)
            throw ApiError(CGE_CATALOG_MISMATCH, "The constraint session belongs to another catalog");
        const auto& graph = owner->ModelGraph();
        auto request = ConfigurationQuery(graph, ParseJson(View(query)));
        if (session) {
            for (const auto& lock : DraftLocks(session->session))
                if (std::ranges::find(request.locks, lock) == request.locks.end()) request.locks.push_back(lock);
        }
        return std::make_unique<cge_search>(cge_search{owner, std::make_unique<ConfigurationSearch>(graph, std::move(request))});
    });
}

cge_status CGE_CALL cge_v1_scene_search_open(const cge_catalog* catalog, cge_utf8 draft, cge_utf8 request,
                                             cge_search** out, cge_buffer** error) {
    return Output(out, error, [&] {
        const auto owner = Checked(catalog).data;
        const auto query = ParseJson(View(request));
        return std::make_unique<cge_search>(cge_search{owner,
            Scene(*owner).BeginSearch(ParseJson(View(draft)), query.at("owner").get_ref<const std::string&>(), query)});
    });
}

void CGE_CALL cge_v1_search_release(cge_search* search) { delete search; }

cge_status CGE_CALL cge_v1_search_advance(cge_search* search, uint32_t milliseconds, uint32_t* done, cge_buffer** error) {
    if (done) *done = 0;
    return Call(error, [&] {
        Checked(done);
        Checked(search);
        const std::chrono::milliseconds slice(milliseconds);
        if (auto* worker = std::get_if<SceneSearch>(&search->worker)) {
            worker->Advance(slice);
            *done = worker->Done();
        } else {
            const auto& configuration = std::get<std::unique_ptr<ConfigurationSearch>>(search->worker);
            if (milliseconds && configuration->Report().stop == SearchStop::Running) configuration->Advance(slice);
            *done = configuration->Report().stop != SearchStop::Running;
        }
    });
}

cge_status CGE_CALL cge_v1_search_cancel(cge_search* search, cge_buffer** error) {
    return Call(error, [&] {
        Checked(search);
        if (auto* worker = std::get_if<SceneSearch>(&search->worker)) worker->Cancel();
        else std::get<std::unique_ptr<ConfigurationSearch>>(search->worker)->Cancel();
    });
}

cge_status CGE_CALL cge_v1_search_read(const cge_search* search, cge_buffer** out, cge_buffer** error) {
    return Output(out, error, [&] {
        const auto& handle = Checked(search);
        if (const auto* worker = std::get_if<SceneSearch>(&handle.worker)) return Encode(worker->Report());
        const auto& worker = std::get<std::unique_ptr<ConfigurationSearch>>(handle.worker);
        return Encode(ConfigurationReport(handle.catalog->ModelGraph(), worker->Report()));
    });
}

cge_status CGE_CALL cge_v1_scene_execute(const cge_catalog* catalog, cge_scene_operation operation,
                                         cge_utf8 input, cge_utf8 request, cge_buffer** out, cge_buffer** error) {
    return Output(out, error, [&] {
        const auto& data = *Checked(catalog).data;
        if (operation == CGE_SCENE_OVERLAY_CHECK)
            return Encode(EvaluateOverlay(data.ModelGraph(),
                ParseJson(View(input), std::numeric_limits<std::size_t>::max()), OptionalJson(request)));
        const auto& model = Scene(data);
        if (operation == CGE_SCENE_STUDIO_OUTFIT)
            return Encode(data.StudioOutfits().Execute(ParseJson(View(input)), OptionalJson(request)));
        if (operation == CGE_SCENE_STUDIO_PROJECT || operation == CGE_SCENE_STUDIO_SELECTION ||
            operation == CGE_SCENE_STUDIO_EDIT || operation == CGE_SCENE_STUDIO_NPC) {
            const auto bytes = View(request);
            const auto options = bytes.empty() ? StudioJson::object() : ParseJson<StudioJson>(bytes);
            if (!options.is_object()) throw std::invalid_argument("Expected a Studio request object");
            auto draft = ParseJson<StudioJson>(View(input));
            const auto outfit = StudioOutfit(data, options);
            const auto selection = [&](const StudioJson& selected, const StudioJson& query) {
                return ExecuteStudioSelection(data.StudioData(), selected, query, outfit);
            };
            if (operation == CGE_SCENE_STUDIO_SELECTION && options.contains("operation"))
                return Encode(selection(draft, options));
            if (operation == CGE_SCENE_STUDIO_EDIT)
                return Encode(ExecuteStudioSceneEdit(data.StudioData(), data.Reference(), model, std::move(draft), options, selection));
            if (operation == CGE_SCENE_STUDIO_NPC)
                return Encode(ExecuteStudioNpc(data.StudioData(), draft, options, outfit));
            const StudioSceneRules studio(data.StudioData(), data.Reference(), selection);
            return Encode(operation == CGE_SCENE_STUDIO_PROJECT ? studio.Project(std::move(draft)) : studio.Selection(draft, options));
        }
        auto draft = ParseJson(View(input));
        const auto options = OptionalJson(request);
        switch (operation) {
        case CGE_SCENE_CONNECTIONS:
            if (draft.contains("catalogRef") && draft.at("catalogRef").is_string() &&
                draft.at("catalogRef") != data.Reference())
                throw ApiError(CGE_CATALOG_MISMATCH, "Connections require the loaded catalog revision");
            return Encode(CalibratedConnections(data, model, draft, options));
        case CGE_SCENE_WEIGHTED_RANK:
        case CGE_SCENE_WEIGHTED_SAMPLE: {
            const auto checkCatalog = [&](const J& identity) {
                if (identity.contains("catalogRef") && identity.at("catalogRef").is_string() &&
                    identity.at("catalogRef") != data.Reference())
                    throw ApiError(CGE_CATALOG_MISMATCH, "Weighted selection requires the loaded catalog revision");
            };
            checkCatalog(draft);
            if (options.contains("preferences")) checkCatalog(options.at("preferences"));
            return Encode(WeightedSelection(data, model, draft, options, operation == CGE_SCENE_WEIGHTED_SAMPLE));
        }
        case CGE_SCENE_EVALUATE: return Encode(model.Evaluate(draft));
        case CGE_SCENE_REBASE: return Encode(model.Rebase(draft));
        case CGE_SCENE_MIGRATE: return Encode(model.Migrate(draft, options.value("characterId", "legacy-character"),
                                                             options.value("sourceCatalogRef", "")));
        case CGE_SCENE_QUERY: return Encode(model.Search(draft, options.at("owner").get<std::string>(), options));
        case CGE_SCENE_EDIT: return Encode(Edit(data, std::move(draft), options));
        default: throw std::invalid_argument("Unknown scene operation");
        }
    });
}
}  // extern "C"
