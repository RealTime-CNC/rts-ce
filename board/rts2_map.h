/*
  rts2_map.h - RealTime CNC RTS-2 board map for the grblHAL STM32F4xx driver.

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
  RTS-2: five plain step/dir drivers with individual enables on PC0-PC4 and one home switch per
  driver. The enables are not grblHAL stepper enables: the drivers must stay enabled at all times,
  and a low pulse on EN resets them. board/board.c owns PC0-PC4: high at all times, pulsed low for
  100 ms at start-up and when the machine comes out of e-stop. Switches on drivers 1-4 are active high, driver 5 (A) is active low;
  none have MCU pull resistors. Both Y motors have their own switch, so the gantry is squared
  automatically when homing (Y_AUTO_SQUARE=1).

  The X, Y1, Y2 and Z switches are limit inputs (homing and optional hard limits). The A switch
  (PC5) shares EXTI line 5 with X (PA5), and the driver needs a unique line per limit input, so
  board/board.c reads it and adds it to the limit signals: A homes, but has no hard-limit alarm.

    Driver | Axis | Home switch
    1      | X    | PA5
    2      | Y1   | PA6
    3      | Y2   | PA7
    4      | Z    | PB15
    5      | A    | PC5 (active low)

  The TCA9555 expander I/O is in board/rts_io.c and RS-485 Modbus on USART1 in board/spindles.c.
  Not yet mapped: driver fault inputs (PA15, PC6, PC7, PC15, expander P12).
*/

#define RTS_BOARD_RTS2
#define BOARD_NAME              "RTS-2"

#include "rts_common.h"

// Driver enables / resets: PC0-PC4, driven by board.c (see above), not by grblHAL.
#define RTS2_DRIVER_EN_PORT     GPIOC
#define RTS2_DRIVER_EN_PINS     (GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_2|GPIO_PIN_3|GPIO_PIN_4)
#define RTS2_DRIVER_RESET_MS    100

// Home switches, used as limit inputs.
#define X_LIMIT_PORT            GPIOA
#define X_LIMIT_PIN             5
#define Y_LIMIT_PORT            GPIOA
#define Y_LIMIT_PIN             6
#define Z_LIMIT_PORT            GPIOB
#define Z_LIMIT_PIN             15
#define M4_LIMIT_PORT           GPIOA
#define M4_LIMIT_PIN            7
#define LIMIT_INMODE            GPIO_BITBAND
