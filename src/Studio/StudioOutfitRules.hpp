#pragma once

#include "SceneModel.hpp"

#include <string_view>

namespace catgirl::engine {

class StudioOutfitRules {
public:
    StudioOutfitRules();
    ~StudioOutfitRules();

    StudioOutfitRules(const StudioOutfitRules&) = delete;
    StudioOutfitRules& operator=(const StudioOutfitRules&) = delete;

    SceneJson Execute(const SceneJson& input, const SceneJson& request) const;
    SceneJson Defaults(std::string_view model) const;
    SceneJson Normalize(std::string_view model, std::string_view key, std::string_view value) const;

private:
    struct Registry;
    std::unique_ptr<Registry> registry_;
};

}  // namespace catgirl::engine
