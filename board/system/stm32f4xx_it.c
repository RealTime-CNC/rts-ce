/*
  stm32f4xx_it.c - Cortex-M4 core exception handlers. Written for RTS-CE.

  Peripheral interrupt handlers live with the code that owns the peripheral (grblHAL driver,
  RTS-CE board code, TinyUSB glue). Fault handlers stop in a loop so a debugger can inspect state.

  Part of RTS-CE, a grblHAL-based firmware for the RealTime CNC RTS-1 controller.

  Copyright (c) 2026 RealTime CNC

  RTS-CE is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  RTS-CE is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with RTS-CE. If not, see <https://www.gnu.org/licenses/>.
*/

#include "main.h"
#include "stm32f4xx_it.h"
#include "driver.h"

static void fault_stop (void)
{
    __disable_irq();
    for(;;)
        __NOP();
}

void NMI_Handler (void)        { fault_stop(); }
void HardFault_Handler (void)  { fault_stop(); }
void MemManage_Handler (void)  { fault_stop(); }
void BusFault_Handler (void)   { fault_stop(); }
void UsageFault_Handler (void) { fault_stop(); }

void SVC_Handler (void) {}
void DebugMon_Handler (void) {}
void PendSV_Handler (void) {}

// DWT cycle counter value sampled at the most recent tick. The grblHAL driver reads it together
// with uwTick to compute microseconds elapsed since boot (getElapsedMicros in driver.c).
__IO uint32_t cycle_count = 0;

// 1 ms system tick: samples the cycle counter, then advances the HAL time base and grblHAL's
// millisecond tick.
void SysTick_Handler (void)
{
    cycle_count = DWT->CYCCNT;
    HAL_IncTick();
    Driver_IncTick();
}
