#pragma once

#include "StudioRuleData.hpp"

#include <functional>
#include <string_view>

namespace catgirl::engine {

struct StudioSelectionOutfit {
    // Both callbacks return ordered {key, value} rows. A rejected normalization returns null.
    std::function<StudioJson()> defaults;
    std::function<StudioJson(std::string_view key, std::string_view value)> normalize;
    std::function<StudioJson(const StudioJson& values)> inspect;
};

bool StudioSelectionIsGlobal(std::string_view field);
bool StudioSelectionIsLocked(const StudioJson& locks, std::string_view field);

StudioJson ExecuteStudioSelection(const StudioRuleData& data, const StudioJson& input,
    const StudioJson& request, const StudioSelectionOutfit& outfit);

}  // namespace catgirl::engine
