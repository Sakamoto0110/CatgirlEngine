#include <CatgirlGraphEngine/CatgirlGraphEngine.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace fs = std::filesystem;

cge_utf8 utf8(std::string_view value)
{
    return {value.data(), value.size()};
}

std::string_view view(cge_utf8 value)
{
    return value.data ? std::string_view(value.data, value.size) : std::string_view{};
}

std::string read(const fs::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("Unable to open catalog input: " + path.string());
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void require_ok(cge_status status, cge_buffer* error)
{
    const std::unique_ptr<cge_buffer, decltype(&cge_v1_buffer_release)> message(error, cge_v1_buffer_release);
    if (status != CGE_OK) {
        const auto details = error ? view(cge_v1_buffer_view(error)) : std::string_view{};
        throw std::runtime_error("Engine status " + std::to_string(status) + ": " + std::string(details));
    }
}

void probe_operation(const cge_catalog* catalog, cge_scene_operation operation,
                     std::string_view input, std::string_view request)
{
    cge_buffer* raw_result = nullptr;
    cge_buffer* error = nullptr;
    const auto status = cge_v1_scene_execute(catalog, operation, utf8(input), utf8(request), &raw_result, &error);
    const std::unique_ptr<cge_buffer, decltype(&cge_v1_buffer_release)> result(raw_result, cge_v1_buffer_release);
    try {
        require_ok(status, error);
    } catch (const std::runtime_error& details) {
        throw std::runtime_error("Scene operation " + std::to_string(operation) + ": " + details.what());
    }
    if (!result || view(cge_v1_buffer_view(result.get())).empty())
        throw std::runtime_error("Scene operation " + std::to_string(operation) + " returned an empty result");
    std::cout << view(cge_v1_buffer_view(result.get())) << '\n';
}

int wmain(int argc, wchar_t** argv)
{
    try {
        if (argc != 3)
            throw std::runtime_error("Usage: cge-sdk-smoke <catalog-directory> <probe-directory>");

        const HMODULE engine = GetModuleHandleW(L"CatgirlGraphEngine.dll");
        std::wstring loaded(32768, L'\0');
        const DWORD length = GetModuleFileNameW(engine, loaded.data(), static_cast<DWORD>(loaded.size()));
        if (!engine || !length || length >= loaded.size())
            throw std::runtime_error("Unable to identify the loaded CatgirlGraphEngine.dll");
        loaded.resize(length);
        const auto expected = fs::absolute(argv[0]).parent_path() / L"CatgirlGraphEngine.dll";
        if (!fs::equivalent(expected, loaded))
            throw std::runtime_error("The executable loaded a DLL outside its directory");
        if (cge_v1_abi_version() != CGE_ABI_VERSION || CGE_ABI_VERSION != 1 ||
            view(cge_v1_version()) != CGE_EXPECTED_VERSION)
            throw std::runtime_error("The header and loaded DLL disagree on the ABI or SDK version");

        const fs::path data(argv[1]);
        const auto manifest = read(data / "manifest.json");
        const auto graph = read(data / "graph.json");
        const auto rules = read(data / "scene25.json");
        cge_catalog* raw_catalog = nullptr;
        cge_buffer* error = nullptr;
        auto status = cge_v1_catalog_open(utf8(manifest), utf8(graph), utf8(rules), &raw_catalog, &error);
        const std::unique_ptr<cge_catalog, decltype(&cge_v1_catalog_release)> catalog(
            raw_catalog, cge_v1_catalog_release);
        require_ok(status, error);
        if (!catalog)
            throw std::runtime_error("Catalog open succeeded without supplying a handle");

        cge_buffer* raw_metadata = nullptr;
        error = nullptr;
        status = cge_v1_graph_read(catalog.get(), CGE_GRAPH_METADATA, 0, 0, &raw_metadata, &error);
        const std::unique_ptr<cge_buffer, decltype(&cge_v1_buffer_release)> metadata(
            raw_metadata, cge_v1_buffer_release);
        require_ok(status, error);
        if (!metadata || view(cge_v1_buffer_view(metadata.get())).empty())
            throw std::runtime_error("The packaged graph returned empty metadata");

        std::cout << view(cge_v1_buffer_view(metadata.get())) << '\n';
        const fs::path probes(argv[2]);
        const auto draft = read(probes / "scene.json");
        probe_operation(catalog.get(), CGE_SCENE_STUDIO_PROJECT, draft, "{}");
        probe_operation(catalog.get(), CGE_SCENE_STUDIO_SELECTION, "null", R"({"operation":"defaults","prefabId":"idle"})");
        probe_operation(catalog.get(), CGE_SCENE_STUDIO_EDIT, draft, R"({"operation":"rebase"})");
        probe_operation(catalog.get(), CGE_SCENE_STUDIO_OUTFIT, read(probes / "outfit.json"), R"({"operation":"register"})");
        probe_operation(catalog.get(), CGE_SCENE_OVERLAY_CHECK,
            R"({"links":[{"from":"dataset","to":"catalog#","type":"compatible","direction":"directed"},)"
            R"({"from":"dataset","to":"catalog#","type":"incompatible","direction":"directed"}]})", "{}");
        probe_operation(catalog.get(), CGE_SCENE_STUDIO_NPC, "null", R"({"operation":"sourceSelection","stored":null})");
        const auto weighted_draft = read(probes / "weighted-scene.json");
        probe_operation(catalog.get(), CGE_SCENE_WEIGHTED_RANK, weighted_draft, read(probes / "weighted-rank.json"));
        probe_operation(catalog.get(), CGE_SCENE_WEIGHTED_SAMPLE, weighted_draft, read(probes / "weighted-sample.json"));
        probe_operation(catalog.get(), CGE_SCENE_CONNECTIONS, weighted_draft, read(probes / "connections.json"));
        const auto connection_draft = read(probes / "connection-edit-scene.json");
        probe_operation(catalog.get(), CGE_SCENE_CONNECTIONS, connection_draft, read(probes / "connection-edit-preview.json"));
        probe_operation(catalog.get(), CGE_SCENE_CONNECTIONS, connection_draft, read(probes / "connection-edit-update.json"));
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
