/*
  test_crc.c - host-side tests for grblHAL's grbl/crc.c. Part of RTS-CE. Copyright (c) 2026 RealTime CNC.
  GPLv3-or-later; see COPYING.
  Build and run on the host:  cc -I. -o /tmp/test_crc tests/test_crc.c grbl/crc.c && /tmp/test_crc
*/
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "grbl/crc.h"

static int fails = 0;
#define CHECK(name, got, want) do { unsigned g = (got), w = (want); \
    printf("%-40s got 0x%04X want 0x%04X %s\n", name, g, w, g == w ? "ok" : "FAIL"); \
    if(g != w) fails++; } while(0)

int main (void)
{
    const uint8_t check[] = "123456789";
    // CRC-16/MODBUS catalogue check value.
    CHECK("modbus_crc16x(\"123456789\")", modbus_crc16x(check, 9), 0x4B37);
    // Empty input returns the preset.
    CHECK("modbus_crc16x(empty)", modbus_crc16x(check, 0), 0xFFFF);
    // Modbus "read holding registers" request 01 03 00 00 00 0A -> CRC bytes C5 CD on the wire.
    const uint8_t req[] = { 0x01, 0x03, 0x00, 0x00, 0x00, 0x0A };
    CHECK("modbus_crc16x(01 03 00 00 00 0A)", modbus_crc16x(req, sizeof(req)), 0xCDC5);
    // grbl_crc8: rotate-left-then-add, worked by hand: 0x01 -> 0x01, 0x02 -> 0x04, 0x03 -> 0x0B.
    const uint8_t s[] = { 0x01, 0x02, 0x03 };
    CHECK("grbl_crc8(01 02 03)", grbl_crc8(s, 3), 0x0B);
    // Rotation carries bit 7 into bit 0: 0x80 -> 0x80, then rotate (0x01) + 0x00 = 0x01.
    const uint8_t r[] = { 0x80, 0x00 };
    CHECK("grbl_crc8(80 00)", grbl_crc8(r, 2), 0x01);
    return fails ? 1 : 0;
}
