#pragma once

#include "WeightedSelection.hpp"

#include <compare>
#include <initializer_list>
#include <map>
#include <span>

namespace catgirl::engine::weighted {
using J = SceneJson;
inline constexpr std::string_view SceneOwner = "$scene";
inline constexpr std::size_t MaxReviews = 1024, MaxActors = 8;

void Require(bool valid, const char* message);
void Keys(const J& object, std::initializer_list<std::string_view> allowed);
std::string Token(const J& object, const char* field);
std::string_view Text(const J& object, const char* key);

struct Field {
    const Dimension* axis;
    WeightedSceneField sceneField;
};

struct Endpoint {
    const Field* field;
    std::string_view id;
};

class Fields {
public:
    Fields(const Graph& graph, const SceneModel& model);
    std::optional<Endpoint> FindEndpoint(std::string_view id) const;
    Endpoint ResolveEndpoint(std::string_view id) const;
    const Field& Axis(std::string_view id) const;
    const Graph& graph;
private:
    std::map<std::string_view, Field> axes;
    std::map<std::string_view, const Field*> endpoints;
};

enum class Scope { Actor, ActorScene, Scene };
std::optional<Scope> DirectionScope(const Endpoint& from, const Endpoint& to);
std::string_view ScopeName(Scope scope);
bool CanCoOccur(const Endpoint& from, const Endpoint& to);

struct Review {
    Endpoint from, to;
    std::string_view scopeName;
    Scope scope;
    double weight;
};

struct Preferences {
    J revision;
    std::vector<Review> reviews;
};

void SortReviews(Preferences& preferences);
Preferences ReadPreferences(const Catalog& catalog, const Fields& fields, const J& request);

struct Slot {
    std::string owner, axis;
    auto operator<=>(const Slot&) const = default;
};

using Assignments = std::map<Slot, std::optional<Vertex>>;

struct FixedEndpoint {
    std::string_view owner;
    Endpoint choice;
};

J Candidate(const Fields& fields, const SceneModel& model, const J& draft, const Preferences& preferences,
            const std::string& id, const Assignments& assignments, std::span<const FixedEndpoint> fixed = {});
} // namespace catgirl::engine::weighted
