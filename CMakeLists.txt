cmake_minimum_required(VERSION 3.21)
project(AdvancedMapGenerator VERSION 0.28.26 LANGUAGES CXX)

if(NOT WIN32 OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" OR
   NOT MSVC_CXX_ARCHITECTURE_ID STREQUAL "x64")
    message(FATAL_ERROR "Use the MSVC x64 developer environment on Windows.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_options(/W4 /permissive-)

set(TESMIO_API_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tesmio/tesmio_api.h")
file(SHA256 "${TESMIO_API_HEADER}" tesmio_api_sha256)
if(NOT tesmio_api_sha256 STREQUAL "33c9fae4acb1041708c7b1b4675b0eb4740f0af737e7a1968c0acb0c325fff3c")
    message(FATAL_ERROR "The Tesmio API header does not match the pinned b0.3.7 revision.")
endif()

add_library(map_overlay_imgui STATIC
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_dx11.cpp
    third_party/imgui/backends/imgui_impl_win32.cpp)
target_include_directories(map_overlay_imgui SYSTEM PUBLIC third_party/imgui)
target_compile_definitions(map_overlay_imgui PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

add_library(map_generator STATIC src/generator/terrain.cpp src/generator/heightmap_dds.cpp src/generator/default_terrain.cpp src/generator/deposits.cpp src/generator/customs.cpp src/generator/map_setup.cpp)
target_include_directories(map_generator PUBLIC src/generator)

add_library(AdvancedMapGenerator MODULE src/plugin.cpp src/map_menu.cpp src/terrain_panel.cpp src/test_map_handoff.cpp src/setup_file.cpp)
# TesmioLoader, the Workshop installer, and the launch script use this file name.
set_target_properties(AdvancedMapGenerator PROPERTIES OUTPUT_NAME "AdvancedMapGenerator")
target_include_directories(AdvancedMapGenerator PRIVATE third_party/tesmio)
target_compile_definitions(AdvancedMapGenerator PRIVATE AMG_VERSION="${PROJECT_VERSION}")
target_link_libraries(AdvancedMapGenerator PRIVATE map_generator map_overlay_imgui d3d11 dxgi d3dcompiler comctl32 ole32 windowscodecs)

install(TARGETS AdvancedMapGenerator
    RUNTIME DESTINATION plugins COMPONENT workshop-installer
    LIBRARY DESTINATION plugins COMPONENT workshop-installer)
install(FILES
    workshop/Install-TesmioPlugin.cmd
    workshop/Install-TesmioPlugin.ps1
    workshop/Installation.txt
    LICENSE
    LICENSING.md
    DESTINATION . COMPONENT workshop-installer)
install(FILES third_party/imgui/LICENSE.txt
    DESTINATION third_party/imgui COMPONENT workshop-installer)
install(FILES third_party/tesmio/LICENSE
    DESTINATION third_party/tesmio COMPONENT workshop-installer)

add_executable(make_test_heightmap tools/make_test_heightmap.cpp)
target_link_libraries(make_test_heightmap PRIVATE map_generator)

add_executable(generate_terrain tools/generate_terrain.cpp)
target_link_libraries(generate_terrain PRIVATE map_generator)
