/*
  stm32f4xx_hal_msp.c - global HAL MCU support init. Written for RTS-CE.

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

// Called by HAL_Init(). Peripheral-specific MSP setup is done by the code that owns each peripheral.
void HAL_MspInit (void)
{
    // If a bootloader or debugger left its own PLL setup driving SYSCLK, HAL_RCC_OscConfig()
    // would refuse to reprogram a PLL that is in use, so drop back to the reset clock state (HSI) first
    // and let the driver's SystemClock_Config() set up the PLL again.
    if(__HAL_RCC_GET_SYSCLK_SOURCE() != RCC_SYSCLKSOURCE_STATUS_HSI)
        HAL_RCC_DeInit();

    __HAL_RCC_SYSCFG_CLK_ENABLE();
    __HAL_RCC_PWR_CLK_ENABLE();

    // 2 bits pre-emption priority, 2 bits sub-priority, as the grblHAL driver's interrupt
    // priority assignments expect.
    HAL_NVIC_SetPriorityGrouping(NVIC_PRIORITYGROUP_2);
}
