# The calls out of the game, and its threads. The game's code is x32: 32-bit pointers, 64-bit registers, System V calls.
    .text

# ---------------------------------------------------------------- the program's functions, in the order of PC_hostTable
    .macro HOST name index
    .globl \name
    .type \name, @function
\name:
    jmpq *(PC_hostTable + 8 * \index)(%rip)
    .size \name, . - \name
    .endm

    HOST PCH_read8 0
    HOST PCH_read16 1
    HOST PCH_read32 2
    HOST PCH_write8 3
    HOST PCH_write16 4
    HOST PCH_write32 5
    HOST PCH_copy 6
    HOST PCH_fill 7
    HOST PCH_send 8
    HOST PCH_halt 9
    HOST PCH_wait 10
    HOST PCH_loadModule 11
    HOST PCH_overlayInfo 12
    HOST PCH_reset 13
    HOST PCH_stop 14
    HOST PCH_log 15
    HOST PCH_event 16

# ---------------------------------------------------------------- threads
# OSContext: the status at 0, then r0-r12 from 4 on, sp at 0x38, lr at 0x3C, pcPlus4 at 0x40.
# The six registers that a function keeps are at 8 to 0x37.

    .globl OS_SaveContext
    .type OS_SaveContext, @function
OS_SaveContext:                         # false; true when OS_LoadContext goes on here
    movl PC_status(%rip), %eax
    movl %eax, (%edi)
    movq %rbx, 0x08(%edi)
    movq %rbp, 0x10(%edi)
    movq %r12, 0x18(%edi)
    movq %r13, 0x20(%edi)
    movq %r14, 0x28(%edi)
    movq %r15, 0x30(%edi)
    leaq 8(%rsp), %rax
    movl %eax, 0x38(%edi)
    movq (%rsp), %rax
    movl %eax, 0x40(%edi)
    xorl %eax, %eax
    ret
    .size OS_SaveContext, . - OS_SaveContext

    .globl OS_LoadContext
    .type OS_LoadContext, @function
OS_LoadContext:
    movl (%edi), %eax
    movl %eax, PC_status(%rip)
    movq 0x08(%edi), %rbx
    movq 0x10(%edi), %rbp
    movq 0x18(%edi), %r12
    movq 0x20(%edi), %r13
    movq 0x28(%edi), %r14
    movq 0x30(%edi), %r15
    movl 0x38(%edi), %eax
    movq %rax, %rsp
    movl 0x40(%edi), %ecx
    movl $1, %eax
    jmpq *%rcx
    .size OS_LoadContext, . - OS_LoadContext

# A thread's first turn: %edi is still its context, with the argument in r0, the function in r1 and what comes after in lr.
    .globl PC_startThread
    .type PC_startThread, @function
PC_startThread:
    movl 0x3C(%edi), %eax
    pushq %rax
    movl 0x08(%edi), %ecx
    movl 0x04(%edi), %edi
    jmpq *%rcx
    .size PC_startThread, . - PC_startThread

    .section .note.GNU-stack,"",@progbits
