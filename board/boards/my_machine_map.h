// my_machine_map.h - shim: the grblHAL STM32F4xx driver includes "boards/my_machine_map.h" when
// BOARD_MY_MACHINE is defined. RTS-CE puts board/ ahead of driver/ on the include path, so this
// file selects the RTS board map (RTS_BOARD=1 or 2, set by the build) without modifying the driver.
// Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.
#if RTS_BOARD == 1
#include "rts1_map.h"
#elif RTS_BOARD == 2
#include "rts2_map.h"
#else
#error "Set RTS_BOARD to 1 (RTS-1) or 2 (RTS-2)"
#endif
