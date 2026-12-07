#ifndef CATGIRL_ENGINE_V1_H
#define CATGIRL_ENGINE_V1_H

#include <stdint.h>

#if defined(_WIN32)
#  define CGE_CALL __cdecl
#  if defined(CGE_BUILD_DLL)
#    define CGE_API __declspec(dllexport)
#  else
#    define CGE_API __declspec(dllimport)
#  endif
#else
#  define CGE_CALL
#  define CGE_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define CGE_ABI_VERSION UINT32_C(1)
#define CGE_VERSION_MAJOR UINT32_C(0)
#define CGE_VERSION_MINOR UINT32_C(2)
#define CGE_VERSION_PATCH UINT32_C(0)
#define CGE_VERSION_BUILD UINT32_C(0)

typedef struct cge_catalog cge_catalog;
typedef struct cge_constraints cge_constraints;
typedef struct cge_search cge_search;
typedef struct cge_buffer cge_buffer;

typedef uint32_t cge_status;
#define CGE_OK UINT32_C(0)
#define CGE_INVALID_ARGUMENT UINT32_C(1)
#define CGE_INVALID_JSON UINT32_C(2)
#define CGE_INVALID_CATALOG UINT32_C(3)
#define CGE_CATALOG_MISMATCH UINT32_C(4)
#define CGE_NOT_FOUND UINT32_C(5)
#define CGE_OUT_OF_MEMORY UINT32_C(6)
#define CGE_INTERNAL_ERROR UINT32_C(7)

typedef struct cge_utf8 {
    const char* data;
    uint64_t size;
} cge_utf8;

/*
 * All text is UTF-8. Input views are borrowed for the duration of the call.
 * Use {NULL, 0} for omitted optional input. Outputs use caller-owned pointer
 * slots. Pass NULL for the optional error slot and release any returned error
 * or result with cge_v1_buffer_release. A buffer view lasts until release.
 * Release functions accept NULL. Serialize operations on each mutable handle.
 * Catalogs are immutable. Child handles retain the catalog they were opened on.
 */
CGE_API uint32_t CGE_CALL cge_v1_abi_version(void);
CGE_API cge_utf8 CGE_CALL cge_v1_version(void);
CGE_API cge_utf8 CGE_CALL cge_v1_buffer_view(const cge_buffer* buffer);
CGE_API void CGE_CALL cge_v1_buffer_release(cge_buffer* buffer);

/*
 * Open exact manifest, normalized graph and scene rules bytes from memory.
 * Manifest and rules may both be omitted for a graph-only catalog. Scene
 * operations require all three. The engine owns its parsed data after return.
 */
CGE_API cge_status CGE_CALL cge_v1_catalog_open(cge_utf8 manifest, cge_utf8 graph, cge_utf8 rules,
                                               cge_catalog** out, cge_buffer** error);
CGE_API void CGE_CALL cge_v1_catalog_release(cge_catalog* catalog);

typedef uint32_t cge_graph_section;
#define CGE_GRAPH_METADATA UINT32_C(0)
#define CGE_GRAPH_VERTICES UINT32_C(1)
#define CGE_GRAPH_EDGES UINT32_C(2)
#define CGE_GRAPH_DIMENSIONS UINT32_C(3)
#define CGE_GRAPH_LAYOUT UINT32_C(4)
#define CGE_GRAPH_RELATION_ROLES UINT32_C(5)

/*
 * Metadata and layout return JSON objects and require first=count=0. Other
 * sections return source-order JSON arrays. first is zero-based, and count is
 * clamped to the remaining rows. Metadata provides statistics and root ID.
 * The layout object is the original visual sidecar, or {} when absent.
 * Relation roles return an object mapping each declared edge type to its role label.
 * This object also requires first=count=0. Unrecognized types are structural.
 */
CGE_API cge_status CGE_CALL cge_v1_graph_read(const cge_catalog* catalog, cge_graph_section section,
                                             uint64_t first, uint64_t count, cge_buffer** out, cge_buffer** error);

CGE_API cge_status CGE_CALL cge_v1_constraints_open(const cge_catalog* catalog, cge_constraints** out,
                                                   cge_buffer** error);
CGE_API void CGE_CALL cge_v1_constraints_release(cge_constraints* session);
/*
 * Returns constraint domains and their options, changes from the last toggle,
 * selected garment profiles, and revision/propagation/conflict counters.
 * Domains are returned in zero-based batches bounded by domainCount.
 */
CGE_API cge_status CGE_CALL cge_v1_constraints_read(const cge_constraints* session, uint64_t first, uint64_t count,
                                                   cge_buffer** out, cge_buffer** error);
/*
 * Resolve the scope and option by canonical graph IDs. An omitted slot selects
 * an unscoped domain. 'changed' reports whether the model accepted the toggle.
 */
CGE_API cge_status CGE_CALL cge_v1_constraints_toggle(cge_constraints* session, cge_utf8 axis, cge_utf8 slot,
                                                     cge_utf8 value, uint32_t* changed, cge_buffer** error);

/*
 * Configuration query JSON uses 'scopes': [{'axis': ID, 'slot'?: ID,
 * 'values'?: [ID, ...]}], and optional 'locks', 'contains', 'neutral' arrays
 * with {'axis': ID, 'slot'?: ID, 'value': ID} entries. Modes are find,
 * enumerate, sample and count. Optional limits are maxStates, maxResults and
 * milliseconds. Optional seed is an unsigned 64-bit integer. An optional
 * constraint session contributes a snapshot of its selected values as locks.
 */
CGE_API cge_status CGE_CALL cge_v1_search_open(const cge_catalog* catalog, const cge_constraints* session,
                                              cge_utf8 query, cge_search** out, cge_buffer** error);

/* Uses the same draft and scoped request as CGE_SCENE_QUERY. */
CGE_API cge_status CGE_CALL cge_v1_scene_search_open(const cge_catalog* catalog, cge_utf8 draft, cge_utf8 request,
                                                    cge_search** out, cge_buffer** error);
CGE_API void CGE_CALL cge_v1_search_release(cge_search* search);
/*
 * Advance resumes the search and zero milliseconds leaves it unchanged.
 * Slices are cooperative. One propagation/evaluation step may overrun its
 * slice. done is 1 after a terminal result. Cancellation is idempotent.
 */
CGE_API cge_status CGE_CALL cge_v1_search_advance(cge_search* search, uint32_t milliseconds, uint32_t* done,
                                                 cge_buffer** error);
CGE_API cge_status CGE_CALL cge_v1_search_cancel(cge_search* search, cge_buffer** error);
CGE_API cge_status CGE_CALL cge_v1_search_read(const cge_search* search, cge_buffer** out, cge_buffer** error);

typedef uint32_t cge_scene_operation;
#define CGE_SCENE_EVALUATE UINT32_C(0)
#define CGE_SCENE_REBASE UINT32_C(1)
#define CGE_SCENE_MIGRATE UINT32_C(2)
#define CGE_SCENE_QUERY UINT32_C(3)
#define CGE_SCENE_EDIT UINT32_C(4)
#define CGE_SCENE_STUDIO_PROJECT UINT32_C(5)
#define CGE_SCENE_STUDIO_SELECTION UINT32_C(6)
#define CGE_SCENE_STUDIO_EDIT UINT32_C(7)
#define CGE_SCENE_STUDIO_OUTFIT UINT32_C(8)
#define CGE_SCENE_OVERLAY_CHECK UINT32_C(9)
#define CGE_SCENE_STUDIO_NPC UINT32_C(10)
#define CGE_SCENE_WEIGHTED_RANK UINT32_C(11)
#define CGE_SCENE_WEIGHTED_SAMPLE UINT32_C(12)
#define CGE_SCENE_CONNECTIONS UINT32_C(13)

/*
 * Input, request, and output match the corresponding SceneCli JSON operation.
 * An omitted request defaults to {}. Use scene_search_open for sliced queries.
 * Studio operations use the Studio projection and edit contracts introduced in 0.1.0.1.
 * Weighted operations introduced in 0.1.0.2 take a scene draft and a bounded explicit domain of
 * canonical alternatives. See docs/weighted-selection.md for the JSON contract.
 * Connections introduced in 0.1.0.3 browse one origin and manage detached
 * preference revisions. Version 0.1.0.4 adds preview and update of existing weights.
 * Version 0.1.0.5 supports up to 1024 reviewed edges per preference document.
 * Version 0.2.0.0 renames the product from CatgirlGraphEngine to CatgirlEngine with the same ABI.
 * See docs/calibrated-connections.md.
 */
CGE_API cge_status CGE_CALL cge_v1_scene_execute(const cge_catalog* catalog, cge_scene_operation operation,
                                                cge_utf8 input, cge_utf8 request, cge_buffer** out, cge_buffer** error);

#ifdef __cplusplus
}
#endif

#endif
