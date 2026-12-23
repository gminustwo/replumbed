# The game's program (tools/pc/build.py) inside the exe, for game::Load.
    .section .rdata,"dr"
    .globl nsmb_game_elf
    .globl nsmb_game_elf_end
    .balign 16
nsmb_game_elf:
    .incbin NSMB_GAME_ELF
nsmb_game_elf_end:
    .byte 0
