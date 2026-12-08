#include "boot_layout.h"
/* Windows x64 ABI at entry: preserve the four handoff argument registers. */
    .text
    .globl door_enter_kernel
    .def door_enter_kernel; .scl 2; .type 32; .endef
door_enter_kernel:
    cli
    leaq door_stack(%rip), %rsp
    addq $DOOR_STACK_SIZE, %rsp
    andq $-16, %rsp
    subq $32, %rsp
    callq door_kernel_main
    ud2
