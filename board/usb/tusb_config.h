/*
  tusb_config.h - TinyUSB configuration for RTS-CE (USB CDC device on the STM32F401 OTG_FS port).

  Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.
*/

#ifndef TUSB_CONFIG_H_
#define TUSB_CONFIG_H_

#define CFG_TUSB_MCU                OPT_MCU_STM32F4
#define CFG_TUSB_OS                 OPT_OS_NONE
#define CFG_TUSB_DEBUG              0

// Root hub port 0 = OTG_FS (PA11/PA12), device mode, full speed.
#define BOARD_TUD_RHPORT            0
#define CFG_TUD_ENABLED             1
#define CFG_TUD_MAX_SPEED           OPT_MODE_FULL_SPEED

// VBUS is not wired to PA9 on the RTS boards (PA9 is the RS-485 UART), so VBUS sensing is off.
#define CFG_TUD_VBUS_DETECT_HW      0

#define CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_ALIGN          __attribute__ ((aligned(4)))

#define CFG_TUD_ENDPOINT0_SIZE      64

// One CDC-ACM interface, nothing else.
#define CFG_TUD_CDC                 1
#define CFG_TUD_MSC                 0
#define CFG_TUD_HID                 0
#define CFG_TUD_MIDI                0
#define CFG_TUD_VENDOR              0

#define CFG_TUD_CDC_RX_BUFSIZE      256
#define CFG_TUD_CDC_TX_BUFSIZE      256
#define CFG_TUD_CDC_EP_BUFSIZE      64

#endif
