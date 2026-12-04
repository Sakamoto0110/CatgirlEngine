#include "OverlayRules.hpp"

#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace catgirl::engine {
namespace {
enum AssertionSide : unsigned { Positive = 1, Negative = 2 };

struct Assertion {
    std::size_t index;
    Vertex from, to;
    AssertionSide side;
    bool undirected;
};

nlohmann::json AuthorizeChange(const Graph& graph, const nlohmann::json& change) {
    const auto& previous = change.at("previous");
    if (!previous.is_null() && !previous.is_object())
        throw std::invalid_argument("Expected the previous authored endpoints or null");
    const auto allowed = [&](const char* side) {
        const auto& id = change.at(side).get_ref<const std::string&>();
        return graph.ids.contains(id) || (!previous.is_null() && previous.at(side) == id);
    };
    const bool from = allowed("from");
    const bool to = allowed("to");
    return {{"allowed", from && to}};
}
}

nlohmann::json EvaluateOverlay(const Graph& graph, const nlohmann::json& input, const nlohmann::json& request) {
    if (!request.is_object() || !request.empty())
        throw std::invalid_argument("Overlay diagnostics do not take request options");
    if (const auto change = input.find("change"); change != input.end()) {
        if (input.contains("links")) throw std::invalid_argument("Send either links or an endpoint change");
        return AuthorizeChange(graph, *change);
    }
    const auto& links = input.at("links");
    if (!links.is_array()) throw std::invalid_argument("Expected an array of authored overlay links");

    std::vector<Assertion> assertions;
    std::unordered_map<Vertex, std::unordered_map<Vertex, unsigned>> orientations;
    for (std::size_t index = 0; index < links.size(); ++index) {
        const auto& link = links[index];
        const auto& type = link.at("type").get_ref<const std::string&>();
        const auto& direction = link.at("direction").get_ref<const std::string&>();
        if (direction != "directed" && direction != "undirected")
            throw std::invalid_argument("Unknown authored overlay direction");
        const auto from = graph.ids.find(link.at("from").get_ref<const std::string&>());
        const auto to = graph.ids.find(link.at("to").get_ref<const std::string&>());
        if (type == "association" || type == "prefers" || type == "similar") continue;
        if (type != "compatible" && type != "requires" && type != "incompatible")
            throw std::invalid_argument("Unknown authored overlay type");
        if (from == graph.ids.end() || to == graph.ids.end()) continue;

        const auto side = type == "incompatible" ? Negative : Positive;
        const auto undirected = direction == "undirected";
        assertions.push_back({index, from->second, to->second, side, undirected});
        orientations[from->second][to->second] |= side;
        if (undirected) orientations[to->second][from->second] |= side;
    }

    const auto hasSide = [&](Vertex from, Vertex to, AssertionSide side) {
        const auto source = orientations.find(from);
        if (source == orientations.end()) return false;
        const auto target = source->second.find(to);
        return target != source->second.end() && (target->second & side) != 0;
    };
    auto contradicted = nlohmann::json::array();
    for (const auto& assertion : assertions) {
        const auto opposite = assertion.side == Positive ? Negative : Positive;
        if (hasSide(assertion.from, assertion.to, opposite) ||
            (assertion.undirected && hasSide(assertion.to, assertion.from, opposite)))
            contradicted.push_back(assertion.index);
    }
    return {{"contradicted", std::move(contradicted)}};
}
}  // namespace catgirl::engine
