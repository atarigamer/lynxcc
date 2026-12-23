/*****************************************************************************/
/*                                                                           */
/*                                coptloop.c                                 */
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



#include <stdlib.h>
#include <string.h>

/* cc65 */
#include "codeent.h"
#include "codeinfo.h"
#include "codelab.h"
#include "coptind.h"
#include "coptinline.h"
#include "coptloop.h"



/*****************************************************************************/
/*                                   Data                                    */
/*****************************************************************************/



/* Instructions in a loop condition, including the branch */
#define MAX_COND        6

/* Entries searched backwards for the start value of the loop variable */
#define MAX_START       12

/* Bytes a loop may grow by to save the jump */
#define MAX_GROWTH      5

/* Reach of a short backward branch, with some reserve */
#define SHORT_REACH     120



/*****************************************************************************/
/*                             Helper functions                              */
/*****************************************************************************/



static int SplitArg (const char* Arg, char* Base, unsigned Size, long* Offs)
/* Split "sym+n+m" into sym and the sum of the numbers. Return false if Arg
** has another shape.
*/
{
    const char* P   = Arg + strcspn (Arg, "+-");
    unsigned    Len = (unsigned) (P - Arg);

    if (Len == 0 || Len >= Size) {
        return 0;
    }
    memcpy (Base, Arg, Len);
    Base[Len] = '\0';
    *Offs = 0;
    while (*P == '+' || *P == '-') {
        char* End;
        long  V = strtol (P + 1, &End, 10);
        if (End == P + 1) {
            return 0;
        }
        *Offs += (*P == '-')? -V : V;
        P = End;
    }
    return *P == '\0';
}



static int IsVariable (const CodeEntry* E)
/* Return true if E accesses a named variable directly: no hardware register,
** no index, and not relative to the C stack pointer.
*/
{
    return (E->AM == AM65_ZP || E->AM == AM65_ABS) && E->Arg != 0 &&
           (E->Info & (OF_BRA | OF_CALL)) == 0                    &&
           !CE_IsIOAccess (E)                                     &&
           strncmp (E->Arg, "sp", 2) != 0;
}



static int StartValue (CodeSeg* S, unsigned I, const char* Arg)
/* Return the value the byte variable Arg has when entry I is reached from
** the entry before it, or -1 if it is not known.
*/
{
    char     Base[128], OtherBase[128];
    long     Offs, OtherOffs;
    unsigned Steps;

    if (!SplitArg (Arg, Base, sizeof (Base), &Offs)) {
        return -1;
    }

    for (Steps = 0; I > 0 && Steps < MAX_START; ++Steps) {

        const CodeEntry* E = CS_GetEntry (S, --I);

        if ((E->Info & (OF_BRA | OF_CALL | OF_RET)) != 0) {
            return -1;
        }

        switch (E->OPC) {

            case OP65_STA:
            case OP65_STX:
            case OP65_STY:
            case OP65_STZ:
                if (!IsVariable (E) ||
                    !SplitArg (E->Arg, OtherBase, sizeof (OtherBase), &OtherOffs)) {
                    return -1;
                }
                if (strcmp (Base, OtherBase) == 0 && Offs == OtherOffs) {
                    short Val = 0;
                    switch (E->OPC) {
                        case OP65_STA:  Val = E->RI->In.RegA;   break;
                        case OP65_STX:  Val = E->RI->In.RegX;   break;
                        case OP65_STY:  Val = E->RI->In.RegY;   break;
                        default:                                break;
                    }
                    return RegValIsKnown (Val)? (Val & 0xFF) : -1;
                }
                break;

            case OP65_LDA: case OP65_LDX: case OP65_LDY:
            case OP65_TAX: case OP65_TAY: case OP65_TXA: case OP65_TYA:
            case OP65_CLC: case OP65_SEC:
            case OP65_ADC: case OP65_SBC:
            case OP65_AND: case OP65_ORA: case OP65_EOR:
                /* Memory is not changed */
                break;

            default:
                return -1;
        }

        /* Something else may jump here, past the store */
        if (CE_HasLabel (E)) {
            return -1;
        }
    }

    return -1;
}



static unsigned CondLength (CodeSeg* S, unsigned T, unsigned I)
/* If a loop condition starts at entry T, that is a few instructions without
** labels that end with a conditional branch before entry I, return their
** number, otherwise zero.
*/
{
    unsigned N;
    for (N = 0; N < MAX_COND && T + N < I; ++N) {
        const CodeEntry* E = CS_GetEntry (S, T + N);
        if (N > 0 && CE_HasLabel (E)) {
            return 0;
        }
        if ((E->Info & OF_CBRA) != 0) {
            return (E->JumpTo != 0)? N + 1 : 0;
        }
        if ((E->Info & (OF_UBRA | OF_RET)) != 0) {
            return 0;
        }
    }
    return 0;
}



static int IsTrueAtStart (CodeSeg* S, unsigned T, unsigned N)
/* Check if the loop condition of N entries at T is known to continue the loop
** (that is, not to branch to the exit) the first time. This is checked for
** "load v / compare with a constant / branch" and "load v / branch" only.
*/
{
    const CodeEntry* L = CS_GetEntry (S, T);
    const CodeEntry* B = CS_GetEntry (S, T + N - 1);
    int V, Diff;
    int K = 0;

    if ((L->OPC != OP65_LDA && L->OPC != OP65_LDX && L->OPC != OP65_LDY) ||
        !IsVariable (L) || N < 2 || N > 3) {
        return 0;
    }
    if (N == 3) {
        const CodeEntry* C = CS_GetEntry (S, T + 1);
        if (C->OPC != (L->OPC == OP65_LDA? OP65_CMP :
                       L->OPC == OP65_LDX? OP65_CPX : OP65_CPY) ||
            !CE_IsConstImm (C)) {
            return 0;
        }
        K = (int) (C->Num & 0xFF);
    }
    V = StartValue (S, T, L->Arg);
    if (V < 0) {
        return 0;
    }
    Diff = (V - K) & 0xFF;
    switch (GetBranchCond (B->OPC)) {
        case BC_EQ: return Diff != 0;
        case BC_NE: return Diff == 0;
        case BC_MI: return (Diff & 0x80) == 0;
        case BC_PL: return (Diff & 0x80) != 0;
        case BC_CC: return N == 3 && V >= K;
        case BC_CS: return N == 3 && V < K;
        default:    return 0;
    }
}



/*****************************************************************************/
/*                     S6: loop conditions at the bottom                     */
/*****************************************************************************/



unsigned OptLoopRotate (CodeSeg* S)
/* Search for a loop that jumps back to its condition:
**
**      T:  lda v / cmp #n / bcs X      (a few instructions and a branch)
**          body
**          jmp T
**      X:
**
** and replace the jump by a copy of the condition with the branch inverted:
**
**          lda v / cmp #n / bcs X
**      B:  body
**          lda v / cmp #n / bcc B
**      X:
**
** Each round saves the jump. The copy runs exactly when the original would
** have run, so the condition may contain anything, also calls.
**
** The condition at the top now runs just once. If it is known to hold then,
** because v was set to a constant right before, it is removed, which more
** than pays for the copy. Otherwise the code may grow by up to MAX_GROWTH
** bytes, and only if the branch back is a short one.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I < CS_GetEntryCount (S)) {

        CodeEntry*  E = CS_GetEntry (S, I);
        CodeEntry*  X;
        CodeEntry*  Top;
        CodeEntry*  Branch;
        CodeEntry*  Body;
        CodeEntry*  Copy;
        CodeLabel*  L;
        unsigned    T, N, J, P;
        int         Growth, Limit, Dist, OnlyRef, Drop, KeepLoad;

        if ((E->OPC != OP65_JMP && E->OPC != OP65_BRA) || E->JumpTo == 0 ||
            (X = CS_GetNextEntry (S, I)) == 0                            ||
            (T = CS_GetEntryIndex (S, E->JumpTo->Owner)) >= I            ||
            (N = CondLength (S, T, I)) == 0                              ||
            T + N >= I) {
            ++I;
            continue;
        }

        /* The loop must be left to the instruction behind it */
        Top    = CS_GetEntry (S, T);
        Branch = CS_GetEntry (S, T + N - 1);
        Body   = CS_GetEntry (S, T + N);
        if (Branch->JumpTo->Owner != X) {
            ++I;
            continue;
        }

        /* Distance back to the body, and the size of the copy */
        Dist = Growth = 0;
        for (J = T + N; J < I; ++J) {
            Dist += CS_GetEntry (S, J)->Size;
        }
        for (J = T; J < T + N - 1; ++J) {
            Growth += CS_GetEntry (S, J)->Size;
        }
        Dist   += Growth;
        Growth += (Dist <= SHORT_REACH)? 0 : 2;     /* bcc for bra, jcc for jmp */

        /* Is the condition at the top still needed? Not if nothing else jumps
        ** there, it is known to hold, and the body doesn't use the flags. The
        ** load has to stay if the body relies on it.
        */
        OnlyRef = (CE_GetLabelCount (Top) == 1 &&
                   CL_GetRefCount (CE_GetLabel (Top, 0)) == 1);
        Drop = OnlyRef && IsTrueAtStart (S, T, N)               &&
               !CarryLive (S, T + N) && !NZLive (S, T + N);
        KeepLoad = 1;
        if (Drop) {
            KeepLoad = (GetRegInfo (S, T + N, REG_AXY) & Top->Chg & REG_AXY) != 0;
            for (J = T + KeepLoad; J < T + N - 1; ++J) {
                Growth -= CS_GetEntry (S, J)->Size;
            }
            Growth -= (Dist <= SHORT_REACH)? 2 : 5;
        }

        Limit = (Dist > SHORT_REACH || S->CodeSizeFactor < 100)? 0 : MAX_GROWTH;
        if (Growth > Limit) {
            ++I;
            continue;
        }

        /* Insert the copy behind the jump, then delete the jump. A label on
        ** the jump (from "continue") moves on to the copy.
        */
        P = I + 1;
        for (J = T; J < T + N - 1; ++J) {
            const CodeEntry* Src = CS_GetEntry (S, J);
            Copy = NewCodeEntry (Src->OPC, Src->AM, Src->Arg, Src->JumpTo, E->LI);
            CS_InsertEntry (S, Copy, P++);
        }
        L = CS_GenLabel (S, Body);
        Copy = NewCodeEntry (MakeLongBranch (GetInverseBranch (Branch->OPC)),
                             AM65_BRA, L->Name, L, E->LI);
        CS_InsertEntry (S, Copy, P);
        CS_DelEntry (S, I);

        if (Drop) {
            CS_DelEntries (S, T + KeepLoad, N - KeepLoad);
        }

        CS_GenRegInfo (S);
        ++Changes;
        ++I;
    }

    return Changes;
}



/*****************************************************************************/
/*                    A high byte compare of zero with zero                  */
/*****************************************************************************/



unsigned OptCmpZeroHigh (CodeSeg* S)
/* Two bytes compared as int:
**
**      cmp op / txa (or lda #$00) / sbc #$00 / bcc L (or bcs L)
**
** with X zero. Zero minus zero minus borrow has the borrow of the compare, so
** the branch can use it directly. Done if A and the flags are not used on
** either path.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I < CS_GetEntryCount (S)) {

        CodeEntry* L[4];

        if (CS_GetEntries (S, L, I, 4)                                    &&
            L[0]->OPC == OP65_CMP                                         &&
            ((L[1]->OPC == OP65_TXA && L[1]->RI->In.RegX == 0) ||
             (L[1]->OPC == OP65_LDA && CE_IsKnownImm (L[1], 0)))          &&
            L[2]->OPC == OP65_SBC && CE_IsKnownImm (L[2], 0)              &&
            (L[3]->OPC == OP65_BCC || L[3]->OPC == OP65_BCS ||
             L[3]->OPC == OP65_JCC || L[3]->OPC == OP65_JCS)              &&
            L[3]->JumpTo != 0                                             &&
            !CS_RangeHasLabel (S, I + 1, 3)) {

            unsigned Target = CS_GetEntryIndex (S, L[3]->JumpTo->Owner);

            if (!RegAUsed (S, I + 4) && !RegAUsed (S, Target) &&
                !NZLive (S, I + 4) && !NZLive (S, Target)) {
                CS_DelEntries (S, I + 1, 2);
                CS_GenRegInfo (S);
                ++Changes;
            }
        }

        ++I;
    }

    return Changes;
}



/*****************************************************************************/
/*                     A local loaded again behind a compare                 */
/*****************************************************************************/



unsigned OptReloadLocal (CodeSeg* S)
/* Search for a local in zero page that is loaded again while still in A:
**
**      lda zplocals+n / cmp op / bcs L / ldx #$00 / lda zplocals+n
**
** and remove the second load. The code between may compare, branch away and
** change X and Y. Only for locals in zero page: an interrupt handler can't
** change them.
*/
{
    unsigned Changes = 0;
    unsigned I;

    for (I = 0; I < CS_GetEntryCount (S); ++I) {

        const CodeEntry* L = CS_GetEntry (S, I);
        unsigned J;

        if (L->OPC != OP65_LDA || !IsVariable (L) ||
            (strncmp (L->Arg, "zplocals+", 9) != 0 &&
             strncmp (L->Arg, "regbank+", 8) != 0)) {
            continue;
        }

        for (J = I + 1; J < CS_GetEntryCount (S); ++J) {

            const CodeEntry* E = CS_GetEntry (S, J);

            if (CE_HasLabel (E)) {
                break;
            }
            if (E->OPC == OP65_LDA) {
                if (E->AM == L->AM && strcmp (E->Arg, L->Arg) == 0 &&
                    J + 1 < CS_GetEntryCount (S)                   &&
                    !LoadFlagsNeeded (S, J + 1)) {
                    CS_DelEntry (S, J);
                    ++Changes;
                }
                break;
            }
            if ((E->Info & OF_CBRA) == 0                            &&
                E->OPC != OP65_CMP && E->OPC != OP65_CPX            &&
                E->OPC != OP65_CPY && E->OPC != OP65_LDX            &&
                E->OPC != OP65_LDY && E->OPC != OP65_TAX            &&
                E->OPC != OP65_TAY && E->OPC != OP65_CLC            &&
                E->OPC != OP65_SEC) {
                break;
            }
        }
    }

    return Changes;
}



/*****************************************************************************/
/*                           Repeated sign extension                         */
/*****************************************************************************/



unsigned OptLongExtend (CodeSeg* S)
/* along extends A to EAX and axlong AX to EAX: behind along, axlong stores
** the same bytes into sreg again. The same goes for aulong and axulong (or
** axlong, since X is zero). Remove the second call if Y, which it changes, is
** not used.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I < CS_GetEntryCount (S)) {

        CodeEntry* E = CS_GetEntry (S, I);
        CodeEntry* N = CS_GetNextEntry (S, I);

        if (N != 0 && !CE_HasLabel (N)                                 &&
            ((CE_IsCallTo (E, "along")  && CE_IsCallTo (N, "axlong")) ||
             (CE_IsCallTo (E, "aulong") && (CE_IsCallTo (N, "axulong") ||
                                            CE_IsCallTo (N, "axlong")))) &&
            !RegYUsed (S, I + 2)) {
            CS_DelEntry (S, I + 1);
            ++Changes;
        } else {
            ++I;
        }
    }

    return Changes;
}
