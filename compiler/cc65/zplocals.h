/*****************************************************************************/
/*                                                                           */
/*                                zplocals.h                                 */
/*                                                                           */
/*            Promotion of auto locals into a zero page pool (G3)            */
/*                                                                           */
/* lynxcc addition, see design/LYNX_LLVMMOS_GAP_DESIGN.md section 6.         */
/*                                                                           */
/*****************************************************************************/



#ifndef ZPLOCALS_H
#define ZPLOCALS_H



#include "datatype.h"



void ZpL_ScanBody (void);
/* Called with CurTok at the opening brace of a function body: read the body
** ahead and record which names are used and which are address-taken.
*/

void ZpL_Done (void);
/* Forget the scan results of the current function */

int ZpL_UsesName (const char* Name);
/* Return true if Name occurs in the scanned body */

int ZpL_IsCandidate (const char* Name, const Type* T, int IsParam);
/* Return true if the auto variable or parameter Name of type T should be
** promoted into the zero page pool.
*/



/* End of zplocals.h */

#endif
