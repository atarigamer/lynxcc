/*****************************************************************************/
/*                                                                           */
/*                                coptinline.c                               */
/*                                                                           */
/*      Byte multiplies, repeated element addresses, in-place shifts,        */
/*                  counters and compares without helpers                    */
/*                                                                           */
/*                                                                           */
/* lynxcc addition, see design/LYNX_LLVMMOS_GAP_DESIGN.md section 18         */
/* (items S1 to S5).                                                         */
/*                                                                           */
/* This software is provided 'as-is', without any expressed or implied       */
/* warranty.  In no event will the authors be held liable for any damages    */
/* arising from the use of this software.                                    */
/*                                                                           */
/*****************************************************************************/



#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* cc65 */
#include "codeent.h"
#include "codeinfo.h"
#include "coptinline.h"
#include "coptnarrow.h"
#include "error.h"
#include "global.h"



/*****************************************************************************/
/*                             Helper functions                              */
/*****************************************************************************/



static void Ins (CodeSeg* S, unsigned* I, opc_t OPC, am_t AM, const char* Arg,
                 LineInfo* LI)
/* Insert one instruction at *I and advance *I */
{
    CodeEntry* X = NewCodeEntry (OPC, AM, Arg, 0, LI);
    CS_InsertEntry (S, X, (*I)++);
}



static int IsPlainOperand (const CodeEntry* E)
/* Return true if E reads an immediate, zero page or absolute operand that
** does not depend on the C stack pointer or an index register.
*/
{
    if (E->AM == AM65_IMM) {
        return 1;
    }
    if (E->AM != AM65_ZP && E->AM != AM65_ABS) {
        return 0;
    }
    return E->Arg != 0 && strncmp (E->Arg, "sp", 2) != 0;
}



static int CarryLive (CodeSeg* S, unsigned I)
/* Like CUsedAt, but a subroutine call, a jump to a subroutine and a return
** end the search with "not used": compiled code never passes the carry into
** a runtime helper (except booleq ... booluge, which count as a use) or back
** to a caller. Unconditional jumps are followed; a
** label reached otherwise or a conditional branch counts as a use.
*/
{
    unsigned Start = I;
    unsigned Steps = 0;
    while (I < CS_GetEntryCount (S) && Steps++ < 64) {
        const CodeEntry* E = CS_GetEntry (S, I);
        if (I > Start && CE_HasLabel (E)) {
            return 1;
        }
        if (E->OPC == OP65_JSR || (E->OPC == OP65_JMP && E->JumpTo == 0)) {
            /* The booleq ... booluge helpers turn the flags into 0/1 */
            return E->Arg != 0 && strncmp (E->Arg, "bool", 4) == 0;
        }
        if (E->OPC == OP65_RTS) {
            return 0;
        }
        if ((E->Info & OF_UBRA) != 0 && E->JumpTo != 0) {
            /* Follow the jump; the target's labels are expected */
            I = Start = CS_GetEntryIndex (S, E->JumpTo->Owner);
            continue;
        }
        if ((E->Info & (OF_CBRA | OF_UBRA | OF_RET)) != 0) {
            return 1;
        }
        switch (E->OPC) {
            case OP65_ADC: case OP65_SBC: case OP65_ROL: case OP65_ROR:
            case OP65_PHP: case OP65_BRK: case OP65_RTI:
                return 1;
            case OP65_CLC: case OP65_SEC: case OP65_CMP: case OP65_CPX:
            case OP65_CPY: case OP65_ASL: case OP65_LSR: case OP65_PLP:
                return 0;
            default:
                break;
        }
        ++I;
    }
    return 1;
}



static int SplitArg (const char* Arg, char* Base, unsigned Size, long* Offs)
/* Split "sym+n+m" (or "sym-n") into sym and the sum of the numbers. Return
** false if Arg has another shape.
*/
{
    const char* P = Arg;
    unsigned    Len = 0;

    while (*P != '\0' && *P != '+' && *P != '-') {
        ++P;
        ++Len;
    }
    if (Len == 0 || Len >= Size) {
        return 0;
    }
    memcpy (Base, Arg, Len);
    Base[Len] = '\0';
    *Offs = 0;
    while (*P == '+' || *P == '-') {
        int  Neg = (*P == '-');
        char* End;
        long V = strtol (P + 1, &End, 10);
        if (End == P + 1) {
            return 0;
        }
        *Offs += Neg? -V : V;
        P = End;
    }
    return *P == '\0';
}



static int NZLive (CodeSeg* S, unsigned I)
/* Like NZUsedAt (coptnarrow.c), but a subroutine call, a jump to a
** subroutine and a return end the search with "not used" (no runtime helper
** but booleq ... booluge reads the N or Z flag, and none is returned to a
** caller), and
** unconditional jumps are followed.
*/
{
    unsigned Start = I;
    unsigned Steps = 0;
    while (I < CS_GetEntryCount (S) && Steps++ < 64) {
        const CodeEntry* E = CS_GetEntry (S, I);
        if (I > Start && CE_HasLabel (E)) {
            return 1;
        }
        if (E->OPC == OP65_JSR || (E->OPC == OP65_JMP && E->JumpTo == 0)) {
            /* The booleq ... booluge helpers turn the flags into 0/1 */
            return E->Arg != 0 && strncmp (E->Arg, "bool", 4) == 0;
        }
        if (E->OPC == OP65_RTS) {
            return 0;
        }
        if ((E->Info & OF_UBRA) != 0 && E->JumpTo != 0) {
            I = Start = CS_GetEntryIndex (S, E->JumpTo->Owner);
            continue;
        }
        if ((E->Info & (OF_CBRA | OF_RET)) != 0 || E->OPC == OP65_PHP ||
            E->OPC == OP65_BRK || E->OPC == OP65_RTI) {
            return 1;
        }
        switch (E->OPC) {
            case OP65_ADC: case OP65_AND: case OP65_ASL: case OP65_CMP:
            case OP65_CPX: case OP65_CPY: case OP65_DEA: case OP65_DEC:
            case OP65_DEX: case OP65_DEY: case OP65_EOR: case OP65_INA:
            case OP65_INC: case OP65_INX: case OP65_INY: case OP65_LDA:
            case OP65_LDX: case OP65_LDY: case OP65_LSR: case OP65_ORA:
            case OP65_PLA: case OP65_ROL: case OP65_ROR: case OP65_SBC:
            case OP65_TAX: case OP65_TAY: case OP65_TXA: case OP65_TYA:
            case OP65_TSX: case OP65_PLX: case OP65_PLY:
                return 0;
            default:
                break;
        }
        ++I;
    }
    return 1;
}



/*****************************************************************************/
/*                S1: multiply by a byte without the C stack                 */
/*****************************************************************************/



unsigned OptMulByte (CodeSeg* S)
/* Search for a multiply whose right operand is a byte:
**
**      jsr pusha0 / lda op / jsr tosmula0 (tosumula0)
**      jsr pushax / lda op / jsr tosmula0 (tosumula0)
**
** (op immediate, zero page or absolute). This is how "arr[i]" with an
** element size that is not a power of two, and "x * c" in general, is
** compiled. Replace it by
**
**      ldy op / jsr mula0y         (byte left operand)
**      ldy op / jsr mulaxy         (int left operand)
**
** which run the same multiply loop without pushing and popping the left
** operand. The low 16 bits of a product do not depend on signedness, so
** tosmula0 and tosumula0 are treated alike. (Inline shift-and-add code was
** tried: for a 23-byte element it is 39 bytes a site, which added 1.5 KB
** to the SDK examples at --codesize 500; the factors where it is small,
** 3, 5, 6, 7, 9 and 10, already get mulaxN from the code generator.)
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I + 2 < CS_GetEntryCount (S)) {

        CodeEntry* L[3];

        if (CS_GetEntries (S, L, I, 3)                                 &&
            L[0]->OPC == OP65_JSR                                      &&
            (strcmp (L[0]->Arg, "pusha0") == 0 ||
             strcmp (L[0]->Arg, "pushax") == 0)                        &&
            L[1]->OPC == OP65_LDA && IsPlainOperand (L[1])             &&
            !CE_HasLabel (L[1])                                        &&
            L[2]->OPC == OP65_JSR                                      &&
            (strcmp (L[2]->Arg, "tosmula0") == 0 ||
             strcmp (L[2]->Arg, "tosumula0") == 0)                     &&
            !CE_HasLabel (L[2])) {

            int        Byte = (strcmp (L[0]->Arg, "pusha0") == 0);
            LineInfo*  LI   = L[2]->LI;
            unsigned   P    = I + 3;

            Ins (S, &P, OP65_LDY, L[1]->AM, L[1]->Arg, LI);
            Ins (S, &P, OP65_JSR, AM65_ABS, Byte? "mula0y" : "mulaxy", LI);
            CS_DelEntries (S, I, 3);
            ++Changes;
        }

        ++I;
    }

    return Changes;
}



/*****************************************************************************/
/*          S1: the same element address computed again into ptr1           */
/*****************************************************************************/



static int WritesMemory (const CodeEntry* E)
/* Return true if E writes a memory operand */
{
    switch (E->OPC) {
        case OP65_STA: case OP65_STX: case OP65_STY: case OP65_STZ:
        case OP65_TSB: case OP65_TRB:
            return 1;
        case OP65_INC: case OP65_DEC: case OP65_ASL: case OP65_LSR:
        case OP65_ROL: case OP65_ROR:
            return E->AM != AM65_ACC && E->AM != AM65_IMP;
        default:
            return 0;
    }
}



static int IsPrivateZp (const CodeEntry* E)
/* Return true if E reads a zero page local (zplocals) or register variable
** (regbank): their address is never taken, so only a direct write changes
** them.
*/
{
    return E->AM == AM65_ZP && E->Arg != 0 &&
           (strncmp (E->Arg, "zplocals", 8) == 0 ||
            strncmp (E->Arg, "regbank", 7) == 0);
}



static int SameEntry (const CodeEntry* A, const CodeEntry* B)
/* Return true if A and B are the same instruction with the same operand */
{
    if (A->OPC != B->OPC || A->AM != B->AM) {
        return 0;
    }
    if (A->Arg == 0 || B->Arg == 0) {
        return A->Arg == B->Arg;
    }
    return strcmp (A->Arg, B->Arg) == 0;
}



static int IsIndexLoad (const CodeEntry* E, const CodeEntry* Prev)
/* Return true if E may load (part of) the index of an element address: an
** immediate into X, a zero page local or register variable into A or X,
** "lda (sp)", or "lda (sp),y" after "ldy #n" (Prev).
*/
{
    if (E->OPC == OP65_LDX) {
        return (E->AM == AM65_IMM && CE_HasNumArg (E)) || IsPrivateZp (E);
    }
    if (E->OPC == OP65_LDY) {
        return E->AM == AM65_IMM && CE_HasNumArg (E);
    }
    if (E->OPC != OP65_LDA) {
        return 0;
    }
    if (IsPrivateZp (E)) {
        return 1;
    }
    if (E->AM == AM65_ZP_IND && strcmp (E->Arg, "sp") == 0) {
        return 1;
    }
    return E->AM == AM65_ZP_INDY && strcmp (E->Arg, "sp") == 0 &&
           Prev != 0 && Prev->OPC == OP65_LDY && CE_IsConstImm (Prev);
}



static unsigned MatchAddrBlock (CodeSeg* S, unsigned I, unsigned* NLoads)
/* Match at I the computation of an element address into ptr1:
**
**      loads / multiply
**      clc / adc #<(sym) / sta ptr1 / txa / adc #>(sym) / sta ptr1+1
**
** where the loads (IsIndexLoad, at most three, A loaded last but one at
** most) set up the index in A/X and the multiply is either
**
**      jsr pusha0 (pushax) / lda #K / jsr tosmula0 (tosumula0)
**      jsr mulax3 (5, 6, 7, 9, 10)
**
** Return the number of entries and set *NLoads, or return 0.
*/
{
    CodeEntry* L[16];
    unsigned   Count = CS_GetEntryCount (S);
    unsigned   N = 0;
    unsigned   M;
    int        HasA = 0;

    /* The loads */
    while (N < 3 && I + N < Count) {
        CodeEntry* E = CS_GetEntry (S, I + N);
        if ((N > 0 && CE_HasLabel (E)) ||
            !IsIndexLoad (E, N > 0? CS_GetEntry (S, I + N - 1) : 0)) {
            break;
        }
        if (E->OPC == OP65_LDA) {
            HasA = 1;
        }
        L[N++] = E;
    }
    if (N == 0 || !HasA || I + N >= Count) {
        return 0;
    }
    if (L[0]->OPC == OP65_LDY && (N < 2 || L[1]->AM != AM65_ZP_INDY)) {
        return 0;
    }

    /* The multiply */
    L[N] = CS_GetEntry (S, I + N);
    if (CE_HasLabel (L[N]) || L[N]->OPC != OP65_JSR) {
        return 0;
    }
    if (strcmp (L[N]->Arg, "pusha0") == 0 || strcmp (L[N]->Arg, "pushax") == 0) {
        if (!CS_GetEntries (S, L + N + 1, I + N + 1, 2)                  ||
            L[N+1]->OPC != OP65_LDA || !CE_IsConstImm (L[N+1])           ||
            L[N+2]->OPC != OP65_JSR                                       ||
            (strcmp (L[N+2]->Arg, "tosmula0") != 0 &&
             strcmp (L[N+2]->Arg, "tosumula0") != 0)) {
            return 0;
        }
        M = N + 3;
    } else if (strncmp (L[N]->Arg, "mulax", 5) == 0 &&
               (strcmp (L[N]->Arg + 5, "3") == 0  ||
                strcmp (L[N]->Arg + 5, "5") == 0  ||
                strcmp (L[N]->Arg + 5, "6") == 0  ||
                strcmp (L[N]->Arg + 5, "7") == 0  ||
                strcmp (L[N]->Arg + 5, "9") == 0  ||
                strcmp (L[N]->Arg + 5, "10") == 0)) {
        M = N + 1;
    } else {
        return 0;
    }

    /* The add of the array address */
    if (!CS_GetEntries (S, L + M, I + M, 6)                              ||
        CS_RangeHasLabel (S, I + 1, M + 5)) {
        return 0;
    }
    if (L[M]->OPC != OP65_CLC                                            ||
        L[M+1]->OPC != OP65_ADC || L[M+1]->AM != AM65_IMM                ||
        L[M+2]->OPC != OP65_STA || L[M+2]->AM != AM65_ZP                 ||
        strcmp (L[M+2]->Arg, "ptr1") != 0                                ||
        L[M+3]->OPC != OP65_TXA                                          ||
        L[M+4]->OPC != OP65_ADC || L[M+4]->AM != AM65_IMM                ||
        L[M+5]->OPC != OP65_STA || L[M+5]->AM != AM65_ZP                 ||
        strcmp (L[M+5]->Arg, "ptr1+1") != 0) {
        return 0;
    }
    *NLoads = N;
    return M + 6;
}



static int KeepsAddr (const CodeEntry* E, CodeEntry* const* Loads,
                      unsigned NLoads)
/* Return true if E, between two address computations, leaves ptr1 and the
** memory the index loads read unchanged and does not leave the
** straight-line code.
*/
{
    unsigned K;
    int      OnStack = 0;

    if (CE_HasLabel (E) || (E->Info & (OF_BRA | OF_RET | OF_CALL)) != 0 ||
        E->OPC == OP65_JSR || E->OPC == OP65_JMP || E->OPC == OP65_RTI ||
        E->OPC == OP65_BRK) {
        return 0;
    }
    if ((E->Chg & REG_PTR1) != 0) {
        return 0;
    }
    if (!WritesMemory (E)) {
        return 1;
    }
    if (E->Arg != 0 && strncmp (E->Arg, "ptr1", 4) == 0 && E->AM == AM65_ZP) {
        return 0;
    }
    if ((E->AM == AM65_ZP_IND || E->AM == AM65_ZP_INDY) &&
        strcmp (E->Arg, "ptr1") == 0) {
        /* A store through ptr1 goes to the element */
        return 1;
    }
    for (K = 0; K < NLoads; ++K) {
        if (Loads[K]->AM == AM65_ZP_IND || Loads[K]->AM == AM65_ZP_INDY) {
            OnStack = 1;
        }
    }
    if (OnStack) {
        /* An index on the C stack: any write that might reach it, or a
        ** change of sp, ends the search.
        */
        if (E->AM == AM65_ABS || E->AM == AM65_ABSX || E->AM == AM65_ABSY) {
            return 1;
        }
        if (E->AM != AM65_ZP || strncmp (E->Arg, "sp", 2) == 0) {
            return 0;
        }
    }
    /* Indexed zero page writes might reach a zero page local */
    if (E->AM == AM65_ZPX || E->AM == AM65_ZPY) {
        return 0;
    }
    if (E->AM == AM65_ZP) {
        char EBase[128];
        long EOffs;
        if (!SplitArg (E->Arg, EBase, sizeof (EBase), &EOffs)) {
            return 0;
        }
        for (K = 0; K < NLoads; ++K) {
            char LBase[128];
            long LOffs;
            if (Loads[K]->AM != AM65_ZP) {
                continue;
            }
            if (!SplitArg (Loads[K]->Arg, LBase, sizeof (LBase), &LOffs)) {
                return 0;
            }
            if (strcmp (EBase, LBase) == 0 && EOffs == LOffs) {
                return 0;
            }
        }
    }
    return 1;
}



unsigned OptAddrReuse (CodeSeg* S)
/* Search for an element address computed into ptr1 by multiplying a byte
** or int index (see MatchAddrBlock) and the same computation again further
** down the same straight-line code, as in
**
**      scb[i].hpos = x; scb[i].hsize = w;
**
** If nothing in between leaves the code, changes ptr1 or writes the index,
** and A, X, Y and the flags the second computation leaves are not used,
** remove the second computation: ptr1 already holds the address.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I < CS_GetEntryCount (S)) {

        unsigned NL;
        unsigned N = MatchAddrBlock (S, I, &NL);

        if (N > 0) {
            CodeEntry* Loads[3];
            unsigned   J = I + N;
            unsigned   K;

            for (K = 0; K < NL; ++K) {
                Loads[K] = CS_GetEntry (S, I + K);
            }

            while (J < CS_GetEntryCount (S)) {
                unsigned NL2;
                unsigned M = MatchAddrBlock (S, J, &NL2);
                if (M == N && NL2 == NL && !CE_HasLabel (CS_GetEntry (S, J))) {
                    for (K = 0; K < N; ++K) {
                        if (!SameEntry (CS_GetEntry (S, I + K),
                                        CS_GetEntry (S, J + K))) {
                            break;
                        }
                    }
                    if (K == N                    &&
                        !RegAUsed (S, J + N)      &&
                        !RegXUsed (S, J + N)      &&
                        !RegYUsed (S, J + N)      &&
                        !NZLive (S, J + N)        &&
                        !CarryLive (S, J + N)) {
                        CS_DelEntries (S, J, N);
                        ++Changes;
                        /* Look for a third one from here */
                        continue;
                    }
                    break;
                }
                if (!KeepsAddr (CS_GetEntry (S, J), Loads, NL)) {
                    break;
                }
                ++J;
            }
        }

        ++I;
    }

    return Changes;
}



/*****************************************************************************/
/*        S3: shifts of a variable that is written back, done in place       */
/*****************************************************************************/



static int ShiftHelper (const char* Name, int* Kind, unsigned* N)
/* Kind 0: left (aslaxN/shlaxN), 1: logical right (shraxN), 2: arithmetic
** right (asraxN); N in 1..4.
*/
{
    if (strncmp (Name, "aslax", 5) == 0 || strncmp (Name, "shlax", 5) == 0) {
        *Kind = 0;
    } else if (strncmp (Name, "shrax", 5) == 0) {
        *Kind = 1;
    } else if (strncmp (Name, "asrax", 5) == 0) {
        *Kind = 2;
    } else {
        return 0;
    }
    if (Name[5] < '1' || Name[5] > '4' || Name[6] != '\0') {
        return 0;
    }
    *N = Name[5] - '0';
    return 1;
}



static int IsVarByte (const CodeEntry* E, const char* Lo, const char* Hi)
/* Return 1 if E's operand is Lo, 2 if it is Hi, else 0 */
{
    if (E->Arg == 0 || (E->AM != AM65_ZP && E->AM != AM65_ABS)) {
        return 0;
    }
    if (strcmp (E->Arg, Lo) == 0) {
        return 1;
    }
    if (strcmp (E->Arg, Hi) == 0) {
        return 2;
    }
    return 0;
}



static int OverwrittenBeforeRead (CodeSeg* S, unsigned J, const char* Lo,
                                  const char* Hi, int Private)
/* Follow the code from J (through unconditional jumps within the function)
** and return true if both bytes Lo and Hi are written before either is
** read, with no call, return or conditional branch on the way. Private is
** true for a zero page local or register variable (no pointer reaches it).
*/
{
    unsigned Steps = 0;
    int Done = 0;       /* bit 0: Lo written, bit 1: Hi written */
    char VBase[128];
    long VOffs;

    if (!SplitArg (Lo, VBase, sizeof (VBase), &VOffs)) {
        return 0;
    }

    while (J < CS_GetEntryCount (S) && Steps++ < 64) {
        const CodeEntry* E = CS_GetEntry (S, J);
        int B = IsVarByte (E, Lo, Hi);

        if ((E->Info & OF_UBRA) != 0 && E->JumpTo != 0) {
            J = CS_GetEntryIndex (S, E->JumpTo->Owner);
            continue;
        }
        if ((E->Info & (OF_BRA | OF_RET | OF_CALL)) != 0 ||
            E->OPC == OP65_JSR || E->OPC == OP65_JMP ||
            E->OPC == OP65_RTI || E->OPC == OP65_BRK) {
            return 0;
        }
        if (B != 0) {
            if (E->OPC == OP65_STA || E->OPC == OP65_STX ||
                E->OPC == OP65_STY || E->OPC == OP65_STZ) {
                Done |= B;
                if (Done == 3) {
                    return 1;
                }
            } else if ((Done & B) == 0) {
                /* Read (or read-modify-write) of a byte not yet written */
                return 0;
            }
        } else if (E->Arg != 0 && E->AM != AM65_IMM && E->AM != AM65_IMP &&
                   E->AM != AM65_ACC && E->AM != AM65_BRA) {
            char Base[128];
            long Offs;
            if (!SplitArg (E->Arg, Base, sizeof (Base), &Offs)) {
                return 0;
            }
            if (strcmp (Base, VBase) == 0) {
                /* Same symbol: another spelling of v, or indexed */
                if (E->AM != AM65_ZP && E->AM != AM65_ABS) {
                    return 0;
                }
                if (Offs == VOffs || Offs == VOffs + 1) {
                    return 0;
                }
            } else if (!Private && E->AM != AM65_ZP && E->AM != AM65_ABS) {
                /* An indexed or indirect access might reach a static */
                return 0;
            }
        } else if (!Private && E->AM == AM65_ZP_IND) {
            return 0;
        }
        ++J;
    }
    return 0;
}



unsigned OptShiftInPlace (CodeSeg* S)
/* Search for
**
**      lda v / ldx v+1 / jsr aslaxN (shlaxN, shraxN, asraxN), N = 1..4
**
** where v is a zero page local, a register variable or a static (not
** hardware) and v is written again, both bytes, before it is read on the
** way on, as in "v <<= 1" or "v = (v << 1) ^ k". Shift v in place:
**
**      asl v / rol v+1                         per step, left
**      lsr v+1 / ror v                         per step, logical right
**      lda v+1 / { cmp #$80 / ror v+1 / ror v } per step, arithmetic right
**
** and load the result: lda v / ldx v+1. If that is stored straight back,
** "sta v / stx v+1" and the load are removed too.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I + 2 < CS_GetEntryCount (S)) {

        CodeEntry* L[3];
        int        Kind;
        unsigned   N;
        char       Hi[128];

        if (CS_GetEntries (S, L, I, 3)                                   &&
            L[0]->OPC == OP65_LDA                                        &&
            (L[0]->AM == AM65_ZP || L[0]->AM == AM65_ABS)                &&
            !CE_IsIOAccess (L[0])                                        &&
            strlen (L[0]->Arg) + 3 < sizeof (Hi)                         &&
            L[1]->OPC == OP65_LDX && L[1]->AM == L[0]->AM                &&
            L[2]->OPC == OP65_JSR                                        &&
            ShiftHelper (L[2]->Arg, &Kind, &N)                           &&
            !CS_RangeHasLabel (S, I + 1, 2)) {

            int Private = IsPrivateZp (L[0]);
            sprintf (Hi, "%s+1", L[0]->Arg);

            /* The flags end as the helper leaves them (N/Z of the high
            ** byte, C the last bit shifted out); only tmp1 differs.
            */
            if (strcmp (L[1]->Arg, Hi) == 0                              &&
                (GetRegInfo (S, I + 3, REG_TMP1) & REG_TMP1) == 0        &&
                OverwrittenBeforeRead (S, I + 3, L[0]->Arg, Hi, Private)) {

                char      Lo[128];
                LineInfo* LI = L[2]->LI;
                am_t      AM = L[0]->AM;
                unsigned  P  = I + 3;
                unsigned  K;
                int       StoreBack;
                CodeEntry* A;
                CodeEntry* B;

                strcpy (Lo, L[0]->Arg);

                if (Kind == 2) {
                    Ins (S, &P, OP65_LDA, AM, Hi, LI);
                }
                for (K = 0; K < N; ++K) {
                    if (Kind == 0) {
                        Ins (S, &P, OP65_ASL, AM, Lo, LI);
                        Ins (S, &P, OP65_ROL, AM, Hi, LI);
                    } else if (Kind == 1) {
                        Ins (S, &P, OP65_LSR, AM, Hi, LI);
                        Ins (S, &P, OP65_ROR, AM, Lo, LI);
                    } else {
                        Ins (S, &P, OP65_CMP, AM65_IMM, "$80", LI);
                        Ins (S, &P, OP65_ROR, AM, Hi, LI);
                        Ins (S, &P, OP65_ROR, AM, Lo, LI);
                    }
                }

                /* Stored straight back? */
                StoreBack = 0;
                if (P + 1 < CS_GetEntryCount (S)) {
                    A = CS_GetEntry (S, P);
                    B = CS_GetEntry (S, P + 1);
                    if (!CE_HasLabel (A) && !CE_HasLabel (B)            &&
                        A->OPC == OP65_STA && IsVarByte (A, Lo, Hi) == 1 &&
                        B->OPC == OP65_STX && IsVarByte (B, Lo, Hi) == 2 &&
                        !RegAXUsed (S, P + 2) && !NZLive (S, P + 2)) {
                        StoreBack = 1;
                    }
                }
                if (StoreBack) {
                    CS_DelEntries (S, P, 2);
                } else {
                    Ins (S, &P, OP65_LDA, AM, Lo, LI);
                    Ins (S, &P, OP65_LDX, AM, Hi, LI);
                }

                /* Remove the loads and the call */
                CS_DelEntries (S, I, 3);
                ++Changes;
            }
        }

        ++I;
    }

    return Changes;
}



/*****************************************************************************/
/*          S3: "x ^ 0" and "x | 0" on the low byte of a 16-bit value       */
/*****************************************************************************/



unsigned OptNoOpByte (CodeSeg* S)
/* Search for
**
**      lda #$00 / eor v (ora v) / sta v
**
** as left by "v ^= (u16) b << 8": the low byte is unchanged. Remove it, or
** keep "lda v" if A or the flags are used afterwards.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I + 2 < CS_GetEntryCount (S)) {

        CodeEntry* L[3];

        if (CS_GetEntries (S, L, I, 3)                                   &&
            L[0]->OPC == OP65_LDA && CE_IsKnownImm (L[0], 0)             &&
            (L[1]->OPC == OP65_EOR || L[1]->OPC == OP65_ORA)             &&
            (L[1]->AM == AM65_ZP || L[1]->AM == AM65_ABS)                &&
            !CE_IsIOAccess (L[1])                                        &&
            L[2]->OPC == OP65_STA && L[2]->AM == L[1]->AM                &&
            strcmp (L[1]->Arg, L[2]->Arg) == 0                           &&
            !CS_RangeHasLabel (S, I + 1, 2)) {

            if (!RegAUsed (S, I + 3) && !NZLive (S, I + 3)) {
                CS_DelEntries (S, I, 3);
            } else {
                CodeEntry* X = NewCodeEntry (OP65_LDA, L[1]->AM, L[1]->Arg,
                                             0, L[1]->LI);
                CS_InsertEntry (S, X, I + 3);
                CS_DelEntries (S, I, 3);
            }
            ++Changes;
        }

        ++I;
    }

    return Changes;
}



/*****************************************************************************/
/*              S4: a 16-bit post-decrement that is only tested              */
/*****************************************************************************/



static unsigned MatchDecAX (CodeSeg* S, unsigned I)
/* Match at I a decrement of AX by one: "jsr decax1", or what --codesize
** makes of it, "sec / sbc #$01 / bcs L / dex" with L on the entry after
** (and referenced only from there). Return the number of entries, or 0.
*/
{
    CodeEntry* L[5];

    if (!CS_GetEntries (S, L, I, 1)) {
        return 0;
    }
    if (L[0]->OPC == OP65_JSR && strcmp (L[0]->Arg, "decax1") == 0) {
        return 1;
    }
    if (CS_GetEntries (S, L, I, 5)                                   &&
        L[0]->OPC == OP65_SEC                                        &&
        L[1]->OPC == OP65_SBC && CE_IsKnownImm (L[1], 1)             &&
        (L[2]->OPC == OP65_BCS || L[2]->OPC == OP65_JCS)             &&
        L[2]->JumpTo != 0 && L[2]->JumpTo->Owner == L[4]             &&
        CL_GetRefCount (L[2]->JumpTo) == 1                           &&
        CE_GetLabelCount (L[4]) == 1                                 &&
        L[3]->OPC == OP65_DEX                                        &&
        !CS_RangeHasLabel (S, I + 1, 3)) {
        return 4;
    }
    return 0;
}



unsigned OptPostDecTest (CodeSeg* S)
/* Search for "while (n--)" on a 16-bit n:
**
**      lda v / ldx v+1 / sta regsave / stx regsave+1 / jsr decax1
**      sta v / stx v+1 / lda regsave / ora regsave+1 / bne T (beq T)
**
** (decax1 may be inline: sec / sbc #$01 / bcs L / dex / L:), with v a zero
** page local, a register variable or a static (not hardware). If A, X and
** regsave are not used after the branch on either path, use
**
**      lda v / bne L / dec v+1 / L: dec v
**      lda v / and v+1 / cmp #$FF / bne T (beq T)
**
** The old value was not zero exactly if the new one is not $FFFF.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I + 9 < CS_GetEntryCount (S)) {

        CodeEntry* L[4];
        CodeEntry* R[5];
        char       Hi[128];
        unsigned   D;

        if (CS_GetEntries (S, L, I, 4)                                   &&
            L[0]->OPC == OP65_LDA                                        &&
            (L[0]->AM == AM65_ZP || L[0]->AM == AM65_ABS)                &&
            !CE_IsIOAccess (L[0])                                        &&
            strlen (L[0]->Arg) + 3 < sizeof (Hi)                         &&
            !CS_RangeHasLabel (S, I + 1, 3)                              &&
            (D = MatchDecAX (S, I + 4)) != 0                             &&
            !CE_HasLabel (CS_GetEntry (S, I + 4))                        &&
            CS_GetEntries (S, R, I + 4 + D, 5)                           &&
            !CS_RangeHasLabel (S, I + 5 + D, 4)                          &&
            (D == 4 || !CE_HasLabel (R[0]))) {

            sprintf (Hi, "%s+1", L[0]->Arg);

            if (L[1]->OPC == OP65_LDX && L[1]->AM == L[0]->AM            &&
                strcmp (L[1]->Arg, Hi) == 0                              &&
                L[2]->OPC == OP65_STA && L[2]->AM == AM65_ZP             &&
                strcmp (L[2]->Arg, "regsave") == 0                       &&
                L[3]->OPC == OP65_STX && L[3]->AM == AM65_ZP             &&
                strcmp (L[3]->Arg, "regsave+1") == 0                     &&
                R[0]->OPC == OP65_STA && R[0]->AM == L[0]->AM            &&
                strcmp (R[0]->Arg, L[0]->Arg) == 0                       &&
                R[1]->OPC == OP65_STX && R[1]->AM == L[0]->AM            &&
                strcmp (R[1]->Arg, Hi) == 0                              &&
                R[2]->OPC == OP65_LDA && R[2]->AM == AM65_ZP             &&
                strcmp (R[2]->Arg, "regsave") == 0                       &&
                R[3]->OPC == OP65_ORA && R[3]->AM == AM65_ZP             &&
                strcmp (R[3]->Arg, "regsave+1") == 0                     &&
                (R[4]->OPC == OP65_BNE || R[4]->OPC == OP65_BEQ ||
                 R[4]->OPC == OP65_JNE || R[4]->OPC == OP65_JEQ)         &&
                R[4]->JumpTo != 0) {

                unsigned Br = I + 4 + D + 4;
                unsigned T = CS_GetEntryIndex (S, R[4]->JumpTo->Owner);
                unsigned Wanted = REG_AX | REG_SAVE;

                if ((GetRegInfo (S, Br + 1, Wanted) & Wanted) == 0 &&
                    (GetRegInfo (S, T, Wanted) & Wanted) == 0) {

                    LineInfo*  LI = L[0]->LI;
                    am_t       AM = L[0]->AM;
                    char       Lo[128];
                    unsigned   P = I + 1;
                    CodeEntry* Dec;
                    CodeLabel* DL;
                    CodeEntry* B;

                    strcpy (Lo, L[0]->Arg);

                    /* Keep "lda v" (L[0]) and the branch (R[4]) */
                    CS_DelEntries (S, I + 1, Br - I - 1);

                    Ins (S, &P, OP65_DEC, AM, Hi, LI);
                    Dec = NewCodeEntry (OP65_DEC, AM, Lo, 0, LI);
                    CS_InsertEntry (S, Dec, P++);
                    Ins (S, &P, OP65_LDA, AM, Lo, LI);
                    Ins (S, &P, OP65_AND, AM, Hi, LI);
                    Ins (S, &P, OP65_CMP, AM65_IMM, "$FF", LI);

                    /* lda v / bne L: no borrow into the high byte */
                    DL = CS_GenLabel (S, Dec);
                    B  = NewCodeEntry (OP65_BNE, AM65_BRA, DL->Name, DL, LI);
                    CS_InsertEntry (S, B, I + 1);

                    ++Changes;
                }
            }
        }

        ++I;
    }

    return Changes;
}



/*****************************************************************************/
/*        S5: the sign of "c - byte" from the carry, not from X              */
/*****************************************************************************/



unsigned OptCarrySign (CodeSeg* S)
/* Search for the high byte of a subtraction of zero-extended bytes, such as
** "63 - i" in "j < 63 - i", tested for a negative result:
**
**      pha / lda #$00 / sbc #$00 / tax / pla / cpx #$00 / bne L
**  L:  cpx #$80 / bcs T
**
** ("txa" in place of "lda #$00" if X is known to be zero).
**
** X is $00 if the carry was set and $FF if not, so the branch to L is taken
** exactly on a clear carry, and from L (X = $FF) always goes on to T. If X
** and the flags are not used on either path, use "bcc T" instead.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I + 6 < CS_GetEntryCount (S)) {

        CodeEntry* L[7];
        CodeEntry* N[2];
        unsigned   NI;

        if (CS_GetEntries (S, L, I, 7)                                   &&
            L[0]->OPC == OP65_PHA                                        &&
            ((L[1]->OPC == OP65_LDA && CE_IsKnownImm (L[1], 0)) ||
             (L[1]->OPC == OP65_TXA && L[1]->RI != 0 &&
              L[1]->RI->In.RegX == 0))                                   &&
            L[2]->OPC == OP65_SBC && CE_IsKnownImm (L[2], 0)             &&
            L[3]->OPC == OP65_TAX                                        &&
            L[4]->OPC == OP65_PLA                                        &&
            L[5]->OPC == OP65_CPX && CE_IsKnownImm (L[5], 0)             &&
            (L[6]->OPC == OP65_BNE || L[6]->OPC == OP65_JNE)             &&
            L[6]->JumpTo != 0                                            &&
            !CS_RangeHasLabel (S, I + 1, 6)                              &&
            (NI = CS_GetEntryIndex (S, L[6]->JumpTo->Owner)) + 1 <
                CS_GetEntryCount (S)                                     &&
            CS_GetEntries (S, N, NI, 2)                                  &&
            N[0]->OPC == OP65_CPX && CE_IsKnownImm (N[0], 0x80)          &&
            (N[1]->OPC == OP65_BCS || N[1]->OPC == OP65_JCS)             &&
            N[1]->JumpTo != 0 && !CE_HasLabel (N[1])) {

            CodeLabel* TL = N[1]->JumpTo;
            unsigned   T  = CS_GetEntryIndex (S, TL->Owner);

            if ((GetRegInfo (S, I + 7, REG_X) & REG_X) == 0              &&
                (GetRegInfo (S, T, REG_X) & REG_X) == 0                  &&
                !NZLive (S, I + 7)                                     &&
                !NZLive (S, T)                                         &&
                !CarryLive (S, T)) {

                CodeEntry* B = NewCodeEntry (OP65_BCC, AM65_BRA, TL->Name,
                                             TL, L[6]->LI);
                CS_InsertEntry (S, B, I + 7);
                CS_DelEntries (S, I, 7);
                ++Changes;
            }
        }

        ++I;
    }

    return Changes;
}



/*****************************************************************************/
/*      S2: long operations with a constant or a byte, without the stack     */
/*****************************************************************************/



static int LongOpOf (const char* Name, opc_t* OPC, int* Carry)
/* Map tosaddeax ... tosxoreax to the byte instruction; *Carry is 1 for an
** add (clc first), 2 for a subtract (sec first), 0 otherwise.
*/
{
    if (strcmp (Name, "tosaddeax") == 0) {
        *OPC = OP65_ADC; *Carry = 1;
    } else if (strcmp (Name, "tossubeax") == 0) {
        *OPC = OP65_SBC; *Carry = 2;
    } else if (strcmp (Name, "tosandeax") == 0) {
        *OPC = OP65_AND; *Carry = 0;
    } else if (strcmp (Name, "tosoreax") == 0) {
        *OPC = OP65_ORA; *Carry = 0;
    } else if (strcmp (Name, "tosxoreax") == 0) {
        *OPC = OP65_EOR; *Carry = 0;
    } else {
        return 0;
    }
    return 1;
}



static int IsConstLoad (const CodeEntry* E)
/* Return true if E only sets A, X, Y or sreg from constants or each other */
{
    switch (E->OPC) {
        case OP65_LDA: case OP65_LDX: case OP65_LDY:
            return E->AM == AM65_IMM && CE_HasNumArg (E);
        case OP65_STA: case OP65_STX: case OP65_STY: case OP65_STZ:
            return E->AM == AM65_ZP &&
                   (strcmp (E->Arg, "sreg") == 0 ||
                    strcmp (E->Arg, "sreg+1") == 0);
        case OP65_TAX: case OP65_TAY: case OP65_TXA: case OP65_TYA:
        case OP65_INA: case OP65_DEA: case OP65_INX: case OP65_DEX:
        case OP65_INY: case OP65_DEY:
            return 1;
        default:
            return 0;
    }
}



unsigned OptLongConst (CodeSeg* S)
/* Search for a long add, subtract, and, or, xor with a constant:
**
**      jsr pusheax / <load the constant into EAX> / jsr tosaddeax (...)
**
** where the constant is loaded with immediate loads, transfers and stores
** to sreg only. The left operand is still in EAX before the loads, so drop
** the push and the loads and work on EAX in place:
**
**      [clc|sec] / op #b0 / tay
**      txa / op #b1 / tax
**      lda sreg / op #b2 / sta sreg
**      lda sreg+1 / op #b3 / sta sreg+1
**      tya
**
** Bytes that and/or/xor leave unchanged are skipped (no carry runs between
** them). Y and the flags are changed differently than by the helper, so
** that is only done if neither is used afterwards.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I < CS_GetEntryCount (S)) {

        CodeEntry* E = CS_GetEntry (S, I);

        if (E->OPC == OP65_JSR && strcmp (E->Arg, "pusheax") == 0) {

            unsigned J = I + 1;
            CodeEntry* C;
            opc_t OPC;
            int Carry;

            /* Skip the constant loads */
            while (J < CS_GetEntryCount (S)) {
                C = CS_GetEntry (S, J);
                if (CE_HasLabel (C) || !IsConstLoad (C)) {
                    break;
                }
                ++J;
            }

            if (J > I + 1 && J < CS_GetEntryCount (S)               &&
                (C = CS_GetEntry (S, J))->OPC == OP65_JSR           &&
                !CE_HasLabel (C)                                    &&
                LongOpOf (C->Arg, &OPC, &Carry)                     &&
                C->RI != 0                                          &&
                RegValIsKnown (C->RI->In.RegA)                      &&
                RegValIsKnown (C->RI->In.RegX)                      &&
                RegValIsKnown (C->RI->In.SRegLo)                    &&
                RegValIsKnown (C->RI->In.SRegHi)                    &&
                !RegYUsed (S, J + 1)                                &&
                !NZLive (S, J + 1)                                &&
                !CarryLive (S, J + 1)) {

                unsigned  B[4];
                LineInfo* LI = C->LI;
                unsigned  P;
                unsigned  K;
                int       Skip[4];
                int       UseY;

                B[0] = (unsigned) C->RI->In.RegA & 0xFF;
                B[1] = (unsigned) C->RI->In.RegX & 0xFF;
                B[2] = (unsigned) C->RI->In.SRegLo & 0xFF;
                B[3] = (unsigned) C->RI->In.SRegHi & 0xFF;
                for (K = 0; K < 4; ++K) {
                    Skip[K] = (Carry == 0) &&
                              ((OPC == OP65_AND && B[K] == 0xFF) ||
                               (OPC != OP65_AND && B[K] == 0));
                }
                /* Y keeps byte 0 while the others use A */
                UseY = !(Skip[1] && Skip[2] && Skip[3]);

                /* Insert behind the call, then drop the push, the loads and
                ** the call. A label on the push moves on to the new code.
                */
                P = J + 1;

                if (Carry) {
                    Ins (S, &P, Carry == 1? OP65_CLC : OP65_SEC, AM65_IMP, 0, LI);
                }
                if (!Skip[0]) {
                    Ins (S, &P, OPC, AM65_IMM, MakeHexArg (B[0]), LI);
                }
                if (UseY) {
                    Ins (S, &P, OP65_TAY, AM65_IMP, 0, LI);
                }
                if (!Skip[1]) {
                    Ins (S, &P, OP65_TXA, AM65_IMP, 0, LI);
                    Ins (S, &P, OPC, AM65_IMM, MakeHexArg (B[1]), LI);
                    Ins (S, &P, OP65_TAX, AM65_IMP, 0, LI);
                }
                for (K = 2; K < 4; ++K) {
                    const char* R = (K == 2)? "sreg" : "sreg+1";
                    if (!Skip[K]) {
                        Ins (S, &P, OP65_LDA, AM65_ZP, R, LI);
                        Ins (S, &P, OPC, AM65_IMM, MakeHexArg (B[K]), LI);
                        Ins (S, &P, OP65_STA, AM65_ZP, R, LI);
                    }
                }
                if (UseY) {
                    Ins (S, &P, OP65_TYA, AM65_IMP, 0, LI);
                }
                CS_DelEntries (S, I, J - I + 1);
                ++Changes;
            }
        }

        ++I;
    }

    return Changes;
}



unsigned OptLongAddByte (CodeSeg* S)
/* Search for a long plus a zero-extended byte loaded without changing EAX:
**
**      jsr pusheax / [ldy op] / lda mem / ldx #$00 / jsr axulong
**      jsr tosaddeax
**
** ("ldx #$00" may also come first)
**
** (mem zero page, absolute, abs,y or (zp),y, no hardware address). Add the
** byte to EAX in place:
**
**      [ldy op] / clc / adc mem / bcc L / inx / bne L / inc sreg / bne L
**      inc sreg+1 / L:
**
** if the flags the helper leaves are not used.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I + 4 < CS_GetEntryCount (S)) {

        CodeEntry* L[6];
        unsigned   N;

        if (!CS_GetEntries (S, L, I, 5)                                  ||
            L[0]->OPC != OP65_JSR || strcmp (L[0]->Arg, "pusheax") != 0) {
            ++I;
            continue;
        }
        /* Optional "ldy op" */
        N = (L[1]->OPC == OP65_LDY &&
             (L[1]->AM == AM65_IMM || L[1]->AM == AM65_ZP ||
              L[1]->AM == AM65_ABS))? 1 : 0;
        if (!CS_GetEntries (S, L + 1, I + 1, N + 4)) {
            ++I;
            continue;
        }
        {
            /* "ldx #$00" may come before or after the load */
            int        XFirst = (L[1+N]->OPC == OP65_LDX);
            CodeEntry* Ld = XFirst? L[2+N] : L[1+N];
            CodeEntry* Lx = XFirst? L[1+N] : L[2+N];
            if (Ld->OPC == OP65_LDA                                      &&
                (Ld->AM == AM65_ZP || Ld->AM == AM65_ABS ||
                 (N == 1 && (Ld->AM == AM65_ABSY ||
                             Ld->AM == AM65_ZP_INDY)) ||
                 Ld->AM == AM65_ZP_IND)                                  &&
                Ld->Arg != 0 && strncmp (Ld->Arg, "sp", 2) != 0         &&
                strncmp (Ld->Arg, "sreg", 4) != 0                        &&
                !CE_IsIOAccess (Ld)                                      &&
                Lx->OPC == OP65_LDX && CE_IsKnownImm (Lx, 0)             &&
                L[3+N]->OPC == OP65_JSR                                  &&
                strcmp (L[3+N]->Arg, "axulong") == 0                     &&
                L[4+N]->OPC == OP65_JSR                                  &&
                strcmp (L[4+N]->Arg, "tosaddeax") == 0                   &&
                !CS_RangeHasLabel (S, I + 1, N + 4)                      &&
                !NZLive (S, I + N + 5)                                 &&
                !CarryLive (S, I + N + 5)                                &&
                (N == 1 || !RegYUsed (S, I + N + 5))) {

                LineInfo*  LI = L[4+N]->LI;
                unsigned   P  = I + N + 5;
                CodeEntry* X;
                CodeLabel* Lab;
                unsigned   Br[3];
                unsigned   K;

                Ins (S, &P, OP65_CLC, AM65_IMP, 0, LI);
                Ins (S, &P, OP65_ADC, Ld->AM, Ld->Arg, LI);
                Br[0] = P;
                Ins (S, &P, OP65_INX, AM65_IMP, 0, LI);
                Br[1] = P;
                Ins (S, &P, OP65_INC, AM65_ZP, "sreg", LI);
                Br[2] = P;
                Ins (S, &P, OP65_INC, AM65_ZP, "sreg+1", LI);

                /* The label goes on the entry after the add */
                X   = CS_GetEntry (S, P);
                Lab = CS_GenLabel (S, X);
                for (K = 3; K-- > 0; ) {
                    CodeEntry* B = NewCodeEntry (K == 0? OP65_BCC : OP65_BNE,
                                                 AM65_BRA, Lab->Name, Lab, LI);
                    CS_InsertEntry (S, B, Br[K]);
                }

                /* Delete push, load, ldx, axulong, call; keep "ldy op" */
                CS_DelEntries (S, I + N + 1, 4);
                CS_DelEntry (S, I);
                ++Changes;
            }
        }

        ++I;
    }

    return Changes;
}



unsigned OptLongMulByte (CodeSeg* S)
/* Search for a long multiplied by a byte:
**
**      jsr pusheax / ldx #$00 / lda op / jsr tosmul0ax (tosumul0ax)
**
** (op immediate, zero page or absolute; ldx and lda in either order), or,
** before the size passes, "jsr pusheax / constant loads / jsr tosmuleax"
** with a constant 0..255, and use the runtime's muleaxy, which needs no
** stack and loops only over the set bits of the byte:
**
**      ldy op / jsr muleaxy
**
** muleaxy keeps Y = op; the helpers leave Y changed, so where they were
** replaced from the constant form Y must not be used afterwards.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I + 3 < CS_GetEntryCount (S)) {

        CodeEntry* L[4];

        if (CS_GetEntries (S, L, I, 4)                                   &&
            L[0]->OPC == OP65_JSR && strcmp (L[0]->Arg, "pusheax") == 0  &&
            L[3]->OPC == OP65_JSR                                        &&
            (strcmp (L[3]->Arg, "tosmul0ax") == 0 ||
             strcmp (L[3]->Arg, "tosumul0ax") == 0)                      &&
            !CS_RangeHasLabel (S, I + 1, 3)) {

            CodeEntry* Ld = (L[1]->OPC == OP65_LDA)? L[1] : L[2];
            CodeEntry* Lx = (L[1]->OPC == OP65_LDA)? L[2] : L[1];

            if (Ld->OPC == OP65_LDA && IsPlainOperand (Ld)               &&
                !CE_IsIOAccess (Ld)                                      &&
                strncmp (Ld->Arg, "sreg", 4) != 0                        &&
                Lx->OPC == OP65_LDX && CE_IsKnownImm (Lx, 0)) {

                unsigned P = I + 4;
                Ins (S, &P, OP65_LDY, Ld->AM, Ld->Arg, L[3]->LI);
                Ins (S, &P, OP65_JSR, AM65_ABS, "muleaxy", L[3]->LI);
                CS_DelEntries (S, I, 4);
                ++Changes;
                ++I;
                continue;
            }
        }

        /* The constant form, before the size passes: pusheax / constant
        ** loads / jsr tosmuleax (tosumuleax) with EAX known to be 0..255.
        */
        if (CS_GetEntries (S, L, I, 1)                                   &&
            L[0]->OPC == OP65_JSR && strcmp (L[0]->Arg, "pusheax") == 0) {

            unsigned   J = I + 1;
            CodeEntry* C = 0;

            while (J < CS_GetEntryCount (S)) {
                C = CS_GetEntry (S, J);
                if (CE_HasLabel (C) || !IsConstLoad (C)) {
                    break;
                }
                ++J;
            }
            if (J > I + 1 && J < CS_GetEntryCount (S)                  &&
                C->OPC == OP65_JSR && !CE_HasLabel (C)                 &&
                (strcmp (C->Arg, "tosmuleax") == 0 ||
                 strcmp (C->Arg, "tosumuleax") == 0)                   &&
                C->RI != 0                                             &&
                RegValIsKnown (C->RI->In.RegA)                         &&
                C->RI->In.RegX == 0                                    &&
                C->RI->In.SRegLo == 0 && C->RI->In.SRegHi == 0         &&
                !RegYUsed (S, J + 1)) {

                unsigned  K  = (unsigned) C->RI->In.RegA & 0xFF;
                LineInfo* LI = C->LI;
                unsigned  P  = J + 1;

                /* Insert first: a label on the push moves on to it */
                Ins (S, &P, OP65_LDY, AM65_IMM, MakeHexArg (K), LI);
                Ins (S, &P, OP65_JSR, AM65_ABS, "muleaxy", LI);
                CS_DelEntries (S, I, J - I + 1);
                ++Changes;
            }
        }

        ++I;
    }

    return Changes;
}
