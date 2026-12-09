/* Synthetic import library and a PE consumer; no Windows binaries are used. */
    .text
#ifdef DOOR_WIN_IMPORT_PROVIDER
    .globl ExitProcess
ExitProcess:
    ud2
    .globl GetStdHandle
GetStdHandle:
    ud2
    .globl WriteFile
WriteFile:
    ud2
#else
    .globl win_probe
win_probe:
    /* Door starts with aligned RSP; reserve Win64 home space before CALL. */
    subq $32, %rsp
    movl $305419896, %ecx
    callq *__imp_ExitProcess(%rip)
    ud2
#endif
