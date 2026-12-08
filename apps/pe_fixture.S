/* Read-only inspection fixture: never executed by Door. */
.text
.globl pe_probe
pe_probe:
    xorl %eax, %eax
    retq
    .space 6000, 0x90
