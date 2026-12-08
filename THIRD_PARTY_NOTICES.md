# Third-party notices

RTS-CE as a whole is distributed under the GNU General Public License v3 or later
([COPYING](COPYING)). It includes the following components, each under its own licence. The full
licence texts are kept with each component at the paths given.

| Component | Path | Licence | Licence text |
|---|---|---|---|
| grblHAL core | `grbl/` | GPL-3.0-or-later. `strutils.h` BSD-3-Clause; `utf8.c` includes an MIT-licensed function; `crc.c` `modbus_crc16x()` is from the FreeModbus library, BSD-3-Clause, (c) 2006 Christian Walter. | `grbl/COPYING`, file headers |
| grblHAL STM32F4xx driver (trimmed) | `driver/` | GPL-3.0-or-later | `driver/COPYING` (upstream notices file, unmodified; it also lists ST USB files that RTS-CE removed) |
| grblHAL plugins: spindle, EEPROM | `plugins/` | GPL-3.0-or-later | `plugins/*/COPYING` |
| STM32F4xx HAL and LL drivers, `system_stm32f4xx.c`, startup file, `stm32f4xx_hal_conf.h`, `syscalls.c`, `sysmem.c` | `driver/Drivers/STM32F4xx_HAL_Driver/`, `driver/Src/`, `driver/Startup/`, `driver/Inc/` | BSD-3-Clause, (c) STMicroelectronics | `driver/Drivers/STM32F4xx_HAL_Driver/LICENSE.txt`, file headers |
| CMSIS Core | `driver/Drivers/CMSIS/Include/` | Apache-2.0, (c) Arm Limited | `driver/Drivers/CMSIS/LICENSE.txt` |
| CMSIS Device STM32F4xx | `driver/Drivers/CMSIS/Device/ST/STM32F4xx/` | Apache-2.0, (c) STMicroelectronics | `driver/Drivers/CMSIS/Device/ST/STM32F4xx/LICENSE.txt` |
| TinyUSB | `third_party/tinyusb/` | MIT, (c) hathach (tinyusb.org) and contributors | `third_party/tinyusb/LICENSE`, file headers. Linked: `tusb.c`, `common/tusb_fifo.c`, `device/usbd.c`, `class/cdc/cdc_device.c`, `portable/synopsys/dwc2/dcd_dwc2.c`, `dwc2_common.c`. |
| newlib-nano (libc, libm) | Arm GNU Toolchain | BSD-style and other permissive licences | The toolchain's licence file (`license.txt`, which includes the newlib and libgloss licences); binary releases include it as `TOOLCHAIN-LICENSES.txt` |
| libgcc | Arm GNU Toolchain | GPL-3.0 with GCC Runtime Library Exception 3.1 | Toolchain licence files |

**Not included in RTS-CE**: ST USB Device Library and the CubeMX USB and
application skeleton files (SLA0044), lwIP, FatFs, the WIZnet driver and `grbl/ngc_expr.c` (not built).
