/*
  rts_io.h - RTS-1/RTS-2 expander I/O and motor supply monitor; see rts_io.c.

  Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.
*/

#ifndef RTS_IO_H_
#define RTS_IO_H_

#include <stdbool.h>

void rts_io_init (void);    // call from board_init(), after the board check passed
bool rts_io_vm_ok (void);   // motor supply in range
void rts_io_report (void);  // $RTS diagnostics line
void rts_io_spindle_out (bool on); // on/off spindle (OUT0)

#endif
