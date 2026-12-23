/*
 * The interface between the program and the game library (the game's ARM9 code
 * recompiled to C, built on the player's computer from their own ROM).
 *
 * Plain C, so the library can be built by any C compiler: it includes no melonDS
 * header. It reaches the emulated CPU through rc_layout.h, which the program writes
 * from its own build (field offsets), and the interpreter through the function
 * pointers below. A library built for a different layout is refused at load.
 *
 * Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
 */
#ifndef RC_ABI_H
#define RC_ABI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bumped whenever this file changes in a way a built library cannot follow. */
#define RC_ABI_VERSION 2

/* Values the program sets that recompiled code reads in place of an immediate of the game's
   (patch points: tools/recomp.py PATCH_IMM; the program's game/ code sets them). */
#define RC_VALUE_COUNT 16

typedef void (*RcHandler)(void* cpu);
typedef void (*RcChunkFn)(void* cpu, void* nds, uint32_t addr);

/* What the program gives the library. */
typedef struct RcHostApi
{
    uint32_t abi_version;
    uint32_t layout_hash;
    /* melonDS's interpreter: ARMInstrTable (4096) and THUMBInstrTable (1024) handlers. */
    const RcHandler* arm_handlers;
    const RcHandler* thumb_handlers;
    RcHandler a_blx_imm;
    /* ARMv5::CodeRead32 for what the inline fetch does not handle itself. */
    uint32_t (*code_read32)(void* cpu, uint32_t addr, int branch);
    /* ARMv5::JumpTo(addr) and the data accesses, with fast paths for the TCMs and main RAM. */
    void (*jump)(void* cpu, uint32_t addr);
    void (*dr32)(void* cpu, uint32_t addr, uint32_t* val);
    void (*dr16)(void* cpu, uint32_t addr, uint32_t* val);
    void (*dr8)(void* cpu, uint32_t addr, uint32_t* val);
    void (*dw32)(void* cpu, uint32_t addr, uint32_t val);
    void (*dw16)(void* cpu, uint32_t addr, uint16_t val);
    void (*dw8)(void* cpu, uint32_t addr, uint8_t val);
    void (*dr32s)(void* cpu, uint32_t addr, uint32_t* val);
    void (*dw32s)(void* cpu, uint32_t addr, uint32_t val);
    /* The opcode in memory is not the one a statement was made from: run the real one on
       the interpreter and drop the chunk. */
    void (*bail_arm)(void* cpu, uint32_t section);
    void (*bail_thumb)(void* cpu, uint32_t section);
    /* Nonzero: chunks return to the dispatcher after every instruction (tracing). */
    const volatile uint8_t* single_step;
    /* The patch points' values (RC_VALUE_COUNT). */
    const volatile uint32_t* values;
} RcHostApi;

/* A recompiled run of consecutive instructions of one mode. */
typedef struct RcChunk
{
    uint32_t start, end;
    uint16_t thumb, section;
    RcChunkFn fn;
} RcChunk;

/* A block of code at a fixed address: the main program, an autoload block, an overlay.
   image is its bytes as the ROM has them, compared with memory before a chunk is used. */
typedef struct RcSection
{
    const char* name;
    uint32_t base, size;
    const uint8_t* image;
    uint32_t first_chunk, num_chunks;
} RcSection;

/* What the library gives the program. */
typedef struct RcGameInfo
{
    uint32_t abi_version;
    uint32_t layout_hash;
    const char* game_code;      /* "A2DE" */
    const char* rom_sha1;       /* of the ROM it was built from */
    const char* generator;      /* recompiler version */
    const RcChunk* chunks;
    uint32_t num_chunks;
    const RcSection* sections;
    uint32_t num_sections;
    uint32_t num_instructions;
} RcGameInfo;

#if defined(_WIN32)
#define RC_EXPORT __declspec(dllexport)
#else
#define RC_EXPORT __attribute__((visibility("default")))
#endif

/* The one function the library exports. */
typedef const RcGameInfo* (*RcGameInitFn)(const RcHostApi* host);
#define RC_GAME_INIT_NAME "rc_game_init"

#ifdef __cplusplus
}
#endif
#endif
