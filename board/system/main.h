/*
  main.h - common HAL includes and the error handler prototype expected by the grblHAL
  STM32F4xx driver. Written for RTS-CE.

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

#ifndef RTSCE_MAIN_H
#define RTSCE_MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f4xx_hal.h"
#include "stm32f4xx_ll_rcc.h"

void Error_Handler (void);

#ifdef __cplusplus
}
#endif

#endif // RTSCE_MAIN_H
