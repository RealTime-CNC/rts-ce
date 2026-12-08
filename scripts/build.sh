#!/bin/sh
# build.sh - build an RTS-CE image with arm-none-eabi-gcc directly, without CMake.
#
# Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.
#
# For quick local checks on machines without CMake/Docker. Release builds use CMake inside the
# pinned container (docker/Dockerfile). Both read cmake/{sources,defines,includes}.list and
# cmake/board-<board>.list, so the set of files and options can't drift between them.
#
# Usage: [BOARD=rts1|rts2] [DEBUG=1] ARM_GCC_BIN=/path/to/toolchain/bin scripts/build.sh [outdir]
#   BOARD selects the board (default rts1). DEBUG=1 builds for source-level debugging (-Og -g3,
#   no LTO) instead of the release flags (-Os -flto). Output: <outdir>/rts-ce-<board>.elf and .bin,
#   default outdir build/<board>, or build/<board>-debug with DEBUG=1.
#   IDE builders may pass a make target: "all" builds into the default outdir, "clean" deletes it.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BOARD=${BOARD:-rts1}
[ -f "$ROOT/cmake/board-$BOARD.list" ] || { echo "Unknown BOARD=$BOARD (use rts1 or rts2)" >&2; exit 1; }
if [ "${DEBUG:-0}" = 1 ]; then
    OPT="-Og -g3"; SUFFIX=-debug
else
    OPT="-Os -g -flto"; SUFFIX=
fi
DEFAULT_OUT=$ROOT/build/$BOARD$SUFFIX
case "${1:-}" in
    all) shift ;;
    clean) rm -rf "$DEFAULT_OUT"; echo "Removed $DEFAULT_OUT"; exit 0 ;;
esac
OUT=${1:-$DEFAULT_OUT}
NAME=rts-ce-$BOARD
BIN=${ARM_GCC_BIN:+$ARM_GCC_BIN/}
CC=${BIN}arm-none-eabi-gcc
OBJCOPY=${BIN}arm-none-eabi-objcopy
SIZE=${BIN}arm-none-eabi-size

list() { grep -vE '^\s*(#|$)' "$ROOT/cmake/$1"; }

CPU="-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard"
# Keep build paths out of the image and its debug information (same as CMakeLists.txt)
PATHS="-ffile-prefix-map=$ROOT=."
CFLAGS="$CPU -std=gnu11 $OPT $PATHS -ffunction-sections -fdata-sections -Wall -MMD --specs=nano.specs"
DEFS=$( (list defines.list; list "board-$BOARD.list") | sed 's/^/-D/' | tr '\n' ' ')
INCS=$(list includes.list | sed "s|^|-I$ROOT/|" | tr '\n' ' ')

mkdir -p "$OUT/obj"
OBJS=""
for src in $(list sources.list); do
    obj="$OUT/obj/$(echo "$src" | tr '/' '_').o"
    case "$src" in
        *.s) $CC $CPU -x assembler-with-cpp -c "$ROOT/$src" -o "$obj" ;;
        *)   $CC $CFLAGS $DEFS $INCS -c "$ROOT/$src" -o "$obj" ;;
    esac
    OBJS="$OBJS $obj"
done

$CC $CPU $OPT $PATHS --specs=nano.specs -T "$ROOT/ld/stm32f401rc.ld" -Wl,--gc-sections \
    -Wl,-Map="$OUT/$NAME.map" -o "$OUT/$NAME.elf" $OBJS -lc -lm
$OBJCOPY -O binary "$OUT/$NAME.elf" "$OUT/$NAME.bin"
$SIZE "$OUT/$NAME.elf"
echo "Built $OUT/$NAME.elf and $OUT/$NAME.bin (install at 0x08000000 over DFU, see INSTALLING.md)"
