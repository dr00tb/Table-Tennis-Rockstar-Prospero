# Rockstar Games presents Table Tennis - PlayStation 5 build.
#
# Configure with ps5/cmake/ps5-toolchain.cmake. The ReXGlue SDK is built from
# source in-tree (REXSDK_DIR, patched for PS5); the generated game code comes
# from ../project/generated, produced on the build machine by `rexglue codegen`.
# CMake stops at one relocatable archive set: ps5/tools/link-package.sh does
# the PS5-specific link, FSELF conversion and packaging.

cmake_minimum_required(VERSION 3.25)
project(tabletennis_ps5 LANGUAGES C CXX)

if(NOT PS5)
    message(FATAL_ERROR "Configure with -DCMAKE_TOOLCHAIN_FILE=ps5/cmake/ps5-toolchain.cmake")
endif()
if(NOT REXSDK_DIR)
    message(FATAL_ERROR "Set REXSDK_DIR to the PS5-patched rexglue-sdk source tree")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(TT_PROJECT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../project")
set(TT_GENERATED_DIR "${TT_PROJECT_DIR}/generated/default")
if(NOT EXISTS "${TT_GENERATED_DIR}/sources.cmake")
    message(FATAL_ERROR "Generated game code not found; run codegen first (see ps5/README.md)")
endif()

# The CAS and FSR 1 output filters: shaders the SDK already carries.
set(REXGLUE_FIDELITYFX_SPATIAL ON CACHE BOOL "" FORCE)
add_subdirectory("${REXSDK_DIR}" rexglue-sdk)

include("${TT_GENERATED_DIR}/sources.cmake")

# Recompiled guest code. Its PCH is its own, so it is a separate target.
add_library(tabletennis_recomp STATIC ${GENERATED_SOURCES})
# src first: the edited game code includes intro_skip.h, frame_pacer.h,
# pc_features.h and system_link.h, and must get the console versions.
target_include_directories(tabletennis_recomp PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${TT_PROJECT_DIR}"
    "${TT_GENERATED_DIR}")
target_link_libraries(tabletennis_recomp PRIVATE rex::runtime)
rexglue_apply_target_settings(tabletennis_recomp)
target_precompile_headers(tabletennis_recomp PRIVATE "${TT_GENERATED_DIR}/tabletennis_pch.h")
set(TT_RECOMP_DEBUG_INFO "none" CACHE STRING "Debug info for generated code: none or line-tables-only")
if(TT_RECOMP_DEBUG_INFO STREQUAL "line-tables-only")
    target_compile_options(tabletennis_recomp PRIVATE -gline-tables-only)
else()
    target_compile_options(tabletennis_recomp PRIVATE -g0)
endif()

# Host application. A static library as far as CMake is concerned: the final
# link needs the console's linker script and import conversion.
add_library(tabletennis_host STATIC src/main.cpp src/game_hooks.cpp src/console_settings.cpp
    src/ps5_glue.cpp)
target_include_directories(tabletennis_host PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${TT_PROJECT_DIR}"
    "${TT_GENERATED_DIR}")
target_link_libraries(tabletennis_host PRIVATE rex::runtime)
# Headers only: imgui's objects are already part of the static runtime.
target_include_directories(tabletennis_host PRIVATE
    $<TARGET_PROPERTY:imgui,INTERFACE_INCLUDE_DIRECTORIES>)
rexglue_configure_target(tabletennis_host)

# PlayStation button icons: the Windows project's implementation, built as it
# is so that it follows upstream (new icon variants arrive with a merge). It
# needs the runtime's texture-load hook (in sdk-patches/1000) and asks SDL for
# the controller type, which src/shim answers with "no gamepads".
target_sources(tabletennis_host PRIVATE "${TT_PROJECT_DIR}/src/button_prompts.cpp")
set_source_files_properties("${TT_PROJECT_DIR}/src/button_prompts.cpp" PROPERTIES
    COMPILE_DEFINITIONS TT_TEXTURE_LOAD_HOOK
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/src/shim")

# Diagnostic builds only: catch writes to freed heap blocks (see the file).
option(TT_PS5_HEAP_DEBUG "Quarantine freed heap blocks and report writes to them" OFF)
if(TT_PS5_HEAP_DEBUG)
    target_sources(tabletennis_host PRIVATE src/ps5_heap_debug.c)
endif()

# The stock SDK leaves host floating-point exceptions unmasked when the guest
# writes its FPSCR, which this game does: use the repository's corrected
# headers ahead of the SDK's, as the Windows build does.
foreach(_target tabletennis_recomp tabletennis_host)
    target_include_directories(${_target} BEFORE PRIVATE "${TT_PROJECT_DIR}/sdk-overrides")
endforeach()

# Everything the title links, in one list the packaging script reads.
set(TT_LINK_ARCHIVES
    $<TARGET_FILE:tabletennis_host>
    $<TARGET_FILE:tabletennis_recomp>
    $<TARGET_FILE:rexgpu-xenos>
    $<TARGET_FILE:rexruntime>
    $<TARGET_FILE:libavcodec>
    $<TARGET_FILE:libavutil>
    $<TARGET_FILE:SPIRV>
    $<TARGET_FILE:glslang>
    $<TARGET_FILE:MachineIndependent>
    $<TARGET_FILE:GenericCodeGen>
    $<TARGET_FILE:OSDependent>
    $<TARGET_FILE:OGLCompiler>
    $<TARGET_FILE:spdlog>
    $<TARGET_FILE:fmt>
    $<TARGET_FILE:xxhash>
    $<TARGET_FILE:mspack>
    $<TARGET_FILE:aes128>
    $<TARGET_FILE:o1heap>)
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/link-archives.txt"
     CONTENT "$<JOIN:${TT_LINK_ARCHIVES},\n>\n")
add_custom_target(tabletennis_ps5 ALL DEPENDS
    tabletennis_host tabletennis_recomp rexgpu-xenos rexruntime libavcodec libavutil
    SPIRV glslang MachineIndependent GenericCodeGen OSDependent OGLCompiler
    spdlog fmt xxhash mspack aes128 o1heap)
