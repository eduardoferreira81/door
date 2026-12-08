#include "user_layout.h"

/* Compiled as PE32+ but talks only to Door's laboratory ABI, not Win32. */
.text
    ud2
    .globl door_pe_entry
door_pe_entry:
    leaq 3f(%rip), %rsi
1:  movzbl (%rsi), %edi
    testl %edi, %edi
    jz 4f
    movl $DOOR_SYSCALL_OUT_BYTE, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    testq %rax, %rax
    jne 2f
    incq %rsi
    jmp 1b
2:  ud2
3:  .asciz "PE DE TESTE NO DOOR\n"
4:  movl $73, %edi
    movl $DOOR_USER_COOKIE, %eax
    int $DOOR_USER_EXIT_VECTOR
    ud2
