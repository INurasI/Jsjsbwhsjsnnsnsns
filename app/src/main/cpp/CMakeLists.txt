cmake_minimum_required(VERSION 3.22.1)
project(tmnt2007)

# C++17, arm64-v8a only — task талабы
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Warnings for the native prototype and asset-inspection code.
add_compile_options(-Wall -Wextra -Wpedantic -Wno-unused-parameter)

# Native lib — loaded via System.loadLibrary("tmnt2007") in MainActivity.kt
add_library(tmnt2007 SHARED
    tmnt_jni.cpp
    renderer/renderer.cpp
    renderer/gles_renderer.cpp
    resources/bf_reader.cpp
    resources/folder_scanner.cpp
    resources/virtus_reader.cpp
    audio/sound_reader.cpp
    audio/audio_engine.cpp
    input/input.cpp
    perf/perf.cpp
    testing/test_runner.cpp
    game/scene.cpp
    game/character.cpp
    game/camera.cpp
    game/collision.cpp
    game/physics.cpp
    game/save.cpp
    game/gameplay.cpp
    game/game_loop.cpp
)

# Android NDK platform libraries. GLES renderer probes EGL during initialization.
find_library(log-lib log)
find_library(android-lib android)
find_library(egl-lib EGL)
find_library(gles-lib GLESv2)

target_link_libraries(tmnt2007
    ${log-lib}
    ${android-lib}
    ${egl-lib}
    ${gles-lib}
)

target_include_directories(tmnt2007 PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

# Future modules (empty placeholders — not compiled until implemented)
# core/ platform/ renderer/ audio/ input/ resources/ game/ jni/
# See docs/ARCHITECTURE.md §4 — each module added only with a test.
