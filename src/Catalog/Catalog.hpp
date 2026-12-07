#pragma once

#include "SceneModel.hpp"
#include "StudioOutfitRules.hpp"
#include "StudioRuleData.hpp"

#include <mutex>

namespace catgirl::engine {
class Catalog {
public:
    Catalog(std::string_view manifest, std::string_view graph, std::string_view rules);
    Catalog(const Catalog&) = delete;
    Catalog& operator=(const Catalog&) = delete;

    const Graph& ModelGraph() const { return graph_; }
    const SceneJson& Metadata() const { return graphDocument_; }
    const SceneJson& Layout() const { return layout_; }
    const SceneJson& Vertices() const { return vertices_; }
    const SceneJson& Edges() const { return edges_; }
    const SceneJson& Dimensions() const { return dimensions_; }
    const SceneModel* Scene() const { return scene_.get(); }
    const std::string& Reference() const { return reference_; }
    const StudioRuleData& StudioData() const;
    const StudioOutfitRules& StudioOutfits() const { return studioOutfits_; }
    const std::string& DefaultOutfitModel() const;

private:
    SceneJson graphDocument_;
    SceneJson vertices_, edges_, dimensions_;
    SceneJson layout_ = SceneJson::object();
    SceneJson rules_;
    Graph graph_;
    std::string reference_;
    std::unique_ptr<SceneModel> scene_;
    std::string studioRulesBytes_;
    mutable std::once_flag studioOnce_, defaultOutfitOnce_;
    mutable StudioRuleData studioData_;
    StudioOutfitRules studioOutfits_;
    mutable std::string defaultOutfitModel_;
};
}  // namespace catgirl::engine
