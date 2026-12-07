add_executable(catgirl-engine-c-header CHeader.c)
target_link_libraries(catgirl-engine-c-header PRIVATE CatgirlGraphEngine::CatgirlGraphEngine)
target_compile_definitions(catgirl-engine-c-header PRIVATE CGE_EXPECTED_VERSION="${PROJECT_VERSION}")
set_target_properties(catgirl-engine-c-header PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
add_test(NAME engine-c-header COMMAND catgirl-engine-c-header)

set(CGE_252_EXPLORER_SOURCE "" CACHE PATH "Registered Explorer 2.5.2 worktree used to generate regression data")
set(CGE_STUDIO_CONTEXT "" CACHE FILEPATH "Optional Studio context evidence JSON")
set(CGE_STUDIO_REPLAYS "" CACHE PATH "Optional folder of archived Studio fixture and draft evidence")
set(CGE_STUDIO_CONSOLIDATION_BASELINE "" CACHE PATH "Optional directory with frozen Studio and CLI contracts")
if(NOT CGE_252_EXPLORER_SOURCE)
    return()
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(scene_data "${CMAKE_BINARY_DIR}/fixtures/scene25")
set(origin "${CGE_252_EXPLORER_SOURCE}")
add_custom_command(OUTPUT "${scene_data}/manifest.json"
    BYPRODUCTS "${scene_data}/graph.json" "${scene_data}/scene25.json" "${scene_data}/mapa_macros_grafo.json"
        "${scene_data}/declarations.json" "${scene_data}/normalization.json"
    COMMAND "${Python3_EXECUTABLE}" -B "${origin}/tools/build_scene25.py" "${origin}" "${scene_data}"
    DEPENDS "${origin}/tools/build_scene25.py" "${origin}/tools/normalize.py" "${origin}/tools/topology.py"
        "${origin}/data/graph.json" "${origin}/data/mapa_macros_grafo.json" "${origin}/data/layout-continuity.json"
        "${origin}/data/scene25.json" "${origin}/data/source/catalog.json"
        "${origin}/data/source/outfits.json" "${origin}/data/source/prefabs.json"
    VERBATIM)
add_custom_target(catgirl-engine-test-data ALL DEPENDS "${scene_data}/manifest.json")

add_executable(catgirl-engine-constraints ConstraintTests.cpp)
add_executable(catgirl-engine-search ConfigurationSearchTests.cpp)
add_executable(catgirl-engine-scenes SceneModelTests.cpp)
foreach(test catgirl-engine-constraints catgirl-engine-search catgirl-engine-scenes)
    target_link_libraries(${test} PRIVATE catgirl-graph-core)
    if(MSVC)
        target_compile_options(${test} PRIVATE /utf-8)
    endif()
endforeach()
add_dependencies(catgirl-engine-scenes catgirl-engine-test-data)
add_test(NAME engine-constraints COMMAND catgirl-engine-constraints "${origin}/data/graph.json")
add_test(NAME engine-configuration-search COMMAND catgirl-engine-search "${origin}/data/graph.json")

set(fixtures "${origin}/tests/fixtures/scene25")
set(scene_args "${scene_data}" "${fixtures}")
if(CGE_STUDIO_CONTEXT)
    list(APPEND scene_args "${CGE_STUDIO_CONTEXT}")
endif()
add_test(NAME engine-scene-model COMMAND catgirl-engine-scenes ${scene_args})
set(abi_args "$<TARGET_FILE:CatgirlGraphEngine>" "${scene_data}" "${fixtures}")
if(CGE_STUDIO_REPLAYS)
    list(APPEND abi_args "${CGE_STUDIO_REPLAYS}")
endif()
if(CGE_STUDIO_CONSOLIDATION_BASELINE)
    list(APPEND abi_args --consolidation-contracts "${CGE_STUDIO_CONSOLIDATION_BASELINE}"
        --studio-sources "${origin}/data/source")
endif()
list(APPEND abi_args --version "${PROJECT_VERSION}")
add_test(NAME engine-dll-abi COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/AbiTests.py" ${abi_args})
add_test(NAME engine-weighted-selection COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_CURRENT_SOURCE_DIR}/WeightedSelectionTests.py" "$<TARGET_FILE:CatgirlGraphEngine>" "${scene_data}"
    --version "${PROJECT_VERSION}")
add_test(NAME engine-calibrated-connections COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_CURRENT_SOURCE_DIR}/CalibratedConnectionsTests.py" "$<TARGET_FILE:CatgirlGraphEngine>" "${scene_data}"
    --version "${PROJECT_VERSION}")
add_test(NAME engine-connection-weight-edit COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_CURRENT_SOURCE_DIR}/ConnectionWeightEditTests.py" "$<TARGET_FILE:CatgirlGraphEngine>" "${scene_data}"
    --version "${PROJECT_VERSION}")
add_test(NAME engine-preference-capacity COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_CURRENT_SOURCE_DIR}/PreferenceCapacityTests.py" "$<TARGET_FILE:CatgirlGraphEngine>" "${scene_data}")
