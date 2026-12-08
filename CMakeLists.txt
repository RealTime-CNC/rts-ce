# CMakeLists.txt - RTS-CE firmware build.
# Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.
#
#   cmake -S . -B build/cmake-rts1 -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake -DRTS_BOARD=rts1
#   cmake --build build/cmake-rts1
#
# -DRTS_DEBUG=ON builds for source-level debugging (-Og -g3, no LTO) instead of the release flags
# (-Os -g -flto), as DEBUG=1 does for scripts/build.sh. The two builds use the same flags, so
# with the same toolchain they produce the same .bin.
#
# Sources, definitions and include paths come from cmake/*.list (shared with
# scripts/build.sh). Only files listed in cmake/sources.list are built.

cmake_minimum_required(VERSION 3.20)
project(rts-ce C ASM)

function(read_list name out)
    file(STRINGS "${CMAKE_SOURCE_DIR}/cmake/${name}" _lines)
    set(_items "")
    foreach(_l IN LISTS _lines)
        string(STRIP "${_l}" _l)
        if(_l STREQUAL "" OR _l MATCHES "^#")
            continue()
        endif()
        list(APPEND _items "${_l}")
    endforeach()
    set(${out} "${_items}" PARENT_SCOPE)
endfunction()

read_list(sources.list  RTSCE_SOURCES)
set(RTS_BOARD rts1 CACHE STRING "Board: rts1 or rts2")
set_property(CACHE RTS_BOARD PROPERTY STRINGS rts1 rts2)
if(NOT EXISTS "${CMAKE_SOURCE_DIR}/cmake/board-${RTS_BOARD}.list")
    message(FATAL_ERROR "Unknown RTS_BOARD=${RTS_BOARD} (rts1 or rts2)")
endif()
set(NAME rts-ce-${RTS_BOARD})

read_list(defines.list  RTSCE_DEFINES)
read_list(board-${RTS_BOARD}.list RTSCE_BOARD_DEFINES)
list(APPEND RTSCE_DEFINES ${RTSCE_BOARD_DEFINES})
read_list(includes.list RTSCE_INCLUDES)

list(TRANSFORM RTSCE_SOURCES  PREPEND "${CMAKE_SOURCE_DIR}/")
list(TRANSFORM RTSCE_INCLUDES PREPEND "${CMAKE_SOURCE_DIR}/")

set(CPU_FLAGS -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard)
option(RTS_DEBUG "Debug build (-Og -g3, no LTO)" OFF)
if(RTS_DEBUG)
    set(OPT_FLAGS -Og -g3)
else()
    set(OPT_FLAGS -Os -g -flto)
endif()
# Keep build paths out of the image and its debug information (reproducible builds)
set(PATH_FLAGS -ffile-prefix-map=${CMAKE_SOURCE_DIR}=. -ffile-prefix-map=${CMAKE_BINARY_DIR}=build)

add_executable(${NAME}.elf ${RTSCE_SOURCES})
target_compile_definitions(${NAME}.elf PRIVATE ${RTSCE_DEFINES})
target_include_directories(${NAME}.elf PRIVATE ${RTSCE_INCLUDES})
target_compile_options(${NAME}.elf PRIVATE
    ${CPU_FLAGS}
    $<$<COMPILE_LANGUAGE:C>:-std=gnu11 ${OPT_FLAGS} ${PATH_FLAGS} -ffunction-sections -fdata-sections -Wall --specs=nano.specs>
    $<$<COMPILE_LANGUAGE:ASM>:-x assembler-with-cpp>)
target_link_options(${NAME}.elf PRIVATE
    ${CPU_FLAGS} ${OPT_FLAGS} ${PATH_FLAGS} --specs=nano.specs
    -T${CMAKE_SOURCE_DIR}/ld/stm32f401rc.ld
    -Wl,--gc-sections -Wl,-Map=${CMAKE_BINARY_DIR}/${NAME}.map)
target_link_libraries(${NAME}.elf PRIVATE c m)

add_custom_command(TARGET ${NAME}.elf POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary ${NAME}.elf ${NAME}.bin
    COMMAND ${CMAKE_SIZE} ${NAME}.elf
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    COMMENT "Creating ${NAME}.bin")
