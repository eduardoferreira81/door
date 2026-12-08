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

    .globl door_breakpoint_entry
    .def door_breakpoint_entry; .scl 2; .type 32; .endef
door_breakpoint_entry:
    /* No general-purpose registers touched; IRET restores flags. */
    incl door_breakpoint_count(%rip)
    iretq

    .globl door_unexpected_vector
    .def door_unexpected_vector; .scl 2; .type 32; .endef
door_unexpected_vector:
    /* Fail closed: unknown vectors, including ones with error codes, do
       not return through an unclassified exception frame. */
    cli
1:  hlt
    jmp 1b

    .globl door_timer_entry
    .def door_timer_entry; .scl 2; .type 32; .endef
door_timer_entry:
    pushq %rax
    incl door_timer_ticks(%rip)
    movq door_apic_mmio(%rip), %rax
    movl $0, 0xb0(%rax)
    popq %rax
    iretq

    .globl door_spurious_entry
    .def door_spurious_entry; .scl 2; .type 32; .endef
door_spurious_entry:
    /* Spurious local APIC deliveries have no in-service bit to clear. */
    iretq
