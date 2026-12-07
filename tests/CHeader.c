#include <CatgirlGraphEngine/CatgirlGraphEngine.h>

#include <string.h>

int main(void) {
    const cge_utf8 version = cge_v1_version();
    if (cge_v1_abi_version() != CGE_ABI_VERSION || version.size != sizeof(CGE_EXPECTED_VERSION) - 1 ||
        memcmp(version.data, CGE_EXPECTED_VERSION, (size_t)version.size) != 0) return 1;

    cge_buffer* result = NULL;
    cge_buffer* error = NULL;
    if (cge_v1_graph_read(NULL, CGE_GRAPH_METADATA, 0, 0, &result, &error) != CGE_INVALID_ARGUMENT ||
        result || !error) return 2;

    cge_utf8 message = cge_v1_buffer_view(error);
    const int empty_error = message.size == 0;
    cge_v1_buffer_release(error);
    cge_v1_buffer_release(NULL);
    cge_v1_catalog_release(NULL);
    cge_v1_constraints_release(NULL);
    cge_v1_search_release(NULL);
    return empty_error ? 3 : 0;
}
