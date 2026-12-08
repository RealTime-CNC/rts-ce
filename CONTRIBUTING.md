# Contributing to RTS-CE

RTS-CE is licensed GPL-3.0-or-later. By contributing you agree that your contribution is
licensed under the same terms.

## Code origin rules (mandatory)

1. No code under a licence that is incompatible with GPLv3.
2. Hardware facts come from datasheets, vendor manuals and the board map in `board/`.
3. Every source file you add carries a licence header. Every third-party file keeps its original
   header.
4. Only files listed in `cmake/sources.list` are built. Adding one means adding a row to
   [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) if it is third-party code, and running
   `python3 scripts/licence_scan.py`.
5. **Never add** the ST USB Device Library, CubeMX-generated USB or skeleton files, or anything
   under SLA0044 or another licence that is incompatible with GPLv3.
6. Changes to upstream files are recorded in [CHANGES.md](CHANGES.md).

## Building

With Docker (the pinned toolchain used for releases):

```sh
docker build -t rts-ce-build docker/
docker run --rm -v "$PWD":/src -w /src rts-ce-build sh scripts/release.sh
```

This builds both boards into `out/release/` and runs the licence scan. It needs a clean checkout;
set `ALLOW_DIRTY=1` (`docker run -e ALLOW_DIRTY=1 ...`) to try uncommitted changes.

With CMake and any Arm GNU Toolchain 13.x on your `PATH`, or with `scripts/build.sh` (no
CMake needed, works in Git Bash on Windows): see [README.md](README.md#building).

## Sign your commits (DCO)

Every commit must carry a `Signed-off-by` line with your real name and the email address you
commit with. It certifies that you wrote the change or otherwise have the right to submit it
under the project's licence, as set out in the
[Developer Certificate of Origin 1.1](https://developercertificate.org/). Add it with:

```sh
git commit -s
```

Pull requests with unsigned commits fail the DCO check. To fix the last commit, run
`git commit --amend -s --no-edit`; for several, `git rebase --signoff main`, then force-push your
branch.

## Pull requests

- One topic per pull request. Say which board(s) you tested on, and how.
- Keep the build warnings-clean for the files you touch, and run the licence scan.
- Questions and ideas are welcome in [Discussions](https://github.com/RealTime-CNC/rts-ce/discussions).
