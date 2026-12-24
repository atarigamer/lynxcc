/*****************************************************************************/
/*                                                                           */
/*                                  ppexpr.h                                 */
/*                                                                           */
/*                        Expressions in #if and #elif                       */
/*                                                                           */
/*                                                                           */
/*                                                                           */
/* lynxcc addition.                                                          */
/*                                                                           */
/* This software is provided 'as-is', without any expressed or implied       */
/* warranty.  In no event will the authors be held liable for any damages    */
/* arising from the use of this software.                                    */
/*                                                                           */
/*****************************************************************************/



#ifndef PPEXPR_H
#define PPEXPR_H



/*****************************************************************************/
/*                                    Code                                   */
/*****************************************************************************/



long PPExpression (void);
/* Evaluate the expression of an #if or #elif directive. CurTok and NextTok must
** have been read from the line, and a semicolon marks its end. All values have
** 32 bits, like a long. Return the value, or zero after an error.
*/



/* End of ppexpr.h */

#endif
