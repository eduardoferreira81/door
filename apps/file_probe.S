#include "user_layout.h"

/* Standalone payload, copied to disk separately, never linked into the kernel. */
.text
    ud2 /* Entry offset skips this deliberate invalid instruction. */
#if defined(DOOR_APP_SPIN)
1:  pause
    jmp 1b
#elif defined(DOOR_APP_FAULT)
    ud2
#elif defined(DOOR_APP_DATA)
    movabsq $DOOR_USER_DATA_ADDR, %rdi
    movabsq $0x8877665544332211, %rax
    cmpq %rax, (%rdi)
    jne 2f
    cmpq $0, 8(%rdi)
    jne 2f
    cmpq $0, 4088(%rdi)
    jne 2f
    movq $42, (%rdi)
    movq $17, 4088(%rdi)
    cmpq $42, (%rdi)
    jne 2f
    cmpq $17, 4088(%rdi)
    jne 2f
    movl $DOOR_USER_COOKIE, %eax
    int $DOOR_USER_EXIT_VECTOR
2:  ud2
#else
    movl $DOOR_SYSCALL_VERSION, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    cmpq $DOOR_SYSCALL_ABI_V1, %rax
    jne 2f
    movabsq $0x7766554433221100, %rdi
    movl $DOOR_SYSCALL_ECHO64, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    cmpq %rdi, %rax
    jne 2f
    movl $DOOR_USER_COOKIE, %eax
    int $DOOR_USER_EXIT_VECTOR
2:  ud2
#endif
