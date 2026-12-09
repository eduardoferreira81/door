/* Ordinary read-only input bigger than two guest pages. */
    .section .rdata,"dr"
    .globl door_win_ro
door_win_ro:
    .byte 33
    .zero 8998
    .byte 91
