#!/bin/sh
# release.sh - build the RTS-CE release files from a clean checkout.
#
# Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.
#
# Run inside the pinned build image (docker/Dockerfile), from the top of a checkout with its
# submodules:
#
#   docker build -t rts-ce-build docker/
#   docker run --rm -v "$PWD":/src -w /src rts-ce-build sh scripts/release.sh [outdir]
#
# Builds both boards with CMake, checks that build.sh gives the same .bin (so the two builds
# can't drift), runs the licence scan, and writes to outdir (default out/release):
#   rts-ce-rts1-X.Y.Z.bin, rts-ce-rts2-X.Y.Z.bin    images to install at 0x08000000 over DFU
#   rts-ce-X.Y.Z-source.tar.gz                     the complete source, submodules included
#   COPYING, THIRD_PARTY_NOTICES.md                licences
#   COPYING.NEWLIB, COPYING.LIBGLOSS               licences of the C library linked into the images
#                                                  (or TOOLCHAIN-LICENSES.txt, the toolchain's own
#                                                  file with them, where it ships no separate files)
#   SHA256SUMS
# X.Y.Z comes from cmake/defines.list. If RELEASE_TAG is set (for example v1.0.0), it must match;
# a pre-release suffix is allowed (v1.0.0-rc.1) and goes into the file names.
# The checkout must be clean (no changed or untracked files) unless ALLOW_DIRTY=1.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
OUT=${1:-out/release}
case "$OUT" in /*) ;; *) OUT=$ROOT/$OUT ;; esac
GIT="git -c safe.directory=*"

ver() { sed -n "s/^RTSCE_VERSION_$1=\([0-9]*\)\s*$/\1/p" cmake/defines.list; }
VER=$(ver MAJOR).$(ver MINOR).$(ver PATCH)
echo "RTS-CE version $VER"
# A pre-release tag adds a suffix (v1.0.0-rc.1): the X.Y.Z part must still match, and the file
# names carry the whole tag.
REL=$VER
if [ -n "${RELEASE_TAG:-}" ]; then
    case "$RELEASE_TAG" in
        "v$VER") ;;
        "v$VER"-[0-9A-Za-z]*) REL=${RELEASE_TAG#v} ;;
        *) echo "error: tag $RELEASE_TAG does not match version v$VER in cmake/defines.list" >&2
           exit 1 ;;
    esac
fi

if [ "${ALLOW_DIRTY:-0}" != 1 ]; then
    DIRTY=$($GIT status --porcelain --ignore-submodules=none --untracked-files=normal -- . ':!out' ':!build' ':!build-*')
    if [ -n "$DIRTY" ]; then
        echo "error: the checkout is not clean:" >&2
        echo "$DIRTY" >&2
        exit 1
    fi
fi

# Timestamps in the source tarball come from the commit, not the clock
SOURCE_DATE_EPOCH=${SOURCE_DATE_EPOCH:-$($GIT log -1 --format=%ct)}
export SOURCE_DATE_EPOCH

arm-none-eabi-gcc --version | head -n 1
cmake --version | head -n 1
echo "ninja $(ninja --version)"

rm -rf "$OUT"
mkdir -p "$OUT"
WORK=$OUT/.work
mkdir -p "$WORK"

for b in rts1 rts2; do
    cmake -S . -B "$WORK/cmake-$b" -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake \
        -DRTS_BOARD=$b >/dev/null
    cmake --build "$WORK/cmake-$b"
    BOARD=$b sh scripts/build.sh "$WORK/script-$b" >/dev/null
    if ! cmp -s "$WORK/cmake-$b/rts-ce-$b.bin" "$WORK/script-$b/rts-ce-$b.bin"; then
        echo "error: CMake and scripts/build.sh images differ for $b" >&2
        exit 1
    fi
    python3 scripts/licence_scan.py --build-dir "$WORK/script-$b"
    cp "$WORK/cmake-$b/rts-ce-$b.bin" "$OUT/rts-ce-$b-$REL.bin"
done

# Complete source: the tracked files of the repository and of every submodule
$GIT ls-files -z --recurse-submodules \
    | tar --null -T - --sort=name --mtime="@$SOURCE_DATE_EPOCH" --owner=0 --group=0 \
        --numeric-owner --mode='go-w' --transform="s,^,rts-ce-$REL/," -cf - \
    | gzip -9 -n > "$OUT/rts-ce-$REL-source.tar.gz"

cp COPYING THIRD_PARTY_NOTICES.md "$OUT/"
TC=$(cd "$(dirname "$(command -v arm-none-eabi-gcc)")/.." && pwd)
NL=$(find "$TC" -name COPYING.NEWLIB -type f | sort | head -n 1)
LG=$(find "$TC" -name COPYING.LIBGLOSS -type f | sort | head -n 1)
if [ -n "$NL" ] && [ -n "$LG" ]; then
    cp "$NL" "$OUT/COPYING.NEWLIB"
    cp "$LG" "$OUT/COPYING.LIBGLOSS"
elif [ -f "$TC/license.txt" ] && grep -qi newlib "$TC/license.txt" && grep -qi libgloss "$TC/license.txt"; then
    # The Arm GNU Toolchain ships the licences of all its parts, newlib and libgloss included,
    # in one file
    cp "$TC/license.txt" "$OUT/TOOLCHAIN-LICENSES.txt"
else
    echo "error: no newlib/libgloss licence text found in the toolchain at $TC. Candidates:" >&2
    find "$TC" -maxdepth 3 \( -iname '*licen*' -o -iname 'copying*' \) >&2
    exit 1
fi

rm -rf "$WORK"
(cd "$OUT" && sha256sum -- * > SHA256SUMS)
echo "Release files in $OUT:"
cat "$OUT/SHA256SUMS"
