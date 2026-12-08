/*
  rts_io.c - RTS-1/RTS-2 I/O: TCA9555 expander (inputs, probe, tool setter, outputs, status LED)
             and the motor supply (VM) monitor that drives e-stop.

  Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.

  TCA9555 at I2C 0x27, interrupt output IO_INT on PB4 (falling edge on any input change):

    P00-P07  INPUT0-INPUT7     grblHAL aux inputs 0-7 (active low, inverted in the expander)
    P10      probe             grblHAL probe (default; active low, inverted in the expander)
    P11      tool setter       grblHAL probe (tool setter; active low, inverted in the expander)
    P12      unused            input
    P14      OUT0              grblHAL aux output 0; also the on/off spindle output
    P15      OUT1              grblHAL aux output 1
    P16      OUT2              grblHAL aux output 2
    P13      OUT3              grblHAL aux output 3
    P17      status LED        pattern per machine state, see led_pattern()

  The expander shares the I2C bus with the settings EEPROM, so every I2C transfer here runs in
  the foreground (grblHAL tasks), never in an interrupt: IO_INT only queues a read. Inputs are
  read into a cache when IO_INT fires and every 10 ms regardless; grblHAL's probe handling, which
  runs in the stepper interrupt, reads the cache. Output changes are written within 1 ms.

  Motor supply: VM is measured on PA4 (ADC1 channel 4) every 1 ms. Outside 1324-3010 counts the
  machine goes into e-stop (the e-stop button removes motor power). When VM has been back in range
  for 200 ms RTS-CE resets grblHAL itself:
  that leaves STATE_ESTOP, resets the stepper drivers (see board.c), and any remaining alarm can
  then be cleared with $X (a sender's unlock button) as usual.
*/

#include <string.h>

#include "driver.h"
#include "grbl/hal.h"
#include "grbl/task.h"
#include "grbl/probe.h"
#include "grbl/ioports.h"
#include "grbl/report.h"
#include "grbl/protocol.h"
#include "grbl/state_machine.h"
#include "grbl/system.h"
#include "grbl/motion_control.h"
#include "grbl/nuts_bolts.h"

#include "rts_io.h"

#define TCA9555_ADDRESS     0x27

#define TCA_INPUT0          0x00    // input port 0 (+ port 1 at 0x01)
#define TCA_OUTPUT0         0x02
#define TCA_POLARITY0       0x04    // 1 = input inverted
#define TCA_CONFIG0         0x06    // 1 = input

// 16-bit pin masks: port 0 in bits 0-7, port 1 in bits 8-15
#define PIN_P(port, n)      (1U << ((port) * 8 + (n)))
#define BIT_PROBE           PIN_P(1, 0)
#define BIT_TOOLSETTER      PIN_P(1, 1)
#define BIT_LED             PIN_P(1, 7)
#define TCA_OUTPUTS         (PIN_P(1, 3)|PIN_P(1, 4)|PIN_P(1, 5)|PIN_P(1, 6)|PIN_P(1, 7))
// The board's inputs, probe and tool setter are active low: invert them in the expander,
// so grblHAL sees them active high (default $6 and aux input settings work).
#define TCA_INVERTED        (0x00FFU|BIT_PROBE|BIT_TOOLSETTER)

#define N_AUX_IN            8
#define N_AUX_OUT           4

static const uint16_t out_bit[N_AUX_OUT] = { PIN_P(1, 4), PIN_P(1, 5), PIN_P(1, 6), PIN_P(1, 3) };

#define INPUT_POLL_MS       10

// VM window (ADC counts) and debounce
#define VM_MIN_COUNTS       1324
#define VM_MAX_COUNTS       3010
#define VM_FAULT_SAMPLES    2       // consecutive 1 ms samples out of range
#define VM_OK_SAMPLES       200     // consecutive 1 ms samples in range

static struct {
    bool present;
    volatile bool read_pending;
    volatile uint16_t in;           // last input state (1 = pin high)
    volatile uint16_t out;          // output latch; changed from the foreground and from interrupts
    uint16_t out_written;
    uint8_t poll_ms;
    uint16_t led_ms;
    uint16_t led_pattern;
} tca = { .out = 0 };

static struct {
    bool fault;
    uint16_t count;
    uint16_t value;
} vm;

static control_signals_get_state_ptr control_get_state;

//
// TCA9555 access (foreground only)
//

// Register write (register address, then port 0 and port 1).
static bool tca_write16 (uint8_t reg, uint16_t value)
{
    uint8_t buf[2] = { (uint8_t)value, (uint8_t)(value >> 8) };
    i2c_transfer_t t = {
        .address = TCA9555_ADDRESS,
        .cmd = reg,
        .cmd_bytes = 1,
        .count = 2,
        .no_block = false,
        .data = buf
    };

    return i2c_transfer(&t, false);
}

static bool tca_read_inputs (void)
{
    uint8_t buf[2];
    i2c_transfer_t t = {
        .address = TCA9555_ADDRESS,
        .cmd = TCA_INPUT0,
        .cmd_bytes = 1,
        .count = 2,
        .data = buf
    };

    if(!i2c_transfer(&t, true))
        return false;

    tca.in = (uint16_t)buf[0] | ((uint16_t)buf[1] << 8);

    return true;
}

static bool tca_config_ok (void)
{
    uint8_t cfg[2];
    i2c_transfer_t t = {
        .address = TCA9555_ADDRESS,
        .cmd = TCA_CONFIG0,
        .cmd_bytes = 1,
        .count = 2,
        .data = cfg
    };

    return i2c_transfer(&t, true) && ((uint16_t)cfg[0] | ((uint16_t)cfg[1] << 8)) == (uint16_t)~TCA_OUTPUTS;
}

//
// Aux inputs and outputs (grblHAL ioports)
//

static io_ports_data_t digital = { .external = true };
static xbar_t aux_in[N_AUX_IN], aux_out[N_AUX_OUT];
static const char *aux_in_descr[N_AUX_IN], *aux_out_descr[N_AUX_OUT];
static struct {
    pin_irq_mode_t mode;
    uint8_t user_port;
    ioport_interrupt_callback_ptr callback;
} in_irq[N_AUX_IN];
static enumerate_pins_ptr on_enumerate_pins;

static inline bool aux_in_level (uint_fast8_t port)
{
    return !!(tca.in & PIN_P(0, port));
}

// Sets or clears bits in the output latch. Atomic, since the spindle and coolant can be switched
// off from an interrupt (alarm, reset) while the foreground is changing other bits.
static void out_bits (uint16_t mask, bool on)
{
    __disable_irq();
    if(on)
        tca.out |= mask;
    else
        tca.out &= ~mask;
    __enable_irq();
}

static void digital_out (uint8_t port, bool on)
{
    if(port < N_AUX_OUT)
        out_bits(out_bit[port], on);
}

static float digital_out_state (xbar_t *output)
{
    return output->id < N_AUX_OUT ? (float)!!(tca.out & out_bit[output->id]) : -1.0f;
}

static void digital_out_set (xbar_t *output, float value)
{
    digital_out(output->id, value != 0.0f);
}

static float digital_in_state (xbar_t *input)
{
    return input->id < N_AUX_IN ? (float)aux_in_level(input->id) : -1.0f;
}

static int32_t wait_on_input (uint8_t port, wait_mode_t wait_mode, float timeout)
{
    if(port >= N_AUX_IN)
        return -1;

    if(wait_mode == WaitMode_Immediate || timeout == 0.0f)
        return aux_in_level(port);

    bool want = wait_mode != WaitMode_Low && wait_mode != WaitMode_Fall;
    uint32_t until = hal.get_elapsed_ticks() + (uint32_t)(timeout * 1000.0f);

    do {
        if(aux_in_level(port) == want)
            return want;
        protocol_execute_realtime();
    } while(hal.get_elapsed_ticks() < until && !sys.abort);

    return -1;
}

static bool register_interrupt_handler (uint8_t port, uint8_t user_port, pin_irq_mode_t irq_mode, ioport_interrupt_callback_ptr callback)
{
    if(port >= N_AUX_IN || (irq_mode != IRQ_Mode_None && !(irq_mode & IRQ_Mode_Edges)))
        return false;

    in_irq[port].callback = irq_mode == IRQ_Mode_None ? NULL : callback;
    in_irq[port].user_port = user_port;
    in_irq[port].mode = aux_in[port].mode.irq_mode = irq_mode;

    return true;
}

static void set_pin_description (io_port_direction_t dir, uint8_t port, const char *description)
{
    if(dir == Port_Input && port < N_AUX_IN)
        aux_in_descr[port] = description;
    else if(dir == Port_Output && port < N_AUX_OUT)
        aux_out_descr[port] = description;
}

static bool set_pin_function (xbar_t *pin, pin_function_t function)
{
    if(pin->mode.input)
        aux_in[pin->id].function = function;
    else
        aux_out[pin->id].function = function;

    return true;
}

static xbar_t *get_pin_info (io_port_direction_t dir, uint8_t port)
{
    static xbar_t pin;
    xbar_t *info = NULL;

    if(dir == Port_Input && port < N_AUX_IN) {
        memcpy(&pin, &aux_in[port], sizeof(xbar_t));
        pin.description = aux_in_descr[port];
        pin.get_value = digital_in_state;
        pin.set_function = set_pin_function;
        info = &pin;
    } else if(dir == Port_Output && port < N_AUX_OUT) {
        memcpy(&pin, &aux_out[port], sizeof(xbar_t));
        pin.description = aux_out_descr[port];
        pin.get_value = digital_out_state;
        pin.set_value = digital_out_set;
        pin.set_function = set_pin_function;
        info = &pin;
    }

    return info;
}

static void on_enumerate (bool low_level, pin_info_ptr pin_info, void *data)
{
    static xbar_t pin;

    on_enumerate_pins(low_level, pin_info, data);

    for(uint_fast8_t i = 0; i < N_AUX_IN; i++) {
        memcpy(&pin, &aux_in[i], sizeof(xbar_t));
        pin.description = aux_in_descr[i];
        if(!low_level)
            pin.port = "TCA9555:P0";
        pin_info(&pin, data);
    }

    for(uint_fast8_t i = 0; i < N_AUX_OUT; i++) {
        memcpy(&pin, &aux_out[i], sizeof(xbar_t));
        pin.description = aux_out_descr[i];
        if(!low_level)
            pin.port = "TCA9555:P1";
        pin_info(&pin, data);
    }
}

static void get_aux_max (xbar_t *pin, void *fn)
{
    pin_function_t *f = (pin_function_t *)fn;

    if(pin->group == PinGroup_AuxInput && f[0] <= pin->function)
        f[0] = pin->function + 1;
    else if(pin->group == PinGroup_AuxOutput && f[1] <= pin->function)
        f[1] = pin->function + 1;
}

//
// Probe and tool setter
//

static bool probe_input (void *bit)
{
    return !!(tca.in & (uint16_t)(uintptr_t)bit);
}

//
// Input updates (foreground)
//

static void update_inputs (void)
{
    uint16_t previous = tca.in;

    tca.read_pending = false;

    if(!tca_read_inputs())
        return;

    uint16_t changed = previous ^ tca.in;

    if(changed & 0xFF) for(uint_fast8_t i = 0; i < N_AUX_IN; i++) {
        if((changed & PIN_P(0, i)) && in_irq[i].callback) {
            bool level = aux_in_level(i);
            if(in_irq[i].mode == IRQ_Mode_Change ||
                (in_irq[i].mode == IRQ_Mode_Rising && level) ||
                 (in_irq[i].mode == IRQ_Mode_Falling && !level))
                in_irq[i].callback(in_irq[i].user_port, level);
        }
    }
}

static void read_inputs_task (void *data)
{
    (void)data;

    update_inputs();
}

static bool io_int_handler (uint_fast8_t id, bool level)
{
    (void)id;
    (void)level;

    if(!tca.read_pending) {
        tca.read_pending = true;
        task_add_immediate(read_inputs_task, NULL);
    }

    return true;
}

//
// Motor supply monitor
//

static void vm_adc_init (void)
{
    GPIO_InitTypeDef gpio = {
        .Pin = GPIO_PIN_4,
        .Mode = GPIO_MODE_ANALOG,
        .Pull = GPIO_NOPULL
    };

    __HAL_RCC_GPIOA_CLK_ENABLE();
    HAL_GPIO_Init(GPIOA, &gpio);

    __HAL_RCC_ADC1_CLK_ENABLE();
    ADC->CCR = (ADC->CCR & ~ADC_CCR_ADCPRE) | ADC_CCR_ADCPRE_0;     // PCLK2 / 4 = 21 MHz
    ADC1->CR1 = 0;                                                  // 12 bit
    ADC1->SMPR2 = (ADC1->SMPR2 & ~ADC_SMPR2_SMP4) | (6U << ADC_SMPR2_SMP4_Pos); // 144 cycles
    ADC1->SQR1 = 0;                                                 // one conversion
    ADC1->SQR3 = 4;                                                 // channel 4
    ADC1->CR2 = ADC_CR2_ADON | ADC_CR2_CONT;
    ADC1->CR2 |= ADC_CR2_SWSTART;
}

static control_signals_t rts_control_get_state (void)
{
    control_signals_t signals = control_get_state ? control_get_state() : (control_signals_t){0};

    if(vm.fault)
        signals.e_stop = On;

    return signals;
}

static void vm_report (void *data)
{
    (void)data;

    report_message(vm.fault ? "Motor supply lost: e-stop" : "Motor supply restored",
                   vm.fault ? Message_Warning : Message_Info);
}

static void vm_check (void)
{
    uint16_t value = (uint16_t)ADC1->DR;
    bool in_range = value >= VM_MIN_COUNTS && value <= VM_MAX_COUNTS;

    vm.value = value;

    if(in_range == !vm.fault) {     // no change pending
        vm.count = 0;
        return;
    }

    if(++vm.count >= (vm.fault ? VM_OK_SAMPLES : VM_FAULT_SAMPLES)) {
        vm.count = 0;
        vm.fault = !vm.fault;
        if(vm.fault) {
            if(hal.control.interrupt_callback)
                hal.control.interrupt_callback((control_signals_t){ .e_stop = On });
        } else if(state_get() & STATE_ESTOP)
            mc_reset();     // supply is back: leave e-stop, as a Ctrl-X would
        task_add_immediate(vm_report, NULL);
    }
}

//
// Status LED
//

// Patterns: 16 steps of 125 ms (a 2 s cycle), bit 0 first; 1 = LED on.
#define LED_STEP_MS         125
#define LED_CYCLE_MS        (16 * LED_STEP_MS)

#define LED_OFF             0x0000  // sleep
#define LED_STEADY          0xFFFF  // running: cycle, jog, homing, check mode
#define LED_SLOW            0x00FF  // idle: 1 s on, 1 s off
#define LED_MEDIUM          0x3333  // hold, safety door, tool change: 2 Hz
#define LED_FAST            0x5555  // alarm: 4 Hz
#define LED_DOUBLE          0x0005  // e-stop: two short flashes, then a pause

static uint16_t led_pattern (sys_state_t state)
{
    if((state & STATE_ESTOP) || vm.fault)
        return LED_DOUBLE;
    if(state & STATE_ALARM)
        return LED_FAST;
    if(state & STATE_SLEEP)
        return LED_OFF;
    if(state & (STATE_HOLD|STATE_SAFETY_DOOR|STATE_TOOL_CHANGE))
        return LED_MEDIUM;
    if(state & (STATE_CYCLE|STATE_JOG|STATE_HOMING|STATE_CHECK_MODE))
        return LED_STEADY;

    return LED_SLOW;
}

static void led_update (void)
{
    uint16_t pattern = led_pattern(state_get());

    // A new pattern starts from its first step, so a state change shows at once.
    if(pattern != tca.led_pattern) {
        tca.led_pattern = pattern;
        tca.led_ms = 0;
    } else if(++tca.led_ms >= LED_CYCLE_MS)
        tca.led_ms = 0;

    bool led = !!(pattern & (1 << (tca.led_ms / LED_STEP_MS)));

    if(!!(tca.out & BIT_LED) != led)
        out_bits(BIT_LED, led);
}

//
// 1 ms foreground task
//

static void io_systick (void *data)
{
    (void)data;

    vm_check();

    if(!tca.present)
        return;

    if(++tca.poll_ms >= INPUT_POLL_MS) {
        tca.poll_ms = 0;
        update_inputs();
    }

    led_update();

    // Write the latch when it differs from what the expander holds; a change made during the
    // write, or a failed write, is picked up on the next tick.
    uint16_t out = tca.out;

    if(out != tca.out_written && tca_write16(TCA_OUTPUT0, out))
        tca.out_written = out;
}

//
// Init
//

static void ports_init (void)
{
    pin_function_t base[2] = { Input_Aux0, Output_Aux0 };

    hal.enumerate_pins(false, get_aux_max, base);

    for(uint_fast8_t i = 0; i < N_AUX_IN; i++) {
        aux_in[i].id = i;
        aux_in[i].pin = i;
        aux_in[i].port = (void *)&tca.in;
        aux_in[i].function = base[0] + i;
        aux_in[i].group = PinGroup_AuxInput;
        aux_in[i].cap.input = On;
        aux_in[i].cap.irq_mode = IRQ_Mode_Edges;
        aux_in[i].cap.external = On;
        aux_in[i].cap.claimable = On;
        aux_in[i].mode.input = On;
    }

    for(uint_fast8_t i = 0; i < N_AUX_OUT; i++) {
        aux_out[i].id = i;
        aux_out[i].pin = i < 3 ? i + 4 : 3;     // P14, P15, P16, P13
        aux_out[i].port = (void *)&tca.out;
        aux_out[i].function = base[1] + i;
        aux_out[i].group = PinGroup_AuxOutput;
        aux_out[i].cap.output = On;
        aux_out[i].cap.external = On;
        aux_out[i].cap.claimable = On;
        aux_out[i].mode.output = On;
    }

    digital.in.n_ports = N_AUX_IN;
    digital.out.n_ports = N_AUX_OUT;

    static io_digital_t dports = {
        .ports = &digital,
        .digital_out = digital_out,
        .register_interrupt_handler = register_interrupt_handler,
        .wait_on_input = wait_on_input,
        .set_pin_description = set_pin_description,
        .get_pin_info = get_pin_info
    };

    ioports_add_digital(&dports);

    on_enumerate_pins = hal.enumerate_pins;
    hal.enumerate_pins = on_enumerate;
}

// Board init (before settings are loaded): register ports and probes, hook e-stop.
void rts_io_init (void)
{
    if((tca.present = i2c_start().ok && i2c_probe(TCA9555_ADDRESS))) {

        tca_write16(TCA_OUTPUT0, tca.out);                              // outputs off before they are enabled
        tca_write16(TCA_POLARITY0, TCA_INVERTED);                       // active-low inputs read as 1 when active
        tca_write16(TCA_CONFIG0, (uint16_t)~TCA_OUTPUTS);               // P13-P17 outputs, rest inputs
        if(!tca_config_ok())
            task_run_on_startup(report_warning, "I/O expander (TCA9555) configuration failed");
        tca.out_written = tca.out;
        tca_read_inputs();                                              // also clears IO_INT

        ports_init();

        // The core only uses probes the driver advertises in driver_cap.
        hal.driver_cap.probe = probe_add(Probe_Default, 0, IRQ_Mode_None, (void *)(uintptr_t)BIT_PROBE, probe_input);
        hal.driver_cap.toolsetter = probe_add(Probe_Toolsetter, 0, IRQ_Mode_None, (void *)(uintptr_t)BIT_TOOLSETTER, probe_input);

        if(hal.irq_claim)
            hal.irq_claim(IRQ_I2C_Strobe, 0, io_int_handler);
    } else
        task_run_on_startup(report_warning, "I/O expander (TCA9555) not found: probe, tool setter and aux I/O unavailable");

    vm_adc_init();
    vm.fault = false;

    control_get_state = hal.control.get_state;
    hal.control.get_state = rts_control_get_state;
    hal.signals_cap.e_stop = On;

    task_add_systick(io_systick, NULL);
}

// On/off spindle output (OUT0), used by board/spindles.c.
void rts_io_spindle_out (bool on)
{
    digital_out(0, on);
}

bool rts_io_vm_ok (void)
{
    return !vm.fault;
}

static char *hex16 (uint16_t v)
{
    static char buf[7];
    static const char hex[] = "0123456789ABCDEF";

    buf[0] = '0';
    buf[1] = 'x';
    for(uint_fast8_t i = 0; i < 4; i++)
        buf[2 + i] = hex[(v >> (12 - 4 * i)) & 0xF];
    buf[6] = '\0';

    return buf;
}

// $RTS: one-line I/O diagnostics.
//   [RTS:expander=found|missing,read=ok|fail,in=<live inputs>,cache=<cached inputs>,out=<outputs>,
//        probe=0|1 (core probe state),caps=<1 probe, 2 tool setter>,vm=<ADC counts>,vm_ok=0|1]
// Inputs: bits 0-7 = INPUT0-7 (P00-P07), bit 8 = probe (P10), bit 9 = tool setter (P11).
void rts_io_report (void)
{
    uint16_t cached = tca.in;
    bool read_ok = tca.present && tca_read_inputs();

    hal.stream.write("[RTS:expander=");
    hal.stream.write(tca.present ? (tca_config_ok() ? "found" : "found,config=bad") : "missing");
    hal.stream.write(",read=");
    hal.stream.write(read_ok ? "ok" : "fail");
    hal.stream.write(",in=");
    hal.stream.write(hex16(tca.in));
    hal.stream.write(",cache=");
    hal.stream.write(hex16(cached));
    hal.stream.write(",out=");
    hal.stream.write(hex16(tca.out));
    hal.stream.write(",probe=");
    hal.stream.write(hal.probe.get_state ? uitoa(hal.probe.get_state().triggered) : "none");
    hal.stream.write(",caps=");
    hal.stream.write(uitoa(hal.driver_cap.probe | (hal.driver_cap.toolsetter << 1)));
    hal.stream.write(",vm=");
    hal.stream.write(uitoa(vm.value));
    hal.stream.write(",vm_ok=");
    hal.stream.write(vm.fault ? "0" : "1");
    hal.stream.write("]" ASCII_EOL);

    // Raw register dump: input, output, polarity, config. The TCA9555 only toggles within a
    // register pair, so each pair is read on its own.
    if(tca.present) {
        hal.stream.write("[RTS:tca=");
        for(uint8_t reg = 0; reg < 8; reg += 2) {
            uint8_t pair[2];
            i2c_transfer_t t = {
                .address = TCA9555_ADDRESS,
                .cmd = reg,
                .cmd_bytes = 1,
                .count = 2,
                .data = pair
            };
            hal.stream.write(i2c_transfer(&t, true) ? hex16((uint16_t)pair[0] | ((uint16_t)pair[1] << 8)) : "fail");
            hal.stream.write(reg < 6 ? "," : "");
        }
        hal.stream.write("]" ASCII_EOL);
    }
}
