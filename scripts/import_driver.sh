#!/bin/sh
# import_driver.sh - import a trimmed copy of the grblHAL STM32F4xx driver into driver/.
#
# Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later.
#
# The upstream repo contains files we must not redistribute or link (ST USB Device Library and
# CubeMX skeleton files under SLA0044) and large trees we don't use (lwIP, FatFs, other MCUs).
# A plain `git subtree add` would put those files into our history, so instead this script exports
# the pinned upstream commit with `git archive` and copies only the allow-listed paths.
#
# Usage: scripts/import_driver.sh <commit-sha>
# Re-running with a newer SHA replaces driver/ entirely; review the diff before committing.
set -eu

UPSTREAM=https://github.com/grblHAL/STM32F4xx.git
SHA=${1:?usage: import_driver.sh <commit-sha>}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

git -c core.hooksPath=/dev/null init -q "$WORK/src"
git -C "$WORK/src" fetch -q --depth 1 "$UPSTREAM" "$SHA"
mkdir "$WORK/tree"
git -C "$WORK/src" archive FETCH_HEAD | tar -x -C "$WORK/tree"
T="$WORK/tree"

# --- Paths that must never be imported (licence) -------------------------------------------
rm -rf "$T/Middlewares/ST"              # ST USB Device Library, SLA0044
rm -rf "$T/USB_DEVICE"                  # CubeMX USB glue (ST, SLA0044 component)
rm -f  "$T/Inc/main.h" "$T/Inc/stm32f4xx_it.h" \
       "$T/Src/stm32f4xx_it.c" "$T/Src/stm32f4xx_hal_msp.c"   # explicit SLA0044 headers

# --- Paths not used by RTS-CE (no hardware / other MCUs / other build systems) --------------
rm -rf "$T/Middlewares" "$T/LWIP" "$T/FatFs" "$T/Drivers/FATFS" "$T/Drivers/BSP" "$T/media" \
       "$T/StartupF407" "$T/StartupF429" "$T/StartupF446" "$T/platformio_boards"
rm -f  "$T"/*.launch "$T"/*.ld "$T"/*.py "$T"/*.ini "$T"/*.tpl "$T"/uf2families.json "$T"/driver.json
rm -f  "$T/Src/enet.c" "$T/Inc/enet.h" "$T/Src/w5x00_ll_driver.c" "$T/Inc/w5x00_ll_driver.h" \
       "$T/Src/diskio.c"
rm -f  "$T"/.cproject "$T"/.project "$T"/.mxproject "$T"/*.ioc
rm -rf "$T/.settings" "$T/.github"
rm -f  "$T/.gitmodules"                 # upstream submodules are replaced by ours at the repo root
find "$T" -mindepth 1 -type d -empty -delete   # empty submodule placeholders

# Fail if anything SLA0044-marked survived. Upstream's COPYING is a notices file that lists the
# (now removed) ST USB files; it is kept unmodified as upstream's notice and is exempt here.
LEFT=$(grep -rlE "SLA0044|Ultimate Liberty" "$T" | grep -v "^$T/COPYING\$" || true)
if [ -n "$LEFT" ]; then
    echo "error: SLA0044 material still present:" >&2
    echo "$LEFT" >&2
    exit 1
fi

rm -rf "$ROOT/driver"
cp -a "$T" "$ROOT/driver"
printf 'upstream: %s\ncommit: %s\nimported-by: scripts/import_driver.sh\n' \
    "$UPSTREAM" "$SHA" > "$ROOT/driver/UPSTREAM"
echo "Imported grblHAL STM32F4xx @ $SHA into driver/"
