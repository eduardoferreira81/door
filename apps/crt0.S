#include "user_layout.h"

    .section .text.start,"ax"
    .globl _start
    .type _start,@function
_start:
    /* Door starts with a 16-byte-aligned stack and no return address. */
    callq door_main
    movl %eax, %edi
    movl $DOOR_USER_COOKIE, %eax
    int $DOOR_USER_EXIT_VECTOR
    ud2
    .size _start, .-_start
    .section .note.GNU-stack,"",@progbits
