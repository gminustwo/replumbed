// Context.S for arm64 (tools/pc/arm64.py): the calls out of the game, and its threads. x28 is where the DS's memory begins in
// this computer's: it stays as it is while the game runs. Addresses that the game keeps are the DS's, of 32 bits.
    .text

    .macro PLACE register name
    adrp \register, \name
    add \register, \register, :lo12:\name
    .endm

// ---------------------------------------------------------------- the program's functions, in the order of PC_hostTable
// They run on the console's stack, so that the game's stacks hold nothing but the game's own addresses.
    .macro HOST name index
    .globl \name
    .type \name, %function
\name:
    PLACE x16, PC_hostTable
    ldr x16, [x16, #(8 * \index)]
    b PC_call
    .size \name, . - \name
    .endm

    .set TURN_OVER, 12                  // PCShared::turnOver
    .set LEAVE, 17                      // nsmb_leave in PC_hostTable

    .type PC_call, %function
PC_call:
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    PLACE x17, PC_callStack
    mov w9, w29
    str x9, [x17]
    PLACE x17, PC_hostStack
    ldr x17, [x17]
    mov sp, x17
    blr x16
    mov sp, x29
    PLACE x17, PC_shared
    ldr w17, [x17, #TURN_OVER]
    cbnz w17, 1f
    ldp x29, x30, [sp], #16
    ret
1:  stp x0, x1, [sp, #-16]!
    bl PC_giveBack
    ldp x0, x1, [sp], #16
    ldp x29, x30, [sp], #16
    ret
    .size PC_call, . - PC_call

// The console's turn. It comes back here through nsmb_enter.
    .type PC_giveBack, %function
PC_giveBack:
    stp x29, x30, [sp, #-64]!
    stp x19, x20, [sp, #16]
    stp x21, x22, [sp, #32]
    str x23, [sp, #48]
    PLACE x17, PC_gameStack
    mov x9, sp
    mov w9, w9
    str x9, [x17]
    PLACE x17, PC_hostStack
    ldr x17, [x17]
    mov sp, x17
    PLACE x16, PC_hostTable
    ldr x16, [x16, #(8 * LEAVE)]
    br x16
    .size PC_giveBack, . - PC_giveBack

    .bss
    .balign 8
    .globl PC_gameStack, PC_hostStack, PC_callStack
PC_gameStack: .quad 0                   // where the game goes on (the DS's address)
PC_hostStack: .quad 0                   // where the console goes on (this computer's)
PC_callStack: .quad 0                   // the game's when it called the program last (the DS's)
    .text

    HOST PCH_read8 0
    HOST PCH_read16 1
    HOST PCH_read32 2
    HOST PCH_write8 3
    HOST PCH_write16 4
    HOST PCH_write32 5
    HOST PCH_copySome 6
    HOST PCH_fillSome 7
    HOST PCH_sendSome 8
    HOST PCH_halt 9
    HOST PCH_wait 10
    HOST PCH_loadModule 11
    HOST PCH_overlayInfo 12
    HOST PCH_reset 13
    HOST PCH_stop 14
    HOST PCH_log 15
    HOST PCH_event 16

// ---------------------------------------------------------------- threads
// OSContext: the status at 0, then r0-r12 from 4 on, sp at 0x38, lr at 0x3C, pcPlus4 at 0x40.
// The six registers that a function keeps (tools/pc/arm64.py leaves the others alone) are at 8 to 0x37.

    .globl OS_SaveContext
    .type OS_SaveContext, %function
OS_SaveContext:                         // false; true when OS_LoadContext goes on here
    add x0, x28, w0, uxtw
    PLACE x9, PC_status
    ldr w9, [x9]
    str w9, [x0]
    stp x19, x20, [x0, #0x08]
    stp x21, x22, [x0, #0x18]
    stp x23, x29, [x0, #0x28]
    mov x9, sp
    str w9, [x0, #0x38]
    str w30, [x0, #0x40]
    mov w0, #0
    ret
    .size OS_SaveContext, . - OS_SaveContext

    .globl OS_LoadContext
    .type OS_LoadContext, %function
OS_LoadContext:
    add x1, x28, w0, uxtw               // (w0 stays: PC_startThread gets it)
    ldr w9, [x1]
    PLACE x10, PC_status
    str w9, [x10]
    ldp x19, x20, [x1, #0x08]
    ldp x21, x22, [x1, #0x18]
    ldp x23, x29, [x1, #0x28]
    ldr w9, [x1, #0x38]
    add x9, x28, w9, uxtw
    mov sp, x9
    ldr w30, [x1, #0x40]
    add x30, x28, w30, uxtw
    mov w9, w0
    mov w0, #1
    ret
    .size OS_LoadContext, . - OS_LoadContext

// A thread's first turn: w9 is still its context, with the argument in r0, the function in r1 and what comes after in lr.
    .globl PC_startThread
    .type PC_startThread, %function
PC_startThread:
    add x1, x28, w9, uxtw
    ldr w30, [x1, #0x3C]
    add x30, x28, w30, uxtw
    ldr w9, [x1, #0x08]
    add x9, x28, w9, uxtw
    ldr w0, [x1, #0x04]
    mov x29, #0
    br x9
    .size PC_startThread, . - PC_startThread

// What va_start makes of the arguments, for the front end's code, which looks for them where x86-64 has them (w0: that list, w1: arm64's,
// w2: room for 24 of 8 bytes). All of them are put behind each other in the room, and the list says that no registers are left.
    .globl PC_variables
    .type PC_variables, %function
PC_variables:
    add x0, x28, w0, uxtw
    add x1, x28, w1, uxtw
    add x9, x28, w2, uxtw
    ldp w10, w11, [x1]                  // the arguments on the stack, the end of those in registers
    ldr w12, [x1, #12]                  // where those begin, from their end: a negative number
    add x10, x28, w10, uxtw
    add x11, x28, w11, uxtw
    sxtw x12, w12
    mov w13, #24
1:  tbz x12, #63, 2f
    ldr x14, [x11, x12]
    str x14, [x9], #8
    add x12, x12, #8
    sub w13, w13, #1
    b 1b
2:  ldr x14, [x10], #8
    str x14, [x9], #8
    subs w13, w13, #1
    b.ne 2b
    mov w14, #48
    mov w15, #176
    stp w14, w15, [x0]
    stp w2, w2, [x0, #8]
    ret
    .size PC_variables, . - PC_variables

    .section .note.GNU-stack,"",%progbits
