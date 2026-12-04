#include "StudioSelectionRules.hpp"

#include <algorithm>
#include <array>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace catgirl::engine {
namespace {

using J = StudioJson;
using namespace std::string_view_literals;
constexpr auto Outfit = "outfit"sv;
constexpr auto Custom = "__custom"sv;
constexpr auto Species = "species"sv;

const J& Get(const J& row, std::string_view key) {
    static const J missing;
    if (!row.is_object()) return missing;
    const auto found = row.find(key);
    return found == row.end() ? missing : *found;
}

std::string_view String(const J& value) {
    return value.is_string() ? std::string_view(value.get_ref<const std::string&>()) : std::string_view{};
}

const std::string& RequiredString(const J& value) {
    return value.get_ref<const std::string&>();
}

bool Contains(const J& values, std::string_view value) {
    return StudioHas(values, value);
}

bool IsOutfit(std::string_view key) { return key.starts_with("outfit."); }

std::string_view EditorLockName(std::string_view lock) {
    constexpr auto prefix = "attributes."sv;
    return lock.starts_with(prefix) ? lock.substr(prefix.size()) : lock;
}

bool IsMorphology(std::string_view key) {
    constexpr std::array fields{"height"sv, "build"sv, "proportions"sv, "bustSize"sv, "gluteSize"sv, "hipWidth"sv,
        "waistShape"sv, "thighThickness"sv, "muscleDefinition"sv, "shoulderWidth"sv, "legProportion"sv};
    return std::ranges::find(fields, key) != fields.end();
}

std::string LockPath(std::string_view field) {
    if (IsOutfit(field) && field != "outfit.mode") {
        const auto name = field.substr("outfit."sv.size());
        const auto property = name.find('.');
        auto path = "outfit.slots." + std::string(name.substr(0, property));
        return property == name.npos ? path + ".pieceId" : path + ".properties." + std::string(name.substr(property + 1));
    }
    if (field == "pose" || field == "prefabId") return "pose.prefabId";
    if (field == Outfit || IsOutfit(field) || field.starts_with("action.")) return std::string(field);
    return "attributes." + std::string(field);
}

bool Descendant(std::string_view path, std::string_view parent) {
    return path.size() > parent.size() && path.starts_with(parent) && path[parent.size()] == '.';
}

std::string CanonicalColor(const std::string& text) {
    // The Studio regex also accepts a single final newline via its end anchor.
    const auto colorCode = std::string_view(text).substr(0, 7);
    if (!StudioHex(colorCode) || (text.size() != 7 && (text.size() != 8 || text.back() != '\n'))) return {};
    auto color = text;
    for (std::size_t index = 1; index < 7; ++index) {
        auto& c = color[index];
        if (c >= 'a' && c <= 'f') c -= 'a' - 'A';
    }
    return color;
}

J EmptySelection(const J& prefabId = "") {
    return {{"prefabId", prefabId}, {"values", J::object()}, {"lists", J::object()}, {"custom", J::object()}};
}

void WriteValues(J& values, const J& rows, bool replace) {
    for (const auto& row : rows) {
        const auto& key = RequiredString(row.at("key"));
        if (replace || !values.contains(key)) values[key] = row.at("value");
    }
}

void Overlay(J& into, const J& source, std::string_view group) {
    for (const auto& [key, value] : source.at(group).items()) into.at(group)[key] = value;
}

class Rules {
public:
    Rules(const J& catalog, const J& prefabs, const StudioSelectionOutfit& outfit)
        : catalog_(catalog), vars_(catalog.at("vars")), prefabs_(prefabs.at("prefabs")), outfit_(outfit) {}

    J Execute(const J& input, const J& request) const;

private:
    const J& Options(const J& field) const;
    const J& Prefab(std::string_view id) const;
    J Defaults(const J& prefabId) const;
    bool Normalize(J& selection, std::string_view key, const J& raw) const;
    J ReadLegacy(const J& input) const;
    J Restore(const J& stored) const;
    J Resolve(const J& current, const J& stored) const;
    J ApplyPrefab(J selection, const J& locks, const J& prefab, bool workbench, bool scene = false) const;
    J CopyAppearance(const J& selection, const J& request) const;
    J EditLocks(const J& request, std::string_view operation) const;
    J MergeEditorLocks(const J& request) const;
    J ToggleOption(J selection, std::string_view name, std::string_view id) const;
    J RollFields(const J& request) const;
    J Roll(J selection, const J& request, bool pose, bool plan) const;

    const J& catalog_;
    const J& vars_;
    const J& prefabs_;
    const StudioSelectionOutfit& outfit_;
};

const J& Rules::Options(const J& field) const {
    const auto& options = field.at("options");
    return options.is_string() ? Get(Get(catalog_, "lists"), String(options)) : options;
}

const J& Rules::Prefab(std::string_view id) const {
    const auto& result = StudioDefinition(prefabs_, id);
    return result.is_null() ? prefabs_.at(0) : result;
}

J Rules::Defaults(const J& prefabId) const {
    auto result = EmptySelection(prefabId.is_null() ? prefabs_.at(0).at("id") : prefabId);
    auto& singles = result.at("values");
    auto& lists = result.at("lists");
    for (const auto& [key, field] : vars_.items()) {
        if (Get(field, "sceneOnly") == true) continue;
        const auto& value = Get(field, "default");
        if (Get(field, "multi") == true) lists[key] = value.is_array() ? value : J::array();
        else if (value.is_string()) singles[key] = value;
    }
    if (outfit_.defaults) WriteValues(singles, outfit_.defaults(), false);
    return result;
}

bool Rules::Normalize(J& selection, std::string_view key, const J& raw) const {
    const auto& field = Get(vars_, key);
    auto& singles = selection.at("values");
    if (field.is_null()) {
        if (!raw.is_string() || !outfit_.normalize) return false;
        auto writes = outfit_.normalize(key, String(raw));
        if (writes.is_null()) return false;
        WriteValues(singles, writes, true);
        return true;
    }
    if (Get(field, "multi") == true) {
        if (!raw.is_string() && !raw.is_array()) return false;
        const auto entries = raw.is_array() ? raw : J::array({raw});
        if (!std::ranges::all_of(entries, [](const J& item) { return item.is_string(); })) return false;
        auto picked = J::array();
        for (const auto& value : entries)
            if (!StudioDefinition(Options(field), String(value)).is_null() && !Contains(picked, String(value)))
                picked.push_back(value);
        selection.at("lists")[key] = std::move(picked);
        return true;
    }
    if (!raw.is_string()) return false;
    const auto& value = RequiredString(raw);
    const bool color = Get(field, "options") == "colors" || Get(field, "picker") == true;
    if (color) {
        auto canonical = CanonicalColor(value);
        if (!canonical.empty()) {
            singles[key] = std::move(canonical);
            return true;
        }
    }
    if (value == Custom ? Get(field, "sceneOnly") == true : StudioDefinition(Options(field), value).is_null())
        return false;
    singles[key] = raw;
    return true;
}

J Rules::ReadLegacy(const J& input) const {
    const auto& prefabId = Get(input, "prefabId");
    auto result = EmptySelection(prefabId.is_string() ? prefabId : J(""));
    const auto& values = Get(input, "values");
    const auto readValue = [&](std::string_view key, const J& raw) {
        if (!raw.is_array()) Normalize(result, key, raw);
        else {
            auto strings = J::array();
            for (const auto& entry : raw)
                if (entry.is_string()) strings.push_back(entry);
            Normalize(result, key, strings);
        }
    };
    if (values.is_object()) for (const auto& [key, raw] : values.items()) readValue(key, raw);
    if (values.is_array()) for (const auto& row : values) readValue(RequiredString(row.at("key")), row.at("value"));
    const auto& custom = Get(input, "custom");
    if (custom.is_object()) for (const auto& [key, text] : custom.items())
        if (text.is_string() && vars_.contains(key)) result.at("custom")[key] = text;
    if (custom.is_array()) for (const auto& row : custom) {
        const auto& key = RequiredString(row.at("key"));
        const auto& text = row.at("value");
        if (text.is_string() && vars_.contains(key)) result.at("custom")[key] = text;
    }
    return result;
}

J Rules::Restore(const J& stored) const {
    auto result = Defaults(Prefab(String(stored.at("prefabId"))).at("id"));
    for (const auto group : {"values", "lists", "custom"}) Overlay(result, stored, group);
    return result;
}

J Rules::Resolve(const J& current, const J& stored) const {
    auto result = Defaults(Prefab(String(stored.at("prefabId"))).at("id"));
    for (const auto group : {"values", "lists"}) {
        for (const auto& [key, value] : current.at(group).items()) {
            const auto& field = Get(vars_, key);
            if (Get(field, "identity") == true && Get(field, "sceneOnly") != true) continue;
            if (group == "values"sv && IsOutfit(key)) continue;
            result.at(group)[key] = value;
        }
    }
    for (const auto group : {"values", "lists", "custom"}) Overlay(result, stored, group);
    return result;
}

J Rules::ApplyPrefab(J selection, const J& locks, const J& prefab, bool workbench, bool scene) const {
    const auto& defaults = Get(prefab, "defaults");
    if (workbench) {
        selection["prefabId"] = prefab.at("id");
        auto& values = selection.at("values");
        if (!defaults.contains("format") && Get(values, "format") == "mascot" && !Contains(locks, "format"))
            values["format"] = "portrait";
    } else if (!scene && !StudioSelectionIsLocked(locks, "pose") && !StudioSelectionIsLocked(locks, "prefabId"))
        selection["prefabId"] = prefab.at("id");

    if (defaults.is_object()) for (const auto& [key, value] : defaults.items()) {
        if (workbench) {
            if (!Contains(locks, key)) Normalize(selection, key, value);
            continue;
        }
        if (StudioSelectionIsGlobal(key) != scene || StudioSelectionIsLocked(locks, key) ||
            Get(Get(vars_, key), "identity") == true) continue;
        if (key == Outfit && (Contains(locks, "outfit.mode") || Contains(locks, "outfit.full"))) continue;
        Normalize(selection, key, value);
    }
    return selection;
}

J Rules::CopyAppearance(const J& selection, const J& request) const {
    const auto& values = selection.at("values");
    const auto& custom = selection.at("custom");
    const auto& locks = request.at("locks");
    std::set<std::string_view> seen;
    auto writes = J::array();
    for (const auto& requested : request.at("fields")) {
        const auto& field = RequiredString(requested);
        const auto& def = Get(vars_, field);
        if (!seen.insert(field).second || Get(def, "identity") != true || StudioSelectionIsLocked(locks, field))
            continue;
        const auto& stored = Get(values, field);
        const auto& value = stored.is_null() && Get(def, "sceneOnly") == true ? Get(def, "default") : stored;
        if (value.is_string()) writes.push_back({{"field", field}, {"value", value}, {"custom", Get(custom, field)}});
    }
    return {{"writes", std::move(writes)}};
}

J Rules::EditLocks(const J& request, std::string_view operation) const {
    auto locks = J::array();
    const auto add = [&locks](std::string_view value) {
        if (!Contains(locks, value)) locks.push_back(value);
    };
    for (const auto& row : request.at("locks")) {
        if (operation == "restoreLocks" && row.is_null()) continue;
        auto lock = std::string_view(RequiredString(row));
        if (operation == "editorLocks") lock = EditorLockName(lock);
        if (operation != "restoreLocks" || lock == Outfit || vars_.contains(lock)) add(lock);
    }
    if (operation == "addLocks") for (const auto& row : request.at("fields")) add(RequiredString(row));
    if (operation == "toggleLock") {
        const auto& field = RequiredString(request.at("field"));
        const auto found = std::find(locks.begin(), locks.end(), J(field));
        if (found == locks.end()) locks.push_back(field);
        else locks.erase(found);
    }
    return {{"locks", std::move(locks)}};
}

J Rules::MergeEditorLocks(const J& request) const {
    const auto& editor = request.at("editor");
    auto removed = J::array();
    auto added = J::array();
    std::set<std::string_view> retained;
    for (const auto& row : request.at("locks")) {
        const auto& key = RequiredString(row);
        if (Contains(editor, EditorLockName(key))) retained.insert(key);
        else removed.push_back(key);
    }
    for (const auto& row : editor) {
        const auto& key = RequiredString(row);
        if (!retained.contains("attributes." + key) && retained.insert(key).second)
            added.push_back(key);
    }
    return {{"remove", std::move(removed)}, {"add", std::move(added)}};
}

J Rules::ToggleOption(J selection, std::string_view name, std::string_view id) const {
    const auto& field = vars_.at(name);
    const auto& chosen = StudioDefinition(Options(field), id);
    if (chosen.is_null()) throw std::invalid_argument("Unknown Studio choice");
    auto& lists = selection.at("lists");
    const auto& current = Get(lists, name);
    auto next = J::array();
    const bool adding = !Contains(current, id);
    const auto& slot = Get(chosen, "slot");
    for (const auto& entry : current) {
        if (entry.is_string() && String(entry) == id) continue;
        if (adding && slot.is_string() && Get(StudioDefinition(Options(field), String(entry)), "slot") == slot) continue;
        next.push_back(entry);
    }
    if (adding) next.push_back(id);
    lists[name] = std::move(next);
    return selection;
}

J Rules::RollFields(const J& request) const {
    const auto& locks = request.at("locks");
    std::set<std::string_view> seen{Species};
    for (const auto& field : request.at("touched")) seen.insert(RequiredString(field));
    auto fields = J::array();
    for (const auto& row : request.at("reached")) {
        const auto& field = RequiredString(row);
        if (!Contains(locks, field) && seen.insert(field).second) fields.push_back(field);
    }
    return {{"fields", std::move(fields)}, {"morePasses", request.at("pass").get<int>() < 2}};
}

J Rules::Roll(J selection, const J& request, bool pose, bool plan) const {
    const auto& locks = request.at("locks");
    const auto field = String(Get(request, "field"));
    if (!pose && Get(request, "transient") == true && IsMorphology(field) && StudioSelectionIsLocked(locks, field))
        return {{"skipped", true}};
    if (!pose && field == Outfit) return {{"outfit", true}};

    std::vector<const J*> candidates;
    const auto append = [&candidates](const J& choice) { candidates.push_back(&choice); };
    const bool multi = !pose && Get(vars_.at(field), "multi") == true;
    if (pose) {
        for (const auto& prefab : prefabs_)
            if (prefab.at("id") != selection.at("prefabId")) append(prefab);
    } else {
        for (const auto& option : Options(vars_.at(field))) append(option);
    }
    if (plan) {
        auto draws = J::array({multi ? 3 : candidates.size()});
        if (multi) for (std::size_t index = 0; index < candidates.size(); ++index) draws.push_back(nullptr);
        return {{"drawBounds", std::move(draws)}};
    }
    const auto& draws = request.at("draws");
    if (!draws.is_array() || draws.size() != (multi ? candidates.size() + 1 : 1))
        throw std::invalid_argument("Unexpected number of Studio random draws");
    const auto bound = multi ? 3 : candidates.size();
    const auto first = draws.at(0).get<std::size_t>();
    if (!draws.at(0).is_number_integer() || first >= bound)
        throw std::invalid_argument("Studio random draw outside its bound");
    if (pose) selection = ApplyPrefab(std::move(selection), locks, *candidates.at(first), true);
    else if (!multi) selection.at("values")[field] = candidates.at(first)->at("id");
    else {
        std::vector<std::pair<int, const J*>> ranked;
        for (std::size_t index = 0; index < candidates.size(); ++index) {
            const auto& draw = draws.at(index + 1);
            if (!draw.is_number_integer() || draw < 0 || draw >= 2'147'483'647)
                throw std::invalid_argument("Invalid Studio sort key");
            ranked.emplace_back(draw.get<int>(), candidates[index]);
        }
        std::stable_sort(ranked.begin(), ranked.end(), [](const auto& left, const auto& right) {
            return left.first < right.first;
        });
        std::set<std::string_view> slots;
        auto picked = J::array();
        for (const auto& [draw, option] : ranked) {
            if (picked.size() >= first) break;
            const auto& slot = Get(*option, "slot");
            if (slot.is_string() && !slots.insert(String(slot)).second) continue;
            picked.push_back(option->at("id"));
        }
        selection.at("lists")[field] = std::move(picked);
    }
    return {{"selection", std::move(selection)}};
}

J Rules::Execute(const J& input, const J& request) const {
    const auto op = String(request.at("operation"));
    if (op == "defaults") return {{"selection", Defaults(Get(request, "prefabId"))}};
    if (op == "resolvePrefab") return {{"prefabId", Prefab(String(Get(request, "prefabId"))).at("id")}};
    if (op == "readLegacy") return {{"selection", ReadLegacy(input)}};
    if (op == "restore") return {{"selection", Restore(input)}};
    if (op == "resolve") return {{"selection", Resolve(input, request.at("stored"))}};
    if (op == "normalize") {
        auto selection = input;
        const bool accepted = Normalize(selection, RequiredString(request.at("field")), request.at("raw"));
        return {{"selection", std::move(selection)}, {"accepted", accepted}};
    }
    if (op == "withPose" || op == "applyPreset") {
        const auto& id = RequiredString(request.at("prefabId"));
        const auto& prefab = Prefab(id);
        if (op == "applyPreset" && prefab.at("id") != id) return {{"accepted", false}};
        return {{"selection", ApplyPrefab(input, request.at("locks"), prefab, op == "withPose", Get(request, "scene") == true)},
            {"accepted", true}};
    }
    if (op == "copyAppearance") return CopyAppearance(input, request);
    if (op == "isLocked")
        return {{"locked", StudioSelectionIsLocked(request.at("locks"), RequiredString(request.at("field")))}};
    if (op == "isGlobal") return {{"global", StudioSelectionIsGlobal(RequiredString(request.at("field")))}};
    if (op == "toggleLock" || op == "addLocks" || op == "restoreLocks" || op == "editorLocks")
        return EditLocks(request, op);
    if (op == "mergeEditorLocks") return MergeEditorLocks(request);
    if (op == "toggleOption")
        return {{"selection", ToggleOption(input, RequiredString(request.at("field")), RequiredString(request.at("id")))}};
    if (op == "rollFields") return RollFields(request);
    if (op == "rollPlan" || op == "rollPosePlan" || op == "roll" || op == "rollPose")
        return Roll(input, request, op == "rollPosePlan" || op == "rollPose", op == "rollPlan" || op == "rollPosePlan");
    if (op == "setValue" || op == "setCustom" || op == "applyVariant") {
        auto selection = input;
        const auto& field = RequiredString(request.at("field"));
        const auto& value = RequiredString(request.at("value"));
        if (op == "applyVariant" && field == "pose")
            selection = ApplyPrefab(std::move(selection), request.at("locks"), Prefab(value), true);
        else if (op == "applyVariant" && field == Outfit) {
            selection.at("values")["outfit.mode"] = "ready";
            selection.at("values")["outfit.full"] = value;
        } else selection.at(op == "setCustom" ? "custom" : "values")[field] = value;
        return {{"selection", std::move(selection)}};
    }
    throw std::invalid_argument("Unknown Studio selection operation");
}

}  // namespace

bool StudioSelectionIsGlobal(std::string_view field) {
    constexpr std::array fields{"format"sv, "composition"sv, "background"sv, "focus"sv, "camera"sv,
        "style"sv, "palette"sv, "sceneLighting"sv, "coastalWeather"sv, "beachProps"sv, "sceneAccentColor"sv};
    return std::ranges::find(fields, field) != fields.end();
}

bool StudioSelectionIsLocked(const J& locks, std::string_view field) {
    const auto path = LockPath(field);
    return std::ranges::any_of(locks, [&](const J& row) {
        const auto& value = RequiredString(row);
        return value == field || value == path || Descendant(path, value) ||
            (path.starts_with("outfit") && Descendant(value, path));
    });
}

J ExecuteStudioSelection(const StudioRuleData& data, const J& input, const J& request, const StudioSelectionOutfit& outfit) {
    return Rules(data.catalog, data.prefabs, outfit).Execute(input, request);
}

}  // namespace catgirl::engine
