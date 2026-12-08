/*
  board.c - RTS-1/RTS-2 board initialisation and board-specific system commands.

  Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.

  Board check: HW_IDENT (PC14) is low on the RTS-1 and high on the RTS-2. The two boards use the
  same pins for different things (SPI and driver enable on the RTS-1, home switches on the RTS-2),
  so each image only runs on its own board. On the wrong board the grblHAL driver set-up is
  refused: no motor, switch or SPI pins are configured, grblHAL reports a self-test alarm, and
  the USB console stays up so $DFU can be used to install the right image.

  E-stop comes from the motor supply monitor in rts_io.c (the e-stop button removes motor power).
  When the machine leaves e-stop the stepper drivers are reset, as at start-up: the RTS-1 DRV8452s
  are reset through nSLEEP and configured again, the RTS-2 drivers get a low pulse on EN.

  RTS-1 cooling fan (PA15, active low): always on. board.c switches it on at start-up, once the
  board check has passed, and nothing switches it off.

  RTS-2 A home switch (PC5): it shares EXTI line 5 with the X switch (PA5), so it can't be a
  driver limit input. board.c reads it directly and adds it to the limit signals grblHAL sees
  (homing and Pn:A work; A has no hard-limit interrupt). Polarity: limit invert setting ($5), A bit.

  RTS-2 driver enables (PC0-PC4): the drivers must stay enabled; a low pulse on EN resets them.
  board.c drives them high at all times and pulses them low for RTS2_DRIVER_RESET_MS.
  grblHAL's stepper enable is not connected to them.

  $DFU restarts the board in the STM32 ROM DFU bootloader, for installing a new image. The grblHAL
  driver provides the command (it leaves a marker at the top of RAM, resets, and SystemInit() jumps
  to system memory when it finds the marker). board.c registers a guard in front of it that only
  lets it through in Idle, Alarm or E-stop, so it can't reset the board in the middle of a job.

  The firmware version (RTSCE_VERSION_*) is reported by $I as [PLUGIN:RTS-CE vX.Y.Z].
*/

#include "driver.h"
#include "grbl/hal.h"
#include "grbl/report.h"
#include "grbl/system.h"
#include "grbl/task.h"

#include "eeprom_rts.h"
#include "rts_io.h"
#ifdef RTS_BOARD_RTS1
#include "drv8452.h"
#endif

#if defined(RTS_BOARD_RTS1)
#define IMAGE_IS_RTS2 false
#define IMAGE_NAME "rts-ce-rts1"
#elif defined(RTS_BOARD_RTS2)
#define IMAGE_IS_RTS2 true
#define IMAGE_NAME "rts-ce-rts2"
#else
#error "No RTS board selected"
#endif

static driver_setup_ptr driver_setup;
static bool board_ok;

static on_state_change_ptr on_state_change;
static sys_state_t last_state = STATE_IDLE;

#ifdef RTS_BOARD_RTS2

static limits_get_state_ptr limits_get_state;

static limit_signals_t rts2_limits_get_state (void)
{
    limit_signals_t signals = limits_get_state();

    signals.min.a = !!(GPIOC->IDR & GPIO_PIN_5) ^ settings.limits.invert.a;

    return signals;
}

static void rts2_a_switch_init (void)
{
    GPIO_InitTypeDef gpio = {
        .Pin = GPIO_PIN_5,
        .Mode = GPIO_MODE_INPUT,
        .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_LOW
    };

    __HAL_RCC_GPIOC_CLK_ENABLE();
    HAL_GPIO_Init(GPIOC, &gpio);
}

static void rts2_drivers_release (void *data)
{
    (void)data;

    RTS2_DRIVER_EN_PORT->BSRR = RTS2_DRIVER_EN_PINS;                    // EN high: drivers on
}

// Reset all drivers: EN low now, back high after RTS2_DRIVER_RESET_MS (without blocking).
static void rts2_drivers_reset (void)
{
    task_delete(rts2_drivers_release, NULL);
    RTS2_DRIVER_EN_PORT->BSRR = (uint32_t)RTS2_DRIVER_EN_PINS << 16;    // EN low: reset
    if(!task_add_delayed(rts2_drivers_release, NULL, RTS2_DRIVER_RESET_MS)) {
        HAL_Delay(RTS2_DRIVER_RESET_MS);
        rts2_drivers_release(NULL);
    }
}

static void rts2_drivers_init (void)
{
    GPIO_InitTypeDef gpio = {
        .Pin = RTS2_DRIVER_EN_PINS,
        .Mode = GPIO_MODE_OUTPUT_PP,
        .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_LOW
    };

    __HAL_RCC_GPIOC_CLK_ENABLE();
    RTS2_DRIVER_EN_PORT->BSRR = (uint32_t)RTS2_DRIVER_EN_PINS << 16;    // start in reset
    HAL_GPIO_Init(RTS2_DRIVER_EN_PORT, &gpio);

    rts2_drivers_reset();
}

#endif // RTS_BOARD_RTS2

#ifdef RTS_BOARD_RTS1

// The fan runs whenever the board is powered. The fan control is active low.
static void rts1_fan_on (void)
{
    GPIO_InitTypeDef gpio = {
        .Pin = 1 << RTS1_FAN_PIN,
        .Mode = GPIO_MODE_OUTPUT_PP,
        .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_LOW
    };

    __HAL_RCC_GPIOA_CLK_ENABLE();
    RTS1_FAN_PORT->BSRR = (1 << RTS1_FAN_PIN) << 16;   // low = on; set before the pin becomes an output
    HAL_GPIO_Init(RTS1_FAN_PORT, &gpio);
}

#endif // RTS_BOARD_RTS1

// Reset the stepper drivers when the machine leaves e-stop.
static void board_on_state_change (sys_state_t state)
{
    if((last_state & STATE_ESTOP) && !(state & STATE_ESTOP)) {
#ifdef RTS_BOARD_RTS1
        drv8452_configure();
#else
        rts2_drivers_reset();
#endif
    }

    last_state = state;

    if(on_state_change)
        on_state_change(state);
}

static bool board_is_rts2 (void)
{
    GPIO_InitTypeDef gpio = {
        .Pin = GPIO_PIN_14,
        .Mode = GPIO_MODE_INPUT,
        .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_LOW
    };

    __HAL_RCC_GPIOC_CLK_ENABLE();
    HAL_GPIO_Init(GPIOC, &gpio);
    HAL_Delay(1);

    return HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_14) == GPIO_PIN_SET;
}

static void report_wrong_board (void *data)
{
    (void)data;

    report_message(IMAGE_IS_RTS2
                    ? "This image (" IMAGE_NAME ") is for the RTS-2 but this board is an RTS-1. Install rts-ce-rts1 (see INSTALLING.md)."
                    : "This image (" IMAGE_NAME ") is for the RTS-1 but this board is an RTS-2. Install rts-ce-rts2 (see INSTALLING.md).",
                   Message_Warning);
}

static bool board_driver_setup (settings_t *settings)
{
    if(!board_ok) {
        task_run_on_startup(report_wrong_board, NULL);
        return false;   // leave every pin unconfigured; grblHAL raises Alarm_SelftestFailed
    }

    if(!driver_setup(settings))
        return false;

#ifdef RTS_BOARD_RTS1
    drv8452_configure();
#else
    rts2_drivers_init();
    rts2_a_switch_init();
#endif

    on_state_change = grbl.on_state_change;
    grbl.on_state_change = board_on_state_change;

    return true;
}

static status_code_t rts_report (sys_state_t state, char *args)
{
    (void)state;
    (void)args;

    hal.stream.write("[RTS:board=" BOARD_NAME ",image=" IMAGE_NAME ",board_ok=");
    hal.stream.write(board_ok ? "1]" ASCII_EOL : "0]" ASCII_EOL);

    if(board_ok)
        rts_io_report();

    return Status_OK;
}

// Runs before the driver's own $DFU (commands registered later are searched first). Returning
// Status_Unhandled passes the command on to the driver.
static status_code_t dfu_guard (sys_state_t state, char *args)
{
    (void)args;

    // E-stop is allowed: with the motor supply off (often only USB connected) nothing can move.
    return (state == STATE_IDLE || (state & (STATE_ALARM|STATE_ESTOP))) ? Status_Unhandled : Status_IdleError;
}

#ifndef RTSCE_VERSION_MAJOR
#define RTSCE_VERSION_MAJOR 0
#endif
#ifndef RTSCE_VERSION_MINOR
#define RTSCE_VERSION_MINOR 1
#endif
#ifndef RTSCE_VERSION_PATCH
#define RTSCE_VERSION_PATCH 0
#endif
#define RTSCE_STR_(x) #x
#define RTSCE_STR(x) RTSCE_STR_(x)
#define RTSCE_VERSION RTSCE_STR(RTSCE_VERSION_MAJOR) "." RTSCE_STR(RTSCE_VERSION_MINOR) "." RTSCE_STR(RTSCE_VERSION_PATCH)

static on_report_options_ptr on_report_options;

static void board_report_options (bool newopt)
{
    if(on_report_options)
        on_report_options(newopt);

    if(!newopt)
        report_plugin("RTS-CE", RTSCE_VERSION);
}

// Called by the grblHAL driver at the end of driver_init(), after the EEPROM plugin has started
// and before settings are loaded and pins are configured.
void board_init (void)
{
    static const sys_command_t board_command_list[] = {
        { "DFU", dfu_guard, { .allow_blocking = On, .noargs = On } },   // no help text: the driver's entry has it
        { "RTS", rts_report, { .allow_blocking = On, .noargs = On }, { .str = "show RTS board and I/O status" } }
    };

    static sys_commands_t board_commands = {
        .n_commands = sizeof(board_command_list) / sizeof(sys_command_t),
        .commands = board_command_list
    };

    system_register_commands(&board_commands);

    on_report_options = grbl.on_report_options;
    grbl.on_report_options = board_report_options;

    board_ok = board_is_rts2() == IMAGE_IS_RTS2;

    driver_setup = hal.driver_setup;
    hal.driver_setup = board_driver_setup;

    eeprom_rts_init();

    if(board_ok) {
#ifdef RTS_BOARD_RTS1
        rts1_fan_on();
#endif
        rts_io_init();
#ifdef RTS_BOARD_RTS1
        drv8452_init();
#else
        limits_get_state = hal.limits.get_state;
        hal.limits.get_state = rts2_limits_get_state;
#endif
    }
}
