/*****************************************************************************/
/*                                                                           */
/*                                coptinline.h                               */
/*                                                                           */
/*      Byte multiplies, repeated element addresses, in-place shifts,        */
/*                  counters and compares without helpers                    */
/*                                                                           */
/*                                                                           */
/* lynxcc addition, see design/LYNX_LLVMMOS_GAP_DESIGN.md section 18.        */
/*                                                                           */
/* This software is provided 'as-is', without any expressed or implied       */
/* warranty.  In no event will the authors be held liable for any damages    */
/* arising from the use of this software.                                    */
/*                                                                           */
/*****************************************************************************/



#ifndef COPTINLINE_H
#define COPTINLINE_H



/* cc65 */
#include "codeseg.h"



/*****************************************************************************/
/*                                   Code                                    */
/*****************************************************************************/



int CarryLive (CodeSeg* S, unsigned I);
/* Like CUsedAt (coptnarrow.h), but calls and returns do not use the carry.
** Also used by coptloop.c.
*/

int NZLive (CodeSeg* S, unsigned I);
/* Like NZUsedAt, but calls and returns do not use the flags. Also used by
** coptloop.c.
*/

unsigned OptMulByte (CodeSeg* S);
/* S1: x * byte through pusha0/pushax + tosmula0 becomes mula0y/mulaxy, or
** inline shift-and-add code for a constant if --codesize allows.
*/


unsigned OptAddrReuse (CodeSeg* S);
/* S1: a second identical "index * size + array" computation into ptr1 in
** the same straight-line code, with ptr1 and the index unchanged, is
** removed.
*/


unsigned OptShiftInPlace (CodeSeg* S);
/* S3: lda v / ldx v+1 / jsr aslaxN, shraxN, asraxN with v written again
** before it is read: shift v in place.
*/

unsigned OptNoOpByte (CodeSeg* S);
/* S3: lda #0 / eor v (ora v) / sta v leaves v unchanged: removed. */


unsigned OptPostDecTest (CodeSeg* S);
/* S4: "while (n--)" on a 16-bit variable: decrement in place and test the
** new value for $FFFF instead of saving the old one in regsave.
*/


unsigned OptCarrySign (CodeSeg* S);
/* S5: the high byte of "c - byte" computed into X only to test its sign:
** branch on the carry of the low byte instead.
*/


unsigned OptLongConst (CodeSeg* S);
/* S2: long add/sub/and/or/xor with a constant through pusheax and the
** tos..eax helper: done on EAX in place.
*/

unsigned OptLongAddByte (CodeSeg* S);
/* S2: long plus a zero-extended byte through pusheax/axulong/tosaddeax:
** added to EAX in place.
*/


unsigned OptLongMulByte (CodeSeg* S);
/* S2: long times a byte through pusheax/tosmul0ax: ldy op / jsr muleaxy. */



/* End of coptinline.h */

#endif
