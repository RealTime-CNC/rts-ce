/*
  eeprom_rts.h - RTS-CE region of the shared 24CW1280 EEPROM; see eeprom_rts.c.

  Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.
*/

#ifndef EEPROM_RTS_H_
#define EEPROM_RTS_H_

#include <stdbool.h>

#define RTSCE_NVS_BASE  0x2000UL    // first EEPROM byte RTS-CE may use (RTS stock firmware: 0x0000-0x1FFF)
#define RTSCE_NVS_SIZE  0x1000UL    // grblHAL NVS size (EEPROM_ENABLE=32 address space)

bool eeprom_rts_init (void);

#endif
