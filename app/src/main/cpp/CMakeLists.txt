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
    resources/tmnt_big42_reader.cpp
    resources/tmnt_pc_world_reader.cpp
    resources/tmnt_pc_resource_decoder.cpp
    resources/tmnt_pc_file_entry_reader.cpp
    resources/tmnt_pc_geometry_reader.cpp
    resources/tmnt_pc_geometry_color_section.cpp
    resources/tmnt_pc_scene_reader.cpp
    resources/tmnt_pc_cross_resource_linker.cpp
    resources/tmnt_pc_material_reader.cpp
    resources/tmnt_pc_indexed_texture_reader.cpp
    resources/folder_scanner.cpp
    resources/virtus_reader.cpp
    resources/installshield_reader.cpp
    resources/ps2_fat_reader.cpp
    resources/ps2_big_reader.cpp
    resources/ps2_resource_decoder.cpp
    resources/ps2_iso_reader.cpp
    resources/wavefront_obj_reader.cpp
    resources/ps2_geo_mesh_reader.cpp
    resources/ps2_skinning.cpp
    resources/ps2_skeleton_reader.cpp
    resources/ps2_skeleton_debug.cpp
    resources/ps2_animation_reader.cpp
    resources/ps2_animation_pose.cpp
    resources/ps2_iso_geo_loader.cpp
    resources/ps2_jade_scene_reader.cpp
    resources/ps2_iso_scene_loader.cpp
    resources/ps2_iso_bulk_scanner.cpp
    vendor/lzokay/lzokay.cpp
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
    game/ps2_scene_collision.cpp
    game/pc_scene_collision.cpp
    game/player_proxy.cpp
    game/save.cpp
    game/gameplay.cpp
    game/game_loop.cpp
)

# MIT-licensed Unshield 1.6.2: InstallShield 5+ cabinet table reader.
# The small data1.hdr index is copied from the user's SAF folder into app cache before parsing.
add_library(unshield STATIC
    vendor/unshield/lib/component.c
    vendor/unshield/lib/converter.c
    vendor/unshield/lib/directory.c
    vendor/unshield/lib/file.c
    vendor/unshield/lib/file_group.c
    vendor/unshield/lib/helper.c
    vendor/unshield/lib/libunshield.c
    vendor/unshield/lib/log.c
    vendor/unshield/lib/md5/md5c.c
)
set_target_properties(unshield PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_compile_definitions(unshield PRIVATE USE_OUR_OWN_MD5=1 _POSIX_C_SOURCE=200809L)
target_include_directories(unshield PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/vendor/unshield
    ${CMAKE_CURRENT_SOURCE_DIR}/vendor/unshield/lib
    ${CMAKE_CURRENT_SOURCE_DIR}/vendor/unshield/lib/md5
)

# Android NDK platform libraries. GLES renderer probes EGL during initialization.
find_library(log-lib log)
find_library(android-lib android)
find_library(egl-lib EGL)
find_library(gles-lib GLESv2)
find_library(z-lib z)

target_link_libraries(tmnt2007
    ${log-lib}
    ${android-lib}
    ${egl-lib}
    ${gles-lib}
    ${z-lib}
    unshield
)

target_include_directories(tmnt2007 PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/vendor/unshield
    ${CMAKE_CURRENT_SOURCE_DIR}/vendor/unshield/lib
    ${CMAKE_CURRENT_SOURCE_DIR}/vendor/lzokay
)

# Future modules (empty placeholders — not compiled until implemented)
# core/ platform/ renderer/ audio/ input/ resources/ game/ jni/
# See docs/ARCHITECTURE.md §4 — each module added only with a test.
