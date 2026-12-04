#pragma once

#include "StudioSceneRules.hpp"

namespace catgirl::engine {
class SceneModel;

StudioJson ExecuteStudioSceneEdit(const StudioRuleData& data, std::string_view catalogRef,
    const SceneModel& scene, StudioJson input, const StudioJson& request, const StudioSelectionDispatch& selection);
}  // namespace catgirl::engine
