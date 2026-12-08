cmake_minimum_required(VERSION 3.24)
project(NitroFanControl LANGUAGES CXX)

# Nitro Fan Control - custom fan curves for the Acer Nitro AN515-57.
# Pure C++20, Win32 + Direct3D 11 + Dear ImGui/ImPlot, talks to the embedded
# controller through the signed PawnIO driver.

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT MSVC)
    message(FATAL_ERROR "Nitro Fan Control is built with MSVC (Visual Studio Build Tools).")
endif()

set(NFC_THIRD_PARTY ${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty)

add_library(NFC_ImGui STATIC
    ${NFC_THIRD_PARTY}/imgui/imgui.cpp
    ${NFC_THIRD_PARTY}/imgui/imgui_draw.cpp
    ${NFC_THIRD_PARTY}/imgui/imgui_tables.cpp
    ${NFC_THIRD_PARTY}/imgui/imgui_widgets.cpp
    ${NFC_THIRD_PARTY}/imgui/backends/imgui_impl_win32.cpp
    ${NFC_THIRD_PARTY}/imgui/backends/imgui_impl_dx11.cpp
    ${NFC_THIRD_PARTY}/implot/implot.cpp
    ${NFC_THIRD_PARTY}/implot/implot_items.cpp)
target_include_directories(NFC_ImGui PUBLIC
    ${NFC_THIRD_PARTY}/imgui
    ${NFC_THIRD_PARTY}/imgui/backends
    ${NFC_THIRD_PARTY}/implot)
target_compile_definitions(NFC_ImGui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS UNICODE _UNICODE)
target_compile_options(NFC_ImGui PRIVATE /W0)

file(GLOB_RECURSE NFC_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/Private/*.cpp)
file(GLOB_RECURSE NFC_HEADERS CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/Public/*.h)

add_executable(NitroFanControl WIN32
    ${NFC_SOURCES}
    ${NFC_HEADERS}
    ${CMAKE_CURRENT_SOURCE_DIR}/Resources/NFC_Resources.rc)

target_include_directories(NitroFanControl PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Source
    ${CMAKE_CURRENT_SOURCE_DIR}/Resources)
target_compile_definitions(NitroFanControl PRIVATE
    WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(NitroFanControl PRIVATE /W4 /permissive- /utf-8 /sdl /guard:cf)
target_link_options(NitroFanControl PRIVATE
    /MANIFEST:NO              # the .rc embeds our own manifest (requireAdministrator)
    /GUARD:CF /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /CETCOMPAT
    /DEPENDENTLOADFLAG:0x800) # load imported DLLs from System32 only (we run elevated)
target_link_libraries(NitroFanControl PRIVATE
    NFC_ImGui d3d11 dxgi dwmapi shell32 advapi32 secur32 ole32)
