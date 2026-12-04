#include "StudioNpcRules.hpp"

namespace catgirl::engine {
namespace {

using J = StudioJson;
using namespace std::string_view_literals;
constexpr auto Pose = "pose"sv;
constexpr auto Outfit = "outfit"sv;
constexpr auto Expression = "expression"sv;
constexpr auto Background = "background"sv;

enum class VariantContext { Npc, Workbench };

VariantContext Context(const J& request) {
    const auto context = StudioString(request.at("context"));
    if (context == "npc") return VariantContext::Npc;
    if (context == "workbench") return VariantContext::Workbench;
    throw std::invalid_argument("Unknown Studio variant context");
}

const J& Options(const StudioRuleData& data, std::string_view field) {
    const auto& options = StudioField(StudioField(data.catalog.at("vars"), field), "options");
    return options.is_string() ? StudioField(data.catalog.at("lists"), StudioString(options)) : options;
}

bool IsIdentity(const J& field) {
    return StudioField(field, "identity") == true && StudioField(field, "sceneOnly") != true;
}

J IdentityFields(const J& vars) {
    auto fields = J::array();
    for (const auto& [key, field] : vars.items())
        if (IsIdentity(field)) fields.push_back(key);
    return fields;
}

J IdentityChanges(const J& vars, const J& from, const J& target) {
    auto fields = J::array();
    const auto empty = J::array();
    for (const auto& [key, field] : vars.items()) {
        if (!IsIdentity(field)) continue;
        if (StudioField(field, "multi") == true) {
            const auto& before = StudioField(from.at("lists"), key);
            const auto& after = StudioField(target.at("lists"), key);
            if ((before.is_null() ? empty : before) != (after.is_null() ? empty : after)) fields.push_back(key);
            continue;
        }
        const auto& before = StudioField(from.at("values"), key);
        const auto& after = StudioField(target.at("values"), key);
        if (before != after || (before == "__custom" &&
            StudioField(from.at("custom"), key) != StudioField(target.at("custom"), key))) fields.push_back(key);
    }
    return {{"fields", std::move(fields)}};
}

J CopyIdentity(const J& vars, const J& from) {
    auto writes = J::array();
    for (const auto& [key, field] : vars.items()) {
        if (!IsIdentity(field)) continue;
        if (StudioField(field, "multi") == true) {
            const auto& list = StudioField(from.at("lists"), key);
            if (!list.is_null()) writes.push_back({{"field", key}, {"list", list}});
            continue;
        }
        J write = {{"field", key}, {"custom", StudioField(from.at("custom"), key)}};
        const auto& value = StudioField(from.at("values"), key);
        if (!value.is_null()) write["value"] = value;
        writes.push_back(std::move(write));
    }
    return {{"writes", std::move(writes)}};
}

bool IsValueAxis(std::string_view axis, VariantContext context) {
    return axis == Expression || (context == VariantContext::Workbench && axis == Background);
}

class NpcRules {
public:
    NpcRules(const StudioRuleData& data, const StudioSelectionOutfit& outfit) : data_(data), outfit_(outfit) {}

    J Execute(const J& input, const J& request) const;

private:
    J SelectionRule(const J& input, const J& request) const;
    J WithPose(const J& input, const J& prefabId) const;
    J Portrait(const J& input, const J& camera) const;
    J Apply(const J& input, std::string_view axis, const J& id, VariantContext context, const J& locks) const;
    J OutfitState(const J& input) const;
    J VariantIds(const J& input, std::string_view axis, VariantContext context) const;
    J Current(const J& input, std::string_view axis, VariantContext context) const;
    J Plan(const J& input, const J& request, std::string_view axis, VariantContext context) const;

    const StudioRuleData& data_;
    const StudioSelectionOutfit& outfit_;
};

J NpcRules::SelectionRule(const J& input, const J& request) const {
    auto result = ExecuteStudioSelection(data_, input, request, outfit_);
    return std::move(result.at("selection"));
}

J NpcRules::WithPose(const J& input, const J& prefabId) const {
    auto locks = IdentityFields(data_.catalog.at("vars"));
    locks.push_back(Outfit);

    auto selection = SelectionRule(input, {{"operation", "withPose"}, {"prefabId", prefabId}, {"locks", locks}});
    // An NPC drops the old mascot format even if a catalog classifies format as identity.
    if (StudioHas(locks, "format") && StudioField(input.at("values"), "format") == "mascot") {
        const auto& prefab = StudioDefinition(data_.prefabs.at("prefabs"), StudioString(selection, "prefabId"));
        if (!StudioField(prefab, "defaults").contains("format")) selection.at("values")["format"] = "portrait";
    }
    return selection;
}

J NpcRules::Portrait(const J& input, const J& camera) const {
    // A missing idle ID already falls back to the first prefab in the shared selection rule.
    auto selection = WithPose(input, "idle");
    const auto set = [&](std::string_view name, const J& id) {
        if (id.is_string() && !StudioDefinition(Options(data_, name), StudioString(id)).is_null())
            selection.at("values")[name] = id;
    };
    set("idlePose", "neutral");
    set(Expression, "neutral");
    set("gaze", "viewer");
    set(Background, "transparent");
    set("format", "portrait");
    set("camera", camera);
    return selection;
}

J NpcRules::Apply(const J& input, std::string_view axis, const J& id, VariantContext context, const J& locks) const {
    if (axis == Pose && context == VariantContext::Npc) return WithPose(input, id);
    return SelectionRule(input, {{"operation", "applyVariant"}, {"field", axis}, {"value", id}, {"locks", locks}});
}

J NpcRules::OutfitState(const J& input) const {
    if (!outfit_.inspect) throw std::invalid_argument("Studio NPC outfit queries require an outfit model");
    return outfit_.inspect(input.at("values"));
}

J NpcRules::VariantIds(const J& input, std::string_view axis, VariantContext context) const {
    auto ids = J::array();
    if (axis == Outfit) return OutfitState(input).at("slots").at("full").at("offered");
    const auto& definitions = axis == Pose ? data_.prefabs.at("prefabs") : Options(data_, axis);
    if (axis == Pose || IsValueAxis(axis, context)) {
        for (const auto& definition : definitions) {
            const auto& id = definition.at("id");
            if (context == VariantContext::Npc && axis == Expression && id == "neutral") continue;
            ids.push_back(id);
        }
    }
    return ids;
}

J NpcRules::Current(const J& input, std::string_view axis, VariantContext context) const {
    if (axis == Pose) return input.at("prefabId");
    if (IsValueAxis(axis, context)) return StudioField(input.at("values"), axis);
    if (axis != Outfit) return nullptr;
    const auto state = OutfitState(input);
    return state.at("mode") == "ready" ? state.at("slots").at("full").at("piece") : J(nullptr);
}

J NpcRules::Plan(const J& input, const J& request, std::string_view axis, VariantContext context) const {
    const auto& picked = request.at("picked");
    const auto& locks = StudioField(request, "locks");
    const auto method = context == VariantContext::Npc ? (axis == Pose ? "reference" : "edit") :
        (StudioField(request, "editing") == true ? "edit" : "new");
    auto entries = J::array();
    for (const auto& id : VariantIds(input, axis, context)) {
        if (!StudioHas(picked, id)) continue;
        entries.push_back({{"id", id}, {"method", method}, {"selection", Apply(input, axis, id, context, locks)}});
    }
    return {{"entries", std::move(entries)}};
}

J NpcRules::Execute(const J& input, const J& request) const {
    const auto op = StudioString(request.at("operation"));
    if (op == "restoreLook") {
        auto stored = SelectionRule(input, {{"operation", "readLegacy"}});
        return {{"selection", SelectionRule(stored, {{"operation", "restore"}})}};
    }
    if (op == "sourceSelection") {
        const auto& saved = request.at("stored");
        if (saved.is_null()) return {{"selection", nullptr}};
        auto stored = SelectionRule(saved, {{"operation", "readLegacy"}});
        return {{"selection", SelectionRule(input, {{"operation", "resolve"}, {"stored", std::move(stored)}})}};
    }
    if (op == "withPose") return {{"selection", WithPose(input, request.at("prefabId"))}};
    if (op == "portrait") return {{"selection", Portrait(input, request.at("camera"))}};
    const auto& vars = data_.catalog.at("vars");
    if (op == "identityLocks") return {{"fields", IdentityFields(vars)}};
    if (op == "identityChanges") return IdentityChanges(vars, input, request.at("target"));
    if (op == "copyIdentity") return CopyIdentity(vars, input);
    const auto axis = StudioString(request.at("axis"));
    if (op == "unavailable") {
        J reason = nullptr;
        if (axis == "repeat" && request.at("editing") == true) reason = "repeatEdit";
        if (!StudioHas(request.at("reached"), axis)) {
            if (axis == Expression || axis == Background) reason = "unreachedField";
            if (axis == Outfit) reason = "unreachedOutfit";
        }
        return {{"reason", reason}};
    }
    if (op == "withValue") {
        // A direct Character.With call treats even "pose" as a scalar field.
        const auto kind = axis == Outfit ? "applyVariant" : "setValue";
        return {{"selection", SelectionRule(input, {{"operation", kind}, {"field", axis}, {"value", request.at("id")}})}};
    }
    const auto context = Context(request);
    if (op == "options") return {{"ids", VariantIds(input, axis, context)}};
    if (op == "current") return {{"id", Current(input, axis, context)}};
    if (op == "apply") return {{"selection", Apply(input, axis, request.at("id"), context, StudioField(request, "locks"))}};
    if (op == "plan") return Plan(input, request, axis, context);
    throw std::invalid_argument("Unknown Studio NPC operation");
}

}  // namespace

StudioJson ExecuteStudioNpc(const StudioRuleData& data, const StudioJson& input,
    const StudioJson& request, const StudioSelectionOutfit& outfit) {
    return NpcRules(data, outfit).Execute(input, request);
}

}  // namespace catgirl::engine
