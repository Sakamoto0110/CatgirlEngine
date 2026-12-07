cmake_minimum_required(VERSION 3.25)
project(CatgirlEngineSdkSmoke LANGUAGES CXX)

find_package(CatgirlEngine ${SDK_VERSION} EXACT CONFIG REQUIRED
    PATHS "${SDK_ROOT}" NO_DEFAULT_PATH)

get_target_property(runtime CatgirlEngine::CatgirlEngine IMPORTED_LOCATION_RELEASE)
get_target_property(import_library CatgirlEngine::CatgirlEngine IMPORTED_IMPLIB_RELEASE)
get_target_property(include_dirs CatgirlEngine::CatgirlEngine INTERFACE_INCLUDE_DIRECTORIES)
if(NOT runtime STREQUAL "${SDK_ROOT}/bin/CatgirlEngine.dll" OR
   NOT import_library STREQUAL "${SDK_ROOT}/lib/CatgirlEngine.lib" OR
   NOT include_dirs STREQUAL "${SDK_ROOT}/include")
    message(FATAL_ERROR "The imported target resolved artifacts outside the relocated SDK")
endif()

add_executable(cge-sdk-smoke main.cpp)
target_compile_features(cge-sdk-smoke PRIVATE cxx_std_17)
target_compile_definitions(cge-sdk-smoke PRIVATE CGE_EXPECTED_VERSION="${SDK_VERSION}")
target_link_libraries(cge-sdk-smoke PRIVATE CatgirlEngine::CatgirlEngine)
add_custom_command(TARGET cge-sdk-smoke POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "$<TARGET_FILE:CatgirlEngine::CatgirlEngine>"
        "$<TARGET_FILE_DIR:cge-sdk-smoke>"
    VERBATIM)
