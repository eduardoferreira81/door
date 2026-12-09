/* Test a standalone import section without shipping a Windows DLL.
 * The test sets the PE directory entries after linking this COFF object. */
    .text
    .globl win_idata_probe
win_idata_probe:
    cmpb $37, win_constant(%rip)
    jne .Lbad_constant
    subq $40, %rsp
    movl $24680, %ecx
    callq *win_iat(%rip)
.Lbad_constant:
    ud2

    .section .rdata,"dr"
win_constant:
    .byte 37

    .section .zzimp,"dr"
    .rva win_lookup
    .long 0, 0
    .rva win_dll, win_iat
    .zero 20
win_lookup:
    .rva win_api
    .long 0
    .quad 0
win_iat:
    .rva win_api
    .long 0
    .quad 0
win_api:
    .short 0
    .asciz "ExitProcess"
win_dll:
    .asciz "KERNEL32.dll"
