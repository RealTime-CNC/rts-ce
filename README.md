<p align="center"><img src="media/RTSCE-Logo.png" alt="RTS-CE Community Edition" width="420"></p>

# RTS-CE

RTS-CE is a community-edition firmware for the RealTime CNC RTS-1 and RTS-2 controllers
(STM32F401RC), based on [grblHAL](https://github.com/grblHAL). It is free software under the GNU
General Public License v3 or later (see [COPYING](COPYING)). It talks to standard grbl-compatible
G-code senders over USB.

**Version 1.0.0.** RTS-CE installs over the STM32 USB DFU bootloader, runs grblHAL over USB,
drives the five stepper drivers (X, dual-motor Y, Z, A), keeps its settings in the board's
EEPROM, supports the probe, tool setter, INPUT0-7, OUT0-3 and e-stop on motor-supply loss, and
homes with switches (RTS-2) or driver stall detection (RTS-1), and drives a PWM spindle, an on/off
spindle on OUT0 or a Redline VFD over RS-485. Bench-test a new install, with the
motors free to turn, before you run a job.
See [INSTALLING.md](INSTALLING.md) for building and flashing.

There is one image per board, built from the same source:

| Board | Image | Stepper drivers |
|---|---|---|
| RTS-1 | `rts-ce-rts1.bin` | DRV8452, set up over SPI (current and microsteps are grblHAL settings) |
| RTS-2 | `rts-ce-rts2.bin` | Step/dir drivers with home switches |

Each image checks which board it is running on. On the wrong board it configures no motor or
switch pins, reports an alarm and tells you which image to install.

## Getting the source

```sh
git clone --recurse-submodules https://github.com/RealTime-CNC/rts-ce.git
```

## Building

Release builds (pinned toolchain, both boards, output in `out/release/`):

```sh
docker build -t rts-ce-build docker/
docker run --rm -v "$PWD":/src -w /src rts-ce-build sh scripts/release.sh
```

With CMake and an Arm GNU Toolchain 13.x on your `PATH`:

```sh
cmake -S . -B build/cmake-rts1 -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake -DRTS_BOARD=rts1
cmake --build build/cmake-rts1                                           # build/cmake-rts1/rts-ce-rts1.bin
```

Quick local check without CMake (any Arm GNU Toolchain 13.x):

```sh
BOARD=rts1 ARM_GCC_BIN=/path/to/arm-none-eabi/bin scripts/build.sh   # build/rts1/rts-ce-rts1.bin
BOARD=rts2 ARM_GCC_BIN=/path/to/arm-none-eabi/bin scripts/build.sh   # build/rts2/rts-ce-rts2.bin
```

Add `DEBUG=1` for a build to step through with a debugger (`-Og -g3`, no LTO; output in
`build/<board>-debug/`).

With CMake, choose the board with `-DRTS_BOARD=rts1` or `-DRTS_BOARD=rts2`, and add
`-DRTS_DEBUG=ON` for a debug build.

Licence check (run before every commit that changes `cmake/sources.list` or a submodule):

```sh
python3 scripts/licence_scan.py
```

## Layout

| Path | What |
|---|---|
| `grbl/` | grblHAL core (submodule, pinned) |
| `plugins/` | grblHAL plugins (submodules, pinned) |
| `driver/` | grblHAL STM32F4xx driver, trimmed import (`scripts/import_driver.sh`, see `driver/UPSTREAM`) |
| `third_party/tinyusb/` | TinyUSB (submodule, MIT) |
| `board/` | RTS-CE board code (GPLv3+) |
| `ld/` | Linker script (image at 0x08000000, installed over DFU) |
| `cmake/` | Build lists: sources, defines, includes |

## Licence

GPLv3-or-later. Third-party components and their licences are listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Changes to upstream code are listed in
[CHANGES.md](CHANGES.md).

## Trademarks

"RTS-CE", "RTS", "RealTime CNC" and the RTS-CE logo are trademarks of RealTime CNC. The GPL covers
the code, not these names or the logo. If you distribute a modified version, give it a different
name and logo, and don't suggest that it is made or endorsed by RealTime CNC. Saying that your
version is "based on RTS-CE" is fine.
