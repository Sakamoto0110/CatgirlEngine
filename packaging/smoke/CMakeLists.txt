cmake_minimum_required(VERSION 3.25)
project(CatgirlGraphEngineSdkSmoke LANGUAGES CXX)

find_package(CatgirlGraphEngine ${SDK_VERSION} EXACT CONFIG REQUIRED
    PATHS "${SDK_ROOT}" NO_DEFAULT_PATH)

get_target_property(runtime CatgirlGraphEngine::CatgirlGraphEngine IMPORTED_LOCATION_RELEASE)
get_target_property(import_library CatgirlGraphEngine::CatgirlGraphEngine IMPORTED_IMPLIB_RELEASE)
get_target_property(include_dirs CatgirlGraphEngine::CatgirlGraphEngine INTERFACE_INCLUDE_DIRECTORIES)
if(NOT runtime STREQUAL "${SDK_ROOT}/bin/CatgirlGraphEngine.dll" OR
   NOT import_library STREQUAL "${SDK_ROOT}/lib/CatgirlGraphEngine.lib" OR
   NOT include_dirs STREQUAL "${SDK_ROOT}/include")
    message(FATAL_ERROR "The imported target resolved artifacts outside the relocated SDK")
endif()

add_executable(cge-sdk-smoke main.cpp)
target_compile_features(cge-sdk-smoke PRIVATE cxx_std_17)
target_compile_definitions(cge-sdk-smoke PRIVATE CGE_EXPECTED_VERSION="${SDK_VERSION}")
target_link_libraries(cge-sdk-smoke PRIVATE CatgirlGraphEngine::CatgirlGraphEngine)
add_custom_command(TARGET cge-sdk-smoke POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "$<TARGET_FILE:CatgirlGraphEngine::CatgirlGraphEngine>"
        "$<TARGET_FILE_DIR:cge-sdk-smoke>"
    VERBATIM)
