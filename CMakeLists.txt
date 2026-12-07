cmake_minimum_required(VERSION 3.25)
project(CatgirlGraphEngine VERSION 0.1.0.5 LANGUAGES C CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(catgirl-graph-core STATIC
    src/ConfigurationSearch.cpp
    src/Constraints.cpp
    src/Graph.cpp
    src/SceneModel.cpp)
target_compile_features(catgirl-graph-core PUBLIC cxx_std_20)
target_include_directories(catgirl-graph-core PUBLIC src third_party)
set_target_properties(catgirl-graph-core PROPERTIES POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON CXX_EXTENSIONS OFF)

add_library(CatgirlGraphEngine SHARED
    src/CalibratedConnections.cpp
    src/CatgirlGraphEngine.cpp
    src/Catalog.cpp
    src/GraphLayout.cpp
    src/OverlayRules.cpp
    src/StudioNpcRules.cpp
    src/StudioOutfitRules.cpp
    src/StudioSceneEdit.cpp
    src/StudioSceneRules.cpp
    src/StudioSelectionRules.cpp
    src/WeightedSelection.cpp)
add_library(CatgirlGraphEngine::CatgirlGraphEngine ALIAS CatgirlGraphEngine)
target_link_libraries(CatgirlGraphEngine PRIVATE catgirl-graph-core)
if(WIN32)
    enable_language(RC)
    configure_file(src/Version.rc.in "${CMAKE_CURRENT_BINARY_DIR}/Version.rc" @ONLY)
    target_sources(CatgirlGraphEngine PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/Version.rc")
    target_link_libraries(CatgirlGraphEngine PRIVATE bcrypt)
else()
    find_package(OpenSSL REQUIRED COMPONENTS Crypto)
    target_link_libraries(CatgirlGraphEngine PRIVATE OpenSSL::Crypto)
endif()
target_compile_definitions(CatgirlGraphEngine PRIVATE CGE_BUILD_DLL CGE_PRODUCT_VERSION="${PROJECT_VERSION}")
target_include_directories(CatgirlGraphEngine PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
set_target_properties(CatgirlGraphEngine PROPERTIES VERSION "${PROJECT_VERSION}" SOVERSION 1
    CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(catgirl-graph-core PRIVATE /utf-8)
    target_compile_options(CatgirlGraphEngine PRIVATE /utf-8)
endif()

set(package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/CatgirlGraphEngine")
configure_package_config_file(src/CatgirlGraphEngineConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/CatgirlGraphEngineConfig.cmake" INSTALL_DESTINATION "${package_dir}")
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/CatgirlGraphEngineConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}" COMPATIBILITY SameMinorVersion)
install(TARGETS CatgirlGraphEngine EXPORT CatgirlGraphEngineTargets
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(DIRECTORY include/CatgirlGraphEngine DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(FILES third_party/nlohmann/LICENSE.MIT
    DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/CatgirlGraphEngine" RENAME nlohmann-json.LICENSE.MIT)
install(FILES docs/weighted-selection.md docs/calibrated-connections.md DESTINATION "${CMAKE_INSTALL_DOCDIR}")
install(FILES tests/fixtures/calibrated-connection-weight-edit.json DESTINATION "${CMAKE_INSTALL_DOCDIR}/fixtures")
install(EXPORT CatgirlGraphEngineTargets NAMESPACE CatgirlGraphEngine:: DESTINATION "${package_dir}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/CatgirlGraphEngineConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/CatgirlGraphEngineConfigVersion.cmake" DESTINATION "${package_dir}")

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
