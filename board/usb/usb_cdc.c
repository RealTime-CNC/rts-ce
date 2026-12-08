/*
  usb_cdc.c - grblHAL stream on a TinyUSB CDC-ACM virtual serial port (STM32F401 OTG_FS).

  Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.

  Provides usbInit() as declared in the grblHAL STM32F4xx driver's usb_serial.h, in place of the
  driver's usb_serial.c (which is built on a USB library RTS-CE does not use).

  Concurrency model: every TinyUSB call runs in one context only, a low-priority software
  interrupt (USB_TASK_IRQ). The OTG_FS interrupt hands events to TinyUSB and pends that interrupt;
  the main loop talks to it only through the RX and TX ring buffers below and pends it after
  writing. Realtime commands are filtered out of the input in that interrupt, as a UART driver
  does in its RX interrupt.
*/

#include <string.h>

#include "driver.h"
#include "usb_serial.h"
#include "grbl/hal.h"
#include "grbl/protocol.h"

#include "tusb.h"

// Unused peripheral interrupt, used as a software-triggered interrupt for the TinyUSB task.
#define USB_TASK_IRQn       SDIO_IRQn
#define USB_TASK_IRQHandler SDIO_IRQHandler

// Priorities (NVIC_PRIORITYGROUP_2: preempt 0-3). Below the step timers and limit inputs.
#define USB_IRQ_PRIORITY      2
#define USB_TASK_IRQ_PRIORITY 3

#define USB_TX_RING_SIZE 1024   // power of 2

static stream_rx_buffer_t rxbuf = {0};
static enqueue_realtime_command_ptr enqueue_realtime_command = protocol_enqueue_realtime_command;

static struct {
    volatile uint_fast16_t head;    // written by the main loop
    volatile uint_fast16_t tail;    // written by the USB task interrupt
    uint8_t data[USB_TX_RING_SIZE];
} txring = {0};

static volatile bool rx_stalled = false;

volatile usb_linestate_t usb_linestate = {0};

static inline void usb_task_kick (void)
{
    NVIC_SetPendingIRQ(USB_TASK_IRQn);
}

static bool is_connected (void)
{
    return usb_linestate.pin.dtr && hal.get_elapsed_ticks() - usb_linestate.timestamp >= 15;
}

//
// Input side
//

static uint16_t usbRxFree (void)
{
    uint_fast16_t tail = rxbuf.tail, head = rxbuf.head;

    return RX_BUFFER_SIZE - 1 - BUFCOUNT(head, tail, RX_BUFFER_SIZE);
}

static void usbRxFlush (void)
{
    rxbuf.tail = rxbuf.head;
}

static void usbRxCancel (void)
{
    rxbuf.data[rxbuf.head] = ASCII_CAN;
    rxbuf.tail = rxbuf.head;
    rxbuf.head = BUFNEXT(rxbuf.head, rxbuf);
}

static int32_t usbGetC (void)
{
    uint_fast16_t tail = rxbuf.tail;

    if(tail == rxbuf.head)
        return -1;

    int32_t data = (int32_t)rxbuf.data[tail];
    rxbuf.tail = BUFNEXT(tail, rxbuf);

    if(rx_stalled)
        usb_task_kick();    // room again: let the task pull the bytes TinyUSB is holding

    return data;
}

static bool usbSuspendInput (bool suspend)
{
    return stream_rx_suspend(&rxbuf, suspend);
}

static bool usbEnqueueRtCommand (uint8_t c)
{
    return enqueue_realtime_command(c);
}

static enqueue_realtime_command_ptr usbSetRtHandler (enqueue_realtime_command_ptr handler)
{
    enqueue_realtime_command_ptr prev = enqueue_realtime_command;

    if(handler)
        enqueue_realtime_command = handler;

    return prev;
}

// USB task context. Moves received bytes into rxbuf, stripping realtime commands. Leaves bytes in
// TinyUSB's FIFO (so the host is NAKed) when rxbuf is full rather than dropping them.
static void usb_rx_pull (void)
{
    uint8_t c;

    rx_stalled = false;

    while(tud_cdc_available()) {

        uint_fast16_t next_head = BUFNEXT(rxbuf.head, rxbuf);

        if(next_head == rxbuf.tail) {
            rx_stalled = true;
            break;
        }

        if(tud_cdc_read(&c, 1) != 1)
            break;

        if(!enqueue_realtime_command(c)) {
            rxbuf.data[rxbuf.head] = c;
            rxbuf.head = next_head;
        }
    }
}

//
// Output side
//

// USB task context. Moves queued output into TinyUSB.
static void usb_tx_push (void)
{
    uint_fast16_t tail = txring.tail, head = txring.head;

    if(!usb_linestate.pin.dtr) {
        txring.tail = head;     // nobody listening: discard
        return;
    }

    while(tail != head) {

        uint32_t room = tud_cdc_write_available();
        if(room == 0)
            break;

        uint32_t chunk = (head > tail ? head : USB_TX_RING_SIZE) - tail;
        if(chunk > room)
            chunk = room;

        chunk = tud_cdc_write(&txring.data[tail], chunk);
        if(chunk == 0)
            break;

        tail = (tail + chunk) & (USB_TX_RING_SIZE - 1);
    }

    txring.tail = tail;
    tud_cdc_write_flush();
}

static bool usb_put (uint8_t c)
{
    uint_fast16_t next_head = (txring.head + 1) & (USB_TX_RING_SIZE - 1);

    while(next_head == txring.tail) {
        if(!usb_linestate.pin.dtr)
            return true;            // host gone: drop silently, as a UART would
        usb_task_kick();
        if(!hal.stream_blocking_callback())
            return false;
    }

    txring.data[txring.head] = c;
    txring.head = next_head;

    return true;
}

static void usbWrite (const uint8_t *s, uint16_t length)
{
    if(!usb_linestate.pin.dtr)
        return;

    while(length--) {
        if(!usb_put(*s++))
            break;
    }

    usb_task_kick();
}

static void usbWriteS (const char *s)
{
    usbWrite((const uint8_t *)s, (uint16_t)strlen(s));
}

static bool usbPutC (const uint8_t c)
{
    if(!usb_linestate.pin.dtr)
        return true;

    bool ok = usb_put(c);
    usb_task_kick();

    return ok;
}

//
// TinyUSB callbacks (USB task context)
//

void tud_cdc_rx_cb (uint8_t itf)
{
    (void)itf;

    usb_rx_pull();
}

void tud_cdc_tx_complete_cb (uint8_t itf)
{
    (void)itf;

    usb_tx_push();
}

void tud_cdc_line_state_cb (uint8_t itf, bool dtr, bool rts)
{
    serial_linestate_t state = {0};

    (void)itf;

    state.dtr = dtr;
    state.rts = rts;

    usb_linestate.pin = state;
    usb_linestate.timestamp = hal.get_elapsed_ticks();

    stream_usb_linestate_changed(0, state);
}

void tud_umount_cb (void)
{
    usb_linestate.pin.value = 0;
}

void tud_suspend_cb (bool remote_wakeup_en)
{
    (void)remote_wakeup_en;

    usb_linestate.pin.value = 0;
}

//
// Interrupts
//

void OTG_FS_IRQHandler (void)
{
    tud_int_handler(BOARD_TUD_RHPORT);
    usb_task_kick();
}

void USB_TASK_IRQHandler (void)
{
    tud_task();
    usb_rx_pull();
    usb_tx_push();
}

//
// Init
//

static void usb_hw_init (void)
{
    GPIO_InitTypeDef gpio = {
        .Pin = GPIO_PIN_11|GPIO_PIN_12,     // OTG_FS DM / DP
        .Mode = GPIO_MODE_AF_PP,
        .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_VERY_HIGH,
        .Alternate = GPIO_AF10_OTG_FS
    };

    __HAL_RCC_GPIOA_CLK_ENABLE();
    HAL_GPIO_Init(GPIOA, &gpio);

    __HAL_RCC_USB_OTG_FS_CLK_ENABLE();

    HAL_NVIC_SetPriority(OTG_FS_IRQn, USB_IRQ_PRIORITY, 0);
    HAL_NVIC_SetPriority(USB_TASK_IRQn, USB_TASK_IRQ_PRIORITY, 0);
    HAL_NVIC_EnableIRQ(USB_TASK_IRQn);
}

const io_stream_t *usbInit (void)
{
    static const io_stream_t stream = {
        .type = StreamType_Serial,
        .state.is_usb = On,
        .state.linestate_event = On,
        .is_connected = is_connected,
        .read = usbGetC,
        .write = usbWriteS,
        .write_char = usbPutC,
        .write_n = usbWrite,
        .enqueue_rt_command = usbEnqueueRtCommand,
        .get_rx_buffer_free = usbRxFree,
        .reset_read_buffer = usbRxFlush,
        .cancel_read_buffer = usbRxCancel,
        .suspend_read = usbSuspendInput,
        .set_enqueue_rt_handler = usbSetRtHandler
    };

    static const tusb_rhport_init_t dev_init = {
        .role = TUSB_ROLE_DEVICE,
        .speed = TUSB_SPEED_FULL
    };

    usb_hw_init();

    // tusb_init() enables OTG_FS_IRQn. Hold the task interrupt off until the stack is initialised.
    NVIC_DisableIRQ(USB_TASK_IRQn);
    tusb_init(BOARD_TUD_RHPORT, &dev_init);
    NVIC_EnableIRQ(USB_TASK_IRQn);

    return &stream;
}

