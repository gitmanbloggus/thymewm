# Cross-toolchain for ARMv6 soft-float musl targets (HTC Dream / Motorola
# Backflip motus-mainline). Example:
#   cmake -S . -B build-arm \
#     -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/armv6-linux-musleabi.cmake \
#     -DCMAKE_PREFIX_PATH=/path/to/armv6/sysroot/usr
#
# The target sysroot needs libX11 and libXext (headers + libraries). On the
# blmobile setup point CMAKE_PREFIX_PATH at the merged package overlay.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)

set(THYMEWM_ARM_PREFIX "arm-linux-musleabi-" CACHE STRING "Cross tool prefix")
set(CMAKE_C_COMPILER "${THYMEWM_ARM_PREFIX}gcc")
set(CMAKE_CXX_COMPILER "${THYMEWM_ARM_PREFIX}g++")
set(CMAKE_ASM_COMPILER "${THYMEWM_ARM_PREFIX}gcc")
set(CMAKE_AR "${THYMEWM_ARM_PREFIX}ar" CACHE FILEPATH "")
set(CMAKE_RANLIB "${THYMEWM_ARM_PREFIX}ranlib" CACHE FILEPATH "")
set(CMAKE_STRIP "${THYMEWM_ARM_PREFIX}strip" CACHE FILEPATH "")

# HTC Dream: ARMv6, no VFP, no Thumb-2 requirement. -Os matters on the G1.
set(CMAKE_C_FLAGS_INIT "-Os -march=armv6 -marm -msoft-float -mtune=arm1136jf-s -fno-omit-frame-pointer")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static -Wl,--gc-sections")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
