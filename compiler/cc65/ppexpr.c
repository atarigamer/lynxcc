/*****************************************************************************/
/*                                                                           */
/*                                  ppexpr.c                                 */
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



/* cc65 */
#include "datatype.h"
#include "error.h"
#include "expr.h"
#include "exprdesc.h"
#include "scanner.h"
#include "ppexpr.h"



/*****************************************************************************/
/*                                    Data                                   */
/*****************************************************************************/



/* A value. Only the low 32 bits of Val are used. */
typedef struct PPValue PPValue;
struct PPValue {
    unsigned long   Val;
    int             IsUnsigned;
};

/* Mask for the bits of a value and its sign bit */
#define VAL_MASK        0xFFFFFFFFUL
#define VAL_SIGN        0x80000000UL

/* Set after an error, so there is just one message for an expression */
static int Failed;



/*****************************************************************************/
/*                                  Forwards                                 */
/*****************************************************************************/



static void Conditional (PPValue* V, int Eval);
/* Parse a complete expression. If Eval is false, the value isn't used, and an
** operation that cannot be calculated is no error.
*/



/*****************************************************************************/
/*                                    Code                                   */
/*****************************************************************************/



static void ExprError (const char* Msg)
/* Print an error message if this is the first error */
{
    if (!Failed) {
        PPError ("%s", Msg);
        Failed = 1;
    }
}



static int IsNegative (const PPValue* V)
/* Return true if this is a signed value below zero */
{
    return !V->IsUnsigned && (V->Val & VAL_SIGN) != 0;
}



static unsigned long Magnitude (const PPValue* V)
/* Return the absolute value */
{
    return IsNegative (V)? (0 - V->Val) & VAL_MASK : V->Val;
}



static void SetValue (PPValue* V, unsigned long Val, int IsUnsigned)
/* Set value and type */
{
    V->Val        = Val & VAL_MASK;
    V->IsUnsigned = IsUnsigned;
}



static void Primary (PPValue* V, int Eval)
/* Parse a number, a name, an expression in parentheses or a unary operator */
{
    token_t Tok = CurTok.Tok;

    SetValue (V, 0, 0);
    switch (Tok) {

        case TOK_ICONST:
        case TOK_CCONST:
            SetValue (V, (unsigned long) CurTok.IVal, IsSignUnsigned (CurTok.Type));
            NextToken ();
            break;

        case TOK_IDENT:
            /* A name that is no macro is zero */
            NextToken ();
            break;

        case TOK_PLUS:
        case TOK_MINUS:
        case TOK_COMP:
        case TOK_BOOL_NOT:
            NextToken ();
            Primary (V, Eval);
            if (Tok == TOK_MINUS) {
                SetValue (V, 0 - V->Val, V->IsUnsigned);
            } else if (Tok == TOK_COMP) {
                SetValue (V, ~V->Val, V->IsUnsigned);
            } else if (Tok == TOK_BOOL_NOT) {
                SetValue (V, V->Val == 0, 0);
            }
            break;

        case TOK_LPAREN:
            if (!TokIsType (&NextTok) && !TokIsTypeQual (&NextTok)) {
                NextToken ();
                Conditional (V, Eval);
                if (CurTok.Tok == TOK_RPAREN) {
                    NextToken ();
                } else {
                    ExprError ("')' expected");
                }
                break;
            }
            /* FALLTHROUGH */

        case TOK_SIZEOF:
            /* A cast or sizeof isn't possible in standard C, but the compiler
            ** has always accepted them here.
            */
            {
                ExprDesc Expr;
                ConstAbsIntExpr (hie10, &Expr);
                SetValue (V, (unsigned long) Expr.IVal, 0);
            }
            break;

        default:
            ExprError ("Preprocessor expression expected");
            break;
    }
}



static unsigned Precedence (token_t Tok)
/* Return the precedence of a binary operator, or zero if it is none */
{
    switch (Tok) {
        case TOK_MUL:
        case TOK_DIV:
        case TOK_MOD:       return 10;
        case TOK_PLUS:
        case TOK_MINUS:     return 9;
        case TOK_SHL:
        case TOK_SHR:       return 8;
        case TOK_LT:
        case TOK_LE:
        case TOK_GT:
        case TOK_GE:        return 7;
        case TOK_EQ:
        case TOK_NE:        return 6;
        case TOK_AND:       return 5;
        case TOK_XOR:       return 4;
        case TOK_OR:        return 3;
        case TOK_BOOL_AND:  return 2;
        case TOK_BOOL_OR:   return 1;
        default:            return 0;
    }
}



static void Shift (PPValue* L, const PPValue* R, int Left)
/* Shift L. A negative count shifts into the other direction. */
{
    unsigned long Count = Magnitude (R);
    int           Fill  = IsNegative (L);

    if (IsNegative (R)) {
        Left = !Left;
    }
    if (Left) {
        SetValue (L, (Count < 32)? L->Val << Count : 0, L->IsUnsigned);
    } else if (Count >= 32) {
        SetValue (L, Fill? VAL_MASK : 0, L->IsUnsigned);
    } else if (Fill) {
        SetValue (L, ~((~L->Val & VAL_MASK) >> Count), 0);
    } else {
        SetValue (L, L->Val >> Count, L->IsUnsigned);
    }
}



static void Divide (PPValue* L, const PPValue* R, int WantQuot, int Eval)
/* Divide L by R and return the quotient or the remainder in L */
{
    int           IsUnsigned = (L->IsUnsigned || R->IsUnsigned);
    int           LNeg       = !IsUnsigned && IsNegative (L);
    int           RNeg       = !IsUnsigned && IsNegative (R);
    unsigned long LVal       = LNeg? Magnitude (L) : L->Val;
    unsigned long RVal       = RNeg? Magnitude (R) : R->Val;
    unsigned long Val;

    if (RVal == 0) {
        if (Eval) {
            ExprError ("Division by zero");
        }
        SetValue (L, 0, IsUnsigned);
        return;
    }
    if (WantQuot) {
        Val = LVal / RVal;
        if (LNeg != RNeg) {
            Val = 0 - Val;
        }
    } else {
        Val = LVal % RVal;
        if (LNeg) {
            Val = 0 - Val;
        }
    }
    SetValue (L, Val, IsUnsigned);
}



static int IsLess (const PPValue* L, const PPValue* R)
/* Return true if L < R */
{
    /* With the sign bit inverted, signed values have the order of unsigned */
    unsigned long Flip = (L->IsUnsigned || R->IsUnsigned)? 0 : VAL_SIGN;
    return (L->Val ^ Flip) < (R->Val ^ Flip);
}



static void Binary (PPValue* L, unsigned MinPrec, int Eval)
/* Parse binary operators with a precedence of at least MinPrec */
{
    unsigned Prec;

    Primary (L, Eval);
    while (!Failed && (Prec = Precedence (CurTok.Tok)) >= MinPrec && Prec > 0) {

        PPValue R;
        int     IsUnsigned;

        /* The right side of && and || isn't evaluated if the left side is
        ** sufficient.
        */
        token_t Tok       = CurTok.Tok;
        int     EvalRight = Eval;
        if ((Tok == TOK_BOOL_AND && L->Val == 0) || (Tok == TOK_BOOL_OR && L->Val != 0)) {
            EvalRight = 0;
        }

        NextToken ();
        Binary (&R, Prec + 1, EvalRight);
        IsUnsigned = (L->IsUnsigned || R.IsUnsigned);

        switch (Tok) {
            case TOK_MUL:       SetValue (L, L->Val * R.Val, IsUnsigned);           break;
            case TOK_DIV:       Divide (L, &R, 1, Eval);                            break;
            case TOK_MOD:       Divide (L, &R, 0, Eval);                            break;
            case TOK_PLUS:      SetValue (L, L->Val + R.Val, IsUnsigned);           break;
            case TOK_MINUS:     SetValue (L, L->Val - R.Val, IsUnsigned);           break;
            case TOK_SHL:       Shift (L, &R, 1);                                   break;
            case TOK_SHR:       Shift (L, &R, 0);                                   break;
            case TOK_LT:        SetValue (L, IsLess (L, &R), 0);                    break;
            case TOK_LE:        SetValue (L, !IsLess (&R, L), 0);                   break;
            case TOK_GT:        SetValue (L, IsLess (&R, L), 0);                    break;
            case TOK_GE:        SetValue (L, !IsLess (L, &R), 0);                   break;
            case TOK_EQ:        SetValue (L, L->Val == R.Val, 0);                   break;
            case TOK_NE:        SetValue (L, L->Val != R.Val, 0);                   break;
            case TOK_AND:       SetValue (L, L->Val & R.Val, IsUnsigned);           break;
            case TOK_XOR:       SetValue (L, L->Val ^ R.Val, IsUnsigned);           break;
            case TOK_OR:        SetValue (L, L->Val | R.Val, IsUnsigned);           break;
            case TOK_BOOL_AND:  SetValue (L, L->Val != 0 && R.Val != 0, 0);         break;
            case TOK_BOOL_OR:   SetValue (L, L->Val != 0 || R.Val != 0, 0);         break;
            default:            break;
        }
    }
}



static void Conditional (PPValue* V, int Eval)
/* Parse a complete expression. If Eval is false, the value isn't used, and an
** operation that cannot be calculated is no error.
*/
{
    Binary (V, 1, Eval);
    if (!Failed && CurTok.Tok == TOK_QUEST) {

        PPValue V2, V3;
        int     Cond = (V->Val != 0);

        NextToken ();
        Conditional (&V2, Eval && Cond);
        if (CurTok.Tok != TOK_COLON) {
            ExprError ("':' expected");
            return;
        }
        NextToken ();
        Conditional (&V3, Eval && !Cond);
        SetValue (V, Cond? V2.Val : V3.Val, V2.IsUnsigned || V3.IsUnsigned);
    }
}



long PPExpression (void)
/* Evaluate the expression of an #if or #elif directive. CurTok and NextTok must
** have been read from the line, and a semicolon marks its end. All values have
** 32 bits, like a long. Return the value, or zero after an error.
*/
{
    PPValue V;

    Failed = 0;
    Conditional (&V, 1);
    if (CurTok.Tok != TOK_SEMI) {
        ExprError ("Unexpected text in a preprocessor expression");
    }
    if (Failed) {
        return 0;
    }
    return IsNegative (&V)? -(long) (VAL_MASK - V.Val) - 1 : (long) V.Val;
}
