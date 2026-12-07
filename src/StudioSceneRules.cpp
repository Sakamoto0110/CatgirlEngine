#include "StudioSceneRules.hpp"
#include "StudioPoseStaging.hpp"
#include "CatalogRevision.hpp"
#include "StudioContextText.hpp"
#include "StudioSceneContext.hpp"
#include "StudioSelectionRules.hpp"

#include <regex>

#include <map>
#include <optional>
#include <set>

namespace catgirl::engine {
namespace {
using J = StudioJson;
using namespace std::string_view_literals;
const J EmptyObject = J::object();
const J EmptyArray = J::array();

const J& Object(const J& json, std::string_view key) {
    const auto& value = StudioField(json, key);
    return value.is_object() ? value : EmptyObject;
}

const J& Array(const J& json, std::string_view key) {
    const auto& value = StudioField(json, key);
    return value.is_array() ? value : EmptyArray;
}

std::string Selected(const J& selection, std::string_view key) {
    return StudioString(StudioField(selection, "values"), key);
}

std::string Join(const std::vector<std::string>& rows, std::string_view separator) {
    std::string result;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (i) result += separator;
        result += rows[i];
    }
    return result;
}

void Add(J& issues, std::string_view kind, std::string_view scope, std::string_view detail) {
    issues.push_back(StudioIssue(kind, scope, detail));
}

bool ValidId(std::string_view value) {
    const auto alnum = [](char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
    return !value.empty() && alnum(value.front()) && std::ranges::all_of(value, [&](char c) {
        return alnum(c) || c == '.' || c == '_' || c == ':' || c == '-';
    });
}

bool OutfitField(std::string_view key) { return key.starts_with("outfit."); }

const J& Variable(const StudioRuleData& data, std::string_view field) {
    return StudioField(StudioField(data.catalog, "vars"), field);
}

const J& Options(const StudioRuleData& data, const J& variable) {
    const auto& local = StudioField(variable, "options");
    return local.is_string() ? StudioField(StudioField(data.catalog, "lists"), StudioString(local)) : local;
}

const J& Option(const StudioRuleData& data, std::string_view field, std::string_view id) {
    return StudioDefinition(Options(data, Variable(data, field)), id);
}

std::string OptionText(const StudioRuleData& data, const J& selection, std::string_view field) {
    const auto& variable = Variable(data, field);
    if (StudioField(variable, "multi") == true) {
        std::vector<std::string> entries;
        for (const auto& option : Options(data, variable))
            if (StudioHas(StudioField(StudioField(selection, "lists"), field), StudioField(option, "id"))) entries.push_back(StudioString(option, "en"));
        return Join(entries, " ");
    }
    const auto value = Selected(selection, field);
    if (value == "__custom") return StudioString(StudioField(selection, "custom"), field);
    const auto& selected = Option(data, field, value);
    return StudioString(selected.is_null() ? Option(data, field, StudioString(variable, "default")) : selected, "en");
}

bool IsCat(const StudioRuleData& data, const J& selection) {
    const auto& var = Variable(data, "species");
    if (var.is_null()) return true;
    const auto id = Selected(selection, "species");
    if (id == "__custom") return false;
    const auto& option = Option(data, "species", id.empty() ? StudioString(var, "default") : id);
    return (" " + StudioString(option, "traits") + " ").find(" cat ") != std::string::npos;
}

StudioPosePlan Pose(const StudioRuleData& data, const J& selection) {
    const auto& prefabs = StudioField(data.prefabs, "prefabs");
    const auto& found = StudioDefinition(prefabs, StudioString(selection, "prefabId"));
    const auto& prefab = found.is_null() ? prefabs.at(0) : found;
    const auto raw = StudioString(prefab, "pose");
    const auto field = raw == "{{idlePose}}" ? "idlePose"sv : raw == "{{mascotPose}}" ? "mascotPose"sv : "prefabId"sv;
    const auto id = field == "prefabId" ? StudioString(prefab, "id") : Selected(selection, field);
    const auto wording = std::ranges::find_if(studio_text::Poses, [&](const auto& variant) {
        return variant.field == field && variant.id == id;
    });
    StudioPosePlan pose;
    pose.key = std::string(field) + ":" + id;
    pose.text = wording != std::end(studio_text::Poses) ? std::string(wording->text) :
        field == "prefabId" ? raw : OptionText(data, selection, field);
    if (const auto flag = std::ranges::find_if(studio251::PoseVariants, [&](const auto& variant) {
            return variant.field == field && variant.option == id;
        }); flag != std::end(studio251::PoseVariants)) {
        pose.seated = flag->seated;
        pose.eyesClosed = flag->eyesClosed;
        pose.support = flag->support;
        pose.edge = flag->edge;
    }
    return pose;
}

bool Wink(std::string_view id) {
    return id == "wink" || id == "elegant-wink" || id == "exp2-amused-wink";
}

bool EyesClosed(const StudioPosePlan& pose, const J& selection) {
    const auto expression = Selected(selection, "expression");
    return pose.eyesClosed || expression == "happy" || expression == "asleep";
}

void IdentityIssues(const J& draft, J& issues) {
    if (draft.contains("characterCount"))
        Add(issues, "Invalid", "scene", "characterCount is derived from activeCharacterIds and cannot appear in a scene document.");
    const auto& characters = Object(draft, "characters");
    std::set<std::string> ids;
    for (const auto& actor : characters.items())
        if (!ValidId(actor.key())) Add(issues, "Invalid", "scene", "characters: invalid character ID '" + actor.key() + "'.");
    for (const auto& active : Array(draft, "activeCharacterIds")) {
        const auto id = StudioString(active);
        if (id.empty() || !characters.contains(id) || !ids.insert(id).second)
            Add(issues, "Invalid", "scene", "activeCharacterIds: invalid or repeated character ID '" + id + "'.");
    }
    ids.clear();
    for (const auto& interaction : Array(draft, "interactions")) {
        const auto id = StudioString(interaction, "id");
        if (!ValidId(id) || !ids.insert(id).second)
            Add(issues, "Invalid", "scene", "interactions: missing or repeated interaction ID '" + id + "'.");
    }
    for (const auto& target : Object(StudioField(draft, "scene"), "targets").items()) {
        const auto kind = StudioString(target.value(), "kind");
        const auto& id = StudioField(target.value(), "id");
        if (kind == "scene" ? !id.is_null() : (kind != "interaction" && kind != "character") || !ValidId(StudioString(id)))
            Add(issues, "Invalid", "scene", "scene.targets/" + target.key() + ": the target does not match its declared scope.");
    }
}

struct DirectedAttention {
    std::string actor, kind, target;
    bool operator==(const DirectedAttention&) const = default;
};

using Resource = std::pair<std::string, std::string>;

struct Effect {
    std::string owner, scope, id, text;
    std::vector<Resource> resources;
    std::optional<DirectedAttention> attention;
    bool conflicted = false;
    std::string complement;
};

struct Relation {
    Effect effect;
    std::optional<Effect> response;
    std::string source, target;
};

bool Requires(const J& definition, std::string_view key, const J& actor, std::string_view scope, J& issues) {
    bool valid = true;
    const auto name = "'" + StudioString(definition, "id") + "'";
    for (const auto& [field, options] : Object(definition, key).items()) {
        const auto& value = StudioField(StudioField(actor, "attributes"), field);
        if (!value.is_string()) {
            Add(issues, "Unknown", scope, name + " depends on unresolved field " + field + ".");
            valid = false;
        } else if (!StudioHas(options, value)) {
            Add(issues, "Invalid", scope, name + " requires " + field + " in [" +
                Join(options.get<std::vector<std::string>>(), ", ") + "].");
            valid = false;
        }
    }
    return valid;
}

void Claims(Effect& effect, const J& definition, std::string_view field, const std::string& actor) {
    for (const auto& resource : Array(definition, field)) {
        const Resource key(actor, StudioString(resource));
        if (std::ranges::find(effect.resources, key) == effect.resources.end()) effect.resources.push_back(key);
    }
}

std::string Replace(std::string text, std::string_view old, std::string_view replacement) {
    std::size_t offset = 0;
    while ((offset = text.find(old, offset)) != std::string::npos) {
        text.replace(offset, old.size(), replacement);
        offset += replacement.size();
    }
    return text;
}

std::string Bind(std::string text, std::string_view source, std::string_view target) {
    text = Replace(std::move(text), "The source", source);
    text = Replace(std::move(text), "the source", source);
    text = Replace(std::move(text), "The target", target);
    return Replace(std::move(text), "the target", target);
}

bool PoseLocked(const J& actor, const StudioPosePlan& pose) {
    const auto& locks = StudioField(actor, "locks");
    return StudioLocked(locks, "pose") || StudioLocked(locks, pose.key.substr(0, pose.key.find(':')));
}

std::optional<Effect> Action(const StudioRuleData& data, const std::string& id, const J& actor,
                             const StudioPosePlan& pose, J& issues) {
    const auto scope = id + "/action";
    const auto complementScope = id + "/action2";
    const auto& choice = StudioField(actor, "action");
    const auto action = StudioString(choice, "actionId");
    const auto complement = StudioString(choice, "action2Id");
    if (StudioField(choice, "actionId").is_null()) {
        if (!StudioField(choice, "action2Id").is_null()) Add(issues, "Inactive", complementScope, "Complement has no main action.");
        return {};
    }
    const auto& definition = StudioDefinition(StudioField(data.rules, "actions"), action);
    if (definition.is_null()) {
        Add(issues, "Unknown", scope, "Unknown action '" + action + "'.");
        return {};
    }
    if (StudioField(definition, "coverage") == "unknown") {
        Add(issues, "Unknown", scope, "'" + action + "' has incomplete rule coverage.");
        return {};
    }
    if (!Requires(definition, "requires", actor, scope, issues)) return {};
    const auto& requiresPose = Array(definition, "requiresPose");
    if (!requiresPose.empty() && (!StudioHas(requiresPose, pose.key) || (pose.NeutralStanding() && PoseLocked(actor, pose)))) {
        Add(issues, "Inactive", scope, "'" + action + "' is retained until the pose allows the activity.");
        return {};
    }
    Effect result{id, scope, action, StudioString(definition, "text")};
    if (!StudioField(choice, "action2Id").is_null()) {
        const auto& extra = StudioDefinition(StudioField(data.rules, "action2"), complement);
        if (StudioHas(Array(definition, "allowedAction2Ids"), complement) && !extra.is_null()) {
            result.complement = complement;
            result.text += " " + StudioString(extra, "text");
        } else Add(issues, "Inactive", complementScope, "'" + complement + "' is retained outside the action's domain.");
    } else {
        for (const auto& row : Object(choice, "retainedAction2").items()) {
            if (row.key() == action) continue;
            Add(issues, "Inactive", complementScope, "An earlier action's complement remains stored.");
            break;
        }
    }
    Claims(result, definition, "resources", id);
    const auto attention = StudioString(definition, "attention");
    if (!attention.empty()) result.attention = DirectedAttention{id, attention, attention};
    return result;
}

std::optional<Relation> Interaction(const StudioRuleData& data, const J& row, const J& characters,
                                    const std::map<std::string, std::string>& labels, J& issues) {
    const auto id = StudioString(row, "id"), source = StudioString(row, "sourceId"), target = StudioString(row, "targetId");
    const auto scope = "interaction/" + id;
    if (!characters.contains(source) || !characters.contains(target) || source == target) {
        Add(issues, "Invalid", scope, "The endpoints must identify distinct stored characters.");
        return {};
    }
    if (!labels.contains(source) || !labels.contains(target)) {
        Add(issues, "Inactive", scope, "An endpoint is suspended.");
        return {};
    }
    const auto type = StudioString(row, "typeId");
    const auto& definition = StudioDefinition(StudioField(data.rules, "interactionTypes"), type);
    if (definition.is_null() || StudioField(definition, "coverage") == "unknown") {
        Add(issues, "Unknown", scope, "Interaction '" + type + "' has incomplete rule coverage.");
        return {};
    }
    if (!Requires(definition, "requiresSource", characters.at(source), scope + "/source", issues) ||
        !Requires(definition, "requiresTarget", characters.at(target), scope + "/target", issues)) return {};
    const auto text = [&](const J& effect) { return Bind(StudioString(effect, "text"), labels.at(source), labels.at(target)); };
    Relation result{{id, scope, type, text(definition)}, {}, source, target};
    const auto responseScope = scope + "/response";
    const auto& selected = StudioField(row, "response");
    if (!selected.is_null()) {
        const auto answerId = StudioString(selected, "typeId");
        const auto& answer = StudioDefinition(StudioField(data.rules, "responseTypes"), answerId);
        if (!StudioHas(Array(definition, "allowedResponseIds"), answerId) || answer.is_null())
            Add(issues, "Inactive", responseScope, "'" + answerId + "' is retained outside the response domain.");
        else if (Requires(answer, "requires", characters.at(target), responseScope, issues)) {
            auto& response = result.response.emplace(Effect{id, responseScope, answerId, text(answer)});
            Claims(response, answer, "resources", target);
            if (StudioField(answer, "attention") == "partner") response.attention = DirectedAttention{target, "character", source};
        }
    } else {
        for (const auto& retained : Object(row, "retainedResponses").items()) {
            if (retained.key() == type) continue;
            Add(issues, "Inactive", responseScope, "An earlier interaction type's response remains stored.");
            break;
        }
    }
    Claims(result.effect, definition, "sourceResources", source);
    Claims(result.effect, definition, "targetResources", target);
    if (StudioField(definition, "attention") == "partner") result.effect.attention = DirectedAttention{source, "character", target};
    return result;
}

std::vector<Effect*> Effective(std::vector<Effect>& actions, std::vector<Relation>& relations) {
    std::vector<Effect*> result;
    for (auto& action : actions) if (!action.conflicted) result.push_back(&action);
    for (auto& relation : relations) {
        if (relation.effect.conflicted) continue;
        result.push_back(&relation.effect);
        if (relation.response && !relation.response->conflicted) result.push_back(&*relation.response);
    }
    return result;
}

void Suppress(Effect& effect, std::string_view message, J& issues) {
    effect.conflicted = true;
    Add(issues, "Inactive", effect.scope, std::string(message) + " The configured choice is retained.");
}

template<class Key>
struct OrderedClaims {
    std::vector<std::pair<Key, std::vector<Effect*>>> groups;
    std::map<Key, std::size_t> indices;

    void Add(const Key& key, Effect* effect) {
        const auto [position, inserted] = indices.emplace(key, groups.size());
        if (inserted) groups.push_back({key, {}});
        groups[position->second].second.push_back(effect);
    }
};

struct Actor {
    J selected;
    StudioPosePlan pose;
    bool cat = false;
};

std::string_view ActivityPosture(std::string_view key) {
    const auto staging = std::ranges::find(studio_staging::HandPoses, key, &studio_staging::HandPose::key);
    return staging == std::end(studio_staging::HandPoses) ? std::string_view{} : staging->posture;
}

bool HandContact(const StudioPosePlan& pose) {
    return std::ranges::find(studio_staging::HandSupports, pose.support) != std::end(studio_staging::HandSupports);
}

bool IsMirror(const StudioPosePlan& pose) { return pose.key == studio_staging::Mirror; }

bool ResolveEffects(const StudioRuleData& data, const J& characters, const std::map<std::string, Actor>& actors,
                    std::vector<Effect>& actions, std::vector<Relation>& relations, J& issues) {
    bool blocked = false;
    // Take one snapshot per phase. A response reached before its parent is suppressed still receives its own first-phase verdict.
    for (auto* effect : Effective(actions, relations)) {
        if (effect->attention) {
            const auto& id = effect->attention->actor;
            const auto& actor = actors.at(id);
            if (EyesClosed(actor.pose, actor.selected) || Selected(actor.selected, "gaze") == "closed" || StudioLocked(StudioField(characters.at(id), "locks"), "gaze")) {
                Suppress(*effect, "The directed attention conflicts with a locked gaze or a pose or expression that closes both eyes.", issues);
                continue;
            }
        }
        if (std::ranges::any_of(effect->resources, [&](const auto& claim) {
                const auto& [id, resource] = claim;
                const auto& pose = actors.at(id).pose;
                if (resource != "hands") return false;
                if (StudioHas(Array(data.rules, "occupiedHandPoses"), pose.key) ||
                    std::ranges::find(studio_staging::FixedHandPoses, pose.key) != std::end(studio_staging::FixedHandPoses))
                    return true;
                if (IsMirror(pose) && ((effect->id == "photograph" && effect->complement.empty()) ||
                    (effect->id != "read" && effect->id != "photograph"))) return false;
                if ((!ActivityPosture(pose.key).empty() || HandContact(pose) || IsMirror(pose)) &&
                    PoseLocked(characters.at(id), pose)) {
                    const auto& locks = StudioField(characters.at(id), "locks");
                    if (effect->scope == id + "/action" &&
                        (StudioLocked(locks, "action.actionId") ||
                         (!effect->complement.empty() && StudioLocked(locks, "action.action2Id")))) {
                        blocked = true;
                        Add(issues, "Invalid", effect->scope, "The locked activity and locked pose require the same hands.");
                    }
                    return true;
                }
                return false;
            }))
            Suppress(*effect, "The activity needs hands already occupied by the selected pose or fixed by its lock.", issues);
    }
    OrderedClaims<Resource> resources;
    for (auto* effect : Effective(actions, relations))
        for (const auto& key : effect->resources) resources.Add(key, effect);
    for (auto& [key, effects] : resources.groups) {
        if (effects.size() < 2) continue;
        for (auto* effect : effects) {
            effect->conflicted = true;
            Add(issues, "Invalid", effect->scope, "'" + key.second + "' is claimed more than once for " + key.first + ".");
        }
    }
    OrderedClaims<std::string> attention;
    for (auto* effect : Effective(actions, relations))
        if (effect->attention) attention.Add(effect->attention->actor, effect);
    for (auto& [id, effects] : attention.groups)
        if (std::ranges::any_of(effects, [&](const auto* effect) { return effect->attention != effects.front()->attention; }))
            for (auto* effect : effects)
                Suppress(*effect, "The participant has more than one directed attention target in the same moment.", issues);
    return blocked;
}

std::string InteractionText(const std::vector<Relation>& relations, const std::map<std::string, std::string>& labels) {
    std::set<std::pair<std::string, std::string>> conversations, rendered;
    for (const auto& relation : relations)
        if (!relation.effect.conflicted && relation.effect.id == "talk-to") conversations.emplace(relation.source, relation.target);
    std::vector<std::string> lines;
    for (const auto& relation : relations) {
        if (relation.effect.conflicted) continue;
        if (relation.effect.id == "talk-to" && conversations.contains({relation.target, relation.source})) {
            if (rendered.emplace(std::min(relation.source, relation.target), std::max(relation.source, relation.target)).second)
                lines.push_back(labels.at(relation.source) + " and " + labels.at(relation.target) + " are engaged in one conversation.");
        } else lines.push_back(relation.effect.text);
        if (relation.response && !relation.response->conflicted && relation.response->id != "look-toward-source")
            lines.push_back(relation.response->text);
    }
    return Join(lines, " ");
}

std::string Trim(std::string value) {
    constexpr std::string_view whitespace = " \t\r\n";
    const auto start = value.find_first_not_of(whitespace);
    if (start == std::string::npos) return {};
    return value.substr(start, value.find_last_not_of(whitespace) - start + 1);
}

std::string TidyScene(std::string_view text) {
    static const std::regex spaces("[ \t]+"), punct(" +([.,;:!?])"), dots(R"(\.\.(?!\.))"), gaps("\n{3,}");
    std::vector<std::string> lines;
    std::size_t first = 0;
    while (first <= text.size()) {
        const auto next = text.find('\n', first);
        auto line = std::string(text.substr(first, next - first));
        line = std::regex_replace(line, spaces, " ");
        line = std::regex_replace(line, punct, "$1");
        lines.push_back(Trim(std::regex_replace(line, dots, ".")));
        if (next == std::string_view::npos) break;
        first = next + 1;
    }
    return Trim(std::regex_replace(Join(lines, "\n"), gaps, "\n\n"));
}

std::string Sentence(std::string text) {
    if (!text.ends_with('.')) text += ".";
    return text;
}

class SceneText {
public:
    SceneText(const StudioRuleData& data, const J& draft, const J& selection,
              const std::vector<std::string>& active, const std::map<std::string, Actor>& actors,
              const std::map<std::string, std::string>& labels, const std::vector<Relation>& relations, J& issues)
        : data_(data), draft_(draft), selection_(selection), active_(active), actors_(actors), labels_(labels),
          relations_(relations), issues_(issues), background_(Selected(selection, "background")) {}

    std::string Compose() {
        const auto format = Field("format", 0);
        const auto composition = Field("composition", 0);
        const auto background = Field("background", 0);
        const auto lighting = Field("sceneLighting", 0);
        const bool coastal = Contains(studio251::CoastalBackgrounds, background_);
        const auto weather = coastal ? Field("coastalWeather", 0) : "";
        const auto props = coastal ? Field("beachProps", 0) : "";
        const auto focus = Field("focus", 0);
        const auto camera = Field("camera", 0);
        const auto style = Field("style", 0);
        const auto palette = Field("palette", 0);
        Dormant("coastalWeather", "The selected background has no coastal weather instructions.");
        Dormant("beachProps", "The selected background has no beach prop instructions.");
        if (!Reached("sceneAccentColor") && Attributes().contains("sceneAccentColor"))
            Issue("sceneAccentColor", "The selected background and palette do not use the scene accent.");
        std::vector<std::string> lines;
        const auto add = [&](std::string text, std::string_view title = {}) {
            if (!text.empty()) lines.push_back(title.empty() ? std::move(text) : std::string(title) + ": " + Sentence(std::move(text)));
        };
        add(format, "Format");
        add(composition, "Composition");
        add(background);
        add(lighting);
        add(weather);
        add(props);
        add(focus, "Focus");
        add(camera, "Camera");
        add(style, "Style");
        add(palette, "Palette");
        return Join(lines, "\n");
    }

    std::vector<std::string> fields_;
    std::set<std::string> mascot_;
    std::map<std::string, std::string> cameraCrops_;
    std::set<std::string> croppedMirrors_;
    bool blocked_ = false;

private:
    struct Subject { std::string text; std::vector<std::string> ids; };

    static bool Contains(const auto& range, std::string_view id) {
        return std::ranges::find(range, id) != std::end(range);
    }

    bool Reached(std::string_view field) const {
        return std::ranges::find(fields_, field) != fields_.end();
    }

    void Reach(std::string_view field) {
        if (!Reached(field)) fields_.emplace_back(field);
    }

    bool Plain() const { return background_ == "white" || background_ == "transparent" || background_ == "tint"; }
    const J& Attributes() const { return Object(StudioField(draft_, "scene"), "attributes"); }

    void Issue(std::string_view field, std::string_view detail, std::string_view kind = "Inactive") {
        auto row = StudioIssue(kind, field, detail);
        if (!StudioHas(issues_, row)) issues_.push_back(std::move(row));
    }

    void Dormant(std::string_view field, std::string_view reason) {
        if (Reached(field) || !Attributes().contains(std::string(field)) ||
            Trim(OptionText(data_, selection_, field)).empty()) return;
        const auto& list = StudioField(StudioField(selection_, "lists"), field);
        const auto& value = list.is_array() ? list : StudioField(StudioField(selection_, "values"), field);
        const auto ids = value.is_array() ? Join(value.get<std::vector<std::string>>(), ", ") : StudioString(value);
        Issue(field, "'" + ids + "' is retained. " + std::string(reason));
    }

    std::string Accent() {
        Reach("sceneAccentColor");
        if (!Attributes().contains("sceneAccentColor")) return "a neutral color";
        const auto id = StudioString(Attributes(), "sceneAccentColor");
        if (StudioHex(id)) return "{{cgeAccentColor}}";
        const auto& color = StudioDefinition(StudioField(StudioField(data_.catalog, "lists"), "colors"), id);
        if (!color.is_null()) return StudioString(color, "en");
        Issue("sceneAccentColor", "The stored scene accent is not a catalog color or hexadecimal color.", "Invalid");
        return {};
    }

    std::optional<Subject> Resolve(std::string_view field, bool environment, bool& unavailable) {
        const auto& target = StudioField(Object(StudioField(draft_, "scene"), "targets"), field);
        if (target.is_null()) {
            if (active_.empty()) return {};
            return Subject{active_.size() == 1 ? "the participant" : "the participants", active_};
        }
        const auto kind = StudioString(target, "kind"), id = StudioString(target, "id");
        if (kind == "scene") return {};
        if (kind == "character" && labels_.contains(id)) return Subject{labels_.at(id), {id}};
        if (kind == "interaction") {
            const auto relation = std::ranges::find_if(relations_, [&](const Relation& row) {
                return row.effect.owner == id && !row.effect.conflicted;
            });
            if (relation != relations_.end())
                return Subject{labels_.at(relation->source) + " and " + labels_.at(relation->target), {relation->source, relation->target}};
        }
        unavailable = !active_.empty() || !environment;
        const auto choice = "'" + Selected(selection_, field) + "'";
        Issue(field, unavailable ? choice + " requires an explicit active " + kind + " target. The selected target is unavailable." :
            choice + " uses its environment wording while the selected " + kind + " target is suspended.");
        return {};
    }

    bool Camera(std::string_view id, const std::optional<Subject>& subject) {
        if (!subject && Plain()) {
            Issue("camera", "'" + std::string(id) + "' targets scenery that is absent on the selected plain backdrop.");
            return false;
        }
        if (!subject) return true;
        if (id == "exp2-seated-editorial" &&
            std::ranges::any_of(subject->ids, [&](const std::string& actor) { return !actors_.at(actor).pose.seated; })) {
            Issue("camera", "'" + std::string(id) + "' requires a seated pose for each targeted participant.");
            return false;
        }
        if (Contains(studio251::CloseCropCameras, id) &&
            std::ranges::any_of(subject->ids, [&](const std::string& actor) { return mascot_.contains(actor); })) {
            Issue("camera", "'" + std::string(id) + "' crops participants who must be visible head to toe in the selected mascot composition.");
            return false;
        }
        return true;
    }

    std::string Render(std::string_view text, const std::optional<Subject>& subject, int depth) {
        static const std::regex tokens(R"(\{\{([A-Za-z][A-Za-z0-9]*(?:\.[A-Za-z]+)?)\}\})");
        const std::string input(text);
        std::string out;
        std::size_t offset = 0;
        for (auto item = std::sregex_iterator(input.begin(), input.end(), tokens); item != std::sregex_iterator(); ++item) {
            const auto start = static_cast<std::size_t>(item->position());
            out.append(input, offset, start - offset);
            const auto field = item->str(1);
            if (field == "accentColor") out += Accent();
            else if (subject && field == "subjects") out += subject->text;
            else if (subject && field == "faces") out += subject->ids.size() == 1 ? "the face" : "the faces";
            else if (subject && field == "outfits") out += subject->ids.size() == 1 ? "the outfit" : "the outfits";
            else if (subject && field == "catFocus") {
                std::vector<std::string> cats;
                for (const auto& id : subject->ids) if (actors_.at(id).cat) cats.push_back(labels_.at(id));
                if (!cats.empty()) out += "Include the cat ears of " + Join(cats, " and ") + " in that visual emphasis.";
            } else out += Field(field, depth + 1);
            offset = start + item->length();
        }
        out.append(input, offset);
        return TidyScene(out);
    }

    std::string Field(std::string_view field, int depth) {
        if (depth > 12 || !StudioGlobal(data_, field)) {
            Issue(field, "Invalid or recursive scene template reference.", "Invalid");
            return {};
        }
        if (field == "sceneAccentColor") return Accent();
        const auto& variable = Variable(data_, field);
        if (variable.is_null()) return {};
        if (field == "sceneLighting" && Plain() && active_.empty()) {
            Dormant(field, "A blank background without participants has nothing to light.");
            return {};
        }
        Reach(field);
        if (StudioField(variable, "multi") == true) {
            std::vector<std::string> lines;
            const auto& values = StudioField(StudioField(selection_, "lists"), field);
            for (const auto& option : Options(data_, variable)) {
                const auto& value = StudioField(option, "id");
                if (!StudioHas(values, value)) continue;
                auto wording = StudioString(option, "en");
                constexpr std::array dry{"exp2-beach-boardwalk"sv, "exp2-beach-pier"sv, "exp2-beach-club"sv, "exp2-beach-cabana"sv};
                if (Contains(dry, background_)) {
                    if (value == "exp2-prop-towel") wording = "Scene prop: a folded beach towel resting on a nearby dry surface.";
                    if (value == "exp2-prop-shells") wording = "Scene prop: a few natural seashells arranged on a nearby surface.";
                }
                lines.push_back(Render(wording, {}, depth));
            }
            return Join(lines, "\n");
        }
        const auto id = Selected(selection_, field);
        const auto& raw = StudioField(Attributes(), field);
        if (Attributes().contains(std::string(field)) && (!raw.is_string() || StudioString(raw) != id)) return {};
        const auto& option = Option(data_, field, id);
        if (option.is_null()) {
            Issue(field, "'" + id + "' has no reviewed contextual wording. Use a catalog option for 2.5 composition.");
            return {};
        }
        const bool emptyAndPlain = Plain() && active_.empty();
        if ((Plain() && field == "focus" && (id == "scenery" || active_.empty())) ||
            (emptyAndPlain && (field == "camera" || field == "style" || field == "palette" ||
                (field == "composition" && id != "free")))) {
            Issue(field, "'" + id + "' is retained because the selected plain backdrop has no scenery to render.");
            return {};
        }
        if ((id == "exp2-pool-eye-level" || id == "exp2-light-pool-reflect") && !Contains(studio251::PoolBackgrounds, background_)) {
            Issue(field, "'" + id + "' requires a background with a swimming pool.");
            return {};
        }
        const auto variant = std::ranges::find_if(studio_text::Variants, [&](const auto& row) { return row.field == field && row.id == id; });
        const auto setting = std::ranges::find(studio_text::Settings, background_, &studio_text::Setting::id);
        const auto canonical = StudioString(option, "en");
        if (field == "background") {
            static const std::regex refs(R"(,?\s*\{\{(?:focus\.bg|sceneLighting|coastalWeather|beachProps)\}\})");
            auto description = setting == std::end(studio_text::Settings) ? std::regex_replace(canonical, refs, "") :
                "Background: " + std::string(setting->description) + ".";
            if (Plain()) description += active_.empty() ? " Keep the entire backdrop uniform and empty." :
                " Keep the backdrop uniform and free of scenery. Apply lighting, style and palette to the participants and their visible objects only.";
            return Render(description, {}, depth);
        }
        if (canonical.empty()) {
            if (setting == std::end(studio_text::Settings)) return {};
            if (field == "sceneLighting" && !setting->lighting.empty()) return "Lighting: " + std::string(setting->lighting) + ".";
            if (field == "coastalWeather" && !setting->weather.empty()) return "Coastal conditions: " + std::string(setting->weather) + ".";
            return {};
        }
        if (field == "palette" && id == "mono" && !active_.empty()) {
            if (Plain()) {
                Issue(field, "'mono' is retained because the selected plain backdrop has no scenery to render.");
                return {};
            }
            return Render("Use muted monochrome tones only in the environment, with {{sceneAccentColor}} as the environment accent. Preserve the participant colors.", {}, depth);
        }
        if (field == "format" || variant == std::end(studio_text::Variants))
            return Render(variant == std::end(studio_text::Variants) ? std::string_view(canonical) : variant->environment, {}, depth);
        bool unavailable = false;
        const auto subject = Resolve(field, !variant->environment.empty(), unavailable);
        if (unavailable) return {};
        if (!subject && variant->environment.empty()) {
            Issue(field, "'" + id + "' needs at least one active participant in its target.");
            return {};
        }
        if (field == "camera") {
            if (id == "exp2-seated-editorial" && !Camera(id, subject)) return {};
            if (subject && Contains(studio251::CloseCropCameras, id)) {
                const bool mirror = std::ranges::any_of(subject->ids, [&](const auto& actor) { return IsMirror(actors_.at(actor).pose); });
                if (mirror) {
                    const auto& locks = StudioField(StudioField(draft_, "scene"), "locks");
                    if (!StudioLocked(locks, "camera")) {
                        Issue("camera", "'" + id + "' is retained. The mirror pose requires a full reflection.");
                        return Render("keep {{subjects}} in full-body view with room around each silhouette", subject, depth);
                    }
                    const auto& characters = StudioField(draft_, "characters");
                    for (const auto& actor : subject->ids) {
                        const auto& pose = actors_.at(actor).pose;
                        if (!IsMirror(pose)) continue;
                        if (PoseLocked(characters.at(actor), pose) || mascot_.contains(actor)) {
                            blocked_ = true;
                            Issue("camera", "The locked crop cannot include the full reflection required by the fixed mirror pose or mascot composition.", "Invalid");
                            return {};
                        }
                        croppedMirrors_.insert(actor);
                    }
                    Issue("camera", "The editable mirror pose follows the locked crop while retaining the phone viewpoint.");

                }
            }
            if (!Camera(id, subject)) return {};
            constexpr std::array crops{"portrait"sv, "waist"sv, "knees"sv, "closeabove"sv};
            if (subject && Contains(crops, id))
                for (const auto& actor : subject->ids) cameraCrops_.emplace(actor, id);
        }
        const auto wording = !subject ? variant->environment : variant->people.empty() ? std::string_view(canonical) : variant->people;
        auto rendered = Render(wording, subject, depth);
        if (field != "composition" || id != "mascot" || !subject) return rendered;
        std::vector<std::pair<std::string, std::vector<std::string>>> placements;
        for (const auto& id : subject->ids) {
            mascot_.insert(id);
            const auto& edge = actors_.at(id).pose.edge;
            if (edge.empty()) continue;
            const auto group = std::ranges::find(placements, edge, &decltype(placements)::value_type::first);
            if (group == placements.end()) placements.push_back({edge, {labels_.at(id)}});
            else group->second.push_back(labels_.at(id));
        }
        for (const auto& [edge, labels] : placements)
            rendered += " Place " + Join(labels, " and ") + " at the " + edge + " edge of the frame.";
        return rendered;
    }

    const StudioRuleData& data_;
    const J& draft_;
    const J& selection_;
    const std::vector<std::string>& active_;
    const std::map<std::string, Actor>& actors_;
    const std::map<std::string, std::string>& labels_;
    const std::vector<Relation>& relations_;
    J& issues_;
    const std::string background_;
};

J PersistedSelection(J selected) {
    for (const auto& [field, values] : Object(selected, "lists").items()) selected.at("values")[field] = values;
    selected.erase("lists");
    return selected;
}

J ActorPlan(const std::string& id, const Actor& actor, const J& attention, const J& sceneSelection,
            bool mascot, bool walking, bool usingHands, std::string_view cameraCrop, bool croppedMirror,
            const std::string& action, J& issues, bool legacy) {
    auto appearance = actor.selected;
    auto poseText = actor.pose.text;
    std::string_view expressionMode = "standard", gazeMode = "standard";
    if (!legacy) {
        if (Selected(appearance, "theme") == "streamer" && Selected(appearance, "streamProp") == "rgb") {
            Add(issues, "Inactive", id + "/streamProp", "'rgb' is retained. It requires a declared streaming setup in the background.");
            appearance["values"]["streamProp"] = "none";
        }
        const auto posture = ActivityPosture(actor.pose.key);
        if (IsMirror(actor.pose)) {
            poseText = studio_staging::MirrorFraming;
            if (!croppedMirror) poseText += " with her entire reflection visible from head to toe";
        }
        else if (actor.pose.NeutralStanding() && walking) poseText = "keeping her torso upright while taking a natural step";
        else if (usingHands && !posture.empty()) poseText = posture;
        if ((!IsMirror(actor.pose) && poseText != actor.pose.text) ||
            (usingHands && HandContact(actor.pose)))
            Add(issues, "Inactive", id + "/pose", "The saved pose is retained. Its arm or foot placement follows the effective activity.");
        if (!actor.pose.support.empty()) {
            const auto background = Selected(sceneSelection, "background");
            std::vector<std::string> backgrounds;
            for (const auto& support : studio251::PoseSupports)
                if (support.id == actor.pose.support) backgrounds.push_back(std::string(support.background));
            if (std::ranges::find(backgrounds, background) != backgrounds.end()) {
                const auto contact = std::ranges::find(studio_text::Supports, actor.pose.support, &studio_text::Support::id);
                if ((!usingHands || !HandContact(actor.pose)) && contact != std::end(studio_text::Supports)) {
                    std::string phrase(contact->contact);
                    if (!phrase.empty() && phrase.front() >= 'a' && phrase.front() <= 'z') phrase.front() -= 'a' - 'A';
                    poseText += ". " + phrase;
                }
            } else Add(issues, "Inactive", id + "/pose",
                "Pose contact '" + actor.pose.support + "' requires a compatible background: " + Join(backgrounds, ", ") +
                ". The independent body posture is used.");
        }
        if (!actor.pose.edge.empty() && !mascot) Add(issues, "Inactive", id + "/pose",
            "The pose's " + actor.pose.edge + " frame-edge placement requires the mascot composition to target this participant. The independent body posture is used.");
        if (!cameraCrop.empty()) {
            // Scope substitutions to the authored pose and its compatible support.
            // Keep the conjunction that introduces an independent arm instruction.
            poseText = Replace(std::move(poseText), " with feet planted securely and hands", " with hands");
            poseText = Replace(std::move(poseText), " with ankles lightly crossed and both hands", " with both hands");
            poseText = Replace(std::move(poseText), " with ankles crossed and hands", " with hands");
            poseText = Replace(std::move(poseText), " with ankles lightly crossed and shoulders", " with shoulders");
            poseText = Replace(std::move(poseText), " with her ankles lightly crossed and her upper", " with her upper");
            poseText = Replace(std::move(poseText), " with her feet supported and hands", " with hands");
            constexpr std::array croppedDetails{
                " with her feet on the deck"sv, " with feet together"sv, " with her feet together"sv,
                " with her feet planted securely"sv, " with both feet set naturally"sv,
                " with her ankles comfortably crossed"sv, " with ankles comfortably crossed"sv,
                " with her ankles lightly crossed"sv, " with her ankles crossed"sv,
                ", ankles lightly crossed"sv, ", one foot slightly forward"sv,
                " while her feet remain in a relaxed three-quarter stance"sv, " with her feet dangling"sv,
                " with her weight on one foot"sv, " with one foot placed slightly behind the other"sv,
                ", weight evenly on both feet"sv, " with her weight evenly on both feet"sv,
                " and both feet set naturally"sv, " with both feet off the ground"sv,
                "[cat: and her tail wrapped around her feet]"sv, "[cat:, tail wrapped around her feet]"sv,
                " and her feet lifted behind her"sv, " with her feet supported"sv,
            };
            for (const auto detail : croppedDetails) poseText = Replace(std::move(poseText), detail, "");
        }
        const auto expression = Selected(actor.selected, "expression");
        const auto gaze = Selected(actor.selected, "gaze");
        if (actor.pose.eyesClosed && Wink(expression)) {
            expressionMode = "relaxedSmile";
            Add(issues, "Inactive", id + "/expression", "'" + expression + "' requires one eye open while the selected pose is asleep.");
        } else if (actor.pose.eyesClosed || (attention.is_null() && gaze == "closed")) expressionMode = "closedEyes";
        if (!attention.is_null()) {
            gazeMode = "directed";
            Add(issues, "Inactive", id + "/gaze", "The configured gaze is retained. Effective attention follows " +
                Join(attention.at("sources").get<std::vector<std::string>>(), ", ") + ".");
        } else if (EyesClosed(actor.pose, actor.selected)) {
            gazeMode = "suppressed";
            if (gaze != "closed") Add(issues, "Inactive", id + "/gaze",
                "'" + gaze + "' is retained because the selected pose or expression closes both eyes.");
        } else if (gaze == "closed" && Wink(expression)) {
            gazeMode = "suppressed";
            Add(issues, "Inactive", id + "/gaze", "'closed' requires both eyes shut. The selected wink closes one eye.");
        }
    }
    return {{"selection", PersistedSelection(actor.selected)}, {"appearanceSelection", PersistedSelection(std::move(appearance))},
        {"pose", {{"key", actor.pose.key}, {"text", poseText}, {"seated", actor.pose.seated},
            {"eyesClosed", actor.pose.eyesClosed}, {"support", actor.pose.support}, {"mascotEdge", actor.pose.edge}}},
        {"expressionMode", expressionMode}, {"gazeMode", gazeMode}, {"actionText", action}};
}

bool HasSceneMorphology(const StudioRuleData& data, const J& actor) {
    constexpr std::array fields{"height"sv, "build"sv, "proportions"sv, "bustSize"sv, "gluteSize"sv,
        "hipWidth"sv, "waistShape"sv, "thighThickness"sv, "muscleDefinition"sv, "shoulderWidth"sv, "legProportion"sv};
    return std::ranges::any_of(fields, [&](auto field) {
        const auto& choice = StudioField(StudioField(actor, "values"), field);
        return StudioField(Variable(data, field), "sceneOnly") == true && choice.is_string() && choice != "notset";
    });
}

}  // namespace

StudioJson StudioIssue(std::string_view kind, std::string_view scope, std::string_view detail) {
    return {{"kind", kind}, {"scope", scope}, {"detail", detail}};
}

bool StudioLocked(const J& locks, std::string_view key) {
    return StudioSelectionIsLocked(locks, key);
}

bool StudioGlobal(const StudioRuleData&, std::string_view field) {
    return StudioSelectionIsGlobal(field);
}

bool StudioPosePlan::NeutralStanding() const { return key == "idlePose:front" || key == "idlePose:neutral"; }
bool StudioPosePlan::NeedsHandPlacement() const { return NeutralStanding() || key == "idlePose:exp2-shore-step"; }

J RebaseStudioDraft(J draft, std::string_view catalogRef, const StudioRuleData& data) {
    const auto upgrade = RebaseBetween(StudioString(draft, "catalogRef"), catalogRef);
    if (upgrade == CatalogRebase::None) return draft;
    draft["catalogRef"] = catalogRef;
    if (upgrade == CatalogRebase::LegacyComposition && !Variable(data, "composition").is_null()) {
        auto& scene = draft["scene"];
        const auto format = StudioString(StudioField(scene, "attributes"), "format");
        const auto composition = LegacyComposition(format);
        if (composition != "free" && !StudioField(scene, "attributes").contains("composition")) {
            const bool lock = StudioLocked(StudioField(scene, "locks"), "format") && !StudioLocked(StudioField(scene, "locks"), "composition");
            scene["attributes"]["composition"] = composition;
            const auto target = StudioField(StudioField(scene, "targets"), "format");
            if (!target.is_null() && !StudioField(scene, "targets").contains("composition")) scene["targets"]["composition"] = target;
            if (lock) scene["locks"].push_back("attributes.composition");
        }
    }
    return draft;
}

bool StudioSceneRules::Normalize(J& selection, std::string_view field, const J& value) const {
    const auto result = selection_(selection, {{"operation", "normalize"}, {"field", field}, {"raw", value}});
    selection = result.at("selection");
    return result.at("accepted").get<bool>();
}

void StudioSceneRules::ApplyValues(J& selection, const J& rows, std::string_view owner,
                                   bool global, J* issues) const {
    const auto& vars = StudioField(data_.catalog, "vars");
    for (const bool canonical : {false, true}) {
        for (const auto& [field, value] : rows.items()) {
            if ((OutfitField(field) || vars.contains(field)) != canonical || field == "sceneAccentColor") continue;
            const auto note = [&](std::string_view detail) {
                if (issues) Add(*issues, "Invalid", owner, std::string(owner) + "/" + field + ": " + std::string(detail));
            };
            if (StudioGlobal(data_, field) != global) {
                note("this field belongs to a different scope.");
                continue;
            }
            const bool valid = value.is_string() || (value.is_array() && std::ranges::all_of(value, [](const J& row) { return row.is_string(); }));
            if (!Normalize(selection, field, valid ? value : J{}) ||
                (valid && value.is_array() && StudioField(StudioField(selection, "lists"), field).size() != value.size()))
                note("unknown or unsupported selection.");
        }
    }
}

J StudioSceneRules::SceneSelection(const J& draft, J* issues) const {
    auto selection = selection_(EmptyObject, {{"operation", "defaults"}}).at("selection");
    const auto composition = StudioString(Variable(data_, "composition"), "default");
    if (!composition.empty()) selection["values"]["composition"] = composition;
    const auto& scene = StudioField(draft, "scene");
    ApplyValues(selection, Object(scene, "attributes"), "scene", true, issues);
    for (const auto& [field, value] : Object(scene, "custom").items()) selection["custom"][field] = value;
    return selection;
}

J StudioSceneRules::ActorSelection(const J& draft, std::string_view id, J* issues, const J* preparedScene) const {
    auto selection = preparedScene ? *preparedScene : SceneSelection(draft, nullptr);
    const auto& actor = StudioField(draft, "characters").at(std::string(id));
    const auto prefab = StudioField(StudioField(actor, "pose"), "prefabId");
    if (prefab.is_string()) {
        selection["prefabId"] = prefab;
        if (issues && StudioDefinition(StudioField(data_.prefabs, "prefabs"), StudioString(prefab)).is_null())
            Add(*issues, "Invalid", id, std::string(id) + "/prefabId: unknown preset '" + StudioString(prefab) + "'.");
    }
    ApplyValues(selection, Object(actor, "attributes"), id, false, issues);
    J outfit = J::object();
    const auto& raw = StudioField(actor, "outfit");
    if (StudioField(raw, "mode").is_string()) outfit["outfit.mode"] = raw.at("mode");
    for (const auto& [slot, value] : Object(raw, "slots").items()) {
        if (StudioField(value, "pieceId").is_string()) outfit["outfit." + slot] = value.at("pieceId");
        for (const auto& [field, prop] : Object(value, "properties").items()) outfit["outfit." + slot + "." + field] = prop;
    }
    ApplyValues(selection, outfit, id, false, issues);
    for (const auto& [field, value] : Object(actor, "custom").items()) selection["custom"][field] = value;
    return selection;
}

J StudioSceneRules::Selection(const J& draft, const J& request) const {
    J issues = J::array();
    const auto& id = StudioField(request, "characterId");
    auto selection = id.is_null() ? SceneSelection(draft, &issues) : ActorSelection(draft, id.get<std::string>(), &issues);
    return {{"selection", PersistedSelection(std::move(selection))}, {"issues", std::move(issues)}};
}

J StudioSceneRules::Project(J draft) const {
    if (!draft.is_object() || StudioField(draft, "schemaVersion") != "catgirl.scene-draft/1" ||
        !StudioField(draft, "scene").is_object() || !StudioField(draft, "characters").is_object() ||
        !StudioField(draft, "activeCharacterIds").is_array() || !StudioField(draft, "interactions").is_array())
        throw std::invalid_argument("Expected a versioned Studio scene with its scopes");
    draft = RebaseStudioDraft(std::move(draft), catalogRef_, data_);
    J issues = J::array();
    IdentityIssues(draft, issues);
    if (StudioString(draft, "catalogRef") != catalogRef_)
        Add(issues, "Invalid", "catalogRef", "The document uses a different catalog revision.");
    if (!issues.empty())
        return {{"schemaVersion", "catgirl.studio-projection/1"}, {"draft", std::move(draft)}, {"render", false},
            {"sceneFields", EmptyArray}, {"referenceAssets", EmptyArray}, {"issues", std::move(issues)}};

    const auto selected = SceneSelection(draft, &issues);
    const auto& legacy = StudioField(draft, "legacy");
    const auto& source = StudioField(legacy, "source");
    const auto& wrapped = StudioField(source, "selection");
    for (const auto& [field, raw] : Object(wrapped.is_object() ? wrapped : source, "values").items()) {
        auto empty = J{{"prefabId", ""}, {"values", EmptyObject}, {"lists", EmptyObject}, {"custom", EmptyObject}};
        const bool valueShape = raw.is_string() || (raw.is_array() && std::ranges::all_of(raw, [](const J& item) { return item.is_string(); }));
        const bool known = Normalize(empty, field, valueShape ? raw : J{});
        std::set<std::string> distinct;
        if (valueShape && raw.is_array()) for (const auto& value : raw) distinct.insert(StudioString(value));
        if (!known || (valueShape && raw.is_array() && distinct.size() != StudioField(StudioField(empty, "lists"), field).size()))
            Add(issues, "Unknown", "legacy/" + field, "Unrecognized input is preserved in legacy.source.");
    }

    const auto active = draft.at("activeCharacterIds").get<std::vector<std::string>>();
    const auto& characters = draft.at("characters");
    std::map<std::string, Actor> actors;
    std::map<std::string, std::string> labels;
    for (std::size_t index = 0; index < active.size(); ++index) {
        const auto& id = active[index];
        labels.emplace(id, "Participant " + std::to_string(index + 1));
        auto selection = ActorSelection(draft, id, &issues, &selected);
        auto pose = Pose(data_, selection);
        const auto cat = IsCat(data_, selection);
        actors.emplace(id, Actor{std::move(selection), std::move(pose), cat});
    }
    auto references = J::array();
    for (const auto& id : active) {
        const auto& assets = StudioField(characters.at(id), "references");
        if (assets.is_null()) continue;
        if (!assets.is_array() || !std::ranges::all_of(assets, [](const J& value) { return value.is_string(); }))
            Add(issues, "Invalid", id + "/references", "This Studio cannot map the stored reference format.");
        else for (const auto& asset : assets) references.push_back({{"characterId", id}, {"asset", asset}});
    }

    std::vector<Effect> actions;
    std::vector<Relation> relations;
    for (const auto& id : active)
        if (auto action = Action(data_, id, characters.at(id), actors.at(id).pose, issues)) actions.push_back(std::move(*action));
    for (const auto& interaction : draft.at("interactions"))
        if (auto relation = Interaction(data_, interaction, characters, labels, issues)) relations.push_back(std::move(*relation));
    const bool effectsBlocked = ResolveEffects(data_, characters, actors, actions, relations, issues);
    J actionIds = J::object(), relationIds = J::object(), answerIds = J::object(), attention = J::object();
    std::map<std::string, std::string> actionText;
    std::set<std::string> hands;
    for (const auto& effect : actions) if (!effect.conflicted) {
        actionIds[effect.owner] = effect.id;
        auto wording = effect.text;
        if (IsMirror(actors.at(effect.owner).pose)) {
            if (effect.id == "read") {
                wording = "Reads " + std::string(studio_staging::SupportedBook) + ".";
                if (effect.complement == "turn-page") wording += " Turns a page with the hand that is free of the phone.";
                if (effect.complement == "adjust-glasses") wording += " Adjusts her reading glasses with the hand that is free of the phone.";
            } else if (effect.id == "photograph") {
                wording = "Takes the photograph with the smartphone already aimed into the mirror.";
                if (effect.complement == "adjust-camera") wording += " Adjusts the phone camera with her free hand.";
            }
        } else if (effect.id == "read") {
            if (effect.complement == "turn-page")
                wording = "Supports an open book with one hand. Turns a page with the other.";
            if (effect.complement == "adjust-glasses")
                wording = "Supports an open book with one hand and adjusts her reading glasses with the other.";
        }
        actionText.emplace(effect.owner, std::move(wording));
    }
    for (const auto& relation : relations) if (!relation.effect.conflicted) {
        relationIds[relation.effect.owner] = relation.effect.id;
        if (relation.response && !relation.response->conflicted) answerIds[relation.effect.owner] = relation.response->id;
    }
    for (const auto* effect : Effective(actions, relations)) {
        for (const auto& [id, resource] : effect->resources) if (resource == "hands") hands.insert(id);
        if (!effect->attention) continue;
        const auto& claim = *effect->attention;
        if (!attention.contains(claim.actor))
            attention[claim.actor] = {{"kind", claim.kind}, {"target", claim.target}, {"sources", J::array()}};
        attention[claim.actor]["sources"].push_back(effect->scope);
        if (IsMirror(actors.at(claim.actor).pose)) {
            if (claim.kind == "book") attention[claim.actor]["text"] = "looking down at the open book resting on its stand";
            if (claim.kind == "camera") attention[claim.actor]["text"] = "looking at the screen of the smartphone aimed into the mirror";
        }
    }
    for (auto& value : attention) std::ranges::sort(value["sources"].get_ref<J::array_t&>());
    auto composition = Selected(selected, "composition");
    if (composition.empty()) composition = "free";
    const bool useLegacy = active.size() == 1 && StudioField(legacy, "compatibility") == true &&
        StudioField(StudioField(characters.at(active.front()), "action"), "actionId").is_null() &&
        composition == LegacyComposition(Selected(selected, "format")) && !HasSceneMorphology(data_, actors.at(active.front()).selected);
    SceneText context(data_, draft, selected, active, actors, labels, relations, issues);
    auto sceneText = useLegacy ? std::string{} : context.Compose();
    auto projectedActors = J::object();
    for (const auto& id : active) {
        const auto crop = context.cameraCrops_.find(id);
        const auto cropId = crop == context.cameraCrops_.end() ? std::string_view{} : std::string_view(crop->second);
        projectedActors[id] = ActorPlan(id, actors.at(id), StudioField(attention, id), selected, context.mascot_.contains(id),
            StudioField(actionIds, id) == "walk", hands.contains(id), cropId, context.croppedMirrors_.contains(id),
            actionText[id], issues, useLegacy);
        if (!cropId.empty()) projectedActors[id]["cameraCrop"] = cropId;
    }
    Add(issues, "Unknown", "scene/CSP", "Studio checks declared applicability. Full scene satisfiability is unknown.");
    return {{"schemaVersion", "catgirl.studio-projection/1"}, {"draft", std::move(draft)}, {"render", !effectsBlocked && !context.blocked_},
        {"legacyCompatibility", useLegacy}, {"sceneSelection", PersistedSelection(selected)}, {"actors", std::move(projectedActors)},
        {"effectiveActions", std::move(actionIds)}, {"effectiveInteractions", std::move(relationIds)},
        {"effectiveResponses", std::move(answerIds)}, {"effectiveAttention", std::move(attention)},
        {"referenceAssets", std::move(references)}, {"sceneFields", context.fields_}, {"sceneText", std::move(sceneText)},
        {"interactionText", InteractionText(relations, labels)}, {"issues", std::move(issues)}};
}

}  // namespace catgirl::engine
