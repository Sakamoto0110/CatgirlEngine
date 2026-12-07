#pragma once

#include "SceneModel.hpp"

namespace catgirl::engine {
class Catalog;

SceneJson WeightedSelection(const Catalog& catalog, const SceneModel& model,
                            const SceneJson& draft, const SceneJson& request, bool sample);
}  // namespace catgirl::engine
