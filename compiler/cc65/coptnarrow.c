/*****************************************************************************/
/*                                                                           */
/*                                coptnarrow.c                               */
/*                                                                           */
/*   Byte-wide arithmetic, zp pointers, inline longs, branches, indexing     */
/*                                                                           */
/*                                                                           */
/*                                                                           */
/* lynxcc addition, see design/LYNX_LLVMMOS_GAP_DESIGN.md section 17         */
/* (items N1 to N6).                                                         */
/*                                                                           */
/* This software is provided 'as-is', without any expressed or implied       */
/* warranty.  In no event will the authors be held liable for any damages    */
/* arising from the use of this software.                                    */
/*                                                                           */
/*****************************************************************************/



#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* common */
#include "cpu.h"
#include "xsprintf.h"

/* cc65 */
#include "codeent.h"
#include "codeinfo.h"
#include "coptnarrow.h"
#include "error.h"
#include "global.h"



/*****************************************************************************/
/*                             Helper functions                              */
/*****************************************************************************/



int NZUsedAt (CodeSeg* S, unsigned I)
/* Return true if the N or Z flag as it is before entry I may be read by I or
** a later entry before an instruction sets both again. Conservative: a
** label, a jump, a return or the end of the segment count as a use.
*/
{
    unsigned Start = I;
    while (I < CS_GetEntryCount (S)) {
        const CodeEntry* E = CS_GetEntry (S, I);
        if (I > Start && CE_HasLabel (E)) {
            return 1;
        }
        if ((E->Info & (OF_CBRA | OF_UBRA | OF_RET)) != 0 ||
            E->OPC == OP65_PHP || E->OPC == OP65_JSR || E->OPC == OP65_JMP ||
            E->OPC == OP65_BRK || E->OPC == OP65_RTI) {
            /* A conditional branch reads them; for the rest, don't know */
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
                /* Sets N and Z (reading C at most) */
                return 0;
            default:
                break;
        }
        ++I;
    }
    return 1;
}



static void Ins (CodeSeg* S, unsigned* I, opc_t OPC, am_t AM, const char* Arg,
                 LineInfo* LI)
/* Insert one instruction at *I and advance *I */
{
    CodeEntry* X = NewCodeEntry (OPC, AM, Arg, 0, LI);
    CS_InsertEntry (S, X, (*I)++);
}



/*****************************************************************************/
/*            N1: byte-wide arithmetic when X is not used later              */
/*****************************************************************************/



static int ParseHelper (const char* Name, const char* Prefix, unsigned* N)
/* If Name is Prefix followed by a single digit 1..9 or "10", set *N and
** return true. "Prefix" + "y" sets *N to 0.
*/
{
    size_t Len = strlen (Prefix);
    if (strncmp (Name, Prefix, Len) != 0) {
        return 0;
    }
    Name += Len;
    if (Name[0] == 'y' && Name[1] == '\0') {
        *N = 0;
        return 1;
    }
    if (Name[0] >= '1' && Name[0] <= '9' && Name[1] == '\0') {
        *N = Name[0] - '0';
        return 1;
    }
    if (strcmp (Name, "10") == 0) {
        *N = 10;
        return 1;
    }
    return 0;
}



unsigned OptNarrowX (CodeSeg* S)
/* A 16-bit helper whose result high byte is never used only needs its low
** byte, which depends only on the low byte of its input. Replace
**
**      jsr incaxN / incaxy / decaxN / decaxy      (ldy #n in front for y)
**
** by "clc / adc #n" ("ina" for 1) or "sec / sbc #n" ("dea" for 1), and
**
**      jsr mulaxN      (N = 3, 5, 6, 7, 9, 10)
**
** by shifts and an add or subtract of the operand kept in ptr1 (which the
** helper changes as well). Only done if X is not used later and the next
** instruction does not test the flags the call left.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;
    int C02 = (CPUIsets[CPU] & CPU_ISET_65SC02) != 0;

    while (I < CS_GetEntryCount (S)) {

        CodeEntry* E = CS_GetEntry (S, I);
        unsigned N;
        int Kind = 0;           /* 1 inc, 2 dec, 3 mul */

        if (E->OPC == OP65_JSR) {
            if (ParseHelper (E->Arg, "incax", &N) && N <= 8) {
                Kind = 1;
            } else if (ParseHelper (E->Arg, "decax", &N) && N <= 8) {
                Kind = 2;
            } else if (ParseHelper (E->Arg, "mulax", &N) &&
                       (N == 3 || N == 5 || N == 6 || N == 7 || N == 9 ||
                        N == 10)) {
                /* Inline is a few bytes longer than the call */
                Kind = (S->CodeSizeFactor >= 100)? 3 : 0;
            }
        }

        if (Kind != 0 && N == 0) {
            /* The y variants: the count must be known */
            if (E->RI == 0 || !RegValIsKnown (E->RI->In.RegY)) {
                Kind = 0;
            } else {
                N = (unsigned) E->RI->In.RegY & 0xFF;
            }
        }

        if (Kind != 0                               &&
            !RegXUsed (S, I+1)                      &&
            !NZUsedAt (S, I+1)) {

            LineInfo* LI = E->LI;
            unsigned  P  = I + 1;

            if (Kind == 1 || Kind == 2) {
                if (N == 0) {
                    /* Nothing to add: just drop the call */
                } else if (N == 1 && C02) {
                    Ins (S, &P, Kind == 1? OP65_INA : OP65_DEA, AM65_IMP, 0, LI);
                } else {
                    Ins (S, &P, Kind == 1? OP65_CLC : OP65_SEC, AM65_IMP, 0, LI);
                    Ins (S, &P, Kind == 1? OP65_ADC : OP65_SBC, AM65_IMM,
                         MakeHexArg (N), LI);
                }
            } else {
                /* x3:  sta ptr1 / asl / clc / adc ptr1
                ** x5:  sta ptr1 / asl / asl / clc / adc ptr1
                ** x6:  x3 / asl         x10: x5 / asl
                ** x7:  sta ptr1 / asl / asl / asl / sec / sbc ptr1
                ** x9:  sta ptr1 / asl / asl / asl / clc / adc ptr1
                */
                unsigned Base = (N == 6)? 3 : (N == 10)? 5 : N;
                unsigned Shifts = (Base == 3)? 1 : (Base == 5)? 2 : 3;
                Ins (S, &P, OP65_STA, AM65_ZP, "ptr1", LI);
                while (Shifts--) {
                    Ins (S, &P, OP65_ASL, AM65_ACC, "a", LI);
                }
                if (Base == 7) {
                    Ins (S, &P, OP65_SEC, AM65_IMP, 0, LI);
                    Ins (S, &P, OP65_SBC, AM65_ZP, "ptr1", LI);
                } else {
                    Ins (S, &P, OP65_CLC, AM65_IMP, 0, LI);
                    Ins (S, &P, OP65_ADC, AM65_ZP, "ptr1", LI);
                }
                if (N == 6 || N == 10) {
                    Ins (S, &P, OP65_ASL, AM65_ACC, "a", LI);
                }
            }

            /* Remove the call */
            CS_DelEntry (S, I);
            ++Changes;
        }

        ++I;
    }

    return Changes;
}



/*****************************************************************************/
/*         N2: use zero page pointers in place of copies (*p++ etc.)         */
/*****************************************************************************/



static int SplitZpArg (const char* Arg, char* Base, unsigned Size, long* Offs)
/* Split a symbolic zero page argument "sym", "sym+3" or "sym+30+1" into the
** symbol and a numeric offset. Return false if the argument has another form.
*/
{
    unsigned I = 0;
    *Offs = 0;
    if (Arg == 0 || Arg[0] == '\0' || Arg[0] == '$' || Arg[0] == '<' ||
        Arg[0] == '>' || Arg[0] == '(') {
        return 0;
    }
    while (Arg[I] != '\0' && Arg[I] != '+' && Arg[I] != '-') {
        if (I + 1 >= Size) {
            return 0;
        }
        Base[I] = Arg[I];
        ++I;
    }
    Base[I] = '\0';
    while (Arg[I] == '+') {
        char* End;
        long V = strtol (Arg + I + 1, &End, 10);
        if (End == Arg + I + 1) {
            return 0;
        }
        *Offs += V;
        I = (unsigned) (End - Arg);
    }
    return Arg[I] == '\0';
}



typedef struct ZpPair ZpPair;
struct ZpPair {
    char        Base[64];
    long        Offs;
    const char* Lo;             /* Argument text of the low byte */
};



static int MakeZpPair (ZpPair* P, const CodeEntry* Lo, const CodeEntry* Hi)
/* Set up P for the two-byte zero page variable read or written by Lo and Hi
** (Hi's argument must be Lo's + 1). Return false if they don't form one.
*/
{
    char B[64];
    long O;
    if (Lo->AM != AM65_ZP || Hi->AM != AM65_ZP) {
        return 0;
    }
    if (!SplitZpArg (Lo->Arg, P->Base, sizeof (P->Base), &P->Offs) ||
        !SplitZpArg (Hi->Arg, B, sizeof (B), &O)                   ||
        strcmp (B, P->Base) != 0 || O != P->Offs + 1) {
        return 0;
    }
    P->Lo = Lo->Arg;
    return 1;
}



static int TouchesPair (const CodeEntry* E, const ZpPair* P)
/* Return true if E may read or write either byte of P (also through an
** indexed access based on the same symbol).
*/
{
    char B[64];
    long O;
    if (E->Arg == 0 || E->AM == AM65_IMM || E->AM == AM65_BRA) {
        return 0;
    }
    if (!SplitZpArg (E->Arg, B, sizeof (B), &O)) {
        /* "(x)", numeric or other: only a match if the text contains it */
        return strstr (E->Arg, P->Base) != 0;
    }
    if (strcmp (B, P->Base) != 0) {
        return 0;
    }
    switch (E->AM) {
        case AM65_ZP: case AM65_ABS:
            return O == P->Offs || O == P->Offs + 1;
        case AM65_ZP_IND: case AM65_ZP_INDY:
            /* Reads O and O+1 as a pointer */
            return O + 1 >= P->Offs && O <= P->Offs + 1;
        default:
            /* Indexed: anything */
            return 1;
    }
}



static int ReadsOnly (const CodeEntry* E)
/* Return true if E only reads its memory operand (or uses it as a pointer) */
{
    if (E->AM == AM65_ZP_IND || E->AM == AM65_ZP_INDY) {
        /* The operand bytes are only read as the pointer */
        return 1;
    }
    switch (E->OPC) {
        case OP65_LDA: case OP65_LDX: case OP65_LDY: case OP65_CMP:
        case OP65_CPX: case OP65_CPY: case OP65_ADC: case OP65_SBC:
        case OP65_AND: case OP65_ORA: case OP65_EOR: case OP65_BIT:
            return 1;
        default:
            return 0;
    }
}



int CUsedAt (CodeSeg* S, unsigned I)
/* Return true if the carry as it is before entry I may be read before it is
** set again (conservative, like NZUsedAt).
*/
{
    unsigned Start = I;
    while (I < CS_GetEntryCount (S)) {
        const CodeEntry* E = CS_GetEntry (S, I);
        if (I > Start && CE_HasLabel (E)) {
            return 1;
        }
        if ((E->Info & (OF_CBRA | OF_UBRA | OF_RET)) != 0 ||
            E->OPC == OP65_JSR || E->OPC == OP65_JMP) {
            return 1;
        }
        switch (E->OPC) {
            case OP65_ADC: case OP65_SBC: case OP65_ROL: case OP65_ROR:
            case OP65_PHP:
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



static unsigned MatchPostStep (CodeSeg* S, unsigned I, ZpPair* P, long* Step)
/* Match a post-increment/decrement of a zero page pointer that keeps the old
** value in regsave, starting at I:
**
**      lda zp / ldx zp+1 / sta regsave / stx regsave+1
**      ina / bne L / inx / L:          or  clc / adc #n / bcc L / inx / L:
**                                      or  jsr incaxN / decaxN
**      sta zp / stx zp+1
**
** Return the number of entries matched (0 if none), set P and *Step.
*/
{
    CodeEntry* L[11];
    unsigned   N;
    unsigned   K;

    if (!CS_GetEntries (S, L, I, 7)) {
        return 0;
    }
    if (L[0]->OPC != OP65_LDA || L[1]->OPC != OP65_LDX       ||
        !MakeZpPair (P, L[0], L[1])                           ||
        L[2]->OPC != OP65_STA || L[2]->AM != AM65_ZP          ||
        strcmp (L[2]->Arg, "regsave") != 0                    ||
        L[3]->OPC != OP65_STX || L[3]->AM != AM65_ZP          ||
        strcmp (L[3]->Arg, "regsave+1") != 0                  ||
        CS_RangeHasLabel (S, I+1, 3)) {
        return 0;
    }

    if (L[4]->OPC == OP65_JSR && ParseHelper (L[4]->Arg, "incax", &N) &&
        N >= 1 && N <= 8) {
        *Step = (long) N;
        K = 5;
    } else if (L[4]->OPC == OP65_JSR && ParseHelper (L[4]->Arg, "decax", &N) &&
               N >= 1 && N <= 8) {
        *Step = -(long) N;
        K = 5;
    } else if (L[4]->OPC == OP65_INA                          &&
               L[5]->OPC == OP65_BNE && L[5]->JumpTo != 0     &&
               L[6]->OPC == OP65_INX                          &&
               CS_GetEntries (S, L+7, I+7, 1)                 &&
               L[5]->JumpTo->Owner == L[7]                    &&
               CollCount (&L[5]->JumpTo->JumpFrom) == 1       &&
               !CS_RangeHasLabel (S, I+4, 3)                  &&
               CE_GetLabelCount (L[7]) == 1) {
        *Step = 1;
        K = 7;
    } else if (L[4]->OPC == OP65_CLC                          &&
               L[5]->OPC == OP65_ADC && CE_IsConstImm (L[5])  &&
               L[5]->Num >= 1 && L[5]->Num <= 255             &&
               L[6]->OPC == OP65_BCC && L[6]->JumpTo != 0     &&
               CS_GetEntries (S, L+7, I+7, 2)                 &&
               L[7]->OPC == OP65_INX                          &&
               L[6]->JumpTo->Owner == L[8]                    &&
               CollCount (&L[6]->JumpTo->JumpFrom) == 1       &&
               !CS_RangeHasLabel (S, I+4, 4)                  &&
               CE_GetLabelCount (L[8]) == 1) {
        *Step = (long) L[5]->Num;
        K = 8;
    } else {
        return 0;
    }

    /* The stores back */
    if (!CS_GetEntries (S, L+K, I+K, 2)                       ||
        L[K]->OPC != OP65_STA || L[K]->AM != AM65_ZP          ||
        strcmp (L[K]->Arg, L[0]->Arg) != 0                    ||
        L[K+1]->OPC != OP65_STX || L[K+1]->AM != AM65_ZP      ||
        strcmp (L[K+1]->Arg, L[1]->Arg) != 0                  ||
        CE_HasLabel (L[K+1])) {
        return 0;
    }
    if (K == 5 && CE_HasLabel (L[K])) {
        return 0;
    }
    return K + 2;
}



static int InsertStep (CodeSeg* S, unsigned P, const ZpPair* Z, const char* Hi,
                       long Step, LineInfo* LI)
/* Insert code that adds Step to the pointer Z in front of entry P. Return
** the number of entries inserted.
*/
{
    unsigned   Start = P;
    CodeEntry* Next  = CS_GetEntry (S, P);
    CodeLabel* Lbl   = CS_GenLabel (S, Next);
    CodeEntry* X;

    if (Step == 1) {
        /* inc zp / bne L / inc zp+1 / L: */
        Ins (S, &P, OP65_INC, AM65_ZP, Z->Lo, LI);
        X = NewCodeEntry (OP65_BNE, AM65_BRA, Lbl->Name, Lbl, LI);
        CS_InsertEntry (S, X, P++);
        Ins (S, &P, OP65_INC, AM65_ZP, Hi, LI);
    } else if (Step == -1) {
        /* lda zp / bne L / dec zp+1 / L: dec zp, the dec after the label */
        CodeEntry* D;
        Ins (S, &P, OP65_LDA, AM65_ZP, Z->Lo, LI);
        D = NewCodeEntry (OP65_DEC, AM65_ZP, Z->Lo, 0, LI);
        X = NewCodeEntry (OP65_BNE, AM65_BRA, 0, 0, LI);
        CS_InsertEntry (S, X, P++);
        Ins (S, &P, OP65_DEC, AM65_ZP, Hi, LI);
        CS_InsertEntry (S, D, P++);
        /* Branch to the dec zp */
        Lbl = CS_GenLabel (S, D);
        CS_GetEntry (S, Start + 1)->JumpTo = 0;
        CS_DelEntry (S, Start + 1);
        X = NewCodeEntry (OP65_BNE, AM65_BRA, Lbl->Name, Lbl, LI);
        CS_InsertEntry (S, X, Start + 1);
    } else if (Step > 0) {
        /* lda zp / clc / adc #n / sta zp / bcc L / inc zp+1 / L: */
        Ins (S, &P, OP65_LDA, AM65_ZP, Z->Lo, LI);
        Ins (S, &P, OP65_CLC, AM65_IMP, 0, LI);
        Ins (S, &P, OP65_ADC, AM65_IMM, MakeHexArg ((unsigned) Step), LI);
        Ins (S, &P, OP65_STA, AM65_ZP, Z->Lo, LI);
        X = NewCodeEntry (OP65_BCC, AM65_BRA, Lbl->Name, Lbl, LI);
        CS_InsertEntry (S, X, P++);
        Ins (S, &P, OP65_INC, AM65_ZP, Hi, LI);
    } else {
        /* lda zp / sec / sbc #n / sta zp / bcs L / dec zp+1 / L: */
        Ins (S, &P, OP65_LDA, AM65_ZP, Z->Lo, LI);
        Ins (S, &P, OP65_SEC, AM65_IMP, 0, LI);
        Ins (S, &P, OP65_SBC, AM65_IMM, MakeHexArg ((unsigned) -Step), LI);
        Ins (S, &P, OP65_STA, AM65_ZP, Z->Lo, LI);
        X = NewCodeEntry (OP65_BCS, AM65_BRA, Lbl->Name, Lbl, LI);
        CS_InsertEntry (S, X, P++);
        Ins (S, &P, OP65_DEC, AM65_ZP, Hi, LI);
    }
    return (int) (P - Start);
}



unsigned OptPtrPostInc (CodeSeg* S)
/* For p++ / p-- on a pointer in zero page (register variable or zero page
** local), cc65 copies the old value to regsave, updates the pointer through
** A/X and then uses regsave (often copied on to ptr1) as the pointer:
**
**      lda zp / ldx zp+1 / sta regsave / stx regsave+1
**      <add or subtract the step> / sta zp / stx zp+1
**      ... lda (regsave),y / sta (regsave) / lda regsave ...
**
** Use the pointer itself instead and step it in place after its last use:
**
**      ... lda (zp),y / sta (zp) / lda zp ...
**      inc zp / bne L / inc zp+1 / L:                  (step +1)
**
** Done if A and X are not used after the original sequence, nothing up to
** the step touches the pointer, regsave is dead afterwards, and the flags the
** step code changes are not used where it is inserted. Matches are handled
** from the end of the function backwards, so that *d++ = *s++ handles s
** first.
*/
{
    unsigned Changes = 0;
    unsigned I = CS_GetEntryCount (S);

    while (I-- > 0) {

        ZpPair   Z;
        long     Step;
        unsigned Len = MatchPostStep (S, I, &Z, &Step);
        unsigned K, J, Stop, LastUse, P;
        char     Hi[80];
        int      NeedA, NeedC;

        if (Len == 0) {
            continue;
        }
        K = I + Len;
        if (K >= CS_GetEntryCount (S) || RegAXUsed (S, K)) {
            continue;
        }

        /* Scan forward for the uses of regsave */
        LastUse = K;            /* insertion lower bound: just behind */
        Stop = K;
        for (J = K; J < CS_GetEntryCount (S); ++J) {
            const CodeEntry* E = CS_GetEntry (S, J);
            int UsesSave;
            if ((J > K && CE_HasLabel (E))                       ||
                (E->Info & (OF_CBRA | OF_UBRA | OF_RET)) != 0    ||
                E->OPC == OP65_JSR || E->OPC == OP65_JMP         ||
                TouchesPair (E, &Z)) {
                break;
            }
            UsesSave = E->Arg != 0 && E->AM != AM65_IMM && E->AM != AM65_BRA &&
                       strncmp (E->Arg, "regsave", 7) == 0;
            if (UsesSave) {
                if (!ReadsOnly (E)                               ||
                    (strcmp (E->Arg, "regsave") != 0 &&
                     strcmp (E->Arg, "regsave+1") != 0)          ||
                    ((E->AM == AM65_ZP_IND || E->AM == AM65_ZP_INDY) &&
                     strcmp (E->Arg, "regsave") != 0)            ||
                    (E->AM != AM65_ZP && E->AM != AM65_ZP_IND &&
                     E->AM != AM65_ZP_INDY)) {
                    /* Written, or used in another way: stop here */
                    break;
                }
                LastUse = J + 1;
            }
        }
        Stop = J;
        if (Stop >= CS_GetEntryCount (S) ||
            (GetRegInfo (S, Stop, REG_SAVE) & REG_SAVE) != 0) {
            continue;
        }

        /* Find the latest insertion point in LastUse..Stop where the step
        ** code does not disturb anything.
        */
        NeedA = (Step != 1);
        NeedC = (Step != 1 && Step != -1);
        for (P = Stop + 1; P-- > LastUse; ) {
            if (!NZUsedAt (S, P)                       &&
                (!NeedA || !RegAUsed (S, P))           &&
                (!NeedC || !CUsedAt (S, P))) {
                break;
            }
            if (P == LastUse) {
                P = (unsigned) -1;
                break;
            }
        }
        if (P == (unsigned) -1 || P < LastUse) {
            continue;
        }

        /* Rewrite the uses of regsave between K and P */
        for (J = K; J < P; ++J) {
            CodeEntry* E = CS_GetEntry (S, J);
            if (E->Arg != 0 && E->AM != AM65_IMM && E->AM != AM65_BRA) {
                if (strcmp (E->Arg, "regsave") == 0) {
                    CE_SetArg (E, Z.Lo);
                    CE_ReplaceOPC (E, E->OPC);  /* Refresh Use/Chg */
                } else if (strcmp (E->Arg, "regsave+1") == 0) {
                    CE_SetArg (E, CS_GetEntry (S, I+1)->Arg);
                    CE_ReplaceOPC (E, E->OPC);
                }
            }
        }

        /* Insert the step, then delete the original sequence front first so
        ** its internal label goes away with its last reference.
        */
        strncpy (Hi, CS_GetEntry (S, I+1)->Arg, sizeof (Hi) - 1);
        Hi[sizeof (Hi) - 1] = '\0';
        InsertStep (S, P, &Z, Hi, Step, CS_GetEntry (S, I)->LI);
        for (J = 0; J < Len; ++J) {
            CS_DelEntry (S, I);
        }

        ++Changes;
    }

    return Changes;
}



unsigned OptPtrAlias (CodeSeg* S)
/* Search for a copy of a zero page pointer into ptr1/ptr2 that is only used
** as a pointer:
**
**      lda zp+1 / sta ptr1+1 / lda zp / sta ptr1      (or lo first, or
**      lda zp / ldx zp+1 / sta ptr1 / stx ptr1+1)
**      ... lda (ptr1),y / sta (ptr1) ...
**
** and use the original pointer: (zp),y / (zp). The stores to ptr1 go; the
** loads are left for OptUnusedLoads. Done if nothing up to the last use
** changes zp or ptr1 and ptr1 is dead afterwards.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I < CS_GetEntryCount (S)) {

        CodeEntry* L[4];
        ZpPair     Z, P;
        int        StLo, StHi;          /* Indices (relative) of the stores */
        const char* PtrName;
        unsigned   PtrReg;
        unsigned   J, Stop, LastUse;
        int        Ok = 0;

        if (!CS_GetEntries (S, L, I, 4) || CS_RangeHasLabel (S, I+1, 3)) {
            ++I;
            continue;
        }

        /* lda zp+1 / sta P+1 / lda zp / sta P */
        if (L[0]->OPC == OP65_LDA && L[1]->OPC == OP65_STA &&
            L[2]->OPC == OP65_LDA && L[3]->OPC == OP65_STA &&
            MakeZpPair (&Z, L[2], L[0]) && MakeZpPair (&P, L[3], L[1])) {
            StLo = 3; StHi = 1; Ok = 1;
        } else if (L[0]->OPC == OP65_LDA && L[1]->OPC == OP65_STA &&
                   L[2]->OPC == OP65_LDA && L[3]->OPC == OP65_STA &&
                   MakeZpPair (&Z, L[0], L[2]) && MakeZpPair (&P, L[1], L[3])) {
            StLo = 1; StHi = 3; Ok = 1;
        } else if (L[0]->OPC == OP65_LDA && L[1]->OPC == OP65_LDX &&
                   L[2]->OPC == OP65_STA && L[3]->OPC == OP65_STX &&
                   MakeZpPair (&Z, L[0], L[1]) && MakeZpPair (&P, L[2], L[3])) {
            StLo = 2; StHi = 3; Ok = 1;
        }
        if (!Ok) {
            ++I;
            continue;
        }
        if (strcmp (P.Lo, "ptr1") == 0) {
            PtrName = "ptr1"; PtrReg = REG_PTR1;
        } else if (strcmp (P.Lo, "ptr2") == 0) {
            PtrName = "ptr2"; PtrReg = REG_PTR2;
        } else {
            ++I;
            continue;
        }
        if (strcmp (Z.Base, "ptr1") == 0 || strcmp (Z.Base, "ptr2") == 0 ||
            strcmp (Z.Base, "sp") == 0 || strcmp (Z.Base, "regsave") == 0) {
            ++I;
            continue;
        }

        /* Scan the uses */
        LastUse = 0;
        for (J = I + 4; J < CS_GetEntryCount (S); ++J) {
            const CodeEntry* E = CS_GetEntry (S, J);
            if (CE_HasLabel (E)                                    ||
                (E->Info & (OF_CBRA | OF_UBRA | OF_RET)) != 0      ||
                E->OPC == OP65_JSR || E->OPC == OP65_JMP) {
                break;
            }
            if (TouchesPair (E, &Z) && !ReadsOnly (E)) {
                break;
            }
            if (TouchesPair (E, &P)) {
                if ((E->AM == AM65_ZP_IND || E->AM == AM65_ZP_INDY) &&
                    strcmp (E->Arg, PtrName) == 0) {
                    LastUse = J;
                    continue;
                }
                break;
            }
        }
        Stop = J;
        if (LastUse == 0 || Stop >= CS_GetEntryCount (S) ||
            (GetRegInfo (S, Stop, PtrReg) & PtrReg) != 0) {
            ++I;
            continue;
        }

        /* Rewrite */
        for (J = I + 4; J <= LastUse; ++J) {
            CodeEntry* E = CS_GetEntry (S, J);
            if ((E->AM == AM65_ZP_IND || E->AM == AM65_ZP_INDY) &&
                strcmp (E->Arg, PtrName) == 0) {
                CE_SetArg (E, Z.Lo);
                CE_ReplaceOPC (E, E->OPC);      /* Refresh Use/Chg */
            }
        }
        /* Delete the two stores, the later one first */
        if (StLo > StHi) {
            CS_DelEntry (S, I + StLo);
            CS_DelEntry (S, I + StHi);
        } else {
            CS_DelEntry (S, I + StHi);
            CS_DelEntry (S, I + StLo);
        }
        ++Changes;
        ++I;
    }

    return Changes;
}



/*****************************************************************************/
/*                N3: inline 32-bit operations on known longs                */
/*****************************************************************************/



static int IsByteOf (const char* Arg, const ZpPair* L, long N)
/* Return true if Arg names byte N of the variable L */
{
    char B[64];
    long O;
    return SplitZpArg (Arg, B, sizeof (B), &O) && strcmp (B, L->Base) == 0 &&
           O == L->Offs + N;
}



static int MatchLongLoad (CodeSeg* S, unsigned I, ZpPair* L)
/* Match the load of a static or zero page long into EAX at I:
**
**      lda m+3 / sta sreg+1 / lda m+2 / sta sreg / ldx m+1 / lda m
*/
{
    CodeEntry* E[6];
    if (!CS_GetEntries (S, E, I, 6) || CS_RangeHasLabel (S, I+1, 5)) {
        return 0;
    }
    if (E[5]->OPC != OP65_LDA ||
        (E[5]->AM != AM65_ZP && E[5]->AM != AM65_ABS) ||
        !SplitZpArg (E[5]->Arg, L->Base, sizeof (L->Base), &L->Offs) ||
        CE_IsIOAccess (E[5])) {
        return 0;
    }
    L->Lo = E[5]->Arg;
    return E[0]->OPC == OP65_LDA && E[0]->AM == E[5]->AM &&
           IsByteOf (E[0]->Arg, L, 3)                       &&
           E[1]->OPC == OP65_STA && E[1]->AM == AM65_ZP     &&
           strcmp (E[1]->Arg, "sreg+1") == 0                &&
           E[2]->OPC == OP65_LDA && E[2]->AM == E[5]->AM    &&
           IsByteOf (E[2]->Arg, L, 2)                       &&
           E[3]->OPC == OP65_STA && E[3]->AM == AM65_ZP     &&
           strcmp (E[3]->Arg, "sreg") == 0                  &&
           E[4]->OPC == OP65_LDX && E[4]->AM == E[5]->AM    &&
           IsByteOf (E[4]->Arg, L, 1);
}



static int LongOpKind (const char* Name, opc_t* OPC, int* Sub)
/* Return true if Name is a long operator we inline; set the opcode */
{
    *Sub = 0;
    if (strcmp (Name, "tosaddeax") == 0) {
        *OPC = OP65_ADC;
    } else if (strcmp (Name, "tossubeax") == 0) {
        *OPC = OP65_ADC;
        *Sub = 1;
    } else if (strcmp (Name, "tosandeax") == 0) {
        *OPC = OP65_AND;
    } else if (strcmp (Name, "tosoreax") == 0) {
        *OPC = OP65_ORA;
    } else if (strcmp (Name, "tosxoreax") == 0) {
        *OPC = OP65_EOR;
    } else {
        return 0;
    }
    return 1;
}



static int HarmlessLongCall (const char* Name)
/* Calls that may appear between the push and the op: they work on EAX
** (and Y, tmp1) only.
*/
{
    static const char* const Tab[] = {
        "asreax1", "asreax2", "asreax3", "asreax4",
        "axlong", "axulong", "compleax", "negeax",
        "shleax1", "shleax2", "shleax3", "shleax4",
        "shreax1", "shreax2", "shreax3", "shreax4",
    };
    unsigned I;
    for (I = 0; I < sizeof (Tab) / sizeof (Tab[0]); ++I) {
        if (strcmp (Name, Tab[I]) == 0) {
            return 1;
        }
    }
    return 0;
}



static void ByteName (char* Buf, unsigned Size, const ZpPair* L, unsigned N)
/* Name of byte N of the long L, in the "sym+offs+n" style cc65 uses */
{
    if (N == 0) {
        strncpy (Buf, L->Lo, Size - 1);
        Buf[Size - 1] = '\0';
    } else {
        snprintf (Buf, Size, "%s+%u", L->Lo, N);
    }
}



static void InsertLongOp (CodeSeg* S, unsigned* P, opc_t OPC, int Sub,
                          const char* const* B, am_t AM, int StoreBack,
                          int KeepResult, LineInfo* LI)
/* Insert EAX = B op EAX (B - EAX for Sub) at *P. B are the names of the four
** bytes of the memory operand. With StoreBack, the result is also stored
** to B. With KeepResult, EAX holds the result afterwards.
*/
{
    unsigned N;
    for (N = 0; N < 4; ++N) {
        /* Get byte N into A */
        if (N == 1) {
            Ins (S, P, OP65_TXA, AM65_IMP, 0, LI);
        } else if (N == 2) {
            Ins (S, P, OP65_LDA, AM65_ZP, "sreg", LI);
        } else if (N == 3) {
            Ins (S, P, OP65_LDA, AM65_ZP, "sreg+1", LI);
        }
        if (Sub) {
            Ins (S, P, OP65_EOR, AM65_IMM, "$FF", LI);
        }
        if (N == 0 && OPC == OP65_ADC) {
            Ins (S, P, Sub? OP65_SEC : OP65_CLC, AM65_IMP, 0, LI);
        }
        Ins (S, P, OPC, AM, B[N], LI);
        if (StoreBack) {
            Ins (S, P, OP65_STA, AM, B[N], LI);
        }
        if (KeepResult) {
            if (N == 0) {
                Ins (S, P, OP65_PHA, AM65_IMP, 0, LI);
            } else if (N == 1) {
                Ins (S, P, OP65_TAX, AM65_IMP, 0, LI);
            } else if (N == 2) {
                Ins (S, P, OP65_STA, AM65_ZP, "sreg", LI);
            } else {
                Ins (S, P, OP65_STA, AM65_ZP, "sreg+1", LI);
                Ins (S, P, OP65_PLA, AM65_IMP, 0, LI);
            }
        }
    }
}



unsigned OptLongOps (CodeSeg* S)
/* Inline long add, subtract, and, or and xor whose left operand is a static
** or zero page long:
**
**      <load m into EAX> / jsr pusheax / <rhs into EAX> / jsr tosaddeax
**  ->  <rhs into EAX> / clc / adc m / pha / txa / adc m+1 / tax / ...
**
** and long op-assignments to such a variable:
**
**      ldy #<(m) / sty ptr1 / ldy #>(m) / jsr laddeq (lsubeq)
**  ->  clc / adc m / sta m / ... (the result kept in EAX if used)
**
** The rhs code must not change m or use the C stack, and may only call
** helpers that work on EAX.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I < CS_GetEntryCount (S)) {

        CodeEntry* E = CS_GetEntry (S, I);

        if (CE_IsCallTo (E, "pusheax")) {

            ZpPair   L;
            unsigned J;
            opc_t    OPC = OP65_NOP;
            int      Sub = 0;
            int      Ok = 1;
            ZpPair   Hi;

            /* The lhs must be loaded from a variable right before the push.
            ** Saving a computed lhs to ptr1/ptr2 instead was tried: it costs
            ** more bytes than the calls and saves little (design 17.3).
            */
            if (I < 6 || CE_HasLabel (E) || !MatchLongLoad (S, I - 6, &L)) {
                ++I;
                continue;
            }
            Hi = L;
            Hi.Offs += 2;

            /* Find the op */
            for (J = I + 1; J < CS_GetEntryCount (S); ++J) {
                const CodeEntry* R = CS_GetEntry (S, J);
                if (CE_HasLabel (R) || (R->Info & OF_BRA) != 0 ||
                    (R->Info & OF_RET) != 0) {
                    Ok = 0;
                    break;
                }
                if (R->OPC == OP65_JSR) {
                    if (LongOpKind (R->Arg, &OPC, &Sub)) {
                        break;
                    }
                    if (!HarmlessLongCall (R->Arg)) {
                        Ok = 0;
                        break;
                    }
                }
                if (R->Arg != 0 && R->AM != AM65_IMM && R->AM != AM65_BRA &&
                    (strncmp (R->Arg, "sp", 2) == 0 ||
                     strstr (R->Arg, "(sp)") != 0)) {
                    Ok = 0;
                    break;
                }
                if ((TouchesPair (R, &L) || TouchesPair (R, &Hi)) &&
                    !ReadsOnly (R)) {
                    Ok = 0;
                    break;
                }
            }

            if (Ok && J < CS_GetEntryCount (S) && !NZUsedAt (S, J + 1)) {

                CodeEntry* Op = CS_GetEntry (S, J);
                LineInfo*  LI = Op->LI;
                char       Buf[4][80];
                const char* B[4];
                unsigned   N, P;
                am_t       AM;

                for (N = 0; N < 4; ++N) {
                    ByteName (Buf[N], sizeof (Buf[N]), &L, N);
                    B[N] = Buf[N];
                }
                AM = CS_GetEntry (S, I - 1)->AM;

                /* The op */
                P = J + 1;
                InsertLongOp (S, &P, OPC, Sub, B, AM, 0, 1, LI);
                CS_DelEntry (S, J);

                /* The push, and the lhs load if nothing else needs it */
                if (!RegEAXUsed (S, I + 1)) {
                    CS_DelEntry (S, I);
                    CS_DelEntries (S, I - 6, 6);
                    I -= 6;
                } else {
                    CS_DelEntry (S, I);
                }
                ++Changes;
            }

        } else if ((CE_IsCallTo (E, "laddeq") || CE_IsCallTo (E, "lsubeq")) &&
                   I >= 3) {

            /* ldy #<(m) / sty ptr1 / ldy #>(m) / jsr laddeq */
            CodeEntry* L[3];
            char       Sym[80];
            size_t     Len;
            ZpPair     M;
            int        Sub = CE_IsCallTo (E, "lsubeq");

            if (CS_GetEntries (S, L, I - 3, 3)                       &&
                !CS_RangeHasLabel (S, I - 2, 3)                      &&
                L[0]->OPC == OP65_LDY && L[0]->AM == AM65_IMM        &&
                strncmp (L[0]->Arg, "<(", 2) == 0                    &&
                L[1]->OPC == OP65_STY && L[1]->AM == AM65_ZP         &&
                strcmp (L[1]->Arg, "ptr1") == 0                      &&
                L[2]->OPC == OP65_LDY && L[2]->AM == AM65_IMM        &&
                strncmp (L[2]->Arg, ">(", 2) == 0                    &&
                strcmp (L[0]->Arg + 1, L[2]->Arg + 1) == 0           &&
                (Len = strlen (L[0]->Arg)) > 3 && Len - 3 < sizeof (Sym) &&
                L[0]->Arg[Len-1] == ')'                              &&
                (memcpy (Sym, L[0]->Arg + 2, Len - 3), Sym[Len-3] = '\0',
                 SplitZpArg (Sym, M.Base, sizeof (M.Base), &M.Offs)) &&
                (GetRegInfo (S, I + 1, REG_PTR1) & REG_PTR1) == 0    &&
                !NZUsedAt (S, I + 1)) {

                char        Buf[4][80];
                const char* B[4];
                unsigned    N, P = I + 1;
                int         Keep = RegEAXUsed (S, I + 1);
                const ZPInfo* Z = GetZPInfo (M.Base);
                am_t        AM = (Z != 0 || strcmp (M.Base, "zplocals") == 0)?
                                 AM65_ZP : AM65_ABS;

                M.Lo = Sym;
                for (N = 0; N < 4; ++N) {
                    ByteName (Buf[N], sizeof (Buf[N]), &M, N);
                    B[N] = Buf[N];
                }
                InsertLongOp (S, &P, OP65_ADC, Sub, B, AM, 1, Keep, E->LI);
                CS_DelEntry (S, I);
                ++Changes;
            }
        }

        ++I;
    }

    return Changes;
}



/*****************************************************************************/
/*             N4: branch on a compare instead of on a 0/1 value             */
/*****************************************************************************/



unsigned OptBoolBranch (CodeSeg* S)
/* A compare whose 0/1 result is merged with another path before it is
** tested:
**
**      cmp ... / jsr boolugt / bra L
**      ...
**  L:  beq T
**  N:  ...
**
** gets the test copied in front of the jump, which then goes to N:
**
**      cmp ... / jsr boolugt / beq T / bra N
**
** OptBoolTrans then turns "jsr boolugt / beq T" into branches on the flags of
** the compare. Registers and flags are the same on every path as before.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I + 1 < CS_GetEntryCount (S)) {

        CodeEntry* E = CS_GetEntry (S, I);
        CodeEntry* J = CS_GetEntry (S, I + 1);
        CodeEntry* T;
        CodeEntry* N;
        unsigned   TI;

        if (E->OPC == OP65_JSR                                 &&
            FindBoolCmpCond (E->Arg) != CMP_INV                &&
            (J->Info & OF_UBRA) != 0 && J->JumpTo != 0         &&
            !CE_HasLabel (J)                                   &&
            (T = J->JumpTo->Owner) != 0                        &&
            (T->Info & OF_ZBRA) != 0 && T->JumpTo != 0         &&
            (TI = CS_GetEntryIndex (S, T)) + 1 < CS_GetEntryCount (S) &&
            TI != I + 2) {

            CodeLabel* NL;
            CodeEntry* X;

            N  = CS_GetEntry (S, TI + 1);
            NL = CS_GenLabel (S, N);

            /* The copy of the test */
            X = NewCodeEntry (T->OPC, AM65_BRA, T->JumpTo->Name, T->JumpTo, J->LI);
            CS_InsertEntry (S, X, I + 1);

            /* The jump goes behind the test now */
            CS_MoveLabelRef (S, J, NL);

            ++Changes;
        }

        ++I;
    }

    return Changes;
}



unsigned OptCarryBranch (CodeSeg* S)
/* Search for a carry turned into 0/1 and tested:
**
**      lda #$00 / rol a [/ eor #$01] / beq T (bne T)
**
** and branch on the carry instead: bcc T (bcs T), with the eor inverted.
** Done if A and the N/Z flags are not used on either path afterwards.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I < CS_GetEntryCount (S)) {

        CodeEntry* L[4];
        unsigned   B;
        int        Inv;

        if (CS_GetEntries (S, L, I, 3)                           &&
            L[0]->OPC == OP65_LDA && CE_IsKnownImm (L[0], 0)     &&
            L[1]->OPC == OP65_ROL && L[1]->AM == AM65_ACC        &&
            !CE_HasLabel (L[1])) {

            if (L[2]->OPC == OP65_EOR && CE_IsKnownImm (L[2], 1) &&
                !CE_HasLabel (L[2])                              &&
                CS_GetEntries (S, L+3, I+3, 1)) {
                Inv = 1;
                B = 3;
            } else {
                Inv = 0;
                B = 2;
            }

            if ((L[B]->OPC == OP65_BEQ || L[B]->OPC == OP65_BNE ||
                 L[B]->OPC == OP65_JEQ || L[B]->OPC == OP65_JNE) &&
                L[B]->JumpTo != 0 && !CE_HasLabel (L[B])         &&
                !RegAUsed (S, I + B + 1)                         &&
                !RegAUsed (S, CS_GetEntryIndex (S, L[B]->JumpTo->Owner)) &&
                !NZUsedAt (S, I + B + 1)                         &&
                !NZUsedAt (S, CS_GetEntryIndex (S, L[B]->JumpTo->Owner))) {

                /* beq: taken if the 0/1 value is 0 */
                int OnZero = (L[B]->OPC == OP65_BEQ || L[B]->OPC == OP65_JEQ);
                int Long   = (L[B]->OPC == OP65_JEQ || L[B]->OPC == OP65_JNE);
                /* value = C (or !C with Inv): taken on zero means C clear */
                int OnCarryClear = OnZero ^ Inv;
                opc_t OPC = OnCarryClear? (Long? OP65_JCC : OP65_BCC)
                                        : (Long? OP65_JCS : OP65_BCS);
                CodeEntry* X = NewCodeEntry (OPC, AM65_BRA, L[B]->JumpTo->Name,
                                             L[B]->JumpTo, L[B]->LI);
                CS_InsertEntry (S, X, I + B + 1);
                CS_DelEntries (S, I, B + 1);
                ++Changes;
            }
        }

        ++I;
    }

    return Changes;
}



/*****************************************************************************/
/*            N5: byte-indexed loads and stores without ptr1                 */
/*****************************************************************************/



static int ImmSym (const CodeEntry* E, char Sel, char* Sym, unsigned Size)
/* If E has an immediate argument "<(sym)" or ">(sym)" (Sel is '<' or '>'),
** copy sym to Sym and return true. Numeric (hardware) addresses are refused.
*/
{
    size_t Len;
    if (E->AM != AM65_IMM || E->Arg == 0 || E->Arg[0] != Sel ||
        E->Arg[1] != '(') {
        return 0;
    }
    Len = strlen (E->Arg);
    if (Len < 4 || E->Arg[Len-1] != ')' || Len - 3 >= Size) {
        return 0;
    }
    memcpy (Sym, E->Arg + 2, Len - 3);
    Sym[Len-3] = '\0';
    if (Sym[0] == '$' || (Sym[0] >= '0' && Sym[0] <= '9')) {
        return 0;
    }
    return 1;
}



unsigned OptIdxLoad (CodeSeg* S)
/* Search for a byte-indexed load of a static array that went through ptr1:
**
**      sta ptr1 / lda #$00 / clc / adc #>(sym) / sta ptr1+1
**      ldy #<(sym) [/ ldx #n] / lda (ptr1),y
**
** (A holds the byte index) and replace it by
**
**      tay [/ ldx #n] / lda sym,y [/ ldy #<(sym)]
**
** which reads the same address for every index 0..255. The ldy at the end
** restores Y when it may be used later (and the flags allow it). Done if
** ptr1 is not used afterwards.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I < CS_GetEntryCount (S)) {

        CodeEntry* L[8];
        char Hi[80], Lo[80];
        unsigned Ld;            /* Index (relative) of the lda (ptr1),y */

        if (CS_GetEntries (S, L, I, 7)                          &&
            L[0]->OPC == OP65_STA && L[0]->AM == AM65_ZP        &&
            strcmp (L[0]->Arg, "ptr1") == 0                     &&
            L[1]->OPC == OP65_LDA && CE_IsKnownImm (L[1], 0)    &&
            L[2]->OPC == OP65_CLC                               &&
            L[3]->OPC == OP65_ADC && ImmSym (L[3], '>', Hi, sizeof (Hi)) &&
            L[4]->OPC == OP65_STA && L[4]->AM == AM65_ZP        &&
            strcmp (L[4]->Arg, "ptr1+1") == 0                   &&
            L[5]->OPC == OP65_LDY && ImmSym (L[5], '<', Lo, sizeof (Lo)) &&
            strcmp (Hi, Lo) == 0) {

            Ld = 6;
            if (L[6]->OPC == OP65_LDX && L[6]->AM == AM65_IMM &&
                CS_GetEntries (S, L+7, I+7, 1)) {
                Ld = 7;
            }
            if (L[Ld]->OPC == OP65_LDA && L[Ld]->AM == AM65_ZP_INDY &&
                strcmp (L[Ld]->Arg, "ptr1") == 0                     &&
                !CS_RangeHasLabel (S, I+1, Ld)                       &&
                (GetRegInfo (S, I+Ld+1, REG_PTR1) & REG_PTR1) == 0) {

                int YUsed = RegYUsed (S, I+Ld+1);
                if (!YUsed || !NZUsedAt (S, I+Ld+1)) {
                    unsigned P = I + Ld + 1;
                    Ins (S, &P, OP65_TAY, AM65_IMP, 0, L[0]->LI);
                    if (Ld == 7) {
                        Ins (S, &P, OP65_LDX, AM65_IMM, L[6]->Arg, L[6]->LI);
                    }
                    Ins (S, &P, OP65_LDA, AM65_ABSY, Hi, L[Ld]->LI);
                    if (YUsed) {
                        Ins (S, &P, OP65_LDY, AM65_IMM, L[5]->Arg, L[5]->LI);
                    }
                    /* Front first, a label of L[0] moves to the tay */
                    CS_DelEntries (S, I, Ld + 1);
                    ++Changes;
                }
            }
        }

        ++I;
    }

    return Changes;
}



unsigned OptIdxStore (CodeSeg* S)
/* Search for a store into a static byte array at a byte index whose address
** went through ptr1 because the value is computed afterwards:
**
**      lda #<(sym) / ldx #>(sym) [/ ldy #n] / clc / adc idx / bcc L / inx
**  L:  sta ptr1 / stx ptr1+1
**      <value into A>
**      sta (ptr1)              (or sta (ptr1),y with Y == 0)
**
** and index with X instead:
**
**      [ldy #n /] ldx idx (or lda idx / tax) / <value into A> / sta sym,x
**
** Done if the value code does not change X, use ptr1, jump, or read the A/X
** the address left, and X and ptr1 are not used after the store.
*/
{
    unsigned Changes = 0;
    unsigned I = 0;

    while (I < CS_GetEntryCount (S)) {

        CodeEntry* L[10];
        char Lo[80], Hi[80];
        unsigned A, K, J;
        int HasY;

        if (!CS_GetEntries (S, L, I, 2)                         ||
            L[0]->OPC != OP65_LDA || !ImmSym (L[0], '<', Lo, sizeof (Lo)) ||
            L[1]->OPC != OP65_LDX || !ImmSym (L[1], '>', Hi, sizeof (Hi)) ||
            strcmp (Lo, Hi) != 0) {
            ++I;
            continue;
        }
        HasY = CS_GetEntries (S, L+2, I+2, 1) && L[2]->OPC == OP65_LDY &&
               L[2]->AM == AM65_IMM;
        A = HasY? 3 : 2;            /* Index of the clc */
        if (!CS_GetEntries (S, L+A, I+A, 7)                     ||
            L[A]->OPC != OP65_CLC                               ||
            L[A+1]->OPC != OP65_ADC                             ||
            (L[A+1]->AM != AM65_ZP && L[A+1]->AM != AM65_ABS &&
             !(L[A+1]->AM == AM65_ZP_INDY && HasY))             ||
            (L[A+1]->AM != AM65_ZP_INDY && CE_IsIOAccess (L[A+1])) ||
            L[A+2]->OPC != OP65_BCC || L[A+2]->JumpTo == 0      ||
            L[A+3]->OPC != OP65_INX                             ||
            L[A+2]->JumpTo->Owner != L[A+4]                     ||
            CollCount (&L[A+2]->JumpTo->JumpFrom) != 1          ||
            CE_GetLabelCount (L[A+4]) != 1                      ||
            L[A+4]->OPC != OP65_STA || L[A+4]->AM != AM65_ZP    ||
            strcmp (L[A+4]->Arg, "ptr1") != 0                   ||
            L[A+5]->OPC != OP65_STX || L[A+5]->AM != AM65_ZP    ||
            strcmp (L[A+5]->Arg, "ptr1+1") != 0                 ||
            CS_RangeHasLabel (S, I+1, A+3)                      ||
            CE_HasLabel (L[A+5])) {
            ++I;
            continue;
        }
        K = I + A + 6;
        if (RegAXUsed (S, K)) {
            ++I;
            continue;
        }

        /* Scan the value code up to the store */
        for (J = K; J < CS_GetEntryCount (S); ++J) {
            const CodeEntry* E = CS_GetEntry (S, J);
            if (CE_HasLabel (E) || (E->Info & (OF_BRA | OF_RET)) != 0) {
                J = CS_GetEntryCount (S);
                break;
            }
            if (E->OPC == OP65_STA && E->Arg != 0 &&
                strcmp (E->Arg, "ptr1") == 0 &&
                (E->AM == AM65_ZP_IND ||
                 (E->AM == AM65_ZP_INDY && E->RI != 0 && E->RI->In.RegY == 0))) {
                break;
            }
            if ((E->Chg & (REG_X | REG_PTR1)) != 0 ||
                (E->Use & REG_PTR1) != 0 ||
                (E->Arg != 0 && strncmp (E->Arg, "ptr1", 4) == 0)) {
                J = CS_GetEntryCount (S);
                break;
            }
        }
        if (J >= CS_GetEntryCount (S)                           ||
            RegXUsed (S, J + 1)                                 ||
            (GetRegInfo (S, J + 1, REG_PTR1) & REG_PTR1) != 0) {
            ++I;
            continue;
        }

        {
            CodeEntry* St = CS_GetEntry (S, J);
            CodeEntry* Adc = L[A+1];
            CodeEntry* X;
            unsigned P;

            /* The store */
            X = NewCodeEntry (OP65_STA, AM65_ABSX, Lo, 0, St->LI);
            CS_InsertEntry (S, X, J + 1);
            CS_DelEntry (S, J);

            /* The index into X, behind the address code */
            P = K;
            if (Adc->AM == AM65_ZP_INDY) {
                Ins (S, &P, OP65_LDA, AM65_ZP_INDY, Adc->Arg, Adc->LI);
                Ins (S, &P, OP65_TAX, AM65_IMP, 0, Adc->LI);
            } else {
                Ins (S, &P, OP65_LDX, Adc->AM, Adc->Arg, Adc->LI);
            }

            /* Remove the address code, keeping the ldy, front first */
            CS_DelEntry (S, I);             /* lda #< */
            CS_DelEntry (S, I);             /* ldx #> */
            if (HasY) {
                ++I;                        /* keep ldy #n */
            }
            for (J = 0; J < 6; ++J) {
                CS_DelEntry (S, I);         /* clc adc bcc inx sta stx */
            }
            ++Changes;
        }

        ++I;
    }

    return Changes;
}



/*****************************************************************************/
/*         N6: fold the offset-0 parameter swap into the entry push          */
/*****************************************************************************/



static int SwapTarget (const CodeEntry* E, char* Buf, unsigned Size, long Delta)
/* E is "ldx <swap index>" as g_swap_regvars emits it. Store the name of byte
** Delta of the register variable it selects in Buf.
*/
{
    const char* A = E->Arg;
    long N;
    char* End;
    if (E->OPC != OP65_LDX || E->AM != AM65_IMM || A == 0) {
        return 0;
    }
    /* Immediate operands are stored without the '#' */
    if (strncmp (A, "<(zplocals-regbank", 18) == 0) {
        N = strtol (A + 18, &End, 10);
        if (End == A + 18 || strcmp (End, ")") != 0) {
            return 0;
        }
        xsprintf (Buf, Size, "zplocals%+ld", N + Delta);
        return 1;
    }
    if (A[0] == '$') {
        N = strtol (A + 1, &End, 16);
        if (*End != '\0') {
            return 0;
        }
        xsprintf (Buf, Size, "regbank%+ld", N + Delta);
        return 1;
    }
    return 0;
}



static int SpOffs (const CodeEntry* E, opc_t OPC, int Y)
/* If E is "OPC (sp),y" or "OPC (sp)", return the stack offset it accesses
** (Y is the known value of Y, -1 if unknown), else -1.
*/
{
    if (E->OPC != OPC || E->Arg == 0 || strcmp (E->Arg, "sp") != 0) {
        return -1;
    }
    if (E->AM == AM65_ZP_IND) {
        return 0;
    }
    return (E->AM == AM65_ZP_INDY)? Y : -1;
}



static unsigned MatchSwap (CodeSeg* S, unsigned I, int* Y, int* Offs,
                           unsigned* Bytes, char* Zp, unsigned ZpSize)
/* Match one parameter swap emitted by g_swap_regvars at I, given the known
** value of Y on entry (-1 if unknown). Returns the number of entries, 0 if
** none. On return *Y is the value of Y after the swap (-1 if unknown),
** *Offs the stack offset swapped, *Bytes its size and Zp the name of the
** first register byte.
*/
{
    CodeEntry* L[7];
    unsigned N = 0;
    int YIn = *Y;

    if (!CS_GetEntries (S, L, I, 1)) {
        return 0;
    }
    /* Optional Y setup */
    if (L[0]->OPC == OP65_LDY && CE_IsConstImm (L[0])) {
        YIn = (int) L[0]->Num;
        N = 1;
    } else if (L[0]->OPC == OP65_DEY && YIn > 0) {
        --YIn;
        N = 1;
    } else if (L[0]->OPC == OP65_LDY || L[0]->OPC == OP65_DEY ||
               L[0]->OPC == OP65_INY) {
        return 0;
    }
    /* "ldx #idx / jsr regswap1|regswap2" */
    if (YIn >= 0 && CS_GetEntries (S, L, I + N, 2) &&
        SwapTarget (L[0], Zp, ZpSize, 0) &&
        (CE_IsCallTo (L[1], "regswap1") || CE_IsCallTo (L[1], "regswap2")) &&
        !CE_HasLabel (L[0]) && !CE_HasLabel (L[1])) {
        *Bytes = CE_IsCallTo (L[1], "regswap1")? 1 : 2;
        *Offs = YIn;
        *Y = YIn + (*Bytes == 2);
        return N + 2;
    }

    /* Inline form: "lda (sp),y / ldx ZP / sta ZP / txa / sta (sp),y" */
    if (CS_GetEntries (S, L, I + N, 5) &&
        (*Offs = SpOffs (L[0], OP65_LDA, YIn)) >= 0 &&
        L[1]->OPC == OP65_LDX && L[1]->AM == AM65_ZP &&
        L[2]->OPC == OP65_STA && L[2]->AM == AM65_ZP &&
        strcmp (L[1]->Arg, L[2]->Arg) == 0 &&
        L[3]->OPC == OP65_TXA &&
        SpOffs (L[4], OP65_STA, YIn) == *Offs &&
        !CS_RangeHasLabel (S, I + N, 5) &&
        strlen (L[1]->Arg) < ZpSize) {
        strcpy (Zp, L[1]->Arg);
        *Bytes = 1;
        *Y = YIn;
        return N + 5;
    }
    return 0;
}



unsigned OptParamSwap (CodeSeg* S)
/* A function whose parameters live in zero page starts with
**
**      jsr     pusha / pushax          ; push the last (register) parameter
**      ...                             ; swap the other parameters
**      ldy     #$00
**      ldx     #idx
**      jsr     regswap1 / regswap2     ; swap the pushed one with zero page
**
** Swap the last parameter before it is pushed instead: A/X already hold it.
**
**      ldx     ZP                      ldy     ZP
**      sta     ZP                      sta     ZP
**      txa                             lda     ZP+1
**      jsr     pusha                   stx     ZP+1
**                                      tax
**                                      tya
**                                      jsr     pushax
**
** The stack frame is the same afterwards: the slot holds the old zero page
** value and zero page the parameter, so the epilogue, inline assembly that
** reads parameters from the stack and the caller are unaffected. The 8-bit
** form is smaller and faster; the 16-bit one is 3 bytes larger and so is
** only used from --codesize 165, where the 8-bit swap is inlined too.
*/
{
    CodeEntry* E;
    unsigned I, Len, Last, LastLen, Bytes, LastBytes, Push;
    int Y, Offs, LastY;
    char Zp[64], LastZp[64], Hi[64];
    LineInfo* LI;

    if (CS_GetEntryCount (S) < 3) {
        return 0;
    }
    E = CS_GetEntry (S, 0);
    if (CE_HasLabel (E) || E->OPC != OP65_JSR) {
        return 0;
    }
    if (CE_IsCallTo (E, "pusha")) {
        Push = 1;
        Y = -1;                 /* pusha leaves Y = low byte of sp */
    } else if (CE_IsCallTo (E, "pushax")) {
        Push = 2;
        Y = 0;
        if (IS_Get (&CodeSizeFactor) < 165) {
            return 0;
        }
    } else {
        return 0;
    }

    /* Walk the chain of swaps; the offset-0 one must be the last */
    I = 1;
    Last = 0;
    LastLen = 0;
    LastBytes = 0;
    LastY = -1;
    while (1) {
        Len = MatchSwap (S, I, &Y, &Offs, &Bytes, Zp, sizeof (Zp));
        if (Len == 0) {
            break;
        }
        Last = I;
        LastLen = Len;
        LastBytes = Bytes;
        LastY = Offs;
        strcpy (LastZp, Zp);
        I += Len;
    }
    if (LastLen == 0 || LastY != 0 || LastBytes != Push) {
        return 0;
    }
    /* Registers after the chain must be dead: they differ afterwards */
    if (I >= CS_GetEntryCount (S) ||
        RegAUsed (S, I) || RegXUsed (S, I) || RegYUsed (S, I)) {
        return 0;
    }

    LI = CS_GetEntry (S, 0)->LI;
    CS_DelEntries (S, Last, LastLen);
    I = 0;
    if (Push == 1) {
        Ins (S, &I, OP65_LDX, AM65_ZP, LastZp, LI);
        Ins (S, &I, OP65_STA, AM65_ZP, LastZp, LI);
        Ins (S, &I, OP65_TXA, AM65_IMP, 0, LI);
    } else {
        /* Hi byte name: same base, offset + 1 */
        const char* Base = (strncmp (LastZp, "zplocals", 8) == 0)? "zplocals" : "regbank";
        long N = strtol (LastZp + strlen (Base), 0, 10);
        xsprintf (Hi, sizeof (Hi), "%s%+ld", Base, N + 1);
        Ins (S, &I, OP65_LDY, AM65_ZP, LastZp, LI);
        Ins (S, &I, OP65_STA, AM65_ZP, LastZp, LI);
        Ins (S, &I, OP65_LDA, AM65_ZP, Hi, LI);
        Ins (S, &I, OP65_STX, AM65_ZP, Hi, LI);
        Ins (S, &I, OP65_TAX, AM65_IMP, 0, LI);
        Ins (S, &I, OP65_TYA, AM65_IMP, 0, LI);
    }
    return 1;
}
