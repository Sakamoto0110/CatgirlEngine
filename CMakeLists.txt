cmake_minimum_required(VERSION 3.25)
project(CatgirlsEngine VERSION 0.2.0.0 LANGUAGES C CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(catgirl-graph-core STATIC
    src/Solver/ConfigurationSearch.cpp
    src/Solver/Constraints.cpp
    src/Graph/Graph.cpp
    src/Scenes/SceneModel.cpp)
target_compile_features(catgirl-graph-core PUBLIC cxx_std_20)
target_include_directories(catgirl-graph-core PUBLIC
    src src/Api src/Catalog src/Graph src/Solver src/Scenes src/Studio src/Weights
    third_party)
set_target_properties(catgirl-graph-core PROPERTIES POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON CXX_EXTENSIONS OFF)

add_library(CatgirlEngine SHARED
    src/Weights/CalibratedConnections.cpp
    src/Api/CatgirlEngine.cpp
    src/Catalog/Catalog.cpp
    src/Graph/GraphLayout.cpp
    src/Graph/OverlayRules.cpp
    src/Studio/StudioNpcRules.cpp
    src/Studio/StudioOutfitRules.cpp
    src/Scenes/StudioSceneEdit.cpp
    src/Scenes/StudioSceneRules.cpp
    src/Studio/StudioSelectionRules.cpp
    src/Weights/WeightedSelection.cpp)
add_library(CatgirlEngine::CatgirlEngine ALIAS CatgirlEngine)
target_link_libraries(CatgirlEngine PRIVATE catgirl-graph-core)
if(WIN32)
    enable_language(RC)
    configure_file(src/Version.rc.in "${CMAKE_CURRENT_BINARY_DIR}/Version.rc" @ONLY)
    target_sources(CatgirlEngine PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/Version.rc")
    target_link_libraries(CatgirlEngine PRIVATE bcrypt)
else()
    find_package(OpenSSL REQUIRED COMPONENTS Crypto)
    target_link_libraries(CatgirlEngine PRIVATE OpenSSL::Crypto)
endif()
target_compile_definitions(CatgirlEngine PRIVATE CGE_BUILD_DLL CGE_PRODUCT_VERSION="${PROJECT_VERSION}")
target_include_directories(CatgirlEngine PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
set_target_properties(CatgirlEngine PROPERTIES VERSION "${PROJECT_VERSION}" SOVERSION 1
    CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(catgirl-graph-core PRIVATE /utf-8)
    target_compile_options(CatgirlEngine PRIVATE /utf-8)
endif()

set(package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/CatgirlEngine")
configure_package_config_file(src/CatgirlEngineConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/CatgirlEngineConfig.cmake" INSTALL_DESTINATION "${package_dir}")
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/CatgirlEngineConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}" COMPATIBILITY SameMinorVersion)
install(TARGETS CatgirlEngine EXPORT CatgirlEngineTargets
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(DIRECTORY include/CatgirlEngine DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(FILES third_party/nlohmann/LICENSE.MIT
    DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/CatgirlEngine" RENAME nlohmann-json.LICENSE.MIT)
install(FILES docs/weighted-selection.md docs/calibrated-connections.md DESTINATION "${CMAKE_INSTALL_DOCDIR}")
install(FILES tests/fixtures/calibrated-connection-weight-edit.json DESTINATION "${CMAKE_INSTALL_DOCDIR}/fixtures")
install(EXPORT CatgirlEngineTargets NAMESPACE CatgirlEngine:: DESTINATION "${package_dir}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/CatgirlEngineConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/CatgirlEngineConfigVersion.cmake" DESTINATION "${package_dir}")

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
