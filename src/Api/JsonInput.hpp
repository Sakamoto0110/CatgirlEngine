#pragma once

#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace catgirl::engine {
inline constexpr std::size_t SceneJsonLimit = 16 * 1024 * 1024;
inline constexpr std::size_t GraphJsonLimit = 128 * 1024 * 1024;

template<class Json = nlohmann::json>
Json ParseJson(std::string_view bytes, std::size_t limit = SceneJsonLimit) {
    if (bytes.empty() || bytes.size() > limit) throw std::invalid_argument("Invalid JSON input size");
    std::vector<std::set<std::string>> members;
    return Json::parse(bytes.begin(), bytes.end(), [&](int depth, typename Json::parse_event_t event, Json& parsed) {
        if (depth > 64) throw std::invalid_argument("JSON nesting exceeds the supported depth");
        if (event == Json::parse_event_t::object_start) members.emplace_back();
        if (event == Json::parse_event_t::key && !members.back().insert(parsed.template get<std::string>()).second)
            throw std::invalid_argument("Duplicate JSON member");
        if (event == Json::parse_event_t::object_end) members.pop_back();
        return true;
    });
}
}  // namespace catgirl::engine
