/* SPDX-License-Identifier: MPL-2.0
**
** This Source Code Form is subject to the terms of the Mozilla Public License,
** v. 2.0. If a copy of the MPL was not distributed with this file, You can
** obtain one at https://mozilla.org/MPL/2.0/.
**
** Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
*/

/*
** Shared header for the code-quality benchmarks (tests/bench, see
** design/LYNX_LLVMMOS_GAP_DESIGN.md). Each program defines
**
**     u32 bench (void);
**
** which reads its inputs from volatile globals (so no compiler can fold the
** work away at compile time) and returns a checksum. The same source builds
** with lynxcc (cc65) and with llvm-mos; both have a 16-bit int, so the
** fixed-width typedefs below mean the same thing on both and the checksums
** must agree.
*/

#ifndef BENCH_H
#define BENCH_H

typedef unsigned char  u8;
typedef signed   char  i8;
typedef unsigned int   u16;
typedef signed   int   i16;
typedef unsigned long  u32;
typedef signed   long  i32;

#ifdef __clang__
#define NOINLINE __attribute__((noinline))
#else
#define NOINLINE
#endif

u32 bench (void);

#endif
