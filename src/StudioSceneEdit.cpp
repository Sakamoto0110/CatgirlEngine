#include "StudioSceneEdit.hpp"

#include "CatalogRevision.hpp"
#include "StudioSelectionRules.hpp"

#include <set>
#include <utility>
#include <vector>

namespace catgirl::engine {
namespace {
using J = StudioJson;
using namespace std::string_view_literals;

constexpr auto DraftSchema = "catgirl.scene-draft/1"sv;
constexpr auto LegacyCatalogRef = "expansion-02:d540ab7061a00577d87d823a8fb120ad19eaa4e9"sv;
constexpr std::array TargetFields{"focus"sv, "camera"sv, "composition"sv};
constexpr std::size_t EditorCapacity = 2;

void Require(bool condition, const char* message) {
    if (!condition) throw std::invalid_argument(message);
}

const J& ArrayField(const J& owner, std::string_view key) {
    static const auto empty = J::array();
    const auto& value = StudioField(owner, key);
    return value.is_array() ? value : empty;
}

const J& ObjectField(const J& owner, std::string_view key) {
    static const auto empty = J::object();
    const auto& value = StudioField(owner, key);
    return value.is_object() ? value : empty;
}

void Clear(J& object, std::string_view key) {
    if (object.is_object()) object.erase(std::string(key));
}

void StoreOptional(J& object, std::string_view key, const J& value) {
    if (value.is_null()) Clear(object, key);
    else object[std::string(key)] = value;
}

bool ValidId(std::string_view id) {
    const auto alphanumeric = [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    };
    return !id.empty() && alphanumeric(id.front()) && std::ranges::all_of(id, [&](char c) {
        return alphanumeric(c) || c == '.' || c == '_' || c == ':' || c == '-';
    });
}

bool Locked(const J& owner, std::string_view field) {
    return StudioSelectionIsLocked(ArrayField(owner, "locks"), field);
}

void Promote(J& draft) {
    if (StudioField(StudioField(draft, "legacy"), "compatibility") == true)
        draft["legacy"]["compatibility"] = false;
}

J DefinitionIds(const J& rows, const J* allowed = nullptr) {
    auto ids = J::array();
    for (const auto& row : rows) {
        const auto& id = row.at("id");
        if (!allowed || StudioHas(*allowed, id)) ids.push_back(id);
    }
    return ids;
}

J EndpointIds(const J& active, const J& endpoint) {
    auto ids = active;
    if (!StudioHas(active, endpoint)) ids.push_back(endpoint);
    return ids;
}

bool BothActive(const J& active, const J& relation) {
    return StudioHas(active, StudioField(relation, "sourceId")) &&
        StudioHas(active, StudioField(relation, "targetId"));
}

J SceneTargets(const J& draft) {
    auto targets = J::array({{{"kind", "scene"}}});
    const auto& active = ArrayField(draft, "activeCharacterIds");
    for (const auto& id : active) targets.push_back({{"kind", "character"}, {"id", id}});
    for (const auto& relation : ArrayField(draft, "interactions"))
        if (BothActive(active, relation)) targets.push_back({{"kind", "interaction"}, {"id", relation.at("id")}});
    return targets;
}

J PreferredOrder(const J& draft) {
    const auto& characters = ObjectField(draft, "characters");
    auto order = J::array();
    for (const auto& id : ArrayField(StudioField(draft, "scene"), "studioActiveOrder"))
        if (id.is_string() && characters.contains(StudioString(id)) && !StudioHas(order, id)) order.push_back(id);
    return order.empty() ? ArrayField(draft, "activeCharacterIds") : order;
}

J CopySourceIds(const J& draft, std::string_view targetId) {
    auto sources = J::array();
    const auto& characters = ObjectField(draft, "characters");
    if (characters.contains(std::string(targetId)))
        for (const auto& [id, actor] : characters.items())
            if (id != targetId) sources.push_back(id);
    return sources;
}

J EditorDomains(const StudioRuleData& data, const J& draft, const J& request) {
    const auto& active = ArrayField(draft, "activeCharacterIds");
    const auto& types = data.rules.at("interactionTypes");
    auto identities = J::array();
    for (const auto& [id, definition] : data.catalog.at("vars").items())
        if (StudioField(definition, "identity") == true) identities.push_back(id);
    auto inactive = J::array();
    for (const auto& [id, actor] : ObjectField(draft, "characters").items())
        if (!StudioHas(active, id)) inactive.push_back(id);
    auto relations = J::array();
    for (const auto& relation : ArrayField(draft, "interactions")) {
        const auto& definition = StudioDefinition(types, StudioString(relation, "typeId"));
        const auto& allowed = ArrayField(definition, "allowedResponseIds");
        relations.push_back({
            {"id", relation.at("id")},
            {"sourceIds", EndpointIds(active, relation.at("sourceId"))},
            {"targetIds", EndpointIds(active, relation.at("targetId"))},
            {"responseIds", DefinitionIds(data.rules.at("responseTypes"), &allowed)},
            {"responseEnabled", BothActive(active, relation) && !allowed.empty()}
        });
    }
    J actorDomain;
    const auto characterId = StudioString(request, "characterId");
    const auto& actor = StudioField(StudioField(draft, "characters"), characterId);
    if (actor.is_object()) {
        const auto& actions = data.rules.at("actions");
        const auto& definition = StudioDefinition(actions, StudioString(StudioField(actor, "action"), "actionId"));
        const auto& allowed = ArrayField(definition, "allowedAction2Ids");
        const auto complementLocked = Locked(actor, "action.action2Id");
        actorDomain = {
            {"prefabIds", DefinitionIds(data.prefabs.at("prefabs"))},
            {"actionIds", DefinitionIds(actions)},
            {"actionEnabled", !Locked(actor, "action.actionId") && !complementLocked},
            {"action2Ids", DefinitionIds(data.rules.at("action2"), &allowed)},
            {"action2Enabled", !complementLocked},
            {"copySourceIds", CopySourceIds(draft, characterId)}
        };
    }
    return {
        {"scenePresetIds", DefinitionIds(data.rules.at("scenePresets"))},
        {"sceneTargetFields", active.empty() ? J::array() : J(TargetFields)},
        {"sceneTargets", SceneTargets(draft)},
        {"inactiveCharacterIds", std::move(inactive)},
        {"preferredCharacterIds", PreferredOrder(draft)},
        {"interactionTypeIds", DefinitionIds(types)},
        {"canCreateInteraction", active.size() == 2 && !types.empty()},
        {"identityFields", std::move(identities)},
        {"interactions", std::move(relations)},
        {"actor", std::move(actorDomain)}
    };
}

J ResolveAlias(const J& draft, std::string_view input) {
    const auto& characters = ObjectField(draft, "characters");
    if (characters.contains(std::string(input))) return J::array({input});
    const auto fold = [](std::string_view value) {
        constexpr auto whitespace = " \t\r\n"sv;
        const auto start = value.find_first_not_of(whitespace);
        if (start == std::string_view::npos) return std::string{};
        std::string result(value.substr(start, value.find_last_not_of(whitespace) - start + 1));
        std::ranges::transform(result, result.begin(), [](char c) {
            return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
        });
        return result;
    };
    const auto alias = fold(input);
    std::vector<std::string> matches;
    if (!alias.empty())
        for (const auto& [id, actor] : characters.items())
            if (fold(StudioString(actor, "alias")) == alias) matches.push_back(id);
    std::ranges::sort(matches);
    return matches;
}

void SetActive(J& draft, const J& ids) {
    Require(ids.is_array(), "Active characters must be distinct existing IDs.");
    const auto& characters = ObjectField(draft, "characters");
    std::set<std::string> seen;
    for (const auto& item : ids)
        Require(item.is_string() && characters.contains(StudioString(item)) && seen.insert(StudioString(item)).second,
            "Active characters must be distinct existing IDs.");
    draft["activeCharacterIds"] = ids;
    if (ids.size() != 1) Promote(draft);
}

void SelectAction(const StudioRuleData& data, J& draft, J& actor, const J& next) {
    Require(!Locked(actor, "action.actionId") && !Locked(actor, "action.action2Id"), "Action or complement is locked.");
    Require(next.is_null() || (next.is_string() && !StudioDefinition(data.rules.at("actions"), StudioString(next)).is_null()),
        "Unknown action.");
    auto& action = actor["action"];
    if (action.is_null()) action = J::object();
    const auto previous = StudioField(action, "actionId");
    if (previous != next) {
        const auto complement = StudioField(action, "action2Id");
        if (previous.is_string() && complement.is_string()) action["retainedAction2"][StudioString(previous)] = complement;
        const auto restored = StudioField(StudioField(action, "retainedAction2"), StudioString(next));
        StoreOptional(action, "actionId", next);
        StoreOptional(action, "action2Id", next.is_null() ? J{} : restored);
    }
    Promote(draft);
}

void SelectComplement(const StudioRuleData& data, J& draft, J& actor, const J& next) {
    Require(!Locked(actor, "action.action2Id"), "Action complement is locked.");
    auto& action = actor["action"];
    const auto current = StudioString(action, "actionId");
    const auto& definition = StudioDefinition(data.rules.at("actions"), current);
    Require(next.is_null() || (next.is_string() && StudioHas(ArrayField(definition, "allowedAction2Ids"), next)),
        "Unsupported complement for the selected action.");
    if (action.is_null()) action = J::object();
    StoreOptional(action, "action2Id", next);
    if (next.is_null() && action.contains("retainedAction2")) Clear(action["retainedAction2"], current);
    Promote(draft);
}

void SelectInteractionType(const StudioRuleData& data, J& draft, J& relation, const J& next) {
    Require(next.is_string() && !StudioDefinition(data.rules.at("interactionTypes"), StudioString(next)).is_null(),
        "Unknown interaction type.");
    const auto previous = StudioString(relation, "typeId");
    if (StudioField(relation, "typeId") != next) {
        const auto response = StudioField(relation, "response");
        if (response.is_object()) relation["retainedResponses"][previous] = response;
        const auto restored = StudioField(StudioField(relation, "retainedResponses"), StudioString(next));
        relation["typeId"] = next;
        StoreOptional(relation, "response", restored);
    }
    Promote(draft);
}

void SelectResponse(const StudioRuleData& data, J& relation, const J& next) {
    const auto current = StudioString(relation, "typeId");
    const auto& definition = StudioDefinition(data.rules.at("interactionTypes"), current);
    Require(next.is_null() || (next.is_string() && StudioHas(ArrayField(definition, "allowedResponseIds"), next)),
        "Unsupported response for the selected interaction.");
    StoreOptional(relation, "response", next.is_null() ? J{} : J{{"typeId", next}});
    if (next.is_null() && relation.contains("retainedResponses")) Clear(relation["retainedResponses"], current);
}

void EditRelation(const StudioRuleData& data, J& draft, const J& request, std::string_view operation) {
    const auto id = request.at("interactionId").get<std::string>();
    auto& relations = draft["interactions"];
    if (relations.is_null()) relations = J::array();
    const auto relation = std::ranges::find_if(relations, [&](const auto& row) { return StudioString(row, "id") == id; });
    const auto& active = ArrayField(draft, "activeCharacterIds");
    if (operation == "createInteraction") {
        const auto& source = request.at("sourceId");
        const auto& target = request.at("targetId");
        const auto& type = request.at("typeId");
        Require(ValidId(id) && relation == relations.end(), "Choose a unique interaction ID.");
        Require(source.is_string() && target.is_string() && source != target, "Choose distinct participants.");
        Require(StudioHas(active, source) && StudioHas(active, target), "Choose active participants.");
        Require(type.is_string() && !StudioDefinition(data.rules.at("interactionTypes"), StudioString(type)).is_null(),
            "Unknown interaction type.");
        relations.push_back({{"id", id}, {"sourceId", source}, {"targetId", target}, {"typeId", type}});
        return;
    }
    Require(relation != relations.end(), "Unknown interaction ID.");
    if (operation == "removeInteraction") relations.erase(relation);
    else if (operation == "interactionType") SelectInteractionType(data, draft, *relation, request.at("typeId"));
    else if (operation == "response") SelectResponse(data, *relation, StudioField(request, "typeId"));
    else {
        Require(request.contains("sourceId") != request.contains("targetId"), "Choose one interaction endpoint.");
        const auto source = request.contains("sourceId");
        const auto field = source ? "sourceId" : "targetId";
        const auto& next = request.at(field);
        Require(next.is_string() && next != StudioField(*relation, source ? "targetId" : "sourceId"),
            "Choose distinct participants.");
        Require(StudioHas(active, next) || next == StudioField(*relation, field), "Choose an eligible participant.");
        (*relation)[field] = next;
    }
}

void SetSceneTarget(J& draft, const J& request) {
    const auto field = request.at("field").get<std::string>();
    Require(std::ranges::find(TargetFields, field) != TargetFields.end(), "Unknown scene target field.");
    const auto& target = StudioField(request, "target");
    if (!target.is_null()) {
        const auto kind = StudioString(target, "kind");
        J key = {{"kind", kind}};
        if (kind != "scene") key["id"] = StudioField(target, "id");
        Require(StudioHas(SceneTargets(draft), key), "Choose an eligible scene target.");
        Require(kind != "scene" || StudioField(target, "id").is_null(), "The target does not match its declared scope.");
    }
    auto& scene = draft["scene"];
    if (target.is_null() && !scene.contains("targets")) return;
    StoreOptional(scene["targets"], field, target);
}

void ApplyScenePreset(const StudioRuleData& data, J& draft, const J& request) {
    const auto& preset = StudioDefinition(data.rules.at("scenePresets"), request.at("presetId").get<std::string>());
    Require(!preset.is_null(), "Unknown scene preset.");
    auto& scene = draft["scene"];
    for (const auto& [field, value] : ObjectField(StudioField(preset, "scene"), "attributes").items())
        if (StudioSelectionIsGlobal(field) && !Locked(scene, field)) scene["attributes"][field] = value;
}

void CaptureOutfit(J& outfit, std::string_view field, const J& value) {
    if (field == "outfit.mode") {
        outfit["mode"] = value;
        return;
    }
    field.remove_prefix("outfit."sv.size());
    const auto separator = field.find('.');
    auto& slot = outfit["slots"][std::string(field.substr(0, separator))];
    if (separator == field.npos) slot["pieceId"] = value;
    else slot["properties"][std::string(field.substr(separator + 1))] = value;
    if (!slot.contains("properties")) slot["properties"] = J::object();
}

// The flat selection keeps scalar and list values separately so capture follows Studio's stored order.
void CaptureSelection(J& owner, const J& selection, const J& before, bool scene) {
    for (const auto group : {"values", "lists"}) {
        for (const auto& [field, value] : ObjectField(selection, group).items()) {
            if (StudioSelectionIsGlobal(field) != scene || StudioField(StudioField(before, group), field) == value)
                continue;
            if (std::string_view(field).starts_with("outfit.")) CaptureOutfit(owner["outfit"], field, value);
            else owner["attributes"][field] = value;
        }
    }
    if (!scene && StudioField(selection, "prefabId") != StudioField(before, "prefabId"))
        owner["pose"]["prefabId"] = selection.at("prefabId");

    const auto& current = ObjectField(selection, "custom");
    const auto& previous = ObjectField(before, "custom");
    if (owner.contains("custom"))
        for (const auto& [field, value] : previous.items())
            if (StudioSelectionIsGlobal(field) == scene && !current.contains(field)) Clear(owner["custom"], field);
    for (const auto& [field, value] : current.items())
        if (StudioSelectionIsGlobal(field) == scene && StudioField(previous, field) != value) owner["custom"][field] = value;
}

J NewActor(const J& selection) {
    J actor = {{"attributes", J::object()}, {"outfit", J::object()}, {"custom", J::object()}};
    CaptureSelection(actor, selection, J::object(), false);
    auto& outfit = actor.at("outfit");
    if (!outfit.contains("slots")) outfit["slots"] = J::object();
    actor["locks"] = J::array();
    return actor;
}

void SeedCharacter(J& draft, const std::string& id, const StudioSelectionDispatch& select) {
    auto& characters = draft["characters"];
    Require(ValidId(id) && !characters.contains(id), "Choose a unique character ID.");
    const auto defaults = select(J::object(), {{"operation", "defaults"}}).at("selection");
    characters[id] = NewActor(defaults);
}

J EditEditorActivation(J& draft, const J& request, std::string_view operation, const StudioSelectionDispatch& select) {
    auto ids = ArrayField(draft, "activeCharacterIds");
    Require(ids.size() <= EditorCapacity, "This scene exceeds the supported editor capacity.");
    const auto& selected = StudioField(request, "selectedCharacterId");
    if (operation == "reverseActiveOrder") {
        std::ranges::reverse(ids);
        draft["activeCharacterIds"] = ids;
        return {{"preferredCharacterIds", std::move(ids)}};
    }
    if (operation == "replaceActiveCharacter") {
        const auto& next = request.at("characterId");
        Require(next.is_string() && !StudioHas(ids, next), "Choose an inactive character.");
        if (ids.size() == EditorCapacity) {
            const auto position = std::ranges::find(ids, selected);
            Require(position != ids.end(), "Choose an active character to replace.");
            *position = next;
        } else ids.push_back(next);
        SetActive(draft, ids);
        return {{"preferredCharacterIds", std::move(ids)}};
    }

    const auto& countValue = request.at("count");
    Require(countValue.is_number_integer() && countValue >= 0 && countValue <= EditorCapacity,
        "Unsupported active character count.");
    const auto count = countValue.get<std::size_t>();
    const auto preferred = PreferredOrder(draft);
    J remember;
    if (count < ids.size()) {
        remember = ids;
        auto kept = selected.is_null() ? ids.front() : selected;
        Require(count == 0 || StudioHas(ids, kept), "Choose an active character to keep.");
        ids = count == 0 ? J::array() : J::array({std::move(kept)});
    } else if (count > ids.size()) {
        const auto addAvailable = [&](const J& id) {
            if (ids.size() < count && !StudioHas(ids, id)) ids.push_back(id);
        };
        for (const auto& id : preferred) addAvailable(id);
        for (const auto& [id, actor] : ObjectField(draft, "characters").items()) addAvailable(id);

        const auto& newIds = ArrayField(request, "newCharacterIds");
        const auto missing = count - ids.size();
        Require(newIds.size() >= missing, "Provide a new character ID for each remaining slot.");
        for (std::size_t index = 0; index < missing; ++index) {
            const auto id = newIds.at(index).get<std::string>();
            SeedCharacter(draft, id, select);
            ids.push_back(id);
        }
        auto ordered = J::array();
        for (const auto& id : preferred)
            if (StudioHas(ids, id)) ordered.push_back(id);
        for (const auto& id : ids)
            if (!StudioHas(ordered, id)) ordered.push_back(id);
        ids = std::move(ordered);
    }
    SetActive(draft, ids);
    if (remember.is_null() && (count == EditorCapacity || preferred.empty())) remember = std::move(ids);
    return remember.is_null() ? J::object() : J{{"preferredCharacterIds", std::move(remember)}};
}

J Migrate(const StudioRuleData& data, std::string_view catalogRef, J input, const J& request,
    const StudioSelectionDispatch& select) {
    const auto id = request.at("characterId").get<std::string>();
    Require(input.is_object() && ValidId(id), "Expected a legacy selection and stable character ID.");
    const auto& payload = input.contains("selection") ? input.at("selection") : input;
    const auto& source = StudioField(request, "sourceCatalogRef");
    Require(source.is_null() || source.is_string(), "Invalid legacy catalog reference.");
    const auto selection = select(payload, {{"operation", "readLegacy"}}).at("selection");
    J scene = {{"attributes", J::object()}, {"custom", J::object()}, {"locks", J::array()}, {"targets", J::object()}};
    auto actor = NewActor(selection);
    CaptureSelection(scene, selection, J::object(), true);
    const auto& accent = StudioField(StudioField(selection, "values"), "accentColor");
    const auto& fallback = StudioField(StudioField(data.catalog.at("vars"), "accentColor"), "default");
    StoreOptional(scene["attributes"], "sceneAccentColor", accent.is_null() ? fallback : accent);

    const auto& locks = input.contains("locks") ? ArrayField(input, "locks") : ArrayField(payload, "locks");
    for (const auto& lock : locks) {
        if (!lock.is_string()) continue;
        auto& target = (StudioSelectionIsGlobal(StudioString(lock)) ? scene : actor).at("locks");
        if (!StudioHas(target, lock)) target.push_back(lock);
    }
    const auto& reference = StudioField(input, "reference");
    const auto& references = StudioField(input, "references");
    const auto& nestedReferences = StudioField(payload, "references");
    if (reference.is_string()) actor["references"] = J::array({reference});
    else if (references.is_object() || references.is_array()) actor["references"] = references;
    else if (nestedReferences.is_object() || nestedReferences.is_array()) actor["references"] = nestedReferences;

    J draft = {
        {"schemaVersion", DraftSchema}, {"catalogRef", PreviousCatalogRef}, {"scene", std::move(scene)},
        {"characters", {{id, std::move(actor)}}}, {"activeCharacterIds", J::array({id})}, {"interactions", J::array()},
        {"legacy", {{"source", std::move(input)}, {"compatibility", true},
            {"sourceCatalogRef", source.is_null() ? J(LegacyCatalogRef) : source}}}
    };
    draft = RebaseStudioDraft(std::move(draft), catalogRef, data);
    draft["catalogRef"] = catalogRef;
    return draft;
}

J FlatSelection(const J& draft, const J& characterId, const StudioRuleData& data, std::string_view catalogRef,
    const StudioSelectionDispatch& select) {
    auto selection = StudioSceneRules(data, catalogRef, select).Selection(draft, {{"characterId", characterId}}).at("selection");
    J lists = J::object();
    auto& values = selection.at("values");
    for (auto row = values.begin(); row != values.end();) {
        if (row->is_array()) {
            lists[row.key()] = *row;
            row = values.erase(row);
        } else ++row;
    }
    selection["lists"] = std::move(lists);
    return selection;
}

J CopyAppearance(J& draft, const J& request, const StudioRuleData& data, std::string_view catalogRef,
    const StudioSelectionDispatch& select) {
    const auto& source = request.at("sourceId");
    const auto targetId = request.at("targetId").get<std::string>();
    Require(source.is_string() && StudioHas(CopySourceIds(draft, targetId), source), "Choose a different source character.");
    const auto before = FlatSelection(draft, source, data, catalogRef, select);
    auto& actor = draft.at("characters").at(targetId);
    const auto writes = select(before, {{"operation", "copyAppearance"}, {"locks", ArrayField(actor, "locks")},
        {"fields", request.at("fields")}}).at("writes");
    auto copied = J::array();
    for (const auto& row : writes) {
        const auto field = row.at("field").get<std::string>();
        actor["attributes"][field] = row.at("value");
        const auto& custom = row.at("custom");
        if (custom.is_string()) actor["custom"][field] = custom;
        else if (actor.contains("custom")) Clear(actor["custom"], field);
        copied.push_back(field);
    }
    if (!copied.empty()) Promote(draft);
    return {{"copied", std::move(copied)}};
}

void ApplyPrefab(J& draft, const J& request, const StudioRuleData& data, std::string_view catalogRef,
    const StudioSelectionDispatch& select) {
    const auto& characterId = StudioField(request, "characterId");
    const auto before = FlatSelection(draft, characterId, data, catalogRef, select);
    const bool scene = characterId.is_null();
    auto& owner = scene ? draft["scene"] : draft.at("characters").at(characterId.get<std::string>());
    const auto result = select(before, {{"operation", "applyPreset"}, {"locks", ArrayField(owner, "locks")},
        {"scene", scene}, {"prefabId", request.at("prefabId")}});
    Require(result.at("accepted") == true, "Unknown preset.");
    CaptureSelection(owner, result.at("selection"), before, scene);
}

}  // namespace

StudioJson ExecuteStudioSceneEdit(const StudioRuleData& data, std::string_view catalogRef,
    const SceneModel&, StudioJson draft, const StudioJson& request, const StudioSelectionDispatch& select) {
    const auto operation = request.at("operation").get<std::string>();
    if (operation == "migrate") return {{"draft", Migrate(data, catalogRef, std::move(draft), request, select)}};
    Require(draft.is_object() && StudioString(draft, "schemaVersion") == DraftSchema, "Invalid Studio scene draft version.");

    J report;
    if (operation == "rebase") {
        draft = RebaseStudioDraft(std::move(draft), catalogRef, data);
        if (StudioString(draft, "catalogRef") != catalogRef)
            report = {{"issues", J::array({StudioIssue("Invalid", "catalogRef", "The document uses a different catalog revision.")})}};
    } else if (operation == "editorDomains") report = EditorDomains(data, draft, request);
    else if (operation == "resolveAlias") report = {{"matches", ResolveAlias(draft, request.at("input").get<std::string>())}};
    else if (operation == "createCharacter") {
        const auto id = request.at("characterId").get<std::string>();
        SeedCharacter(draft, id, select);
        if (request.value("activate", true)) draft["activeCharacterIds"].push_back(id);
    } else if (operation == "activate") SetActive(draft, request.at("activeCharacterIds"));
    else if (operation == "setActiveCount" || operation == "replaceActiveCharacter" || operation == "reverseActiveOrder")
        report = EditEditorActivation(draft, request, operation, select);
    else if (operation == "action" || operation == "action2") {
        auto& actor = draft.at("characters").at(request.at("characterId").get<std::string>());
        if (operation == "action") SelectAction(data, draft, actor, StudioField(request, "actionId"));
        else SelectComplement(data, draft, actor, StudioField(request, "action2Id"));
    } else if (operation == "applyScenePreset") ApplyScenePreset(data, draft, request);
    else if (operation == "sceneTarget") SetSceneTarget(draft, request);
    else if (operation == "copyAppearance") report = CopyAppearance(draft, request, data, catalogRef, select);
    else if (operation == "applyPrefab") ApplyPrefab(draft, request, data, catalogRef, select);
    else if (operation == "createInteraction" || operation == "retargetInteraction" || operation == "removeInteraction" ||
        operation == "interactionType" || operation == "response")
        EditRelation(data, draft, request, operation);
    else throw std::invalid_argument("Unknown Studio scene edit operation.");

    J result = {{"draft", std::move(draft)}};
    if (!report.is_null()) result["report"] = std::move(report);
    return result;
}
}  // namespace catgirl::engine
