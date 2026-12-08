/*
  eeprom_rts.c - keeps RTS-CE settings in their own region of the shared 24CW1280 EEPROM.

  Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.

  The RTS-1/RTS-2 carry one 16 KB 24CW1280 EEPROM (I2C address 0x50, 32-byte pages). The RTS
  firmware keeps its data in 0x0000-0x1FFF; RTS-CE must never write there, so a board can go back
  to the RTS firmware with its settings intact.

  grblHAL's EEPROM plugin (plugins/eeprom, unmodified) is built with EEPROM_ENABLE=32. That mode
  uses 2-byte word addresses and 32-byte page writes, which match the 24CW1280, and a 4 KB
  address space. eeprom_rts_init() wraps the plugin's hal.nvs handlers so that grblHAL address N
  becomes EEPROM address RTSCE_NVS_BASE + N, and refuses anything outside RTSCE_NVS_SIZE:

    grblHAL NVS 0x0000-0x0FFF  ->  EEPROM 0x2000-0x2FFF   (0x3000-0x3FFF left free)

  Page alignment is preserved because RTSCE_NVS_BASE is a multiple of the page size.
*/

#include "driver.h"
#include "grbl/hal.h"
#include "grbl/nvs.h"

#include "eeprom_rts.h"

#if EEPROM_ENABLE

#if EEPROM_ENABLE != 32
#error "RTS-CE uses the EEPROM plugin with EEPROM_ENABLE=32 (32-byte pages, 4 KB); see eeprom_rts.c"
#endif

#if (RTSCE_NVS_BASE % 32) != 0
#error "RTSCE_NVS_BASE must be page aligned"
#endif

static nvs_io_t plugin;     // the EEPROM plugin's handlers, called with physical addresses

static inline bool in_region (uint32_t addr, uint32_t size)
{
    return addr < RTSCE_NVS_SIZE && size <= RTSCE_NVS_SIZE - addr;
}

static uint8_t rts_get_byte (uint32_t addr)
{
    return in_region(addr, 1) ? plugin.get_byte(RTSCE_NVS_BASE + addr) : 0xFF;
}

static void rts_put_byte (uint32_t addr, uint8_t new_value)
{
    if(in_region(addr, 1))
        plugin.put_byte(RTSCE_NVS_BASE + addr, new_value);
}

static bool rts_memcpy_to_nvs (uint32_t dest, uint8_t *source, uint32_t size, bool with_checksum)
{
    if(!in_region(dest, size + (with_checksum ? NVS_CRC_BYTES : 0)))
        return false;

    return plugin.memcpy_to_nvs(RTSCE_NVS_BASE + dest, source, size, with_checksum);
}

static bool rts_memcpy_from_nvs (uint8_t *dest, uint32_t source, uint32_t size, bool with_checksum)
{
    if(!in_region(source, size + (with_checksum ? NVS_CRC_BYTES : 0)))
        return false;

    return plugin.memcpy_from_nvs(dest, RTSCE_NVS_BASE + source, size, with_checksum);
}

// Call after the driver has run the EEPROM plugin's i2c_eeprom_init(), before settings are read.
bool eeprom_rts_init (void)
{
    if(hal.nvs.type != NVS_EEPROM || !hal.nvs.get_byte || !hal.nvs.memcpy_to_nvs)
        return false;   // no EEPROM found: grblHAL has already raised Alarm_NVS_Failed

    plugin = hal.nvs;

    hal.nvs.size_max = RTSCE_NVS_SIZE;
    hal.nvs.get_byte = rts_get_byte;
    hal.nvs.put_byte = rts_put_byte;
    hal.nvs.memcpy_to_nvs = rts_memcpy_to_nvs;
    hal.nvs.memcpy_from_nvs = rts_memcpy_from_nvs;

    return true;
}

#endif
