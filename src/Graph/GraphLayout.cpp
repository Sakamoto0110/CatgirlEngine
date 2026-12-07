#include "GraphLayout.hpp"

#include "Graph.hpp"

#include <algorithm>
#include <stdexcept>
#include <unordered_set>

namespace catgirl::engine {
void ValidateGraphLayout(const Graph& graph, const nlohmann::json& layout) {
    using Json = nlohmann::json;
    std::unordered_set<Vertex> annotationLeaves;
    const auto& counts = layout.at("leafCounts");
    if (!counts.is_object()) throw std::runtime_error("Expected layout leaf counts by canonical ID");
    for (const auto& row : counts.items()) {
        const auto vertex = graph.ids.at(row.key());
        if (vertex == graph.root || !row.value().is_number_unsigned() || row.value() == 0) {
            throw std::runtime_error("Invalid layout leaf count for " + row.key());
        }
    }
    const auto annotations = layout.value("annotationLeaves", Json::array());
    if (!annotations.is_array()) throw std::runtime_error("Expected canonical annotation leaf IDs");
    for (const auto& id : annotations) {
        const auto vertex = graph.ids.at(id.get<std::string>());
        const auto& node = graph.At(vertex);
        if (!node.parent || node.type != "string" || !node.children.empty() ||
            !annotationLeaves.insert(vertex).second)
            throw std::runtime_error("Invalid layout annotation leaf: " + node.id);
    }
    const auto reserved = layout.value("annotationSubtrees", Json::array());
    if (!reserved.is_array()) throw std::runtime_error("Expected canonical annotation subtree IDs");
    for (const auto& id : reserved) {
        const auto vertex = graph.ids.at(id.get<std::string>());
        const auto& node = graph.At(vertex);
        if (!node.parent || node.type != "object" || node.children.empty() ||
            !annotationLeaves.insert(vertex).second)
            throw std::runtime_error("Invalid layout annotation subtree: " + node.id);
    }
    const auto secondary = layout.value("secondaryAnnotationSubtrees", Json::array());
    if (!secondary.is_array()) throw std::runtime_error("Expected secondary annotation subtree IDs");
    for (const auto& id : secondary) {
        const auto vertex = graph.ids.at(id.get<std::string>());
        const auto& node = graph.At(vertex);
        if (!node.parent || node.type != "object" || node.children.empty() ||
            !annotationLeaves.insert(vertex).second)
            throw std::runtime_error("Invalid secondary annotation subtree: " + node.id);
    }
    for (const auto vertex : annotationLeaves) {
        const auto& siblings = graph.At(*graph.At(vertex).parent).children;
        if (std::ranges::all_of(siblings, [&](Vertex child) { return annotationLeaves.contains(child); }))
            throw std::runtime_error("A layout annotation needs a retained sibling");
    }
}
}  // namespace catgirl::engine
