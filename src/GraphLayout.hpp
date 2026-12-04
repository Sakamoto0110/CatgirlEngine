#pragma once

#include <nlohmann/json.hpp>

namespace catgirl::engine {
class Graph;

// Validate the visual adapter's source metadata separately from graph semantics.
void ValidateGraphLayout(const Graph& graph, const nlohmann::json& layout);
}  // namespace catgirl::engine
