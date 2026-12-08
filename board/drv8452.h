/*
  drv8452.h - RTS-1 DRV8452 stepper driver set-up; see drv8452.c.

  Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.
*/

#ifndef DRV8452_H_
#define DRV8452_H_

#include <stdbool.h>

// Defaults for a fresh install or $RST=*. Set the real values for your motors with $140-$143,
// $150-$153 and $200-$203.
#ifndef DRV8452_DEFAULT_CURRENT_MA
#define DRV8452_DEFAULT_CURRENT_MA  500
#endif
#ifndef DRV8452_DEFAULT_MICROSTEPS
#define DRV8452_DEFAULT_MICROSTEPS  16
#endif
#ifndef DRV8452_DEFAULT_HOLD_PCT
#define DRV8452_DEFAULT_HOLD_PCT    50
#endif

bool drv8452_init (void);       // register settings (call from board_init)
void drv8452_configure (void);  // reset and configure the drivers (call once settings are loaded)

#endif
