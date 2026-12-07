#pragma once

#include "StudioRuleData.hpp"
#include "StudioSelectionRules.hpp"

namespace catgirl::engine {

StudioJson ExecuteStudioNpc(const StudioRuleData& data, const StudioJson& input,
    const StudioJson& request, const StudioSelectionOutfit& outfit);

}  // namespace catgirl::engine
