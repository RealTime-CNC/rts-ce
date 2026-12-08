/*
  rts1_map.h - RealTime CNC RTS-1 board map for the grblHAL STM32F4xx driver.

  Part of RTS-CE, a grblHAL-based firmware for the RealTime CNC RTS-1 and RTS-2 controllers.

  Copyright (c) 2026 RealTime CNC

  RTS-CE is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  RTS-CE is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with RTS-CE. If not, see <https://www.gnu.org/licenses/>.
*/

/*
  RTS-1: five DRV8452 SPI stepper drivers on SPI1 (PA5 SCK, PA6 MISO, PA7 MOSI), chip selects on
  PC0-PC4, shared nSLEEP on PC15, shared nFAULT on PC5, global driver ENABLE on PB15 (active high).
  board/drv8452.c configures the drivers over SPI and holds the global enable on at all times, as
  the drivers expect; grblHAL's stepper enable is not connected to it.

  There are no limit or home switch inputs: homing on the RTS-1 is sensorless (driver stall
  detection, board/drv8452.c). The grblHAL driver requires limit inputs, so pins that are unused
  on the RTS-1 (PC6, PC7, PC13, PA2) stand in for them; grblHAL never reads them, because
  drv8452.c supplies the limit signals.

  The TCA9555 expander I/O is in board/rts_io.c and RS-485 Modbus on USART1 in board/spindles.c.
  Not yet mapped: driver fault reporting (shared nFAULT on PC5).
*/

#define RTS_BOARD_RTS1
#define BOARD_NAME              "RTS-1"

#include "rts_common.h"

// Global driver enable PB15: driven by board/drv8452.c, not by grblHAL.

// Cooling fan PA15 (active low): switched on at start-up by board/board.c and left on.
#define RTS1_FAN_PORT           GPIOA
#define RTS1_FAN_PIN            15

// Placeholder limit inputs (unused pins, see above). The limit signals grblHAL sees on the
// RTS-1 are the drivers' stall flags (board/drv8452.c), not these pins. Y2 needs its own input
// for gantry squaring: PA2 (unused on RTS boards).
#define X_LIMIT_PORT            GPIOC
#define X_LIMIT_PIN             6
#define Y_LIMIT_PORT            GPIOC
#define Y_LIMIT_PIN             7
#define Z_LIMIT_PORT            GPIOC
#define Z_LIMIT_PIN             13
#define M4_LIMIT_PORT           GPIOA
#define M4_LIMIT_PIN            2
#define LIMIT_INMODE            GPIO_BITBAND
