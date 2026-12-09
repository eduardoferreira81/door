/* Test a standalone import section without shipping a Windows DLL.
 * The test sets the PE directory entries after linking this COFF object. */
    .text
    .globl win_idata_probe
win_idata_probe:
#ifdef DOOR_PE_RO_FIXUP
    movq win_pointer(%rip), %rax
    leaq win_constant(%rip), %rdx
    cmpq %rdx, %rax
    jne .Lbad_constant
    cmpb $37, (%rax)
#ifdef DOOR_PE_RO_WRITE
    movb $38, (%rax)
#endif
#else
    cmpb $37, win_constant(%rip)
#endif
    jne .Lbad_constant
#ifdef DOOR_PE_RESOURCE
    cmpb $83, win_resource + 16(%rip)
    jne .Lbad_constant
#endif
    subq $40, %rsp
    movl $24680, %ecx
    callq *win_iat(%rip)
.Lbad_constant:
    ud2

    .section .rdata,"dr"
win_constant:
    .byte 37
#ifdef DOOR_PE_RO_FIXUP
    .p2align 3
win_pointer:
    .quad win_constant
#endif

#ifdef DOOR_PE_RESOURCE
    .p2align 2
    .long 0, 0, 0, 0, 0, 0, 0  /* One inert debug directory entry at byte 16. */
#endif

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

#ifdef DOOR_PE_RESOURCE
    .section .zzzres,"dr"
win_resource:
    .zero 16  /* Empty directory root; the trailing byte must still be mapped. */
    .byte 83
#endif
