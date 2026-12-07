#include "Catalog.hpp"
#include "CatalogRevision.hpp"
#include "GraphLayout.hpp"
#include "JsonInput.hpp"

#include <array>
#include <numeric>
#include <stdexcept>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#else
#include <openssl/evp.h>
#endif

namespace catgirl::engine {
namespace {
using J = SceneJson;

void Require(bool valid, std::string_view message) {
    if (!valid) throw std::invalid_argument(std::string(message));
}

std::string Sha256(std::string_view content) {
    std::array<unsigned char, 32> digest{};
#ifdef _WIN32
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
        throw std::runtime_error("Cannot initialize SHA-256");
    const auto* bytes = reinterpret_cast<const unsigned char*>(content.data());
    const auto status = BCryptHash(algorithm, nullptr, 0, const_cast<unsigned char*>(bytes),
                                   static_cast<ULONG>(content.size()), digest.data(), static_cast<ULONG>(digest.size()));
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) throw std::runtime_error("Cannot compute SHA-256");
#else
    unsigned size = 0;
    if (!EVP_Digest(content.data(), content.size(), digest.data(), &size, EVP_sha256(), nullptr) || size != digest.size())
        throw std::runtime_error("Cannot compute SHA-256");
#endif
    constexpr std::string_view hex = "0123456789abcdef";
    std::string result;
    result.reserve(64);
    for (const auto byte : digest) {
        result.push_back(hex[byte >> 4]);
        result.push_back(hex[byte & 0x0f]);
    }
    return result;
}

void ValidateStatistics(const Graph& graph, const J& stats) {
    const auto depth = std::ranges::max_element(graph.nodes, {}, &Node::depth)->depth;
    const auto cardinality = std::accumulate(graph.dimensions.begin(), graph.dimensions.end(), std::size_t{},
        [](std::size_t sum, const Dimension& dimension) { return sum + dimension.cardinality; });
    Require(stats.at("vertices") == graph.nodes.size() && stats.at("edges") == graph.edges.size() &&
            stats.at("dimensions") == graph.dimensions.size() && stats.at("maximumDepth") == depth &&
            stats.at("enumeratedCardinalitySum") == cardinality, "Invalid graph statistics");
}

void ValidateRules(const J& rules) {
    const auto& scopes = rules.at("fieldScopes");
    Require(scopes.is_object(), "Expected scene field scopes");
    for (const auto& scope : scopes)
        Require(scope == "scene" || scope == "character", "Invalid scene field scope");
    for (const auto key : {"sceneContext", "backgroundFields"})
        Require(rules.at(key).is_object(), "Expected a scene context object");
    if (rules.contains("occupiedHandPoses"))
        Require(rules.at("occupiedHandPoses").is_array(), "Expected an occupied-hand pose list");
    for (const auto key : {"actions", "action2", "interactionTypes", "responseTypes", "scenePresets"}) {
        const auto& list = rules.at(key);
        Require(list.is_array(), "Expected a scene declaration list");
        std::set<std::string> ids;
        for (const auto& row : list) {
            const auto id = row.at("id").get<std::string>();
            Require(!id.empty() && ids.insert(id).second, "Missing or duplicate scene declaration ID");
        }
    }
}

std::string ValidateManifest(const J& manifest, const J& graph, std::string_view graphBytes,
                             std::string_view rulesBytes) {
    Require(manifest.at("schemaVersion") == "catgirl.scene-catalog/1", "Unsupported catalog manifest");
    Require(manifest.at("graphSha256") == Sha256(graphBytes), "Graph checksum differs from the manifest");
    Require(manifest.at("statistics") == graph.at("statistics"), "Graph statistics differ from the manifest");
    const auto& files = manifest.at("files");
    const auto& sources = graph.at("sources");
    Require(files.is_object() && sources.is_object() && files.size() == sources.size(), "Invalid manifest file list");
    for (const auto name : {"catalog", "outfits", "prefabs", "scene25"})
        Require(sources.contains(name), "Missing normalized catalog source");
    // The producer hashes the sorted name=digest lines, including their newlines.
    std::string fingerprints;
    for (const auto& [name, value] : files.items()) {
        const auto digest = value.get<std::string>();
        Require(name.ends_with(".json") && IsDigest(digest) &&
                sources.at(name.substr(0, name.size() - 5)).at("sha256") == digest,
                "Source checksum differs from the normalized graph");
        fingerprints += name + "=" + digest + "\n";
    }
    Require(files.at("scene25.json") == Sha256(rulesBytes) && sources.at("scene25").at("bytes") == rulesBytes.size(),
            "Scene rules differ from the normalized graph and manifest");
    auto reference = "sha256:" + Sha256(fingerprints);
    Require(manifest.at("catalogRef") == reference, "Catalog reference differs from its source fingerprints");
    return reference;
}
}  // namespace

namespace {
StudioJson RestoreSource(const Graph& graph, const J& rows, Vertex index) {
    const auto& node = graph.At(index);
    if (node.type == "object") {
        auto value = StudioJson::object();
        for (const auto child : node.children)
            value[rows.at(child).at("member").get<std::string>()] = RestoreSource(graph, rows, child);
        return value;
    }
    if (node.type == "array") {
        auto value = StudioJson::array();
        for (const auto child : node.children) value.push_back(RestoreSource(graph, rows, child));
        return value;
    }
    return node.type == "string" ? StudioJson(node.value) : StudioJson::parse(node.value);
}

std::string RegisterDefaultOutfit(const StudioOutfitRules& outfits, const StudioRuleData& source) {
    J lists = J::object();
    for (const auto& [key, options] : source.catalog.at("lists").items()) {
        auto ids = J::array();
        for (const auto& option : options) ids.push_back(J(option.at("id")));
        lists[key] = std::move(ids);
    }
    const J input{{"outfitsJson", source.outfits.dump()}, {"lists", std::move(lists)}};
    return outfits.Execute(input, {{"operation", "register"}}).at("model");
}
}  // namespace

Catalog::Catalog(std::string_view manifest, std::string_view graph, std::string_view rules)
    : graphDocument_(ParseJson(graph, GraphJsonLimit)), graph_(Graph::FromJson(graphDocument_)) {
    Require(manifest.empty() == rules.empty(), "Supply both the manifest and scene rules, or omit both");
    ValidateStatistics(graph_, graphDocument_.at("statistics"));
    if (auto layout = graphDocument_.find("layout"); layout != graphDocument_.end()) {
        ValidateGraphLayout(graph_, *layout);
        layout_ = std::move(*layout);
        graphDocument_.erase(layout);
    }
    if (!manifest.empty()) {
        const auto document = ParseJson(manifest);
        rules_ = ParseJson(rules);
        reference_ = ValidateManifest(document, graphDocument_, graph, rules);
        ValidateRules(rules_);
        scene_ = std::make_unique<SceneModel>(graph_, rules_, reference_);
        studioRulesBytes_ = rules;
    }
    vertices_ = std::move(graphDocument_.at("vertices"));
    edges_ = std::move(graphDocument_.at("edges"));
    dimensions_ = std::move(graphDocument_.at("dimensions"));
    graphDocument_.erase("vertices");
    graphDocument_.erase("edges");
    graphDocument_.erase("dimensions");
}
const StudioRuleData& Catalog::StudioData() const {
    std::call_once(studioOnce_, [&] {
        StudioRuleData data;
        data.catalog = RestoreSource(graph_, vertices_, graph_.ids.at("catalog#"));
        data.outfits = RestoreSource(graph_, vertices_, graph_.ids.at("outfits#"));
        data.prefabs = RestoreSource(graph_, vertices_, graph_.ids.at("prefabs#"));
        data.rules = ParseJson<StudioJson>(studioRulesBytes_);
        studioData_ = std::move(data);
    });
    return studioData_;
}

const std::string& Catalog::DefaultOutfitModel() const {
    std::call_once(defaultOutfitOnce_, [&] { defaultOutfitModel_ = RegisterDefaultOutfit(studioOutfits_, StudioData()); });
    return defaultOutfitModel_;
}
}  // namespace catgirl::engine
