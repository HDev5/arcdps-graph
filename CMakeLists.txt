cmake_minimum_required(VERSION 3.20)
project(arcdps_graph VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ── Output as a DLL (arcdps extension) ─────────────────────────────────────
add_library(arcdps_graph SHARED
    src/plugin.cpp
    src/combat_tracker.cpp
    src/graph_window.cpp
)

# Rename the output to arcdps_graph.dll (arcdps loads all DLLs in its folder)
set_target_properties(arcdps_graph PROPERTIES
    PREFIX ""
    OUTPUT_NAME "arcdps_graph"
)

# ── Dependencies ────────────────────────────────────────────────────────────
include(FetchContent)

# ImGui — arcdps ships its own ImGui; we only need the HEADERS for compilation.
# Point this at your local arcdps SDK / imgui headers, or fetch a matching version.
# arcdps currently uses ImGui 1.89.x. Adjust the GIT_TAG to match your arcdps build.
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.92.7        # match the version bundled with arcdps build 20260507
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(imgui)

# ImPlot — we compile this ourselves and statically link it into our DLL.
FetchContent_Declare(
    implot
    GIT_REPOSITORY https://github.com/epezent/implot.git
    GIT_TAG        master   # v0.16 breaks on ImGui 1.92+; master has the fixes
)
FetchContent_MakeAvailable(implot)

# Build ImPlot as a static library
add_library(implot_static STATIC
    ${implot_SOURCE_DIR}/implot.cpp
    ${implot_SOURCE_DIR}/implot_items.cpp
)
target_include_directories(implot_static PUBLIC
    ${implot_SOURCE_DIR}
    ${imgui_SOURCE_DIR}           # ImPlot needs imgui headers
)
# ImPlot needs these ImGui source files compiled alongside it
target_sources(implot_static PRIVATE
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
)

# ── Includes ────────────────────────────────────────────────────────────────
target_include_directories(arcdps_graph PRIVATE
    include
    ${imgui_SOURCE_DIR}
    ${implot_SOURCE_DIR}
)

# ── Link ────────────────────────────────────────────────────────────────────
target_link_libraries(arcdps_graph PRIVATE implot_static)

# NOMINMAX: prevent windows.h from defining min/max macros that clobber std::min/max.
# Apply to every target in this build so nothing sneaks through transitively.
add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)

# Windows-specific: export decorated names cleanly, no default lib noise
if(MSVC)
    target_compile_options(arcdps_graph PRIVATE /W3 /WX-)
    target_compile_definitions(arcdps_graph PRIVATE _CRT_SECURE_NO_WARNINGS)
elseif(MINGW)
    target_compile_options(arcdps_graph PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# ── Install ─────────────────────────────────────────────────────────────────
install(TARGETS arcdps_graph RUNTIME DESTINATION .)
