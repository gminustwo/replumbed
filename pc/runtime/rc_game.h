/*
 * Included by every generated source file of the game library (tools/recomp.py).
 *
 * Each recompiled instruction repeats the interpreter's per-instruction sequence
 * exactly (prefetch, execute, cycle accounting), so a recompiled run is bit-identical
 * to an interpreted one; the lockstep test (--lockstep) checks that after every
 * instruction. Adapted from ssrecomp's runtime/recomp_gen.h (GPL-3.0-or-later,
 * https://github.com/ClickingMaster/ssrecomp), rewritten in C against offsets
 * instead of melonDS's headers.
 *
 * Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
 */
#ifndef RC_GAME_H
#define RC_GAME_H

#include <stddef.h>
#include <stdint.h>
#include "rc_abi.h"
#include "rc_layout.h"   /* written by the program: where melonDS keeps each field */

#define RC_UNLIKELY(x) __builtin_expect(!!(x), 0)
#define RC_LIKELY(x) __builtin_expect(!!(x), 1)

/* The ARMv5 object, seen through the offsets of the program that runs this library.
   Each member sits at the same place as in melonDS's class (anonymous structs padded
   to the offset), so cpu->R[3] is one load at a constant displacement. */
#define RC_FIELD(type, name, dims, off) struct { uint8_t pad_##name[off]; type name dims; }
typedef union RcCpu
{
    RC_FIELD(int32_t, Cycles, , RC_OFF_Cycles);
    RC_FIELD(uint32_t, StopExecution, , RC_OFF_StopExecution);
    RC_FIELD(int32_t, CodeCycles, , RC_OFF_CodeCycles);
    RC_FIELD(int32_t, DataCycles, , RC_OFF_DataCycles);
    RC_FIELD(uint32_t, R, [16], RC_OFF_R);
    RC_FIELD(uint32_t, CPSR, , RC_OFF_CPSR);
    RC_FIELD(uint32_t, CurInstr, , RC_OFF_CurInstr);
    RC_FIELD(uint32_t, NextInstr, [2], RC_OFF_NextInstr);
    RC_FIELD(uint8_t*, CodeMemMem, , RC_OFF_CodeMemMem);
    RC_FIELD(uint32_t, CodeMemMask, , RC_OFF_CodeMemMask);
    RC_FIELD(uint32_t, ITCMSize, , RC_OFF_ITCMSize);
    RC_FIELD(int32_t, RegionCodeCycles, , RC_OFF_RegionCodeCycles);
    RC_FIELD(uint8_t, ITCM, [RC_ITCM_PHYSICAL_SIZE], RC_OFF_ITCM);
} RcCpu;

typedef union RcNds
{
    RC_FIELD(uint64_t, ARM9Timestamp, , RC_NDS_OFF_ARM9Timestamp);
    RC_FIELD(uint64_t, ARM9Target, , RC_NDS_OFF_ARM9Target);
} RcNds;
#undef RC_FIELD

/* A field the compiler had to move to align it would be read at the wrong place: refuse to build. */
#define RC_AT(type, field, off) _Static_assert(offsetof(type, field) == (off), #field " is not where the program has it")
RC_AT(RcCpu, Cycles, RC_OFF_Cycles);
RC_AT(RcCpu, StopExecution, RC_OFF_StopExecution);
RC_AT(RcCpu, CodeCycles, RC_OFF_CodeCycles);
RC_AT(RcCpu, DataCycles, RC_OFF_DataCycles);
RC_AT(RcCpu, R, RC_OFF_R);
RC_AT(RcCpu, CPSR, RC_OFF_CPSR);
RC_AT(RcCpu, CurInstr, RC_OFF_CurInstr);
RC_AT(RcCpu, NextInstr, RC_OFF_NextInstr);
RC_AT(RcCpu, CodeMemMem, RC_OFF_CodeMemMem);
RC_AT(RcCpu, CodeMemMask, RC_OFF_CodeMemMask);
RC_AT(RcCpu, ITCMSize, RC_OFF_ITCMSize);
RC_AT(RcCpu, RegionCodeCycles, RC_OFF_RegionCodeCycles);
RC_AT(RcCpu, ITCM, RC_OFF_ITCM);
RC_AT(RcNds, ARM9Timestamp, RC_NDS_OFF_ARM9Timestamp);
RC_AT(RcNds, ARM9Target, RC_NDS_OFF_ARM9Target);
_Static_assert(sizeof(void*) == RC_SIZEOF_POINTER, "the game library must be built for the program's architecture");
#undef RC_AT

/* The program's functions, copied in by rc_game_init (rc_tables.c). */
extern RcHostApi rc_h;
extern RcHandler rc_arm_h[4096];
extern RcHandler rc_thumb_h[1024];

#define RC_ARM_HANDLER(icode) rc_arm_h[icode]((void*)cpu)
#define RC_THUMB_HANDLER(icode) rc_thumb_h[icode]((void*)cpu)

/* ARMv5::CodeRead32(addr, branch), inlined: the prefetch of every recompiled
   instruction goes through it. Has to stay identical to the function in CP15.cpp
   (kCodeCacheTiming there is 3). */
static inline __attribute__((always_inline)) uint32_t rc_code_read32(RcCpu* cpu, uint32_t addr, int branch)
{
    if (addr < cpu->ITCMSize)
    {
        cpu->CodeCycles = 1;
        return *(uint32_t*)&cpu->ITCM[addr & (RC_ITCM_PHYSICAL_SIZE - 1)];
    }
    int32_t cycles = cpu->RegionCodeCycles;
    if (cycles == 0xFF) cycles = (branch || !(addr & 0x1F)) ? 3 : 1;
    cpu->CodeCycles = cycles;
    if (RC_LIKELY(cpu->CodeMemMem != 0)) return *(uint32_t*)&cpu->CodeMemMem[addr & cpu->CodeMemMask];
    return rc_h.code_read32(cpu, addr, branch);
}

#define rc_jump(cpu, a) rc_h.jump((cpu), (a))
#define rc_dr32(cpu, a, v) rc_h.dr32((cpu), (a), (v))
#define rc_dr16(cpu, a, v) rc_h.dr16((cpu), (a), (v))
#define rc_dr8(cpu, a, v) rc_h.dr8((cpu), (a), (v))
#define rc_dw32(cpu, a, v) rc_h.dw32((cpu), (a), (v))
#define rc_dw16(cpu, a, v) rc_h.dw16((cpu), (a), (uint16_t)(v))
#define rc_dw8(cpu, a, v) rc_h.dw8((cpu), (a), (uint8_t)(v))
#define rc_dr32s(cpu, a, v) rc_h.dr32s((cpu), (a), (v))
#define rc_dw32s(cpu, a, v) rc_h.dw32s((cpu), (a), (v))

/* ARMv5::AddCycles_CD and AddCycles_CDI (ARM.h): the same for both on the ARM9. */
static inline void rc_add_cd(RcCpu* cpu)
{
    int32_t numC = (cpu->R[15] & 0x2) ? 0 : cpu->CodeCycles;
    int32_t numD = cpu->DataCycles;
    int32_t m = numC > numD ? numC : numD;
    int32_t s = numC + numD - 6;
    cpu->Cycles += s > m ? s : m;
}
#define rc_add_cdi rc_add_cd

/* Chunks are entered with R15 pointing one instruction past the one to run and the
   pipeline loaded, which is the state the interpreter has at every instruction boundary.
   R15 is known at each statement: the dispatcher enters with R15 one instruction past it,
   and each way in from another statement has checked R15 or cannot have changed it. */
#define RC_A_FETCH_AT(r15) \
    cpu->R[15] = (r15); \
    cpu->CurInstr = cpu->NextInstr[0]; \
    cpu->NextInstr[0] = cpu->NextInstr[1]; \
    cpu->NextInstr[1] = rc_code_read32(cpu, (r15), 0);

#define RC_T_FETCH_READ_AT(r15) \
    cpu->R[15] = (r15); \
    cpu->CurInstr = cpu->NextInstr[0]; \
    cpu->NextInstr[0] = cpu->NextInstr[1]; \
    cpu->NextInstr[1] = rc_code_read32(cpu, (r15), 0);

#define RC_T_FETCH_SHIFT_AT(r15) \
    cpu->R[15] = (r15); \
    cpu->CurInstr = cpu->NextInstr[0]; \
    cpu->NextInstr[0] = cpu->NextInstr[1]; \
    cpu->NextInstr[1] >>= 16; \
    cpu->CodeCycles = 0;

/* The opcode actually fetched must be the one this statement was generated from. It is
   not when another overlay occupies the address, or before the code is loaded. */
#define RC_A_GUARD(opc) \
    if (RC_UNLIKELY(cpu->CurInstr != (opc))) goto rc_bail;

#define RC_T_GUARD(opc) \
    if (RC_UNLIKELY((uint16_t)cpu->CurInstr != (opc))) goto rc_bail;

/* After an instruction: leave the chunk if control flow left the straight line, if the
   CPU must stop (halt or IRQ), or if the time slice is used up. The dispatcher then does
   the interpreter's post-instruction steps, so returning early is always safe. */
#define RC_POST(expected_r15) \
    if (RC_UNLIKELY((cpu->R[15] != (expected_r15)) | cpu->StopExecution | rc_single_here)) return; \
    { \
        uint64_t ts = nds->ARM9Timestamp + (uint64_t)(int64_t)cpu->Cycles; \
        if (RC_UNLIKELY(ts >= nds->ARM9Target)) return; \
        nds->ARM9Timestamp = ts; \
        cpu->Cycles = 0; \
    }

/* After an instruction that cannot change R15 or stop the CPU (translated arithmetic,
   which calls nothing): only the time slice is checked. */
#define RC_POST_PURE \
    if (RC_UNLIKELY(rc_single_here)) return; \
    { \
        uint64_t ts = nds->ARM9Timestamp + (uint64_t)(int64_t)cpu->Cycles; \
        if (RC_UNLIKELY(ts >= nds->ARM9Target)) return; \
        nds->ARM9Timestamp = ts; \
        cpu->Cycles = 0; \
    }

/* A branch whose target is in this chunk: when taken, execution continues at the
   target's statement instead of going back through the dispatcher. */
#define RC_POST_BR(expected_r15, target_r15, label) \
    if (RC_UNLIKELY(cpu->StopExecution | rc_single_here)) return; \
    if (cpu->R[15] == (target_r15)) \
    { \
        uint64_t ts = nds->ARM9Timestamp + (uint64_t)(int64_t)cpu->Cycles; \
        if (RC_UNLIKELY(ts >= nds->ARM9Target)) return; \
        nds->ARM9Timestamp = ts; \
        cpu->Cycles = 0; \
        goto label; \
    } \
    RC_POST(expected_r15)

/* Flag updates of ARM::SetC, SetNZ and SetNZCV and the carry and overflow tests of
   ARMInterpreter_ALU.cpp, with the same results. */
static inline void rc_setc(RcCpu* cpu, uint32_t c)
{
    cpu->CPSR = (cpu->CPSR & ~0x20000000u) | (c ? 0x20000000u : 0);
}
static inline void rc_nz(RcCpu* cpu, uint32_t r)
{
    cpu->CPSR = (cpu->CPSR & ~0xC0000000u) | (r & 0x80000000u) | (r ? 0 : 0x40000000u);
}
static inline void rc_nzcv(RcCpu* cpu, uint32_t r, uint32_t c, uint32_t v)
{
    cpu->CPSR = (cpu->CPSR & ~0xF0000000u) | (r & 0x80000000u) | (r ? 0 : 0x40000000u) |
        (c ? 0x20000000u : 0) | (v ? 0x10000000u : 0);
}
static inline uint32_t rc_ror(uint32_t x, uint32_t n)
{
    return (x >> (n & 0x1F)) | (x << ((32 - n) & 0x1F));
}
static inline int rc_carry_add(uint32_t a, uint32_t b) { return (0xFFFFFFFFu - a) < b; }
static inline int rc_carry_sub(uint32_t a, uint32_t b) { return a >= b; }
static inline int rc_overflow_add(uint32_t a, uint32_t b)
{
    uint32_t r = a + b;
    return !((a ^ b) & 0x80000000u) && ((a ^ r) & 0x80000000u);
}
static inline int rc_overflow_sub(uint32_t a, uint32_t b)
{
    uint32_t r = a - b;
    return ((a ^ b) & 0x80000000u) && ((a ^ r) & 0x80000000u);
}
static inline int rc_overflow_adc(uint32_t a, uint32_t b, uint32_t c)
{
    int64_t full = (int64_t)(int32_t)a + (int32_t)b + c;
    return (int32_t)(a + b + c) != full;
}
static inline int rc_overflow_sbc(uint32_t a, uint32_t b, uint32_t c)
{
    int64_t full = (int64_t)(int32_t)a - (int32_t)b - c;
    return (int32_t)(a - b - c) != full;
}

#define RC_N (cpu->CPSR & 0x80000000u)
#define RC_Z (cpu->CPSR & 0x40000000u)
#define RC_C (cpu->CPSR & 0x20000000u)
#define RC_V (cpu->CPSR & 0x10000000u)

#define RC_CC_EQ (RC_Z)
#define RC_CC_NE (!RC_Z)
#define RC_CC_CS (RC_C)
#define RC_CC_CC (!RC_C)
#define RC_CC_MI (RC_N)
#define RC_CC_PL (!RC_N)
#define RC_CC_VS (RC_V)
#define RC_CC_VC (!RC_V)
#define RC_CC_HI (RC_C && !RC_Z)
#define RC_CC_LS (!RC_C || RC_Z)
#define RC_CC_GE (!RC_N == !RC_V)
#define RC_CC_LT (!RC_N != !RC_V)
#define RC_CC_GT (!RC_Z && (!RC_N == !RC_V))
#define RC_CC_LE (RC_Z || (!RC_N != !RC_V))

#endif
