/* Ordinary read-only input bigger than two guest pages. */
    .section .rdata,"dr"
#ifdef DOOR_WIN_BIG_TEXT
    /* Put referenced constants and the linker-generated IAT well past 16 KiB. */
    .zero 128 * 1024
#endif
    .globl door_win_ro
door_win_ro:
    .byte 33
    .zero 8998
    .byte 91

    /* The calling fixture must fetch instructions from the third code page. */
    .section .text$z,"xr"
    #ifdef DOOR_WIN_BIG_TEXT
    .space 2 * 1024 * 1024 + 17, 0x90
#else
    .space 8999, 0x90
#endif
    .globl door_win_text_tail
#ifdef DOOR_WIN_PDATA
    .seh_proc door_win_text_tail
#endif
door_win_text_tail:
#ifdef DOOR_WIN_PDATA
    subq $8, %rsp
    .seh_stackalloc 8
    .seh_endprologue
#endif
    movl $91, %eax
#ifdef DOOR_WIN_PDATA
    addq $8, %rsp
#endif
    ret
#ifdef DOOR_WIN_PDATA
    .seh_endproc
#endif


#ifdef DOOR_WIN_PDATA
    /* Synthetic table on the scale of SQLite's x64 procedure directory. */
    .macro meta_sample
    .seh_proc .Lmeta\@
.Lmeta\@:
    .seh_endprologue
    ret
    .seh_endproc
    .endm
    .rept 12500
    meta_sample
    .endr

    /* Link a real relocated pointer in .data$z after this file-backed gap. */
    .section .data$y,"dw"
    .zero 128 * 1024
#endif
