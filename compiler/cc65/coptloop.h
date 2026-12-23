/*****************************************************************************/
/*                                                                           */
/*                                coptloop.h                                 */
/*                                                                           */
/*        Loop conditions at the bottom, redundant high byte compares        */
/*                             and long extensions                           */
/*                                                                           */
/*                                                                           */
/* lynxcc addition, see design/LYNX_LLVMMOS_GAP_DESIGN.md section 19.        */
/*                                                                           */
/* This software is provided 'as-is', without any expressed or implied       */
/* warranty.  In no event will the authors be held liable for any damages    */
/* arising from the use of this software.                                    */
/*                                                                           */
/*****************************************************************************/



#ifndef COPTLOOP_H
#define COPTLOOP_H



/* cc65 */
#include "codeseg.h"



/*****************************************************************************/
/*                                   Code                                    */
/*****************************************************************************/



unsigned OptLoopRotate (CodeSeg* S);
/* S6: a jump back to a short loop condition becomes a copy of the condition
** with the branch inverted.
*/

unsigned OptCmpZeroHigh (CodeSeg* S);
/* "txa (or lda #0) / sbc #0 / bcc (bcs)" with X zero leaves the carry of the
** byte compare in front unchanged: branch on that.
*/

unsigned OptReloadLocal (CodeSeg* S);
/* A zero page local that is loaded into A again behind a compare and branch,
** with A unchanged: the second load goes.
*/

unsigned OptLongExtend (CodeSeg* S);
/* "jsr along / jsr axlong" extends the sign twice: the second call goes. */



/* End of coptloop.h */

#endif
