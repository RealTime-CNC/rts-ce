# Dockerfile - pinned build environment for RTS-CE release builds.
# Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.
#
# Release binaries are built only inside this image, from a clean checkout of a release tag,
# so that the published Corresponding Source reproduces them. Bump versions deliberately.
#
#   docker build -t rts-ce-build docker/
#   docker run --rm -v "$PWD":/src -w /src rts-ce-build sh scripts/release.sh
#
# Pinned: the base image (by digest) and the Arm GNU Toolchain archive (by SHA-256). The archive
# is also checked against the .sha256asc file Arm publishes next to it.

FROM debian:bookworm-slim@sha256:e67eeead736ff7bbe258ef088bff683635c561b1fcfefad0806c1df4ab49ce0e

ARG ARM_GNU_VERSION=13.3.rel1
ARG ARM_GNU_SHA256=95c011cee430e64dd6087c75c800f04b9c49832cc1000127a92a97f9c8d83af4

RUN apt-get update && apt-get install -y --no-install-recommends \
        ca-certificates curl xz-utils cmake ninja-build python3 git \
    && rm -rf /var/lib/apt/lists/*

RUN set -eu; \
    f="arm-gnu-toolchain-${ARM_GNU_VERSION}-x86_64-arm-none-eabi.tar.xz"; \
    url="https://developer.arm.com/-/media/Files/downloads/gnu/${ARM_GNU_VERSION}/binrel/$f"; \
    curl -fsSL "$url" -o "/tmp/$f"; \
    curl -fsSL "$url.sha256asc" -o "/tmp/$f.sha256asc"; \
    cd /tmp; \
    actual=$(sha256sum "$f" | cut -d' ' -f1); \
    echo "Arm GNU Toolchain $f sha256 $actual"; \
    grep -qi "^$actual" "$f.sha256asc" || { echo "error: hash does not match Arm's $f.sha256asc" >&2; exit 1; }; \
    if [ -n "$ARM_GNU_SHA256" ] && [ "$actual" != "$ARM_GNU_SHA256" ]; then \
        echo "error: hash does not match the pinned ARM_GNU_SHA256" >&2; exit 1; fi; \
    mkdir -p /opt/arm; \
    tar -xJf "$f" -C /opt/arm --strip-components=1; \
    rm -f "$f" "$f.sha256asc"

ENV PATH=/opt/arm/bin:$PATH
