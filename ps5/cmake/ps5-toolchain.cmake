# CMake toolchain for PlayStation 5 homebrew (x86_64-sie-ps5) using the
# mihawk-99/PS5_PayloadSDK fork (provides libps5platform, libc++ 18).
#
#   cmake -DCMAKE_TOOLCHAIN_FILE=ps5/cmake/ps5-toolchain.cmake -DPS5_SDK_ROOT=...
#
# PS5_SDK_ROOT may also come from the PS5_SDK_ROOT environment variable.

if(NOT PS5_SDK_ROOT)
    set(PS5_SDK_ROOT "$ENV{PS5_SDK_ROOT}")
endif()
if(NOT PS5_SDK_ROOT OR NOT EXISTS "${PS5_SDK_ROOT}/target/include/ps5platform/shm.h")
    message(FATAL_ERROR "PS5_SDK_ROOT must point at the PS5 payload SDK fork (with ps5platform headers)")
endif()
set(PS5_SDK_ROOT "${PS5_SDK_ROOT}" CACHE PATH "PS5 payload SDK fork root")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES PS5_SDK_ROOT)

set(CMAKE_SYSTEM_NAME FreeBSD)
set(CMAKE_SYSTEM_VERSION 11)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(PS5 TRUE)

find_program(PS5_CLANG NAMES clang REQUIRED)
find_program(PS5_CLANGXX NAMES clang++ REQUIRED)
set(CMAKE_C_COMPILER "${PS5_CLANG}")
set(CMAKE_CXX_COMPILER "${PS5_CLANGXX}")
set(CMAKE_ASM_COMPILER "${PS5_CLANG}")
set(CMAKE_C_COMPILER_TARGET x86_64-sie-ps5)
set(CMAKE_CXX_COMPILER_TARGET x86_64-sie-ps5)
set(CMAKE_ASM_COMPILER_TARGET x86_64-sie-ps5)
find_program(CMAKE_AR NAMES llvm-ar REQUIRED)
find_program(CMAKE_RANLIB NAMES llvm-ranlib REQUIRED)

# Same target options as the SDK fork's own compiler wrapper, plus the console CPU (Zen 2). IEEE denormals:
# the PS5 target default assumes a flush-to-zero MXCSR that titles do not have.
# include/ holds the one libc header the SDK lacks (see endian.h there).
set(_ps5_flags "-isystem ${CMAKE_CURRENT_LIST_DIR}/include -fvisibility-nodllstorageclass=default -isysroot ${PS5_SDK_ROOT} -fno-stack-protector -fno-plt -femulated-tls -fdenormal-fp-math=ieee -march=znver2")
set(CMAKE_C_FLAGS_INIT "${_ps5_flags} -isystem ${PS5_SDK_ROOT}/target/include")
# The sie-ps5 target defaults to no exceptions and no RTTI.
set(CMAKE_CXX_FLAGS_INIT "${_ps5_flags} -fexceptions -funwind-tables -frtti -isystem ${PS5_SDK_ROOT}/target/include/c++/v1 -isystem ${PS5_SDK_ROOT}/target/include")
set(CMAKE_ASM_FLAGS_INIT "${_ps5_flags}")

# The final link is done by the packaging script (custom linker script, RADV,
# FSELF conversion), so CMake only ever produces objects and archives.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(BUILD_SHARED_LIBS OFF)

set(CMAKE_FIND_ROOT_PATH "${PS5_SDK_ROOT}/target")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
