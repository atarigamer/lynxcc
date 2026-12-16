/*****************************************************************************/
/*                                                                           */
/*                                zplocals.c                                 */
/*                                                                           */
/*            Promotion of auto locals into a zero page pool (G3)            */
/*                                                                           */
/*                                                                           */
/*                                                                           */
/* lynxcc addition, see design/LYNX_LLVMMOS_GAP_DESIGN.md section 6.         */
/*                                                                           */
/* This software is provided 'as-is', without any expressed or implied       */
/* warranty.  In no event will the authors be held liable for any damages    */
/* arising from the use of this software.                                    */
/*                                                                           */
/*****************************************************************************/



/* cc65 generates code in a single pass, so whether the address of a local
** is taken is normally known only after its code has been emitted. To decide
** before that, the body of each function is read ahead (preprocessed, then
** replayed to the scanner unchanged) and scanned for "&name". A local or
** parameter is promoted into the "zplocals" pool only if its name never
** follows a unary '&' anywhere in the body, and promotion is off for the
** whole function if the body contains inline assembly. The scan is by name
** and therefore conservative: a name that is address-taken in any scope is
** never promoted.
**
** Promoted variables are handled like register variables (callee saved,
** see locals.c and function.c), only their register offset is
** ZPLOC_BASE + the offset in the pool. Locals, also those of inner blocks,
** are saved together on the hardware stack (F_AllocZpLocal, F_SaveZpHw);
** see design section 13.
*/



#include <string.h>

/* common */
#include "chartype.h"
#include "coll.h"
#include "strbuf.h"
#include "xmalloc.h"

/* cc65 */
#include "codegen.h"
#include "datatype.h"
#include "global.h"
#include "input.h"
#include "scanner.h"
#include "zplocals.h"



/*****************************************************************************/
/*                                   Data                                    */
/*****************************************************************************/



typedef struct NameUse NameUse;
struct NameUse {
    unsigned    Count;          /* Occurrences in the body */
    unsigned    Weight;         /* Occurrences, those inside loops x LOOP_WEIGHT */
    int         AddrTaken;      /* Follows a unary '&' somewhere */
    char        Name[1];        /* Identifier, dynamically allocated */
};

static Collection Names     = STATIC_COLLECTION_INITIALIZER;
static int        ScanValid = 0;    /* Scan results apply to the function */

/* Identifier characters */
#define IdStart(C)      (IsAlpha (C) || (C) == '_')
#define IdChar(C)       (IsAlNum (C) || (C) == '_')

/* An occurrence inside a loop counts as this many outside */
#define LOOP_WEIGHT     8

/* Loop tracking. A loop is pending after "for"/"while" (header in parens
** follows) or "do", and covers its header and its body: a braced block or a
** single statement up to the next ';' (approximate for nested unbraced
** statements, which only undercounts).
*/
enum { LOOP_HEADER, LOOP_BODY_NEXT, LOOP_BRACE, LOOP_STMT };
typedef struct { int Kind; int Depth; int Paren; } LoopEntry;
#define MAX_LOOPS       32
static LoopEntry Loops[MAX_LOOPS];
static unsigned  LoopCount;
static unsigned  LoopOverflow;      /* Nesting past MAX_LOOPS */
static int       Paren;

/* Tokenizer state for the scan */
enum { PREV_OTHER, PREV_OPERAND };
static int      Depth;
static int      Prev;
static int      AmpPending;
static int      NoPromote;



/*****************************************************************************/
/*                                   Code                                    */
/*****************************************************************************/



static void FreeNames (void)
{
    unsigned I;
    for (I = 0; I < CollCount (&Names); ++I) {
        xfree (CollAtUnchecked (&Names, I));
    }
    CollDeleteAll (&Names);
}



static NameUse* FindName (const char* Name, unsigned Len, int Create)
{
    unsigned I;
    NameUse* N;
    for (I = 0; I < CollCount (&Names); ++I) {
        N = CollAtUnchecked (&Names, I);
        if (strncmp (N->Name, Name, Len) == 0 && N->Name[Len] == '\0') {
            return N;
        }
    }
    if (!Create) {
        return 0;
    }
    N = xmalloc (sizeof (NameUse) + Len);
    N->Count     = 0;
    N->Weight    = 0;
    N->AddrTaken = 0;
    memcpy (N->Name, Name, Len);
    N->Name[Len] = '\0';
    CollAppend (&Names, N);
    return N;
}



static int IsKeywordBeforeUnary (const char* Name, unsigned Len)
/* Return true for keywords after which a '&' is unary */
{
    static const char* const KW[] = {
        "return", "sizeof", "case", "else", "do", "_Pragma"
    };
    unsigned I;
    for (I = 0; I < sizeof (KW) / sizeof (KW[0]); ++I) {
        if (strlen (KW[I]) == Len && strncmp (KW[I], Name, Len) == 0) {
            return 1;
        }
    }
    return 0;
}



static void PushLoop (int Kind)
{
    if (LoopCount < MAX_LOOPS) {
        Loops[LoopCount].Kind  = Kind;
        Loops[LoopCount].Depth = Depth;
        Loops[LoopCount].Paren = Paren;
        ++LoopCount;
    } else {
        ++LoopOverflow;
    }
}



static void LoopBodyStarts (int C)
/* A token C follows a finished loop header (or "do"): start the body */
{
    LoopEntry* L = &Loops[LoopCount-1];
    if (C == '{') {
        /* Depth is already incremented */
        L->Kind  = LOOP_BRACE;
        L->Depth = Depth;
    } else {
        L->Kind  = LOOP_STMT;
    }
}



static void LoopToken (int C)
/* Update the loop stack for punctuator C, after Depth/Paren are updated */
{
    if (LoopCount == 0) {
        return;
    }
    if (Loops[LoopCount-1].Kind == LOOP_BODY_NEXT) {
        LoopBodyStarts (C);
        if (C != ';') {
            return;
        }
    }
    switch (C) {
        case ')':
            if (Loops[LoopCount-1].Kind == LOOP_HEADER &&
                Paren == Loops[LoopCount-1].Paren) {
                Loops[LoopCount-1].Kind = LOOP_BODY_NEXT;
            }
            break;
        case '}':
            while (LoopCount > 0 && Loops[LoopCount-1].Kind == LOOP_BRACE &&
                   Depth < Loops[LoopCount-1].Depth) {
                --LoopCount;
                /* A braced body may be the statement of an outer loop */
                while (LoopCount > 0 && Loops[LoopCount-1].Kind == LOOP_STMT &&
                       Loops[LoopCount-1].Depth == Depth) {
                    --LoopCount;
                }
            }
            break;
        case ';':
            while (LoopCount > 0 && Loops[LoopCount-1].Kind == LOOP_STMT &&
                   Loops[LoopCount-1].Depth == Depth &&
                   Loops[LoopCount-1].Paren == Paren) {
                --LoopCount;
            }
            break;
        default:
            break;
    }
}



static void Ident (const char* Name, unsigned Len)
/* Handle an identifier in the body */
{
    NameUse* N;

    /* An identifier may start the body of a loop */
    if (LoopCount > 0 && Loops[LoopCount-1].Kind == LOOP_BODY_NEXT) {
        LoopBodyStarts (0);
    }
    if ((Len == 3 && strncmp (Name, "for", 3) == 0) ||
        (Len == 5 && strncmp (Name, "while", 5) == 0)) {
        PushLoop (LOOP_HEADER);
    } else if (Len == 2 && strncmp (Name, "do", 2) == 0) {
        PushLoop (LOOP_BODY_NEXT);
    }

    if ((Len == 3 && strncmp (Name, "asm", 3) == 0) ||
        (Len == 7 && strncmp (Name, "__asm__", 7) == 0)) {
        /* Inline assembly may address locals on the C stack directly */
        NoPromote = 1;
    }

    N = FindName (Name, Len, 1);
    ++N->Count;
    N->Weight += (LoopCount > 0 || LoopOverflow > 0)? LOOP_WEIGHT : 1;
    if (AmpPending) {
        N->AddrTaken = 1;
        AmpPending   = 0;
    }
    Prev = IsKeywordBeforeUnary (Name, Len)? PREV_OTHER : PREV_OPERAND;
}



static void Amp (int Unary)
{
    if (Unary || Prev != PREV_OPERAND) {
        AmpPending = 1;
    }
    Prev = PREV_OTHER;
}



static void ScanText (const char* P, const char* End)
/* Scan preprocessed text, stop when the body's closing brace is reached */
{
    while (P < End && Depth > 0) {
        char C = *P;

        if (IsSpace (C)) {
            ++P;
        } else if (IdStart (C)) {
            const char* S = P;
            while (P < End && IdChar (*P)) {
                ++P;
            }
            Ident (S, (unsigned) (P - S));
        } else if (IsDigit (C) || (C == '.' && P + 1 < End && IsDigit (P[1]))) {
            /* pp-number */
            ++P;
            while (P < End && (IdChar (*P) || *P == '.' ||
                   ((*P == '+' || *P == '-') && strchr ("eEpP", P[-1]) != 0))) {
                ++P;
            }
            AmpPending = 0;
            Prev = PREV_OPERAND;
            if (LoopCount > 0 && Loops[LoopCount-1].Kind == LOOP_BODY_NEXT) {
                LoopBodyStarts (0);
            }
        } else if (C == '"' || C == '\'') {
            if (LoopCount > 0 && Loops[LoopCount-1].Kind == LOOP_BODY_NEXT) {
                LoopBodyStarts (0);
            }
            /* String or character literal */
            ++P;
            while (P < End && *P != C) {
                if (*P == '\\' && P + 1 < End) {
                    ++P;
                }
                ++P;
            }
            ++P;
            AmpPending = 0;
            Prev = PREV_OPERAND;
        } else if (C == '&') {
            if (P + 1 < End && (P[1] == '&' || P[1] == '=')) {
                /* && or &= */
                P += 2;
                AmpPending = 0;
                Prev = PREV_OTHER;
            } else {
                ++P;
                if (LoopCount > 0 && Loops[LoopCount-1].Kind == LOOP_BODY_NEXT) {
                    LoopBodyStarts (0);
                }
                Amp (0);
            }
        } else if (C == '(') {
            /* Keep a pending '&' alive: &(x) */
            ++P;
            Prev = PREV_OTHER;
            if (LoopCount > 0 && Loops[LoopCount-1].Kind == LOOP_BODY_NEXT) {
                LoopBodyStarts (C);
            }
            ++Paren;
        } else {
            if (C == '{') {
                ++Depth;
            } else if (C == '}') {
                --Depth;
            } else if (C == ')') {
                --Paren;
            }
            if (C == '{' || C == '}' || C == ')' || C == ';' ||
                (LoopCount > 0 && Loops[LoopCount-1].Kind == LOOP_BODY_NEXT)) {
                LoopToken (C);
            }
            ++P;
            AmpPending = 0;
            /* ')' may end a cast, so a following '&' counts as unary */
            Prev = (C == ']')? PREV_OPERAND : PREV_OTHER;
        }
    }
}



void ZpL_ScanBody (void)
/* Called with CurTok at the opening brace of a function body: read the body
** ahead and record which names are used and which are address-taken.
*/
{
    const StrBuf* L;

    FreeNames ();
    ScanValid = 0;
    if (ZpLocalsSize == 0 || !IS_Get (&EnableRegVars) || CurTok.Tok != TOK_LCURLY) {
        return;
    }

    Depth      = 1;
    Paren      = 0;
    LoopCount  = 0;
    LoopOverflow = 0;
    Prev       = PREV_OTHER;
    AmpPending = 0;
    NoPromote  = 0;

    /* The scanner has already read the token after the brace. A body that
    ** starts with a loop must see its keyword here, or nothing in that
    ** loop counts as used inside a loop (scopy: "{ while ((*d++ = *s++))").
    */
    switch (NextTok.Tok) {
        case TOK_LCURLY:    ++Depth;                        break;
        case TOK_RCURLY:    --Depth;                        break;
        case TOK_LPAREN:    ++Paren;                        break;
        case TOK_AND:       Amp (1);                        break;
        case TOK_ASM:       NoPromote = 1;                  break;
        case TOK_IDENT:     Ident (NextTok.Ident, strlen (NextTok.Ident)); break;
        case TOK_WHILE:     Ident ("while", 5);             break;
        case TOK_FOR:       Ident ("for", 3);               break;
        case TOK_DO:        Ident ("do", 2);                break;
        default:                                            break;
    }

    /* The rest of the current line */
    ScanText (SB_GetConstBuf (Line) + SB_GetIndex (Line),
              SB_GetConstBuf (Line) + SB_GetLen (Line));

    /* Following lines up to the closing brace */
    LookaheadBegin ();
    while (Depth > 0 && (L = LookaheadNext ()) != 0) {
        ScanText (SB_GetConstBuf (L), SB_GetConstBuf (L) + SB_GetLen (L));
    }
    LookaheadEnd ();

    ScanValid = (Depth == 0 && !NoPromote);
}



void ZpL_Done (void)
/* Forget the scan results of the current function */
{
    FreeNames ();
    ScanValid = 0;
}



int ZpL_UsesName (const char* Name)
/* Return true if Name occurs in the scanned body */
{
    return FindName (Name, strlen (Name), 0) != 0;
}



int ZpL_IsCandidate (const char* Name, const Type* T, int IsParam)
/* Return true if the auto variable or parameter Name of type T should be
** promoted into the zero page pool.
*/
{
    const NameUse* N;
    unsigned Size;

    if (!ScanValid) {
        return 0;
    }

    /* Scalars only: integers and pointers (not arrays), not volatile */
    if (!(IsClassInt (T) || IsTypePtr (T)) || IsQualVolatile (T)) {
        return 0;
    }
    Size = CheckedSizeOf (T);
    if (Size != 1 && Size != 2 && Size != 4) {
        return 0;
    }

    /* A long in zero page is read and written inline (about 12 bytes per
    ** access instead of 5 for a helper call on the C stack): faster, but
    ** larger. Keep longs on the C stack when code size is preferred.
    */
    if (Size == 4 && IS_Get (&CodeSizeFactor) < 100) {
        return 0;
    }

    N = FindName (Name, strlen (Name), 0);
    if (N == 0 || N->AddrTaken) {
        return 0;
    }

    /* Each access to a long in the pool is about 7 bytes larger than on the
    ** C stack. That pays only where it saves cycles repeatedly: the long
    ** must be used inside a loop (Weight exceeds Count only then). Longs
    ** used outside loops only, such as timer readings around a loop, stay
    ** on the C stack (design section 14).
    */
    if (Size == 4 && N->Weight == N->Count) {
        return 0;
    }

    /* A local needs a stack slot anyway; keeping it in the pool adds only a
    ** cheap restore, so two uses besides the declaration, or one inside a
    ** loop, pay for it. Moving
    ** a parameter into the pool costs a swap through regswap plus the
    ** restore, so it needs a use inside a loop or many plain uses.
    */
    if (IsParam) {
        return N->Weight >= LOOP_WEIGHT;
    }
    /* A local used once besides its declaration still pays off when that
    ** use is inside a loop (G4 tuning).
    */
    return N->Count >= 3 || N->Weight >= 1 + LOOP_WEIGHT;
}
