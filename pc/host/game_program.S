// The game's programs (tools/pc/build.py) inside the exe, for game::Load: the one for a single player and the one for co-op.
#if defined(_WIN32)
    .section .rdata,"dr"
#elif defined(__APPLE__)
    .section __TEXT,__const
#define nsmb_game_elf _nsmb_game_elf
#define nsmb_game_elf_end _nsmb_game_elf_end
#define nsmb_game_fits _nsmb_game_fits
#define nsmb_coop_elf _nsmb_coop_elf
#define nsmb_coop_elf_end _nsmb_coop_elf_end
#else
    .section .note.GNU-stack,"",%progbits
    .section .rodata
#endif
    .globl nsmb_game_elf
    .globl nsmb_game_elf_end
    .balign 16
nsmb_game_elf:
    .incbin NSMB_GAME_ELF
nsmb_game_elf_end:
    .byte 0
    .globl nsmb_game_fits
    .balign 4
// (the program whose save states fit too, or 0)
nsmb_game_fits:
    .incbin NSMB_GAME_FITS
    .globl nsmb_coop_elf
    .globl nsmb_coop_elf_end
    .balign 16
nsmb_coop_elf:
    .incbin NSMB_COOP_ELF
nsmb_coop_elf_end:
    .byte 0
