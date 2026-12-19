/*****************************************************************************/
/*                                                                           */
/*                                coptnarrow.h                               */
/*                                                                           */
/*      Byte-wide arithmetic, zero page pointers, inline longs, branches     */
/*                                                                           */
/*                                                                           */
/*                                                                           */
/* lynxcc addition, see design/LYNX_LLVMMOS_GAP_DESIGN.md section 17.        */
/*                                                                           */
/* This software is provided 'as-is', without any expressed or implied       */
/* warranty.  In no event will the authors be held liable for any damages    */
/* arising from the use of this software.                                    */
/*                                                                           */
/*****************************************************************************/



#ifndef COPTNARROW_H
#define COPTNARROW_H



/* cc65 */
#include "codeseg.h"



/*****************************************************************************/
/*                                   Code                                    */
/*****************************************************************************/



unsigned OptNarrowX (CodeSeg* S);
/* N1: incaxN/decaxN/mulaxN whose result high byte is unused become 8-bit
** inline code.
*/



unsigned OptPtrPostInc (CodeSeg* S);
/* N2: p++ / p-- on a zero page pointer used through regsave: use the pointer
** itself and step it after its last use.
*/

unsigned OptPtrAlias (CodeSeg* S);
/* N2: a copy of a zero page pointer into ptr1/ptr2 used only as a pointer:
** use the original.
*/



unsigned OptLongOps (CodeSeg* S);
/* N3: inline long add/sub/and/or/xor with a static or zero page left
** operand, and laddeq/lsubeq on such a variable.
*/



unsigned OptBoolBranch (CodeSeg* S);
/* N4: copy the test of a merged 0/1 compare result in front of the jump to
** the merge point, so that OptBoolTrans can branch on the compare flags.
*/



unsigned OptCarryBranch (CodeSeg* S);
/* N4: lda #0 / rol a [/ eor #1] / beq: branch on the carry instead. */



/* End of coptnarrow.h */

#endif
