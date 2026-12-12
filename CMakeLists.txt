# Zama Sniper Native: C++ GDExtension for Godot 4.7.
# Open this folder in Visual Studio (File > Open > Folder) and pick a preset.
cmake_minimum_required(VERSION 3.28)
project(zama LANGUAGES CXX)

# Which Godot API to compile against. Godot 4.7 or newer can load the result.
set(GODOTCPP_API_VERSION "4.7" CACHE STRING "Godot API version")
# template_debug is what the editor and debug exports load.
set(GODOTCPP_TARGET "template_debug" CACHE STRING "template_debug or template_release")

include(FetchContent)
FetchContent_Declare(
    godot-cpp
    # Pinned release archive (no git needed, checked by hash).
    URL https://github.com/godotengine/godot-cpp/archive/refs/tags/10.0.0-stable.tar.gz
    URL_HASH SHA256=ebbf64f0f8f8b8b66bc4bc4d3797db97f95b19cf0dfb5b3f8cf56683d9df7db4
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(godot-cpp)

file(GLOB_RECURSE ZAMA_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/native/src/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/native/src/*.h")
add_library(zama SHARED ${ZAMA_SOURCES})
target_link_libraries(zama PRIVATE godot-cpp)
if(ANDROID)
    # Google Play requires 16 KB page alignment for native code (Android 15+ devices).
    target_link_options(zama PRIVATE "-Wl,-z,max-page-size=16384" "-Wl,-z,common-page-size=16384")
endif()

get_target_property(GODOTCPP_SUFFIX godot-cpp GODOTCPP_SUFFIX)
set(ZAMA_BIN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/game/bin")

set_target_properties(zama PROPERTIES
    CXX_STANDARD 17
    CXX_EXTENSIONS OFF
    CXX_VISIBILITY_PRESET hidden
    POSITION_INDEPENDENT_CODE ON
    # The $<1:...> wrapper stops multi-config generators adding Debug/Release folders.
    LIBRARY_OUTPUT_DIRECTORY "$<1:${ZAMA_BIN_DIR}>"
    RUNTIME_OUTPUT_DIRECTORY "$<1:${ZAMA_BIN_DIR}>"
    PDB_OUTPUT_DIRECTORY "$<1:${ZAMA_BIN_DIR}>"
    PREFIX "lib"
    OUTPUT_NAME "zama${GODOTCPP_SUFFIX}"
)

if(MSVC)
    # C4244/C4267/C4305: float/double narrowing, very noisy in godot-cpp headers.
    target_compile_options(zama PRIVATE /W3 /utf-8 /MP /wd4244 /wd4267 /wd4305)
else()
    target_compile_options(zama PRIVATE -Wall -Wno-unused-parameter)
endif()
