# Cross-toolchain for ARMv7-A soft-float musl targets (blmobile armv7 tier;
# Samsung Galaxy Note 10.1 / Exynos 4412, HTC HD2 / QSD8250).
# Example:
#   cmake -S . -B build-armv7 \
#     -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/armv7-linux-musleabi.cmake \
#     -DCMAKE_PREFIX_PATH=/path/to/armv7/overlay/usr
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)

set(THYMEWM_ARM_PREFIX "arm-linux-musleabi-" CACHE STRING "Cross tool prefix")
set(CMAKE_C_COMPILER "${THYMEWM_ARM_PREFIX}gcc")
set(CMAKE_CXX_COMPILER "${THYMEWM_ARM_PREFIX}g++")
set(CMAKE_ASM_COMPILER "${THYMEWM_ARM_PREFIX}gcc")
set(CMAKE_AR "${THYMEWM_ARM_PREFIX}ar" CACHE FILEPATH "")
set(CMAKE_RANLIB "${THYMEWM_ARM_PREFIX}ranlib" CACHE FILEPATH "")
set(CMAKE_STRIP "${THYMEWM_ARM_PREFIX}strip" CACHE FILEPATH "")

# ARMv7-A soft-float (same EABI as the armv5te musl toolchain; ISA tuned for
# Cortex-A9/Scorpion). -Os keeps the static LVGL/X11 binary small.
set(CMAKE_C_FLAGS_INIT "-Os -march=armv7-a -mtune=cortex-a9 -marm -msoft-float -fno-omit-frame-pointer")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static -Wl,--gc-sections")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
