# Changes to upstream code (GPLv3 §5(a) modification notices)

RTS-CE builds on unmodified upstream code wherever it can. This file records every place where
RTS-CE changes, removes or replaces upstream material, with dates.

## v1.0.0 (RealTime CNC)

### grblHAL STM32F4xx driver, commit 2e9de190612d6d8bad4ed031d4602b6da6cf2de1, in `driver/`

Some files were removed (see `scripts/import_driver.sh` for the list). No remaining file was
edited.

- The driver's `Src/usb_serial.c` and `Src/i2c.c` are not built. They are replaced in the build by
  `board/usb/usb_cdc.c` and `board/i2c_rts.c`, which provide the same functions.

### grblHAL core and plugins, TinyUSB

The submodules `grbl`, `plugins/eeprom`, `plugins/spindle` and `third_party/tinyusb` are
unmodified. Only the files listed in `cmake/sources.list` are built from them.
