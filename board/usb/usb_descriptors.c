/*
  usb_descriptors.c - USB device, configuration and string descriptors for the RTS-CE CDC console.

  Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.

  The device is a plain CDC-ACM virtual serial port, so the standard class drivers on Windows 10+,
  macOS and Linux bind to it without an .inf or vendor driver, whatever the VID/PID.

  The vendor and product ID come from the build settings RTSCE_USB_VID and RTSCE_USB_PID
  (cmake/defines.list).
*/

#include <string.h>

#include "tusb.h"
#include "stm32f4xx.h"

#if !defined(RTSCE_USB_VID) || !defined(RTSCE_USB_PID)
#error "Set RTSCE_USB_VID and RTSCE_USB_PID in cmake/defines.list"
#endif

#define EPNUM_CDC_NOTIF 0x81
#define EPNUM_CDC_OUT   0x02
#define EPNUM_CDC_IN    0x82

enum {
    ITF_NUM_CDC = 0,
    ITF_NUM_CDC_DATA,
    ITF_NUM_TOTAL
};

enum {
    STRID_LANGID = 0,
    STRID_MANUFACTURER,
    STRID_PRODUCT,
    STRID_SERIAL,
    STRID_CDC
};

static const tusb_desc_device_t device_descriptor = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0200,
    // IAD class triple, required for a composite-style CDC function
    .bDeviceClass       = TUSB_CLASS_MISC,
    .bDeviceSubClass    = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol    = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor           = RTSCE_USB_VID,
    .idProduct          = RTSCE_USB_PID,
    .bcdDevice          = 0x0100,
    .iManufacturer      = STRID_MANUFACTURER,
    .iProduct           = STRID_PRODUCT,
    .iSerialNumber      = STRID_SERIAL,
    .bNumConfigurations = 1
};

#define CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN)

static const uint8_t configuration_descriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, CONFIG_TOTAL_LEN, 0x00, 100),
    TUD_CDC_DESCRIPTOR(ITF_NUM_CDC, STRID_CDC, EPNUM_CDC_NOTIF, 8, EPNUM_CDC_OUT, EPNUM_CDC_IN, 64)
};

static const char *const strings[] = {
    [STRID_MANUFACTURER] = "RealTime CNC",
    [STRID_PRODUCT]      = "RTS-CE",
    [STRID_SERIAL]       = NULL,    // generated from the MCU unique ID
    [STRID_CDC]          = "RTS-CE console"
};

uint8_t const *tud_descriptor_device_cb (void)
{
    return (uint8_t const *)&device_descriptor;
}

uint8_t const *tud_descriptor_configuration_cb (uint8_t index)
{
    (void)index;

    return configuration_descriptor;
}

uint16_t const *tud_descriptor_string_cb (uint8_t index, uint16_t langid)
{
    static uint16_t desc[1 + 32];
    uint_fast8_t len = 0;

    (void)langid;

    if(index == STRID_LANGID) {
        desc[1] = 0x0409;   // English (United States)
        len = 1;
    } else if(index == STRID_SERIAL) {
        // 96-bit unique device ID as 24 hex digits
        static const char hex[] = "0123456789ABCDEF";
        const uint32_t *uid = (const uint32_t *)UID_BASE;
        for(uint_fast8_t w = 0; w < 3; w++) {
            uint32_t v = uid[w];
            for(uint_fast8_t n = 0; n < 8; n++) {
                desc[1 + len++] = hex[v >> 28];
                v <<= 4;
            }
        }
    } else if(index < sizeof(strings) / sizeof(strings[0]) && strings[index]) {
        const char *s = strings[index];
        while(*s && len < 32)
            desc[1 + len++] = (uint8_t)*s++;
    } else
        return NULL;

    desc[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * len + 2));

    return desc;
}
