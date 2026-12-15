/* SPDX-License-Identifier: MPL-2.0
** sim65 helpers for test drivers (test-only). See simcrt0.s.
*/
#ifndef SIM_H
#define SIM_H
int __fastcall__ sim_write (int fd, const void* buf, unsigned n);
void __fastcall__ exit (int code);

/* sim65 cycle counter peripheral (upstream sim65 peripherals.h):
** write $FFC0 to latch, select counter 0 (clock cycles) at $FFC1, read the
** 64-bit value at $FFC2..; the low 32 bits are plenty for one test. */
#define SIM_LATCH   (*(volatile unsigned char*)0xFFC0)
#define SIM_SELECT  (*(volatile unsigned char*)0xFFC1)
#define SIM_VALUE   ((volatile unsigned char*)0xFFC2)
#endif
