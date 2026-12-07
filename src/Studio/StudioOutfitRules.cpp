#include "StudioOutfitRules.hpp"

#include <algorithm>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>

namespace catgirl::engine {
namespace {
using Json = SceneJson;
using OrderedJson = nlohmann::ordered_json;
using Strings = std::vector<std::string>;
using MaybeString = std::optional<std::string>;

constexpr auto ThemePiece = "@theme";

template<class JsonType>
MaybeString String(const JsonType& object, const std::string& key) {
    const auto item = object.find(key);
    if (item == object.end() || item->is_null()) return std::nullopt;
    return item->template get<std::string>();
}

Json Nullable(const MaybeString& value) {
    return value ? Json(*value) : Json(nullptr);
}

bool Contains(const Strings& items, const std::string& value) {
    return std::ranges::find(items, value) != items.end();
}

bool IsOffered(const MaybeString& pieceTheme, const MaybeString& selectedTheme) {
    return !pieceTheme || pieceTheme == selectedTheme;
}

std::string OutfitKey(const std::string& slot) {
    return "outfit." + slot;
}

std::string PropertyKey(const std::string& slot, const std::string& property) {
    return OutfitKey(slot) + "." + property;
}

bool IsHex(const std::string& value) {
    // The Studio regex also accepts a single terminal line feed.
    const auto size = value.size();
    return (size == 7 || (size == 8 && value.back() == '\n')) && value.front() == '#' &&
        std::ranges::all_of(std::string_view(value).substr(1, 6), [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        });
}

Json Write(const std::string& key, const std::string& value) {
    return {{"key", key}, {"value", value}};
}

struct Property {
    std::string id;
    Strings options;
    MaybeString fallback, fixed;
    bool acceptsHex = false;

    MaybeString Resolve(const std::string& slot, const Json& values) const {
        if (fixed) return fixed;
        const auto chosen = String(values, PropertyKey(slot, id));
        if (chosen && (Contains(options, *chosen) || (acceptsHex && IsHex(*chosen)))) return chosen;
        auto value = fallback;
        if (value && value->starts_with('@')) value = String(values, value->substr(1));
        if (value && (Contains(options, *value) || (acceptsHex && IsHex(*value)))) return value;
        return options.empty() ? std::nullopt : MaybeString(options.front());
    }

    bool Editable() const { return !fixed && options.size() > 1; }

    static Property FromWire(const Json& property) {
        auto fallback = String(property, "default");
        if (!fallback) fallback = String(property, "definitionDefault");
        return {property.at("id").get<std::string>(), property.at("options").get<Strings>(),
            std::move(fallback), String(property, "fixed"), property.value("acceptsHex", false)};
    }
};

struct PropertyDefinition {
    Strings options;
    MaybeString fallback;
    bool color;
};

struct Piece {
    std::string id;
    MaybeString theme, profile;
    Strings covers;
    bool legs, relaxed;
    std::vector<Property> properties;

    bool Offered(const MaybeString& selectedTheme) const { return IsOffered(theme, selectedTheme); }
};

struct Slot {
    std::string id;
    std::vector<Piece> pieces;

    const Piece* Find(const MaybeString& pieceId) const {
        if (!pieceId) return nullptr;
        const auto item = std::ranges::find(pieces, *pieceId, &Piece::id);
        return item == pieces.end() ? nullptr : &*item;
    }
};

struct Mode {
    std::string id, main;
    Strings slots;
};

struct UnknownProperty {
    std::string slot, piece, property;
};

OrderedJson MergeProperties(const OrderedJson& slot, const OrderedJson& piece) {
    auto merged = OrderedJson::object();
    for (const auto* source : {&slot, &piece}) {
        if (!source->contains("props") || !source->at("props").is_object()) continue;
        for (const auto& [key, value] : source->at("props").items()) {
            if (value.is_null()) merged.erase(key);
            else merged[key] = value;
        }
    }
    return merged;
}

const std::map<std::string, Strings> LegacyKeys{
    {"top", {"outfit.top"}}, {"dress", {"outfit.dress"}}, {"bottom", {"outfit.bottom"}},
    {"outerwear", {"outfit.outer"}}, {"legwear", {"outfit.legs"}}, {"shoes", {"outfit.feet"}},
    {"topColor", {"outfit.top.color", "outfit.dress.color"}},
    {"topPattern", {"outfit.top.pattern", "outfit.dress.pattern"}},
    {"bottomColor", {"outfit.bottom.color"}}, {"bottomPattern", {"outfit.bottom.pattern"}},
    {"outerColor", {"outfit.outer.color"}}, {"shoesColor", {"outfit.feet.color"}},
    {"sleeves", {"outfit.top.sleeves", "outfit.dress.sleeves"}},
    {"hood", {"outfit.top.hood", "outfit.dress.hood"}}, {"neckwear", {"outfit.top.neckwear"}},
    {"skirtLength", {"outfit.bottom.skirtLength"}}, {"mainColor", {"outfit.full.main"}}
};

constexpr int RollPasses = 2;

class Model {
public:
    Model(OrderedJson source, const Json& lists);
    Json Describe() const;
    const Json& Defaults() const { return defaultWrites_; }
    Json Inspect(const Json& values) const;
    Json Normalize(const std::string& key, const std::string& value) const;
    Json Roll(const Json& values, const Json& request) const;

private:
    struct State {
        const Mode& mode;
        MaybeString theme;
        bool bareTop;
        std::map<std::string, const Piece*> effective;
        Strings active;
    };

    const Mode& ResolveMode(const Json& values) const;
    const Piece* ResolvePiece(const Slot& slot, const Json& values, const MaybeString& theme, bool bareTop) const;
    State Resolve(const Json& values, bool includeInactive) const;

    std::vector<Mode> modes_;
    std::map<std::string, Slot> slots_;
    std::map<std::string, PropertyDefinition> definitions_;
    std::map<std::string, std::string> defaults_;
    Json defaultWrites_ = Json::array();
    Json propertyMetadata_ = Json::object();
    std::set<std::string> selectionKeys_{"outfit.mode", "theme"};
};

Model::Model(OrderedJson source, const Json& lists) {
    for (const auto& [id, definition] : source.at("props").items()) {
        const auto list = String(definition, "list");
        PropertyDefinition property{{}, String(definition, "default"), list == "colors"};
        if (list) property.options = lists.at(*list).get<Strings>();
        else
            for (const auto& option : definition.at("options"))
                property.options.push_back(option.at("id").get<std::string>());
        definitions_.emplace(id, std::move(property));
    }

    for (const auto& mode : source.at("modes"))
        modes_.push_back({mode.at("id").get<std::string>(), mode.at("main").get<std::string>(),
            mode.at("slots").get<Strings>()});
    for (const auto& [id, value] : source.at("defaults").items()) {
        const auto text = value.get<std::string>();
        defaults_.emplace(id, text);
        defaultWrites_.push_back(Write(OutfitKey(id), text));
    }

    for (const auto& [slotId, sourceSlot] : source.at("slots").items()) {
        auto& slot = slots_.emplace(slotId, Slot{slotId, {}}).first->second;
        auto& slotMetadata = propertyMetadata_[slotId] = Json::object();
        selectionKeys_.insert(OutfitKey(slotId));
        for (const auto& sourcePiece : sourceSlot.at("pieces")) {
            const auto profile = sourcePiece.find("modestyProfile");
            Piece piece{sourcePiece.at("id").get<std::string>(), String(sourcePiece, "theme"),
                profile != sourcePiece.end() && profile->is_string() ? MaybeString(profile->get<std::string>()) : std::nullopt,
                sourcePiece.value("covers", Strings{}),
                sourcePiece.value("legs", OrderedJson(false)) == true,
                sourcePiece.value("relaxed", OrderedJson(false)) == true, {}};
            auto metadata = Json::array();
            const auto merged = MergeProperties(sourceSlot, sourcePiece);
            for (const auto& [id, spec] : merged.items()) {
                const auto def = definitions_.find(id);
                if (def == definitions_.end()) throw UnknownProperty{slotId, piece.id, id};
                const auto allowed = spec.contains("allow")
                    ? std::optional(spec.at("allow").get<Strings>()) : std::nullopt;
                const auto ownDefault = String(spec, "default");
                Property property{id, def->second.options, ownDefault ? ownDefault : def->second.fallback,
                    String(spec, "fixed"), def->second.color && !allowed && !String(spec, "fixed")};
                if (allowed)
                    std::erase_if(property.options, [&](const auto& option) { return !Contains(*allowed, option); });
                metadata.push_back({
                    {"id", id}, {"options", property.options}, {"default", Nullable(ownDefault)},
                    {"allow", allowed ? Json(*allowed) : Json(nullptr)}, {"fixed", Nullable(property.fixed)},
                    {"editable", property.Editable()}, {"acceptsHex", property.acceptsHex}
                });
                selectionKeys_.insert(PropertyKey(slotId, id));
                if (property.fallback && property.fallback->starts_with('@'))
                    selectionKeys_.insert(property.fallback->substr(1));
                piece.properties.push_back(std::move(property));
            }
            slotMetadata.emplace(piece.id, std::move(metadata));
            slot.pieces.push_back(std::move(piece));
        }
    }
}

Json Model::Describe() const {
    return {{"defaults", defaultWrites_}, {"selectionKeys", selectionKeys_},
        {"pieces", propertyMetadata_}, {"rollPasses", RollPasses}, {"rollPoolKey", "theme"}};
}

const Mode& Model::ResolveMode(const Json& values) const {
    const auto selected = String(values, "outfit.mode");
    if (selected) {
        const auto mode = std::ranges::find(modes_, *selected, &Mode::id);
        if (mode != modes_.end()) return *mode;
    }
    const auto fallback = std::ranges::find(modes_, defaults_.at("mode"), &Mode::id);
    if (fallback == modes_.end()) throw std::invalid_argument("Outfit default mode is missing");
    return *fallback;
}

const Piece* Model::ResolvePiece(const Slot& slot, const Json& values, const MaybeString& theme, bool bareTop) const {
    auto id = String(values, OutfitKey(slot.id));
    if (slot.id == "underTop" && bareTop && (!id || id == "none" || !slot.Find(id))) id = "softbra";
    if (id == ThemePiece) {
        const auto themed = std::ranges::find_if(slot.pieces,
            [&](const Piece& piece) { return piece.theme && piece.theme == theme; });
        id = themed == slot.pieces.end() ? std::nullopt : MaybeString(themed->id);
    }
    if (const auto* piece = slot.Find(id); piece && piece->Offered(theme)) return piece;
    if (const auto value = defaults_.find(slot.id); value != defaults_.end())
        if (const auto* piece = slot.Find(value->second); piece && piece->Offered(theme)) return piece;
    const auto offered = std::ranges::find_if(slot.pieces, [&](const Piece& piece) { return piece.Offered(theme); });
    return offered == slot.pieces.end() ? nullptr : &*offered;
}

Model::State Model::Resolve(const Json& values, bool includeInactive) const {
    State state{ResolveMode(values), String(values, "theme"), false, {}, {}};
    if (state.mode.id == "pieces") {
        const auto* top = ResolvePiece(slots_.at("top"), values, state.theme, false);
        state.bareTop = top && top->id == "none";
    }

    std::set<std::string> covered;
    for (const auto& id : state.mode.slots) {
        const auto* piece = ResolvePiece(slots_.at(id), values, state.theme, state.bareTop);
        if (!piece) throw std::invalid_argument("No offered outfit piece for active slot " + id);
        state.effective.emplace(id, piece);
        covered.insert(piece->covers.begin(), piece->covers.end());
    }
    const auto* main = state.effective.at(state.mode.main);
    if (covered.contains(state.mode.main)) {
        for (const auto& id : state.mode.slots) {
            if (const auto* piece = state.effective.at(id); Contains(piece->covers, state.mode.main)) {
                main = piece;
                break;
            }
        }
    }
    for (const auto& id : state.mode.slots)
        if (!covered.contains(id) && (id != "legs" || main->legs)) state.active.push_back(id);

    if (includeInactive)
        for (const auto& [id, slot] : slots_)
            if (!state.effective.contains(id))
                state.effective.emplace(id, ResolvePiece(slot, values, state.theme, state.bareTop));
    return state;
}

Json Model::Inspect(const Json& values) const {
    const auto state = Resolve(values, true);
    auto slots = Json::object();
    for (const auto& [id, slot] : slots_) {
        Strings offered;
        for (const auto& piece : slot.pieces)
            if (piece.Offered(state.theme)) offered.push_back(piece.id);
        const auto* effective = state.effective.at(id);
        auto properties = Json::object();
        if (effective)
            for (const auto& property : effective->properties)
                properties[property.id] = Nullable(property.Resolve(id, values));
        slots[id] = {{"piece", effective ? Json(effective->id) : Json(nullptr)},
            {"offered", offered}, {"properties", std::move(properties)}};
    }
    bool relaxed = false;
    auto profiles = Json::object();
    for (const auto& id : state.active) {
        const auto& piece = *state.effective.at(id);
        relaxed |= piece.relaxed;
        const bool eligible = state.mode.id == "pieces"
            ? (id == "top" || id == "outer" || id == "bottom" || id == "underTop" || id == "underBottom")
            : id == state.mode.main;
        if (eligible && piece.profile) profiles[id] = *piece.profile;
    }
    return {{"mode", state.mode.id}, {"active", state.active}, {"slots", std::move(slots)},
        {"bareTop", state.bareTop}, {"relaxed", relaxed}, {"profiles", std::move(profiles)},
        {"legacyModesty", relaxed ? "relaxed" : "default"}};
}

Json Model::Normalize(const std::string& key, const std::string& value) const {
    auto writes = Json::array();
    if (key == "outfit") {
        if (value == "build") writes.push_back(Write("outfit.mode", "pieces"));
        else if (value == "builddress") writes.push_back(Write("outfit.mode", "dress"));
        else if (value == "styled" || slots_.at("full").Find(value)) {
            writes.push_back(Write("outfit.mode", "ready"));
            writes.push_back(Write("outfit.full", value == "styled" ? ThemePiece : value));
        }
    } else if (const auto legacy = LegacyKeys.find(key); legacy != LegacyKeys.end()) {
        for (const auto& target : legacy->second) writes.push_back(Write(target, value));
    } else if (key.starts_with("outfit.")) {
        const auto separator = key.find('.', 7);
        const auto id = key.substr(7, separator == std::string::npos ? separator : separator - 7);
        const auto slot = slots_.find(id);
        if (separator == std::string::npos) {
            if ((id == "mode" && std::ranges::find(modes_, value, &Mode::id) != modes_.end()) ||
                (slot != slots_.end() && (slot->second.Find(value) || value == ThemePiece)))
                writes.push_back(Write(key, value));
        } else if (slot != slots_.end() && key.find('.', separator + 1) == std::string::npos) {
            if (const auto property = definitions_.find(key.substr(separator + 1)); property != definitions_.end()) {
                if (Contains(property->second.options, value)) writes.push_back(Write(key, value));
                else if (property->second.color && IsHex(value)) {
                    auto canonical = value;
                    for (auto& c : canonical)
                        if (c >= 'a' && c <= 'f') c -= 'a' - 'A';
                    writes.push_back(Write(key, canonical));
                }
            }
        }
    }
    return {{"accepted", !writes.empty()}, {"writes", std::move(writes)}};
}

Json Model::Roll(const Json& values, const Json& request) const {
    Strings keys;
    if (const auto remaining = request.find("remaining"); remaining != request.end())
        keys = remaining->get<Strings>();
    else
        for (const auto& id : Resolve(values, false).active) keys.push_back(OutfitKey(id));
    const auto theme = String(values, "theme");
    auto draws = Json::array();
    for (const auto& key : keys) {
        if (!key.starts_with("outfit.")) throw std::invalid_argument("Invalid outfit roll slot");
        const auto& slot = slots_.at(key.substr(7));
        auto offered = Json::array();
        for (const auto& piece : slot.pieces) {
            if (!piece.Offered(theme)) continue;
            auto options = Json::array();
            for (const auto& property : piece.properties) {
                if (!property.Editable()) continue;
                auto choices = Json::array();
                for (const auto& choice : property.options) choices.push_back({{"value", choice}});
                options.push_back({{"key", PropertyKey(slot.id, property.id)}, {"options", std::move(choices)}});
            }
            auto candidate = Json{{"value", piece.id}};
            if (!options.empty()) candidate["draws"] = std::move(options);
            offered.push_back(std::move(candidate));
        }
        draws.push_back({{"key", key}, {"options", std::move(offered)}});
    }
    return {{"draws", std::move(draws)}};
}

}  // namespace

struct StudioOutfitRules::Registry {
    struct Entry {
        std::string source;
        Json lists;
        std::shared_ptr<const Model> model;
    };

    std::mutex mutex;
    std::vector<Entry> models;

    std::shared_ptr<const Model> Find(std::string_view id) {
        std::lock_guard lock(mutex);
        std::size_t used = 0;
        const auto index = std::stoull(std::string(id), &used);
        if (used != id.size() || index >= models.size() || id != std::to_string(index))
            throw std::invalid_argument("Unknown Studio outfit model");
        return models[static_cast<std::size_t>(index)].model;
    }
};

StudioOutfitRules::StudioOutfitRules() : registry_(std::make_unique<Registry>()) {}
StudioOutfitRules::~StudioOutfitRules() = default;

SceneJson StudioOutfitRules::Defaults(std::string_view model) const {
    return registry_->Find(model)->Defaults();
}

SceneJson StudioOutfitRules::Normalize(std::string_view model, std::string_view key, std::string_view value) const {
    auto normalized = registry_->Find(model)->Normalize(std::string(key), std::string(value));
    if (normalized.at("accepted") == false) return nullptr;
    return std::move(normalized.at("writes"));
}

SceneJson StudioOutfitRules::Execute(const SceneJson& input, const SceneJson& request) const {
    const auto operation = request.at("operation").get<std::string>();
    if (operation == "register") {
        const auto source = input.at("outfitsJson").get<std::string>();
        const auto& lists = input.at("lists");
        std::lock_guard lock(registry_->mutex);
        auto& models = registry_->models;
        auto position = std::ranges::find_if(models,
            [&](const auto& entry) { return entry.source == source && entry.lists == lists; });
        if (position == models.end()) {
            try {
                auto model = std::make_shared<const Model>(OrderedJson::parse(source), lists);
                models.push_back({source, lists, std::move(model)});
            } catch (const UnknownProperty& error) {
                return {{"diagnostic", {{"code", "unknownProperty"}, {"slot", error.slot},
                    {"piece", error.piece}, {"property", error.property}}}};
            }
            position = std::prev(models.end());
        }
        auto result = position->model->Describe();
        result["model"] = std::to_string(std::distance(models.begin(), position));
        return result;
    }

    const auto model = registry_->Find(request.at("model").get_ref<const std::string&>());
    if (operation == "inspect") return model->Inspect(input.at("values"));
    if (operation == "offered")
        return {{"offered", IsOffered(String(input, "pieceTheme"), String(input, "theme"))}};
    if (operation == "normalize")
        return model->Normalize(input.at("key").get<std::string>(), input.at("value").get<std::string>());
    if (operation == "properties") {
        const auto& slot = input.at("slot").get_ref<const std::string&>();
        auto values = Json::object();
        for (const auto& spec : input.at("properties")) {
            const auto property = Property::FromWire(spec);
            values[property.id] = Nullable(property.Resolve(slot, input.at("values")));
        }
        return {{"values", std::move(values)}};
    }
    if (operation == "roll") return model->Roll(input.at("values"), request);
    throw std::invalid_argument("Unknown Studio outfit operation");
}

}  // namespace catgirl::engine
