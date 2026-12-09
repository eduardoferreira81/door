/* Ordinary read-only input bigger than two guest pages. */
    .section .rdata,"dr"
    .globl door_win_ro
door_win_ro:
    .byte 33
    .zero 8998
    .byte 91

    /* The calling fixture must fetch instructions from the third code page. */
    .section .text$z,"xr"
    .space 8999, 0x90
    .globl door_win_text_tail
door_win_text_tail:
    movl $91, %eax
    ret
