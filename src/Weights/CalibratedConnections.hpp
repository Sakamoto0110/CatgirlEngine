#pragma once

#include "WeightedSelection.hpp"

namespace catgirl::engine {
SceneJson CalibratedConnections(const Catalog& catalog, const SceneModel& model,
                                const SceneJson& draft, const SceneJson& request);
} // namespace catgirl::engine
