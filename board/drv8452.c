/*
  drv8452.c - RTS-1 stepper driver set-up: five TI DRV8452 drivers on SPI1.

  Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.

  Hardware: SPI1 (PA5 SCK, PA6 MISO, PA7 MOSI), mode 1, 8-bit, MSB first, 84 MHz / 16 = 5.25 MHz.
  Chip selects PC0-PC4 (active low, driver 1-5), shared nSLEEP on PC15. Each transfer is two
  bytes: [0 | R/W | addr(6)] [data]; the reply carries status, then the register value.
  The global driver ENABLE (PB15, active high) is held on at all times, and each driver's EN_OUT
  bit is set once at start-up; grblHAL's stepper enable is not connected to the drivers. Idle
  current is set by the hold current setting and the drivers' standstill power saving.

  Settings (per axis; Y1 and Y2 share the Y settings):
    $140-$143  run current, mA (0-5000; full scale 5 A)
    $150-$153  microsteps (1, 2, 4 ... 256)
    $200-$203  hold current, % of run current
    $210-$213  stall threshold for sensorless homing (0-4095; lower = more sensitive)
  Changing microsteps does not change $100-$103 (steps/mm): set those to match.

  Sensorless homing: the RTS-1 has no dedicated limit switches; each driver's stall detection is
  the home signal. When a homing seek starts, stall detection is armed for the axes in the cycle
  once the motors have had time to reach homing speed (stall detection is not reliable while
  accelerating). A 1 ms foreground task then polls each driver's DIAG2 STALL flag and reports
  stalls to grblHAL as limit signals, Y2 separately so the gantry is squared. The slow locate pass
  is skipped (stall detection does not work at that speed): homing is seek, stall, pull-off. Stall
  detection is switched off again for pull-off and when homing ends.
*/

#include "driver.h"

#ifdef RTS_BOARD_RTS1

#include "grbl/hal.h"
#include "grbl/settings.h"
#include "grbl/nvs_buffer.h"
#include "grbl/task.h"
#include "grbl/machine_limits.h"

#include "drv8452.h"

#define DRV_COUNT           5
#define DRV_FULL_SCALE_MA   5000
#define DRV_MAX_MICROSTEPS  256

// Driver (CS index) -> grblHAL axis, matching rts_common.h
static const uint8_t driver_axis[DRV_COUNT] = { X_AXIS, Y_AXIS, Y_AXIS, Z_AXIS, A_AXIS };

// DRV8452 registers
#define REG_DIAG2   0x02
#define REG_CTRL1   0x04    // EN_OUT, decay mode, TOFF
#define REG_CTRL2   0x05    // microstep mode
#define REG_CTRL3   0x06    // fault recovery, CLR_FLT
#define REG_CTRL4   0x07    // stall detection
#define REG_CTRL5   0x08    // STALL_TH[7:0]
#define REG_CTRL6   0x09    // STALL_TH[11:8], TRQ_SCALE
#define REG_CTRL10  0x0D    // hold current (TRQ_DAC at standstill)
#define REG_CTRL11  0x0E    // run current (TRQ_DAC)
#define REG_CTRL13  0x10    // voltage reference, standstill power saving

#define CTRL1_EN_OUT    (1 << 7)
#define DIAG2_STALL     (1 << 3)
#define CTRL3_CLR_FLT   (1 << 7)
#define CTRL4_STALL_ON  ((1 << 6) | (1 << 4) | (1 << 1))    // 1.5 us blanking, stall detection on, 2% STEP filter
#define CTRL4_STALL_OFF ((1 << 6) | (1 << 1))               // same, stall detection off
#define CTRL6_TRQ_SCALE (1 << 4)
#define STALL_TH_MAX    4095

#define DRVsetting_HoldCurrentPct    Setting_AxisExtended0
#define DRVsetting_StallThreshold    Setting_AxisExtended1

#define STALL_ARM_MARGIN_MS 30

typedef struct {
    uint16_t current_ma;
    uint16_t microsteps;
    uint16_t stall_threshold;
    uint8_t hold_pct;
} drv_axis_settings_t;

typedef struct {
    drv_axis_settings_t axis[N_AXIS];
} drv_settings_t;

static drv_settings_t drv;
static nvs_address_t nvs_address;
static SPI_HandleTypeDef spi;
static bool configured = false;

static const uint16_t default_stall_threshold[4] = { 200, 200, 120, 200 };    // X, Y, Z, A

static struct {
    volatile uint8_t armed_axes;    // axis mask with stall detection armed
    volatile uint8_t stalled;       // driver mask that reported a stall
    uint32_t arm_at;                // ms tick when stall flags start counting
    bool cleared;                   // stall flags cleared after arming
} stall;

static limits_get_state_ptr limits_get_state;
static homing_get_feedrate_ptr homing_get_feedrate;
static on_homing_rate_set_ptr on_homing_rate_set;
static on_homing_completed_ptr on_homing_completed;

//
// SPI register access
//

static uint8_t drv_transfer (uint_fast8_t driver, uint8_t b0, uint8_t b1)
{
    uint8_t tx[2] = { b0, b1 }, rx[2] = { 0, 0 };
    uint16_t cs = (uint16_t)(1 << driver);  // PC0..PC4

    GPIOC->BSRR = (uint32_t)cs << 16;       // CS low
    HAL_SPI_TransmitReceive(&spi, tx, rx, 2, 10);
    GPIOC->BSRR = cs;                       // CS high

    return rx[1];
}

static void drv_write (uint_fast8_t driver, uint8_t reg, uint8_t value)
{
    drv_transfer(driver, reg & 0x3F, value);
}

static uint8_t drv_read (uint_fast8_t driver, uint8_t reg)
{
    return drv_transfer(driver, (reg & 0x3F) | 0x40, 0);
}

//
// Conversions
//

static uint8_t current_to_dac (uint32_t ma)
{
    if(ma > DRV_FULL_SCALE_MA)
        ma = DRV_FULL_SCALE_MA;

    return (uint8_t)((ma * 255UL + DRV_FULL_SCALE_MA / 2) / DRV_FULL_SCALE_MA);
}

// Returns the CTRL2 microstep code, or -1 if not supported.
static int microstep_code (uint_fast16_t microsteps)
{
    switch(microsteps) {
        case 1:   return 0x0;   // full step, 100% current
        case 2:   return 0x3;
        case 4:   return 0x4;
        case 8:   return 0x5;
        case 16:  return 0x6;
        case 32:  return 0x7;
        case 64:  return 0x8;
        case 128: return 0x9;
        case 256: return 0xA;
        default:  return -1;
    }
}

static void apply_axis (uint_fast8_t axis)
{
    const drv_axis_settings_t *cfg = &drv.axis[axis];
    uint8_t run = current_to_dac(cfg->current_ma);
    uint8_t hold = (uint8_t)((uint16_t)run * cfg->hold_pct / 100);
    int ms = microstep_code(cfg->microsteps);

    for(uint_fast8_t d = 0; d < DRV_COUNT; d++) {
        if(driver_axis[d] == axis) {
            if(ms >= 0)
                drv_write(d, REG_CTRL2, (uint8_t)ms);
            drv_write(d, REG_CTRL11, run);
            drv_write(d, REG_CTRL10, hold);
            drv_write(d, REG_CTRL5, (uint8_t)cfg->stall_threshold);
            drv_write(d, REG_CTRL6, (drv_read(d, REG_CTRL6) & 0xF0) | ((cfg->stall_threshold >> 8) & 0x0F));
        }
    }
}

//
// Sensorless homing
//

static void stall_detect (uint8_t axes, bool on)
{
    for(uint_fast8_t d = 0; d < DRV_COUNT; d++) {
        if(axes & (1 << driver_axis[d])) {
            drv_write(d, REG_CTRL4, on ? CTRL4_STALL_ON : CTRL4_STALL_OFF);
            if(on)
                drv_write(d, REG_CTRL6, drv_read(d, REG_CTRL6) | CTRL6_TRQ_SCALE);
            drv_write(d, REG_CTRL3, drv_read(d, REG_CTRL3) | CTRL3_CLR_FLT);
        }
    }
}

static void stall_disarm (void)
{
    uint8_t axes = stall.armed_axes;

    stall.armed_axes = 0;
    stall.stalled = 0;

    if(axes && configured)
        stall_detect(axes, false);
}

// Homing seek starting: arm stall detection once the axes are up to speed.
static void stall_arm (axes_signals_t axes, coord_data_t *rate)
{
    uint32_t delay = 0;

    for(uint_fast8_t axis = 0; axis < N_AXIS; axis++) {
        if((axes.mask & (1 << axis)) && settings.axis[axis].acceleration > 0.0f) {
            // rate in mm/min, acceleration in mm/min^2: time to reach speed in ms
            uint32_t t = (uint32_t)(rate->values[axis] / settings.axis[axis].acceleration * 60000.0f);
            if(t > delay)
                delay = t;
        }
    }

    stall.stalled = 0;
    stall.cleared = false;
    stall.arm_at = hal.get_elapsed_ticks() + delay + STALL_ARM_MARGIN_MS;
    stall.armed_axes = (uint8_t)axes.mask;

    stall_detect(stall.armed_axes, true);
}

// 1 ms foreground task: poll the stall flags of armed drivers.
static void stall_poll (void *data)
{
    (void)data;

    if(!stall.armed_axes || (int32_t)(hal.get_elapsed_ticks() - stall.arm_at) < 0)
        return;

    if(!stall.cleared) {
        // Drop anything flagged while accelerating.
        for(uint_fast8_t d = 0; d < DRV_COUNT; d++) {
            if(stall.armed_axes & (1 << driver_axis[d]))
                drv_write(d, REG_CTRL3, drv_read(d, REG_CTRL3) | CTRL3_CLR_FLT);
        }
        stall.cleared = true;
        return;
    }

    for(uint_fast8_t d = 0; d < DRV_COUNT; d++) {
        if((stall.armed_axes & (1 << driver_axis[d])) && !(stall.stalled & (1 << d))) {
            if(drv_read(d, REG_DIAG2) & DIAG2_STALL)
                stall.stalled |= (1 << d);
        }
    }
}

// Limit signals on the RTS-1 are the stall flags (the board has no switches).
static limit_signals_t stall_limits_get_state (void)
{
    limit_signals_t signals = {0};
    uint8_t s = stall.stalled;

    signals.min.x = !!(s & (1 << 0));
    signals.min.y = !!(s & (1 << 1));
    signals.min2.y = !!(s & (1 << 2));
    signals.min.z = !!(s & (1 << 3));
    signals.min.a = !!(s & (1 << 4));

    return signals;
}

static float stall_homing_feedrate (axes_signals_t axes, homing_mode_t mode)
{
    // No slow locate pass: stall detection does not work at locate speed.
    return mode == HomingMode_Locate ? 0.0f : homing_get_feedrate(axes, mode);
}

static void stall_on_homing_rate_set (axes_signals_t axes, coord_data_t *feedrate, homing_mode_t mode)
{
    if(mode == HomingMode_Seek)
        stall_arm(axes, feedrate);
    else
        stall_disarm();

    if(on_homing_rate_set)
        on_homing_rate_set(axes, feedrate, mode);
}

static void stall_on_homing_completed (axes_signals_t cycle, bool success)
{
    stall_disarm();

    if(on_homing_completed)
        on_homing_completed(cycle, success);
}

//
// Hardware set-up
//

static void spi_hw_init (void)
{
    GPIO_InitTypeDef gpio = {
        .Mode = GPIO_MODE_AF_PP,
        .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_VERY_HIGH,
        .Alternate = GPIO_AF5_SPI1
    };

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_SPI1_CLK_ENABLE();

    gpio.Pin = GPIO_PIN_5|GPIO_PIN_6|GPIO_PIN_7;
    HAL_GPIO_Init(GPIOA, &gpio);

    // Chip selects high (deselected) before they become outputs, nSLEEP low (asleep).
    GPIOC->BSRR = GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_2|GPIO_PIN_3|GPIO_PIN_4;
    GPIOC->BSRR = (uint32_t)GPIO_PIN_15 << 16;

    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = 0;
    gpio.Pin = GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_2|GPIO_PIN_3|GPIO_PIN_4|GPIO_PIN_15;
    HAL_GPIO_Init(GPIOC, &gpio);

    // Global driver enable PB15: on, and left on.
    __HAL_RCC_GPIOB_CLK_ENABLE();
    GPIOB->BSRR = GPIO_PIN_15;
    gpio.Pin = GPIO_PIN_15;
    HAL_GPIO_Init(GPIOB, &gpio);

    spi.Instance = SPI1;
    spi.Init.Mode = SPI_MODE_MASTER;
    spi.Init.Direction = SPI_DIRECTION_2LINES;
    spi.Init.DataSize = SPI_DATASIZE_8BIT;
    spi.Init.CLKPolarity = SPI_POLARITY_LOW;
    spi.Init.CLKPhase = SPI_PHASE_2EDGE;            // mode 1
    spi.Init.NSS = SPI_NSS_SOFT;
    spi.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_16;
    spi.Init.FirstBit = SPI_FIRSTBIT_MSB;
    spi.Init.TIMode = SPI_TIMODE_DISABLE;
    spi.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
    spi.Init.CRCPolynomial = 7;
    HAL_SPI_Init(&spi);
}

void drv8452_configure (void)
{
    if(!configured)
        spi_hw_init();

    // Reset all drivers through nSLEEP.
    GPIOC->BSRR = (uint32_t)GPIO_PIN_15 << 16;
    HAL_Delay(1);
    GPIOC->BSRR = GPIO_PIN_15;
    HAL_Delay(2);

    for(uint_fast8_t d = 0; d < DRV_COUNT; d++) {
        drv_write(d, REG_CTRL13, (1 << 1) | (0x3F << 2));       // internal voltage reference, standstill power saving after ~1 s
        drv_write(d, REG_CTRL1, (1 << 3) | 7);                  // smart tune ripple control decay, TOFF 19 us, outputs off
        drv_write(d, REG_CTRL3, (3 << 4) | (1 << 3) | (1 << 2)); // registers unlocked, TOCP 2.2 us, overcurrent auto-recovery
    }

    for(uint_fast8_t axis = 0; axis < N_AXIS; axis++)
        apply_axis(axis);

    for(uint_fast8_t d = 0; d < DRV_COUNT; d++)
        drv_write(d, REG_CTRL1, drv_read(d, REG_CTRL1) | CTRL1_EN_OUT);

    configured = true;
}

//
// Settings
//

static status_code_t set_axis_setting (setting_id_t setting, uint_fast16_t value)
{
    uint_fast8_t axis;

    switch(settings_get_axis_base(setting, &axis)) {

        case Setting_AxisStepperCurrent:
            if(value > DRV_FULL_SCALE_MA)
                return Status_SettingValueOutOfRange;
            drv.axis[axis].current_ma = (uint16_t)value;
            break;

        case Setting_AxisMicroSteps:
            if(microstep_code(value) < 0)
                return Status_SettingValueOutOfRange;
            drv.axis[axis].microsteps = (uint16_t)value;
            break;

        case DRVsetting_HoldCurrentPct:
            if(value > 100)
                return Status_SettingValueOutOfRange;
            drv.axis[axis].hold_pct = (uint8_t)value;
            break;

        case DRVsetting_StallThreshold:
            if(value > STALL_TH_MAX)
                return Status_SettingValueOutOfRange;
            drv.axis[axis].stall_threshold = (uint16_t)value;
            break;

        default:
            return Status_Unhandled;
    }

    if(configured)
        apply_axis(axis);

    return Status_OK;
}

static uint32_t get_axis_setting (setting_id_t setting)
{
    uint_fast8_t axis;

    switch(settings_get_axis_base(setting, &axis)) {
        case Setting_AxisStepperCurrent: return drv.axis[axis].current_ma;
        case Setting_AxisMicroSteps:     return drv.axis[axis].microsteps;
        case DRVsetting_HoldCurrentPct:  return drv.axis[axis].hold_pct;
        case DRVsetting_StallThreshold:  return drv.axis[axis].stall_threshold;
        default:                         return 0;
    }
}

#define AXIS_OPTS { .subgroups = On, .increment = 1 }

static const setting_detail_t drv_settings[] = {
    { Setting_AxisStepperCurrent, Group_Axis0, "-axis motor current", "mA", Format_Integer, "###0", "0", "5000", Setting_NonCoreFn, set_axis_setting, get_axis_setting, NULL, AXIS_OPTS },
    { Setting_AxisMicroSteps, Group_Axis0, "-axis microsteps", "steps", Format_Integer, "##0", "1", "256", Setting_NonCoreFn, set_axis_setting, get_axis_setting, NULL, AXIS_OPTS },
    { DRVsetting_HoldCurrentPct, Group_Axis0, "-axis hold current", "%", Format_Integer, "##0", "0", "100", Setting_NonCoreFn, set_axis_setting, get_axis_setting, NULL, AXIS_OPTS },
    { DRVsetting_StallThreshold, Group_Axis0, "-axis stall threshold", NULL, Format_Integer, "###0", "0", "4095", Setting_NonCoreFn, set_axis_setting, get_axis_setting, NULL, AXIS_OPTS }
};

static void drv_settings_save (void)
{
    hal.nvs.memcpy_to_nvs(nvs_address, (uint8_t *)&drv, sizeof(drv_settings_t), true);
}

static void drv_settings_restore (void)
{
    for(uint_fast8_t axis = 0; axis < N_AXIS; axis++) {
        drv.axis[axis].current_ma = DRV8452_DEFAULT_CURRENT_MA;
        drv.axis[axis].microsteps = DRV8452_DEFAULT_MICROSTEPS;
        drv.axis[axis].hold_pct = DRV8452_DEFAULT_HOLD_PCT;
        drv.axis[axis].stall_threshold = axis < 4 ? default_stall_threshold[axis] : 200;
    }

    drv_settings_save();
}

static void drv_settings_load (void)
{
    if(hal.nvs.memcpy_from_nvs((uint8_t *)&drv, nvs_address, sizeof(drv_settings_t), true) != NVS_TransferResult_OK)
        drv_settings_restore();
}

bool drv8452_init (void)
{
    static setting_details_t setting_details = {
        .settings = drv_settings,
        .n_settings = sizeof(drv_settings) / sizeof(setting_detail_t),
        .save = drv_settings_save,
        .load = drv_settings_load,
        .restore = drv_settings_restore
    };

    if((nvs_address = nvs_alloc(sizeof(drv_settings_t))) == 0)
        return false;

    settings_register(&setting_details);

    // Sensorless homing hooks
    limits_get_state = hal.limits.get_state;
    hal.limits.get_state = stall_limits_get_state;
    homing_get_feedrate = hal.homing.get_feedrate;
    hal.homing.get_feedrate = stall_homing_feedrate;
    on_homing_rate_set = grbl.on_homing_rate_set;
    grbl.on_homing_rate_set = stall_on_homing_rate_set;
    on_homing_completed = grbl.on_homing_completed;
    grbl.on_homing_completed = stall_on_homing_completed;
    task_add_systick(stall_poll, NULL);

    return true;
}

#endif // RTS_BOARD_RTS1
