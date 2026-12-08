/*
  stm32f4xx_it.h - Cortex-M4 exception handler prototypes. Written for RTS-CE.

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

#ifndef RTSCE_STM32F4XX_IT_H
#define RTSCE_STM32F4XX_IT_H

void NMI_Handler (void);
void HardFault_Handler (void);
void MemManage_Handler (void);
void BusFault_Handler (void);
void UsageFault_Handler (void);
void SVC_Handler (void);
void DebugMon_Handler (void);
void PendSV_Handler (void);
void SysTick_Handler (void);

#endif // RTSCE_STM32F4XX_IT_H
