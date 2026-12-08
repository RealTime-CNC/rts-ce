/*
  rts_common.h - pins shared by the RTS-1 and RTS-2 board maps.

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
  Five step/dir drivers, four axes: X, a dual-motor Y gantry (Y1 + Y2), Z and A.

    Driver | Axis | grblHAL motor | STEP  | DIR   | CS (RTS-1) / EN-reset (RTS-2)
    1      | X    | 0 (X)         | PB0   | PB1   | PC0
    2      | Y1   | 1 (Y)         | PB2   | PB5   | PC1
    3      | Y2   | 4 (Y ganged)  | PB8   | PB9   | PC2
    4      | Z    | 2 (Z)         | PB10  | PB12  | PC3
    5      | A    | 3 (A)         | PB13  | PB14  | PC4

  grblHAL numbers the ganged Y2 motor after the A axis, hence motor 4 on driver 3.
  A is linear or rotary depending on setting $376.
*/

#if N_AXIS != 4 || !Y_GANGED
#error "RTS boards are built with N_AXIS=4 and Y_GANGED=1"
#endif

#define BOARD_URL               "https://www.realtimecnc.com"

// board_init() in board/board.c checks HW_IDENT (PC14) and sets up board-specific hardware.
#define HAS_BOARD_INIT

// Console is USB CDC (USB_SERIAL_CDC=1). USART1 (PA9 TX, PA10 RX) is RS-485 for Modbus VFDs, with
// the transceiver direction (DE) on PA8.
#define SERIAL_PORT             1
#define MODBUS_RTU_STREAM       0
#define RS485_DIR_PORT          GPIOA
#define RS485_DIR_PIN           8

// I2C1 on PB6 (SCL) / PB7 (SDA): TCA9555, 24CW1280 EEPROM, TMP1075.
#define I2C_PORT                1
#define I2C1_ALT_PINMAP

// TCA9555 interrupt output (IO_INT, open drain, low on input change). board/rts_io.c claims it.
#define I2C_STROBE_PORT         GPIOB
#define I2C_STROBE_PIN          4

// Step/dir, all on GPIOB.
#define STEP_PORT               GPIOB
#define X_STEP_PIN              0
#define Y_STEP_PIN              2
#define Z_STEP_PIN              10
#define STEP_OUTMODE            GPIO_MAP

#define DIRECTION_PORT          GPIOB
#define X_DIRECTION_PIN         1
#define Y_DIRECTION_PIN         5
#define Z_DIRECTION_PIN         12
#define DIRECTION_OUTMODE       GPIO_MAP

// Motor 3: A axis on driver 5.
#define M3_AVAILABLE
#define M3_STEP_PORT            GPIOB
#define M3_STEP_PIN             13
#define M3_DIRECTION_PORT       GPIOB
#define M3_DIRECTION_PIN        14

// Motor 4: Y2 (ganged with Y) on driver 3.
#define M4_AVAILABLE
#define M4_STEP_PORT            GPIOB
#define M4_STEP_PIN             8
#define M4_DIRECTION_PORT       GPIOB
#define M4_DIRECTION_PIN        9

// PWM spindle on PA0 (TIM2_CH1); the PWM output alone controls the spindle. The driver only
// sets up spindle pins that are MCU aux outputs, claimed by the spindle at start-up, so PA0 is
// aux output 0. The driver insists on an enable output for a PWM spindle; it gets the spare pin
// PA3, which isn't connected, as aux output 1. Claimed ports drop out of the user port numbers,
// and the expander's ports are added after the claims, so OUT0-OUT3 are still aux outputs 0-3.
#define AUXOUTPUT0_PORT         GPIOA
#define AUXOUTPUT0_PIN          0
#define AUXOUTPUT1_PORT         GPIOA
#define AUXOUTPUT1_PIN          3
#define SPINDLE_PWM_PORT        AUXOUTPUT0_PORT
#define SPINDLE_PWM_PIN         AUXOUTPUT0_PIN
#define SPINDLE_ENABLE_PORT     AUXOUTPUT1_PORT
#define SPINDLE_ENABLE_PIN      AUXOUTPUT1_PIN
