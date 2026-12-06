cmake_minimum_required(VERSION 3.22.1)
project("suraph" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ── ImGui via FetchContent ────────────────────────────────────────────────
# Note for AIDE: FetchContent needs internet on first build.
# Alternative: download imgui to jni/imgui/ manually and use add_subdirectory.
include(FetchContent)
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.90.1
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(imgui)

set(IMGUI_SOURCES
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_android.cpp
)

# ── Suraph native library ─────────────────────────────────────────────────
add_library(
    suraph
    SHARED
    # Entry point
    main.cpp
    # Bypass
    bypass/anticheat.cpp
    # Renderer
    renderer/egl_hook.cpp
    # UI
    ui/menu.cpp
    # ImGui
    ${IMGUI_SOURCES}
    # NOTE: hook_player.hpp, esp_runtime.hpp, box_esp.hpp, skeleton_esp.hpp,
    #       offsets.hpp, il2cpp_meta.hpp are all header-only — no .cpp entries needed.
)

# Include paths — every subdirectory that has headers
target_include_directories(suraph PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}                      # root (for game/, features/, etc.)
    ${CMAKE_CURRENT_SOURCE_DIR}/game                 # offsets.hpp, il2cpp_meta.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/features             # hook_player.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/features/visuals     # esp_runtime.hpp, box_esp.hpp, skeleton_esp.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/bypass               # anticheat.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer             # egl_hook.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui                   # menu.hpp
    ${imgui_SOURCE_DIR}                              # imgui.h
    ${imgui_SOURCE_DIR}/backends                     # imgui_impl_*.h
)

# Compile definitions
target_compile_definitions(suraph PRIVATE
    IMGUI_IMPL_OPENGL_ES3
    __ANDROID__
    SURAPH_VERSION_MAJOR=1
    SURAPH_VERSION_MINOR=0
    SURAPH_VERSION_PATCH=0
)

# Compile flags — O2, strip symbols, hidden visibility
target_compile_options(suraph PRIVATE
    -O2
    -fvisibility=hidden
    -ffunction-sections
    -fdata-sections
    -Wno-unused-variable
    -Wno-unused-function
    -Wno-format
    -march=armv8-a         # ARM64 baseline; enables __builtin___clear_cache
)

# Linker flags — gc dead sections, strip all symbols
target_link_options(suraph PRIVATE
    -Wl,--gc-sections
    -Wl,--strip-all
    -Wl,-z,nocopyreloc
)

# Android system libraries
find_library(log-lib   log)
find_library(android-lib android)
find_library(gles3-lib GLESv3)
find_library(egl-lib   EGL)
find_library(dl-lib    dl)

target_link_libraries(suraph
    ${log-lib}
    ${android-lib}
    ${gles3-lib}
    ${egl-lib}
    ${dl-lib}
)
