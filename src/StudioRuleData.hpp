#pragma once

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string_view>

namespace catgirl::engine {
using StudioJson = nlohmann::ordered_json;

struct StudioRuleData {
    StudioJson catalog, outfits, prefabs, rules;
};

inline const StudioJson& StudioField(const StudioJson& value, std::string_view key) {
    static const StudioJson missing;
    const auto item = value.find(std::string(key));
    return item == value.end() ? missing : *item;
}

inline std::string StudioString(const StudioJson& value) {
    return value.is_string() ? value.get<std::string>() : std::string{};
}

inline std::string StudioString(const StudioJson& object, std::string_view key) {
    return StudioString(StudioField(object, key));
}

inline const StudioJson& StudioDefinition(const StudioJson& values, std::string_view id) {
    static const StudioJson missing;
    const auto found = std::ranges::find_if(values, [&](const auto& row) { return StudioString(row, "id") == id; });
    return found == values.end() ? missing : *found;
}

inline bool StudioHas(const StudioJson& values, const StudioJson& value) {
    return std::ranges::find(values, value) != values.end();
}

inline bool StudioHex(std::string_view value) {
    return value.size() == 7 && value.front() == '#' && std::ranges::all_of(value.substr(1), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    });
}
}  // namespace catgirl::engine
