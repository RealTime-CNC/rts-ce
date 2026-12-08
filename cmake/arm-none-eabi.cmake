# arm-none-eabi.cmake - CMake toolchain file for RTS-CE (Arm GNU Toolchain).
# Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.
#
# The toolchain directory can be given with -DARM_GCC_BIN=/path/to/bin; otherwise the compiler
# must be on PATH. Release builds use the version pinned in docker/Dockerfile.

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

if(DEFINED ARM_GCC_BIN)
    set(_p "${ARM_GCC_BIN}/")
else()
    set(_p "")
endif()

set(CMAKE_C_COMPILER   "${_p}arm-none-eabi-gcc")
set(CMAKE_ASM_COMPILER "${_p}arm-none-eabi-gcc")
set(CMAKE_OBJCOPY      "${_p}arm-none-eabi-objcopy")
set(CMAKE_SIZE         "${_p}arm-none-eabi-size")
