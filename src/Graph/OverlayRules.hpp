#pragma once

#include "Graph.hpp"

#include <nlohmann/json.hpp>

namespace catgirl::engine {
nlohmann::json EvaluateOverlay(const Graph& graph, const nlohmann::json& input, const nlohmann::json& request);
}  // namespace catgirl::engine
