#pragma once

#include "StudioRuleData.hpp"

#include <functional>

namespace catgirl::engine {
using StudioSelectionDispatch = std::function<StudioJson(const StudioJson&, const StudioJson&)>;

struct StudioPosePlan {
    std::string key, text, support, edge;
    bool seated = false, eyesClosed = false;
    bool NeutralStanding() const;
    bool NeedsHandPlacement() const;
};

StudioJson RebaseStudioDraft(StudioJson draft, std::string_view catalogRef, const StudioRuleData& data);
bool StudioLocked(const StudioJson& locks, std::string_view key);
bool StudioGlobal(const StudioRuleData& data, std::string_view field);
StudioJson StudioIssue(std::string_view kind, std::string_view scope, std::string_view detail);

class StudioSceneRules {
public:
    StudioSceneRules(const StudioRuleData& data, std::string_view catalogRef, StudioSelectionDispatch selection)
        : data_(data), catalogRef_(catalogRef), selection_(std::move(selection)) {}

    StudioJson Project(StudioJson draft) const;
    StudioJson Selection(const StudioJson& draft, const StudioJson& request) const;

private:
    StudioJson SceneSelection(const StudioJson& draft, StudioJson* issues) const;
    StudioJson ActorSelection(const StudioJson& draft, std::string_view id, StudioJson* issues,
                              const StudioJson* preparedScene = nullptr) const;
    void ApplyValues(StudioJson& selection, const StudioJson& rows, std::string_view owner,
                     bool global, StudioJson* issues) const;
    bool Normalize(StudioJson& selection, std::string_view field, const StudioJson& value) const;

    const StudioRuleData& data_;
    std::string_view catalogRef_;
    StudioSelectionDispatch selection_;
};
}  // namespace catgirl::engine
