/*
  spindles.c - RTS spindles: the Redline VFD over Modbus RTU, and board glue for spindle selection.

  Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.

  Written for grblHAL's VFD framework (plugins/spindle/vfd); Modbus framing and CRC are grblHAL's.

  Redline VFD (Modbus RTU, default address 1, RS-485 on USART1):
    0xA000  control (write)    1 = run forward, 2 = run reverse, 6 = stop
    0xA001  speed (write)      percent of the VFD's maximum frequency x 100 (0-10000)
    0x9000  output frequency   0.1 Hz units; 4000 = 400.0 Hz = maximum (read)

  Speed scaling: $30 (maximum spindle speed) is the RPM at the VFD's maximum frequency, 24000 for
  the Redline spindle (400 Hz, 2 poles). RPM S is sent as S / $30 x 10000, and the output frequency
  is reported back on the same scale.

  Spindles, chosen with $395:
    PWM        the driver's PWM spindle on PA0
    On/off     relay-switched spindle on expander OUT0 (no speed control, no direction)
    Redline    the VFD below
*/

#include "driver.h"

#include "spindle/shared.h"
#include "spindle/vfd/spindle.h"

#include "grbl/state_machine.h"
#include "grbl/report.h"

#include "rts_io.h"

#define REDLINE_CTRL_REG        0xA000
#define REDLINE_SPEED_REG       0xA001
#define REDLINE_FREQ_REG        0x9000

#define REDLINE_CTRL_FWD        0x0001
#define REDLINE_CTRL_REV        0x0002
#define REDLINE_CTRL_STOP       0x0006

#define REDLINE_SPEED_FULL      10000U  // 100.00 %
#define REDLINE_FREQ_FULL       4000.0f // 400.0 Hz in 0.1 Hz units

static uint32_t modbus_address, exceptions = 0;
static spindle_id_t spindle_id = -1;
static spindle_ptrs_t *spindle_hal = NULL;
static spindle_state_t spindle_state = {0};
static spindle_data_t spindle_data = {0};
static vfd_state_t vfd_state;

static on_report_options_ptr on_report_options;
static on_spindle_selected_ptr on_spindle_selected;
static settings_changed_ptr on_settings_changed;

static void rx_packet (modbus_message_t *msg);
static void rx_exception (uint8_t code, void *context);

static const modbus_callbacks_t callbacks = {
    .retries = VFD_RETRIES,
    .retry_delay = VFD_RETRY_DELAY,
    .on_rx_packet = rx_packet,
    .on_rx_exception = rx_exception
};

static inline float rpm_full_scale (void)
{
    return spindle_hal && spindle_hal->rpm_max > 0.0f ? spindle_hal->rpm_max : 24000.0f;
}

static bool write_register (vfd_response_t context, uint16_t reg, uint16_t value, bool block)
{
    modbus_message_t cmd = {
        .context = (void *)context,
        .crc_check = false,
        .adu[0] = modbus_address,
        .adu[1] = ModBus_WriteRegister,
        .adu[2] = reg >> 8,
        .adu[3] = reg & 0xFF,
        .adu[4] = value >> 8,
        .adu[5] = value & 0xFF,
        .tx_length = 8,
        .rx_length = 8
    };

    return modbus_send(&cmd, &callbacks, block);
}

static bool spindleConfig (spindle_ptrs_t *spindle)
{
    (void)spindle;

    return modbus_isup().rtu;
}

static void set_rpm (float rpm, bool block)
{
    static uint8_t busy = 0;

    if(busy && !block)
        return;

    float pct = rpm / rpm_full_scale() * (float)REDLINE_SPEED_FULL;
    uint16_t data = pct <= 0.0f ? 0 : (pct >= (float)REDLINE_SPEED_FULL ? REDLINE_SPEED_FULL : (uint16_t)pct);

    busy++;
    write_register(VFD_SetRPM, REDLINE_SPEED_REG, data, block);
    spindle_set_at_speed_range(spindle_hal, &spindle_data, rpm);
    busy--;
}

static void spindleUpdateRPM (spindle_ptrs_t *spindle, float rpm)
{
    (void)spindle;

    set_rpm(rpm, false);
}

static void spindleSetState (spindle_ptrs_t *spindle, spindle_state_t state, float rpm)
{
    static bool busy = false;

    (void)spindle;

    if(busy)
        return;

    uint16_t ctrl = !state.on || rpm == 0.0f ? REDLINE_CTRL_STOP : (state.ccw ? REDLINE_CTRL_REV : REDLINE_CTRL_FWD);

    busy = true;

    if(spindle_state.ccw != state.ccw)
        spindle_data.rpm_programmed = -1.0f;

    spindle_state.on = spindle_data.state_programmed.on = state.on;
    spindle_state.ccw = spindle_data.state_programmed.ccw = state.ccw;

    if(write_register(VFD_SetStatus, REDLINE_CTRL_REG, ctrl, true) && ctrl != REDLINE_CTRL_STOP)
        set_rpm(rpm, true);

    busy = false;
}

static spindle_data_t *spindleGetData (spindle_data_request_t request)
{
    (void)request;

    return &spindle_data;
}

static spindle_state_t spindleGetState (spindle_ptrs_t *spindle)
{
    // In e-stop, stop polling: the stop command has been sent, and a VFD with a communication
    // timeout then stops on its own if anything is still running.
    if(vfd_state != VFD_Ready || (state_get() & STATE_ESTOP))
        return spindle_state;

    modbus_message_t cmd = {
        .context = (void *)VFD_GetRPM,
        .crc_check = false,
        .adu[0] = modbus_address,
        .adu[1] = ModBus_ReadHoldingRegisters,
        .adu[2] = REDLINE_FREQ_REG >> 8,
        .adu[3] = REDLINE_FREQ_REG & 0xFF,
        .adu[4] = 0x00,
        .adu[5] = 0x01,
        .tx_length = 8,
        .rx_length = 7
    };

    modbus_send(&cmd, &callbacks, false);

    spindle_state.at_speed = spindle->get_data(SpindleData_AtSpeed)->state_programmed.at_speed;

    return spindle_state;   // previous state; the reply updates spindle_data
}

static void rx_packet (modbus_message_t *msg)
{
    if(spindle_hal && !(msg->adu[0] & 0x80)) {

        switch((vfd_response_t)msg->context) {

            case VFD_SetStatus:
                vfd_state = VFD_Ready;
                break;

            case VFD_GetRPM:
                exceptions = 0;
                spindle_validate_at_speed(spindle_data, (float)((msg->adu[3] << 8) | msg->adu[4]) * rpm_full_scale() / REDLINE_FREQ_FULL);
                break;

            default:
                break;
        }
    }
}

static void rx_exception (uint8_t code, void *context)
{
    (void)code;

    if((vfd_response_t)context != VFD_GetRPM || ++exceptions == VFD_ASYNC_EXCEPTION_LEVEL) {
        exceptions = 0;
        vfd_failed(false);
    }
}

static void onReportOptions (bool newopt)
{
    on_report_options(newopt);

    if(!newopt)
        report_plugin("Redline VFD", "0.1");
}

static void onSpindleSelected (spindle_ptrs_t *spindle)
{
    if(spindle->id == spindle_id) {
        spindle_data.rpm_programmed = -1.0f;
        vfd_atspeed_configure((spindle_hal = spindle), &spindle_data);
        modbus_set_silence(NULL);
        modbus_address = vfd_get_modbus_address(spindle_id);
    } else
        spindle_hal = NULL;

    if(on_spindle_selected)
        on_spindle_selected(spindle);
}

static void onSettingsChanged (settings_t *settings, settings_changed_flags_t changed)
{
    on_settings_changed(settings, changed);

    if(changed.spindle && spindle_id != -1)
        spindle_get_hal(spindle_id, SpindleHAL_Configured)->at_speed_tolerance = vfd_atspeed_configure(spindle_hal, &spindle_data);
}

static void redline_init (void)
{
    static const vfd_spindle_ptrs_t vfd = {
        .spindle = {
            .type = SpindleType_VFD,
            .ref_id = SPINDLE_MY_SPINDLE,
            .cap = {
                .variable = On,
                .at_speed = On,
                .direction = On,
                .cmd_controlled = On
            },
            .config = spindleConfig,
            .set_state = spindleSetState,
            .get_state = spindleGetState,
            .update_rpm = spindleUpdateRPM,
            .get_data = spindleGetData
        }
    };

    if((spindle_id = vfd_register(&vfd, "Redline VFD")) != -1) {

        on_spindle_selected = grbl.on_spindle_selected;
        grbl.on_spindle_selected = onSpindleSelected;

        on_settings_changed = grbl.on_settings_changed;
        grbl.on_settings_changed = onSettingsChanged;

        on_report_options = grbl.on_report_options;
        grbl.on_report_options = onReportOptions;
    }
}

//
// On/off spindle on OUT0
//

static spindle_state_t onoff_state = {0};

static bool onoffConfig (spindle_ptrs_t *spindle)
{
    (void)spindle;

    return true;
}

static void onoffSetState (spindle_ptrs_t *spindle, spindle_state_t state, float rpm)
{
    (void)spindle;
    (void)rpm;

    onoff_state.on = state.on;
    rts_io_spindle_out(state.on);
}

static spindle_state_t onoffGetState (spindle_ptrs_t *spindle)
{
    (void)spindle;

    return onoff_state;
}

static void onoff_init (void)
{
    static const spindle_ptrs_t spindle = {
        .type = SpindleType_Basic,
        .ref_id = SPINDLE_ONOFF1,
        .cap = {
            .gpio_controlled = On
        },
        .config = onoffConfig,
        .set_state = onoffSetState,
        .get_state = onoffGetState
    };

    spindle_register(&spindle, "On/off (OUT0)");
}

// Called by the core after the VFD framework (vfd_init) has started.
void my_plugin_init (void)
{
    onoff_init();
    redline_init();
}

// The spindle plugin's select.c (several spindles at once, chosen by tool number) is not built;
// the core's $395 chooses the active spindle. The core still calls this when N_SPINDLE > 1.
void spindle_select_init (void)
{
}

// Used by the VFD framework to pick the Modbus address setting for a spindle. With one active
// spindle at a time that is always the first one.
int8_t spindle_select_get_binding (spindle_id_t spindle_id)
{
    (void)spindle_id;

    return 0;
}
