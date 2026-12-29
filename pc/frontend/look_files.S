// What the program's screens need inside the exe (look.cpp): its icon and the menu fonts. (Paths from pc/.)
#if defined(_WIN32)
    .section .rdata,"dr"
#elif defined(__APPLE__)
    .section __TEXT,__const
#else
    .section .note.GNU-stack,"",%progbits
    .section .rodata
#endif
#ifdef __APPLE__
    .macro file name, path
    .globl _\name
    .globl _\name\()_end
    .balign 16
_\name:
    .incbin "\path"
_\name\()_end:
    .byte 0
    .endm
#else
    .macro file name, path
    .globl \name
    .globl \name\()_end
    .balign 16
\name:
    .incbin "\path"
\name\()_end:
    .byte 0
    .endm
#endif
    file look_icon, "icon/icon.png"
    file look_inter_regular, "third_party/fonts/Inter/Inter-Regular.ttf"
    file look_inter_semibold, "third_party/fonts/Inter/Inter-SemiBold.ttf"
    file look_inter_bold, "third_party/fonts/Inter/Inter-Bold.ttf"
    file look_noto_jp, "third_party/fonts/NotoSans/MenuJP.ttf"
    file look_noto_kr, "third_party/fonts/NotoSans/MenuKR.ttf"
    file look_noto_sc, "third_party/fonts/NotoSans/MenuSC.ttf"
