#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <nlohmann/json.hpp>
#include <vector>

namespace catgirl::engine {
using Vertex = std::size_t;

struct Node {
    std::string id, kind, label, source, pointer, type, group, sourceId, value;
    std::size_t depth;
    std::optional<Vertex> parent;
    std::vector<Vertex> children;
    std::vector<std::size_t> relations;
};

struct CoOccurrenceContext {
    Vertex fromAxis, toAxis;
    std::vector<Vertex> prefabs;
    std::optional<Vertex> requiredTheme;
};

struct CoOccurrence {
    std::size_t frequency;
    std::string applicability;
    std::vector<CoOccurrenceContext> contexts;
};

struct Derivation {
    std::string rule;
    std::vector<Vertex> declarations;
    std::optional<Vertex> scope;
    std::optional<CoOccurrence> coOccurrence;
};

struct Edge {
    Vertex from, to;
    std::string type, qualifier;
    double weight;
    std::optional<Derivation> derivation;
    bool directed = true;
};

struct Dimension {
    Vertex axis;
    std::string name;
    std::size_t cardinality, declarations;
    bool multiple, customEntries;
    std::vector<Vertex> choices;
    std::optional<Vertex> domain;
};

struct GraphLoadTimings {
    double parseMs = 0;
    double indexMs = 0;
};

class Graph {
public:
    static Graph Load(const std::filesystem::path& file, GraphLoadTimings* timings = nullptr);

    static Graph FromJson(const nlohmann::json& document);

    // Non-hierarchical edges may connect any pair, including vertices from different domains.
    void AddRelation(Edge edge);
    const Node& At(Vertex id) const { return nodes.at(id); }

    std::vector<Node> nodes;
    std::vector<Edge> edges;
    std::vector<Dimension> dimensions;
    std::unordered_map<std::string, Vertex> ids;
    Vertex root = 0;
};
}  // namespace catgirl::engine
