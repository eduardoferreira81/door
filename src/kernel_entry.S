#include "boot_layout.h"
#include "segments.h"
#include "user_layout.h"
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
    cmpb $0, door_timer_slice_active(%rip)
    je door_timer_return
    cmpq $DOOR_USER_CODE, 8(%rsp)
    jne door_timer_return
    cmpq $0, door_active_context(%rip)
    je door_timer_return
    cmpq $0, door_user_resume_stack(%rip)
    je door_timer_return
    movb $0, door_timer_slice_active(%rip)
    movl $DOOR_PROBE_PREEMPTED, door_schedule_reason(%rip)
    jmp door_save_scheduled_context
door_timer_return:
    iretq

    .globl door_spurious_entry
    .def door_spurious_entry; .scl 2; .type 32; .endef
door_spurious_entry:
    /* Spurious local APIC deliveries have no in-service bit to clear. */
    iretq

    /* Normalize the CPU frame to vector, error code, and interrupted RIP.
       These fatal entries never return. Use a separate breakpoint entry. */
    .macro DOOR_EXCEPTION vec, error
door_vector_\vec:
    .if !\error
    pushq $0
    .endif
    pushq $\vec
    jmp door_fatal_exception
    .endm

    DOOR_EXCEPTION 0, 0
    DOOR_EXCEPTION 1, 0
    DOOR_EXCEPTION 2, 0
    DOOR_EXCEPTION 3, 0
    DOOR_EXCEPTION 4, 0
    DOOR_EXCEPTION 5, 0
    DOOR_EXCEPTION 6, 0
    DOOR_EXCEPTION 7, 0
    DOOR_EXCEPTION 8, 1
    DOOR_EXCEPTION 9, 0
    DOOR_EXCEPTION 10, 1
    DOOR_EXCEPTION 11, 1
    DOOR_EXCEPTION 12, 1
    DOOR_EXCEPTION 13, 1
    DOOR_EXCEPTION 14, 1
    DOOR_EXCEPTION 15, 0
    DOOR_EXCEPTION 16, 0
    DOOR_EXCEPTION 17, 1
    DOOR_EXCEPTION 18, 0
    DOOR_EXCEPTION 19, 0
    DOOR_EXCEPTION 20, 0
    DOOR_EXCEPTION 21, 1
    DOOR_EXCEPTION 22, 0
    DOOR_EXCEPTION 23, 0
    DOOR_EXCEPTION 24, 0
    DOOR_EXCEPTION 25, 0
    DOOR_EXCEPTION 26, 0
    DOOR_EXCEPTION 27, 0
    DOOR_EXCEPTION 28, 0
    DOOR_EXCEPTION 29, 1
    DOOR_EXCEPTION 30, 1
    DOOR_EXCEPTION 31, 0

door_fatal_exception:
    cld
    movq (%rsp), %rax
    testq %rax, %rax          /* #DE */
    jz door_check_user_fault
    cmpq $6, %rax             /* #UD */
    je door_check_user_fault
#ifdef DOOR_VM_USER_FILE
    cmpq $13, %rax            /* #GP from a user instruction. */
    je door_check_user_fault
    cmpq $12, %rax            /* #SS */
    je door_check_user_fault
    cmpq $11, %rax            /* #NP */
    je door_check_user_fault
    cmpq $17, %rax            /* #AC */
    je door_check_user_fault
#endif
    cmpq $14, %rax            /* #PF */
    jne door_fatal_kernel_frame
door_check_user_fault:
    cmpq $DOOR_USER_CODE, 24(%rsp)
    jne door_fatal_kernel_frame
    movq door_user_resume_stack(%rip), %r11
    testq %r11, %r11
    jz door_fatal_kernel_frame
    /* Abandon the faulted user image. No kernel-mode exception resumes here. */
    movq %rax, door_user_fault(%rip)
    movq 8(%rsp), %rax
    movq %rax, door_user_fault+8(%rip)
    movq 16(%rsp), %rax
    movq %rax, door_user_fault+16(%rip)
    xorl %eax, %eax
    cmpq $14, (%rsp)
    jne 7f
    movq %cr2, %rax
7:
    movq %rax, door_user_fault+24(%rip)
    movl $DOOR_PROBE_FAULT, %r9d
    jmp door_resume_user_probe

door_fatal_kernel_frame:
    movq (%rsp), %rcx
    movq 8(%rsp), %rdx
    movq 16(%rsp), %r8
    andq $-16, %rsp
    subq $32, %rsp
    callq door_report_exception
    ud2

    .p2align 2
    .globl door_exception_offsets
door_exception_offsets:
    .long door_vector_0 - door_exception_offsets
    .long door_vector_1 - door_exception_offsets
    .long door_vector_2 - door_exception_offsets
    .long door_vector_3 - door_exception_offsets
    .long door_vector_4 - door_exception_offsets
    .long door_vector_5 - door_exception_offsets
    .long door_vector_6 - door_exception_offsets
    .long door_vector_7 - door_exception_offsets
    .long door_vector_8 - door_exception_offsets
    .long door_vector_9 - door_exception_offsets
    .long door_vector_10 - door_exception_offsets
    .long door_vector_11 - door_exception_offsets
    .long door_vector_12 - door_exception_offsets
    .long door_vector_13 - door_exception_offsets
    .long door_vector_14 - door_exception_offsets
    .long door_vector_15 - door_exception_offsets
    .long door_vector_16 - door_exception_offsets
    .long door_vector_17 - door_exception_offsets
    .long door_vector_18 - door_exception_offsets
    .long door_vector_19 - door_exception_offsets
    .long door_vector_20 - door_exception_offsets
    .long door_vector_21 - door_exception_offsets
    .long door_vector_22 - door_exception_offsets
    .long door_vector_23 - door_exception_offsets
    .long door_vector_24 - door_exception_offsets
    .long door_vector_25 - door_exception_offsets
    .long door_vector_26 - door_exception_offsets
    .long door_vector_27 - door_exception_offsets
    .long door_vector_28 - door_exception_offsets
    .long door_vector_29 - door_exception_offsets
    .long door_vector_30 - door_exception_offsets
    .long door_vector_31 - door_exception_offsets

#ifdef DOOR_FAULT_VECTOR
    .globl door_fault_probe
    .def door_fault_probe; .scl 2; .type 32; .endef
door_fault_probe:
#if DOOR_FAULT_VECTOR == 6
    ud2
#elif DOOR_FAULT_VECTOR == 11
    /* A not-present IDT gate must raise #NP with a nonzero error code. */
    int $0x41
    retq
#elif DOOR_FAULT_VECTOR == 14
    /* Ring-0 read of the unmapped page immediately after the test alias. */
    movabsq $0xffff800000001000, %rax
    movq (%rax), %rax
    retq
#else
#error Unsupported fault test vector
#endif
#endif

    .globl door_load_segments
    .def door_load_segments; .scl 2; .type 32; .endef
door_load_segments:
    lgdt (%rcx)
    pushq $DOOR_KERNEL_CODE
    leaq 1f(%rip), %rax
    pushq %rax
    lretq
1:
    movw $DOOR_KERNEL_DATA, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw $DOOR_TASK_SELECTOR, %ax
    ltr %ax
    retq

    .globl door_emergency_probe_entry
    .def door_emergency_probe_entry; .scl 2; .type 32; .endef
door_emergency_probe_entry:
    pushq %rax
    leaq door_emergency_stack(%rip), %rax
    cmpq %rax, %rsp
    jb 2f
    addq $DOOR_EMERGENCY_STACK_SIZE, %rax
    cmpq %rax, %rsp
    jae 2f
    movl $1, door_emergency_probe_ok(%rip)
2:
    popq %rax
    iretq

    .globl door_enter_user_probe
    .def door_enter_user_probe; .scl 2; .type 32; .endef
door_enter_user_probe:
    pushq %rbx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, door_user_resume_stack(%rip)
    fxsave64 door_kernel_fx(%rip)
    fxrstor64 door_clean_fx(%rip)
    pushq $DOOR_USER_DATA
    pushq %rdx
    pushq $2                 /* IF=0, IOPL=0, DF=0. */
    pushq $DOOR_USER_CODE
    pushq %rcx
    xorl %eax, %eax
    xorl %ebx, %ebx
    xorl %ecx, %ecx
    xorl %edx, %edx
    xorl %ebp, %ebp
    xorl %esi, %esi
    xorl %edi, %edi
    xorl %r8d, %r8d
    xorl %r9d, %r9d
    xorl %r10d, %r10d
    xorl %r11d, %r11d
    xorl %r12d, %r12d
    xorl %r13d, %r13d
    xorl %r14d, %r14d
    xorl %r15d, %r15d
    iretq

    .globl door_user_exit_entry
    .def door_user_exit_entry; .scl 2; .type 32; .endef
door_user_exit_entry:
    cld
    /* A ring-3 interrupt uses TSS.RSP0 and pushes the old stack and CS. */
    cmpq $DOOR_USER_CODE, 8(%rsp)
    jne door_unexpected_vector
    movq door_user_resume_stack(%rip), %r11
    testq %r11, %r11
    jz door_unexpected_vector
    xorl %r9d, %r9d
    cmpl $DOOR_USER_COOKIE, %eax
    jne 3f
    leaq door_privilege_stack(%rip), %r10
    cmpq %r10, %rsp
    jb 3f
    addq $DOOR_EMERGENCY_STACK_SIZE, %r10
    cmpq %r10, %rsp
    jae 3f
    movabsq $DOOR_USER_STACK_TOP, %r10
#ifdef DOOR_VM_USER_FILE
    cmpb $1, door_app_output_active(%rip)
    cmoveq door_app_exit_top(%rip), %r10
#endif
    cmpq %r10, 24(%rsp)
    jne 3f
    cmpq $DOOR_USER_DATA, 32(%rsp)
    jne 3f
    movabsq $DOOR_USER_TEXT, %r10
#ifdef DOOR_VM_USER_FILE
    cmpb $1, door_app_output_active(%rip)
    cmoveq door_app_exit_text(%rip), %r10
#endif
    cmpq %r10, (%rsp)
    jb 3f
    addq $4096, %r10
    cmpq %r10, (%rsp)
    jae 3f
#ifdef DOOR_VM_USER_FILE
    cmpb $1, door_app_output_active(%rip)
    jne .Ldoor_no_exit_status
    movl %edi, door_app_exit_status(%rip)
.Ldoor_no_exit_status:
#endif
    movl $DOOR_PROBE_OK, %r9d
3:
door_resume_user_probe:
    movq $0, door_user_resume_stack(%rip)
    movw $DOOR_KERNEL_DATA, %ax
    movw %ax, %ss
    movw %ax, %ds
    movw %ax, %es
    fxrstor64 door_kernel_fx(%rip)
    movq %r11, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rbx
    movl %r9d, %eax
    retq

    .globl door_user_syscall_entry
    .def door_user_syscall_entry; .scl 2; .type 32; .endef
door_user_syscall_entry:
    /* One-shot ABI: RAX = selector/result, RDI = scalar argument. No pointers. */
    cmpq $DOOR_USER_CODE, 8(%rsp)
    jne door_unexpected_vector
    cmpq $0, door_user_resume_stack(%rip)
    je door_unexpected_vector
    incl door_user_syscall_count(%rip)
    cmpq $DOOR_SYSCALL_VERSION, %rax
    je 5f
    cmpq $DOOR_SYSCALL_ECHO64, %rax
    je 6f
#ifdef DOOR_VM_USER_FILE
    cmpb $1, door_app_output_active(%rip)
    jne .Ldoor_no_syscall
    cmpq $DOOR_SYSCALL_PE_FILE_ATTR, %rax
    je .Ldoor_pe_file_attr
    cmpq $DOOR_SYSCALL_PE_FILE_META, %rax
    je .Ldoor_pe_file_attr
    cmpq $DOOR_SYSCALL_PE_FILE_OPEN, %rax
    je .Ldoor_pe_file_attr
    cmpq $DOOR_SYSCALL_PE_FILE_CLOSE, %rax
    je .Ldoor_pe_file_attr
    cmpq $DOOR_SYSCALL_PE_FILE_READ, %rax
    je .Ldoor_pe_file_attr
    cmpq $DOOR_SYSCALL_PE_FILE_SIZE, %rax
    je .Ldoor_pe_file_attr
    cmpq $DOOR_SYSCALL_PE_FILE_SEEK, %rax
    je .Ldoor_pe_file_attr
    cmpq $DOOR_SYSCALL_PE_FILE_TYPE, %rax
    je .Ldoor_pe_file_attr
    cmpq $DOOR_SYSCALL_PE_FILE_TIME, %rax
    je .Ldoor_pe_file_attr
    cmpq $DOOR_SYSCALL_PE_FILE_STANDARD, %rax
    je .Ldoor_pe_file_attr
    cmpq $DOOR_SYSCALL_PE_FILE_IDENTITY, %rax
    je .Ldoor_pe_file_attr
    cmpq $DOOR_SYSCALL_PE_FIND_FIRST, %rax
    je .Ldoor_pe_file_attr
    cmpq $DOOR_SYSCALL_PE_FIND_NEXT, %rax
    je .Ldoor_pe_file_attr
    cmpq $DOOR_SYSCALL_PE_FIND_CLOSE, %rax
    je .Ldoor_pe_file_attr
    cmpq $DOOR_SYSCALL_PE_FILE_BASIC, %rax
    je .Ldoor_pe_file_attr
    cmpq $DOOR_SYSCALL_OUT_BYTE, %rax
    je .Ldoor_output_byte
    cmpq $DOOR_SYSCALL_OUT_SCALAR, %rax
    je .Ldoor_output_scalar
    cmpq $DOOR_SYSCALL_OUT_SPACE, %rax
    jne .Ldoor_no_syscall
    movl $DOOR_APP_OUTPUT_MAX, %eax
    subl door_app_output_count(%rip), %eax
    iretq
.Ldoor_no_syscall:
#endif
    movq $DOOR_SYSCALL_ENOSYS, %rax
    iretq
5:
    movl $DOOR_SYSCALL_ABI_V1, %eax
    iretq
6:
    movq %rdi, %rax
    iretq
#ifdef DOOR_VM_USER_FILE
.Ldoor_pe_file_attr:
    /* INT uses the 16-byte aligned RSP0; its five saved qwords leave RSP at
       8 mod 16. Preserve caller-visible state around the Win64 C ABI. */
    pushq %rcx
    pushq %rdx
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    subq $40, %rsp
    fxsave64 door_stat_user_fx(%rip)
    fxrstor64 door_kernel_fx(%rip)
    cld
    movq %rcx, %rdx /* Scalar handle for file operations; never a user pointer. */
    leal -DOOR_SYSCALL_PE_FILE_ATTR(%rax), %ecx
    callq door_win_stat_dispatch
    fxrstor64 door_stat_user_fx(%rip)
    addq $40, %rsp
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdx
    popq %rcx
    iretq

.Ldoor_output_byte:
    /* Only printable ASCII or LF; the argument is never a pointer. */
    cmpq $10, %rdi
    je .Ldoor_output_bounds
    cmpq $32, %rdi
    jb .Ldoor_output_invalid
    cmpq $126, %rdi
    ja .Ldoor_output_invalid
.Ldoor_output_bounds:
    pushq %rcx
    movl door_app_output_count(%rip), %ecx
    cmpl $DOOR_APP_OUTPUT_MAX, %ecx
    jae .Ldoor_output_full
    leaq door_app_output(%rip), %rax
    movb %dil, (%rax,%rcx)
    incl door_app_output_count(%rip)
    popq %rcx
    xorl %eax, %eax
    iretq
.Ldoor_output_full:
    popq %rcx
    movq $DOOR_SYSCALL_ENOSPC, %rax
    iretq
.Ldoor_output_invalid:
    movq $DOOR_SYSCALL_EINVAL, %rax
    iretq

.Ldoor_output_scalar:
    /* RDI: Unicode scalar; RSI: 0 measures, 1 emits UTF-8. No guest pointers. */
    cmpq $1, %rsi
    ja .Ldoor_output_invalid
    movl $1, %eax
    cmpq $10, %rdi
    je .Lscalar_width
    cmpq $32, %rdi
    jb .Ldoor_output_invalid
    cmpq $127, %rdi
    jb .Lscalar_width
    cmpq $160, %rdi
    jb .Ldoor_output_invalid
    movl $2, %eax
    cmpq $0x7ff, %rdi
    jbe .Lscalar_width
    cmpq $0xd800, %rdi
    jb .Lscalar_three
    cmpq $0xdfff, %rdi
    jbe .Ldoor_output_invalid
    cmpq $0xffff, %rdi
    jbe .Lscalar_three
    cmpq $0x10ffff, %rdi
    ja .Ldoor_output_invalid
    movl $4, %eax
    jmp .Lscalar_width
.Lscalar_three:
    movl $3, %eax
.Lscalar_width:
    testq %rsi, %rsi
    jz .Lscalar_iret
    pushq %rcx
    pushq %rdx
    pushq %r8
    pushq %r9
    pushq %r10
    movl %eax, %edx
    movl door_app_output_count(%rip), %r10d
    addl %edx, %r10d
    cmpl $DOOR_APP_OUTPUT_MAX, %r10d
    ja .Lscalar_full
    movl %edi, %r8d
    movl %edx, %r9d
    leaq door_app_output(%rip), %rax
.Lscalar_tail:
    decl %r10d
    decl %r9d
    jz .Lscalar_lead
    movl %r8d, %ecx
    andl $0x3f, %ecx
    orl $0x80, %ecx
    movb %cl, (%rax,%r10)
    shrl $6, %r8d
    jmp .Lscalar_tail
.Lscalar_lead:
    cmpl $1, %edx
    je .Lscalar_store
    orl $0xc0, %r8d
    cmpl $2, %edx
    je .Lscalar_store
    orl $0x20, %r8d
    cmpl $3, %edx
    je .Lscalar_store
    orl $0x10, %r8d
.Lscalar_store:
    movb %r8b, (%rax,%r10)
    addl %edx, door_app_output_count(%rip)
    movl %edx, %eax
    jmp .Lscalar_release
.Lscalar_full:
    movq $DOOR_SYSCALL_ENOSPC, %rax
.Lscalar_release:
    popq %r10
    popq %r9
    popq %r8
    popq %rdx
    popq %rcx
.Lscalar_iret:
    iretq
#endif

    /* Position-independent code copied into a fresh read/execute page. */
    .globl door_user_blob
    .globl door_user_blob_end
door_user_blob:
    /* Confirm that register state at this entry is initialized. */
    orq %rbx, %rax
    orq %rcx, %rax
    orq %rdx, %rax
    orq %rbp, %rax
    orq %rsi, %rax
    orq %rdi, %rax
    orq %r8, %rax
    orq %r9, %rax
    orq %r10, %rax
    orq %r11, %rax
    orq %r12, %rax
    orq %r13, %rax
    orq %r14, %rax
    orq %r15, %rax
    jnz 4f
    leaq -512(%rsp), %rdi
    fxsave64 (%rdi)
    cmpw $0x037f, (%rdi)
    jne 4f
    cmpw $0, 2(%rdi)
    jne 4f
    cmpb $0, 4(%rdi)
    jne 4f
    cmpl $0x1f80, 24(%rdi)
    jne 4f
    por %xmm1, %xmm0
    por %xmm2, %xmm0
    por %xmm3, %xmm0
    por %xmm4, %xmm0
    por %xmm5, %xmm0
    por %xmm6, %xmm0
    por %xmm7, %xmm0
    por %xmm8, %xmm0
    por %xmm9, %xmm0
    por %xmm10, %xmm0
    por %xmm11, %xmm0
    por %xmm12, %xmm0
    por %xmm13, %xmm0
    por %xmm14, %xmm0
    por %xmm15, %xmm0
    movq %xmm0, %rax
    psrldq $8, %xmm0
    movq %xmm0, %rdx
    orq %rdx, %rax
    jnz 4f

    movl $DOOR_SYSCALL_VERSION, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    cmpq $DOOR_SYSCALL_ABI_V1, %rax
    jne 4f
    movabsq $0x0123456789abcdef, %rdi
    movl $DOOR_SYSCALL_ECHO64, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    movabsq $0x0123456789abcdef, %rcx
    cmpq %rcx, %rax
    jne 4f
    cmpq %rcx, %rdi
    jne 4f
    movq $-1, %rax
    int $DOOR_USER_SYSCALL_VECTOR
    cmpq $DOOR_SYSCALL_ENOSYS, %rax
    jne 4f

    pushq $DOOR_USER_COOKIE
    popq %rax
    int $DOOR_USER_EXIT_VECTOR
4:
    ud2
door_user_blob_end:

    .globl door_user_fault_blob
    .globl door_user_fault_blob_end
door_user_fault_blob:
#if defined(DOOR_USER_TEST) && DOOR_USER_TEST == 1
    /* Test-only read of the known supervisor mapping. */
    movabsq $0xffff800000000000, %rax
    movq (%rax), %rax
#elif defined(DOOR_USER_TEST) && DOOR_USER_TEST == 2
    /* Test-only instruction fetch from the user stack. */
    leaq -8(%rsp), %rax
    jmp *%rax
#elif defined(DOOR_USER_TEST) && DOOR_USER_TEST == 4
    xorl %edx, %edx
    movl $1, %eax
    xorl %ecx, %ecx
    divl %ecx
#endif
    /* The explicit invalid-instruction test (mode 3) starts here. */
    ud2
door_user_fault_blob_end:

    .globl door_enter_scheduled_user
    .def door_enter_scheduled_user; .scl 2; .type 32; .endef
door_enter_scheduled_user:
    /* Save the host ABI context used by the shared resume path. */
    pushq %rbx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, door_user_resume_stack(%rip)
    fxsave64 door_kernel_fx(%rip)
    fxrstor64 DOOR_CONTEXT_FX_OFFSET(%rcx)
    subq $DOOR_CONTEXT_FX_OFFSET, %rsp
    movq %rcx, %rsi
    movq %rsp, %rdi
    movl $DOOR_CONTEXT_QWORDS, %ecx
    cld
    rep movsq
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rbx
    popq %rdx
    popq %rcx
    popq %rax
    iretq

    .globl door_user_yield_entry
    .def door_user_yield_entry; .scl 2; .type 32; .endef
door_user_yield_entry:
    cmpq $DOOR_USER_CODE, 8(%rsp)
    jne door_unexpected_vector
    cmpq $0, door_active_context(%rip)
    je door_unexpected_vector
    cmpq $0, door_user_resume_stack(%rip)
    je door_unexpected_vector
    movl $DOOR_PROBE_YIELDED, door_schedule_reason(%rip)
door_save_scheduled_context:
    pushq %rax
    pushq %rcx
    pushq %rdx
    pushq %rbx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq door_active_context(%rip), %rdi
    movq %rsp, %rsi
    movl $DOOR_CONTEXT_QWORDS, %ecx
    cld
    rep movsq
    fxsave64 (%rdi)
    movq door_user_resume_stack(%rip), %r11
    movl door_schedule_reason(%rip), %r9d
    jmp door_resume_user_probe

    .globl door_sched_blob
    .globl door_sched_blob_end
door_sched_blob:
    movq %rdi, %rbx
    movq %rdi, %xmm6
    pushq %rdi
    stc
    int $DOOR_USER_YIELD_VECTOR
    jnc 8f
    cmpq %rbx, %rdi
    jne 8f
    cmpq %rdi, (%rsp)
    jne 8f
    movq %xmm6, %rax
    cmpq %rdi, %rax
    jne 8f
    /* Odd task IDs finish after one yield; even ones yield again. */
    testl $1, %edi
    jnz 9f
    clc
    int $DOOR_USER_YIELD_VECTOR
    jc 8f
9:
    popq %rax
    cmpq %rdi, %rax
    jne 8f
    movq %xmm6, %rax
    cmpq %rdi, %rax
    jne 8f
    pushq $DOOR_USER_COOKIE
    popq %rax
    int $DOOR_USER_EXIT_VECTOR
8:
    ud2
door_sched_blob_end:

    .globl door_sched_fault_blob
    .globl door_sched_fault_blob_end
door_sched_fault_blob:
    int $DOOR_USER_YIELD_VECTOR
    ud2
door_sched_fault_blob_end:

    .globl door_preempt_blob
    .globl door_preempt_blob_end
    .globl door_preempt_spin
    .globl door_preempt_spin_end
door_preempt_blob:
    movq %rdi, %rbx
    movq %rdi, %xmm6
    movq %rdi, -8(%rsp)
door_preempt_spin:
    pause
    cmpq $0, -16(%rsp)
    je door_preempt_spin
door_preempt_spin_end:
    cmpq %rbx, %rdi
    jne 10f
    cmpq %rdi, -8(%rsp)
    jne 10f
    movq %xmm6, %rax
    cmpq %rdi, %rax
    jne 10f
    movl $DOOR_USER_COOKIE, %eax
    int $DOOR_USER_EXIT_VECTOR
10:
    ud2
door_preempt_blob_end:

#ifdef DOOR_VM_USER_FILE
    .globl door_win_exit_blob
    .globl door_win_exit_blob_end
door_win_exit_blob:
    /* Win64 ECX supplies the status; ExitProcess never returns to the caller. */
    movl %ecx, %edi
    movabsq $DOOR_USER_PE_STACK_TOP, %rsp
    movl $DOOR_USER_COOKIE, %eax
    int $DOOR_USER_EXIT_VECTOR
    ud2
    .macro door_last_error value
    movabsq $DOOR_USER_PE_LASTERR, %r11
    movl $\value, (%r11)
    .endm

    .globl door_win_stdout_blob
door_win_stdout_blob:
    cmp $DOOR_WIN_STD_OUTPUT_HANDLE, %ecx
    jne .Lbad_win_handle
    movl $DOOR_WIN_LAB_STDOUT, %eax
    ret
.Lbad_win_handle:
    door_last_error DOOR_WIN_ERROR_PARAM
    movq $-1, %rax
    ret

    .globl door_win_write_blob
door_win_write_blob:
    /* All pointer reads/writes happen in ring 3. Never give a pointer to the kernel. */
    testq %r9, %r9
    jz .Lbad_win_write
    movl $0, (%r9)
    cmpq $DOOR_WIN_LAB_STDOUT, %rcx
    jne .Lbad_win_write_handle
    cmpq $0, 40(%rsp)
    jne .Lbad_win_write
    testq %rdx, %rdx
    jz .Lbad_win_write
    movl $DOOR_SYSCALL_OUT_SPACE, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    testq %rax, %rax
    js .Lbad_win_write
    cmpl %eax, %r8d
    ja .Lbad_win_write_buffer
    xorl %r10d, %r10d
.Lscan_win_write:
    cmpl %r8d, %r10d
    je .Lstart_win_write
    movzbl (%rdx,%r10), %r11d
    incl %r10d
    cmpb $10, %r11b
    je .Lscan_win_write
    cmpb $32, %r11b
    jb .Lbad_win_write
    cmpb $126, %r11b
    jbe .Lscan_win_write
    jmp .Lbad_win_write
.Lstart_win_write:
    pushq %rdi
    xorl %r10d, %r10d
.Lnext_win_write:
    cmpl %r8d, %r10d
    je .Ldone_win_write
    movzbl (%rdx,%r10), %edi
    movl $DOOR_SYSCALL_OUT_BYTE, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    testq %rax, %rax
    jne .Lshort_win_write
    incl %r10d
    jmp .Lnext_win_write
.Ldone_win_write:
    movl $1, %eax
    jmp .Lreturn_win_write
.Lshort_win_write:
    door_last_error DOOR_WIN_ERROR_BUFFER
    xorl %eax, %eax
.Lreturn_win_write:
    movl %r10d, (%r9)
    popq %rdi
    ret
.Lbad_win_write:
    door_last_error DOOR_WIN_ERROR_PARAM
    xorl %eax, %eax
    ret
.Lbad_win_write_handle:
    door_last_error DOOR_WIN_ERROR_HANDLE
    xorl %eax, %eax
    ret
.Lbad_win_write_buffer:
    door_last_error DOOR_WIN_ERROR_BUFFER
    xorl %eax, %eax
    ret
    .globl door_win_command_blob
door_win_command_blob:
    movabsq $DOOR_USER_PE_ARGS, %rax
    ret
    /* The bitmap and all blocks are in a private user RW/NX page.
       This fixed-block allocator never dereferences caller data in the kernel. */
    .globl door_win_process_heap
door_win_process_heap:
    movl $DOOR_WIN_HEAP_HANDLE, %eax
    ret

    .globl door_win_alloc
door_win_alloc:
    cmpq $DOOR_WIN_HEAP_HANDLE, %rcx
    jne .Lbad_heap
    testl $~DOOR_WIN_HEAP_ZERO, %edx
    jnz .Lbad_heap
    cmpq $DOOR_WIN_HEAP_BLOCK, %r8
    ja .Lbad_heap
    movabsq $DOOR_USER_PE_HEAP, %r10
    movl (%r10), %eax
    notl %eax
    andl $DOOR_WIN_HEAP_MASK, %eax
    jz .Lbad_heap
    bsfl %eax, %ecx
    btsl %ecx, (%r10)
    movw %r8w, DOOR_WIN_HEAP_SIZES(%r10,%rcx,2)
    incl %ecx
    shlq $DOOR_WIN_HEAP_BLOCK_SHIFT, %rcx
    leaq (%r10,%rcx), %r11
    testl $DOOR_WIN_HEAP_ZERO, %edx
    jz .Lreturn_heap
    pushq %rdi
    movq %r11, %rdi
    movl $DOOR_WIN_HEAP_BLOCK, %ecx
    xorl %eax, %eax
    cld
    rep stosb
    popq %rdi
.Lreturn_heap:
    movq %r11, %rax
    ret

    /* Read requested size only for a live, aligned slot in this private heap.
       Invalid inputs return SIZE_T(-1) without updating last error. */
    .globl door_win_heap_size
door_win_heap_size:
    cmpq $DOOR_WIN_HEAP_HANDLE, %rcx
    jne .Lbad_heap_size
    testl %edx, %edx
    jnz .Lbad_heap_size
    movabsq $DOOR_USER_PE_HEAP, %r10
    leaq DOOR_WIN_HEAP_BLOCK(%r10), %r11
    subq %r11, %r8
    cmpq $(DOOR_WIN_HEAP_BLOCK * DOOR_WIN_HEAP_SLOTS), %r8
    jae .Lbad_heap_size
    testq $(DOOR_WIN_HEAP_BLOCK - 1), %r8
    jnz .Lbad_heap_size
    shrq $DOOR_WIN_HEAP_BLOCK_SHIFT, %r8
    btl %r8d, (%r10)
    jnc .Lbad_heap_size
    movzwl DOOR_WIN_HEAP_SIZES(%r10,%r8,2), %eax
    ret
.Lbad_heap_size:
    movq $-1, %rax
    ret

    /* Validate only the fixed metadata of this task's default heap.
       A non-null pointer selects one live slot. Never read payload bytes. */
    .globl door_win_heap_validate
door_win_heap_validate:
    cmpq $DOOR_WIN_HEAP_HANDLE, %rcx
    jne .Lbad_heap_validate
    testl %edx, %edx
    jnz .Lbad_heap_validate
    movabsq $DOOR_USER_PE_HEAP, %r10
    movl (%r10), %r11d
    testq %r8, %r8
    jz .Lvalidate_all_heap
    leaq DOOR_WIN_HEAP_BLOCK(%r10), %r9
    subq %r9, %r8
    cmpq $(DOOR_WIN_HEAP_BLOCK * DOOR_WIN_HEAP_SLOTS), %r8
    jae .Lbad_heap_validate
    testq $(DOOR_WIN_HEAP_BLOCK - 1), %r8
    jnz .Lbad_heap_validate
    shrq $DOOR_WIN_HEAP_BLOCK_SHIFT, %r8
    btl %r8d, %r11d
    jnc .Lbad_heap_validate
    cmpw $DOOR_WIN_HEAP_BLOCK, DOOR_WIN_HEAP_SIZES(%r10,%r8,2)
    ja .Lbad_heap_validate
    jmp .Lvalid_heap
.Lvalidate_all_heap:
    testl $~DOOR_WIN_HEAP_MASK, %r11d
    jnz .Lbad_heap_validate
    xorl %ecx, %ecx
.Lvalidate_next_heap:
    btl %ecx, %r11d
    jnc .Lskip_heap_slot
    cmpw $DOOR_WIN_HEAP_BLOCK, DOOR_WIN_HEAP_SIZES(%r10,%rcx,2)
    ja .Lbad_heap_validate
.Lskip_heap_slot:
    incl %ecx
    cmpl $DOOR_WIN_HEAP_SLOTS, %ecx
    jb .Lvalidate_next_heap
.Lvalid_heap:
    movl $1, %eax
    ret
.Lbad_heap_validate:
    xorl %eax, %eax
    ret

    /* The allocator never joins fixed slots. Report the largest slot that
       the current task can actually allocate, without touching payload. */
    .globl door_win_heap_compact
door_win_heap_compact:
    cmpq $DOOR_WIN_HEAP_HANDLE, %rcx
    jne .Lwin_query_handle
    testl %edx, %edx
    jnz .Lwin_query_param
    movabsq $DOOR_USER_PE_HEAP, %r10
    movl (%r10), %eax
    testl $~DOOR_WIN_HEAP_MASK, %eax
    jnz .Lwin_query_param
    cmpl $DOOR_WIN_HEAP_MASK, %eax
    je .Lwin_heap_no_free_slot
    movl $DOOR_WIN_HEAP_BLOCK, %eax
    ret
.Lwin_heap_no_free_slot:
    door_last_error 0
    xorl %eax, %eax
    ret

    /* Slots already reserve 256 bytes, so supported resizes never move.
       No pointer outside the private heap is dereferenced. */
    .globl door_win_realloc
door_win_realloc:
    cmpq $DOOR_WIN_HEAP_HANDLE, %rcx
    jne .Lbad_heap
    testl $~(DOOR_WIN_HEAP_ZERO | DOOR_WIN_HEAP_IN_PLACE), %edx
    jnz .Lbad_heap
    cmpq $DOOR_WIN_HEAP_BLOCK, %r9
    ja .Lbad_heap
    movabsq $DOOR_USER_PE_HEAP, %r10
    leaq DOOR_WIN_HEAP_BLOCK(%r10), %r11
    movq %r8, %rcx
    subq %r11, %rcx
    cmpq $(DOOR_WIN_HEAP_BLOCK * DOOR_WIN_HEAP_SLOTS), %rcx
    jae .Lbad_heap
    testq $(DOOR_WIN_HEAP_BLOCK - 1), %rcx
    jnz .Lbad_heap
    shrq $DOOR_WIN_HEAP_BLOCK_SHIFT, %rcx
    btl %ecx, (%r10)
    jnc .Lbad_heap
    movzwl DOOR_WIN_HEAP_SIZES(%r10,%rcx,2), %eax
    cmpl $DOOR_WIN_HEAP_BLOCK, %eax
    ja .Lbad_heap
    movw %r9w, DOOR_WIN_HEAP_SIZES(%r10,%rcx,2)
    testl $DOOR_WIN_HEAP_ZERO, %edx
    jz .Lwin_realloc_done
.Lwin_realloc_zero:
    cmpq %r9, %rax
    jae .Lwin_realloc_done
    movb $0, (%r8,%rax)
    incq %rax
    jmp .Lwin_realloc_zero
.Lwin_realloc_done:
    movq %r8, %rax
    ret

    .globl door_win_free
door_win_free:
    cmpq $DOOR_WIN_HEAP_HANDLE, %rcx
    jne .Lbad_free_handle
    testl %edx, %edx
    jnz .Lbad_free
    movabsq $DOOR_USER_PE_HEAP, %r10
    leaq DOOR_WIN_HEAP_BLOCK(%r10), %r11
    subq %r11, %r8
    cmpq $(DOOR_WIN_HEAP_BLOCK * 15), %r8
    jae .Lbad_free
    testq $(DOOR_WIN_HEAP_BLOCK - 1), %r8
    jnz .Lbad_free
    shrq $DOOR_WIN_HEAP_BLOCK_SHIFT, %r8
    btrl %r8d, (%r10)
    jnc .Lbad_free
    movl $1, %eax
    ret
.Lbad_free_handle:
    door_last_error DOOR_WIN_ERROR_HANDLE
    xorl %eax, %eax
    ret
.Lbad_free:
    door_last_error DOOR_WIN_ERROR_PARAM
.Lbad_heap:
    xorl %eax, %eax
    ret
    .globl door_win_get_error
door_win_get_error:
    movabsq $DOOR_USER_PE_LASTERR, %r10
    movl (%r10), %eax
    ret

    .globl door_win_set_error
door_win_set_error:
    movabsq $DOOR_USER_PE_LASTERR, %r10
    movl %ecx, (%r10)
    ret

    .globl door_win_file_type
door_win_file_type:
    cmpq $DOOR_WIN_LAB_STDOUT, %rcx
    jne .Lwin_file_type_disk
    movl $DOOR_WIN_FILE_TYPE_CHAR, %eax
    ret
.Lwin_file_type_disk:
    /* Only kernel-issued disk tokens need a syscall. Others fail locally. */
    movq %rcx, %rax
    shrq $DOOR_WIN_LAB_FILE_SHIFT, %rax
    cmpq $DOOR_WIN_LAB_FILE_PREFIX, %rax
    jne .Lwin_query_handle
    movl $DOOR_SYSCALL_PE_FILE_TYPE, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    testl %eax, %eax
    js .Lwin_query_handle
    ret

    .globl door_win_console_mode
door_win_console_mode:
    cmpq $DOOR_WIN_LAB_STDOUT, %rcx
    jne .Lwin_query_handle
    testq %rdx, %rdx
    jz .Lwin_query_param
    /* Stores remain in ring 3; no caller pointer crosses into the kernel. */
    movl $DOOR_WIN_CONSOLE_OUTPUT_MODE, (%rdx)
    movl $1, %eax
    ret
.Lwin_query_handle:
    movl $DOOR_WIN_ERROR_HANDLE, %r11d
    jmp .Lwin_query_fail
.Lwin_query_param:
    movl $DOOR_WIN_ERROR_PARAM, %r11d
.Lwin_query_fail:
    movabsq $DOOR_USER_PE_LASTERR, %r10
    movl %r11d, (%r10)
    xorl %eax, %eax
    ret

    .globl door_win_write_wide
door_win_write_wide:
    /* Scan UTF-16 in ring 3; the kernel measures and emits only scalar values. */
    testq %r9, %r9
    jz .Lwide_handle
    movl $0, (%r9)
.Lwide_handle:
    cmpq $DOOR_WIN_LAB_STDOUT, %rcx
    jne .Lwide_bad_handle
    cmpq $0, 40(%rsp)
    jne .Lwide_invalid
    testq %rdx, %rdx
    jz .Lwide_invalid
    movl $DOOR_SYSCALL_OUT_SPACE, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    testq %rax, %rax
    js .Lwide_invalid
    /* Each valid scalar uses at least as many UTF-8 bytes as UTF-16 units. */
    cmpl %eax, %r8d
    ja .Lwide_full
    pushq %rdi
    pushq %rsi
    pushq %r12
    movl %eax, %r12d
    xorl %esi, %esi
    xorl %r10d, %r10d
.Lwide_measure_loop:
    cmpl %r8d, %r10d
    je .Lwide_emit_start
    call .Lwide_decode
    jc .Lwide_invalid_saved
    movl $DOOR_SYSCALL_OUT_SCALAR, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    testq %rax, %rax
    js .Lwide_invalid_saved
    subl %eax, %r12d
    jb .Lwide_full_saved
    jmp .Lwide_measure_loop
.Lwide_emit_start:
    movl $1, %esi
    xorl %r10d, %r10d
.Lwide_emit_loop:
    cmpl %r8d, %r10d
    je .Lwide_success
    call .Lwide_decode
    jc .Lwide_invalid_saved
    movl $DOOR_SYSCALL_OUT_SCALAR, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    testq %rax, %rax
    js .Lwide_full_saved
    jmp .Lwide_emit_loop
.Lwide_success:
    testq %r9, %r9
    jz .Lwide_true
    movl %r8d, (%r9)
.Lwide_true:
    movl $1, %eax
    popq %r12
    popq %rsi
    popq %rdi
    ret
.Lwide_invalid_saved:
    popq %r12
    popq %rsi
    popq %rdi
.Lwide_invalid:
    door_last_error DOOR_WIN_ERROR_PARAM
    xorl %eax, %eax
    ret
.Lwide_full_saved:
    popq %r12
    popq %rsi
    popq %rdi
.Lwide_full:
    door_last_error DOOR_WIN_ERROR_BUFFER
    xorl %eax, %eax
    ret
.Lwide_bad_handle:
    door_last_error DOOR_WIN_ERROR_HANDLE
    xorl %eax, %eax
    ret

.Lwide_decode:
    movzwl (%rdx,%r10,2), %edi
    incl %r10d
    cmpl $0xd800, %edi
    jb .Lwide_decoded
    cmpl $0xdfff, %edi
    ja .Lwide_decoded
    cmpl $0xdbff, %edi
    ja .Lwide_bad_unit
    cmpl %r8d, %r10d
    je .Lwide_bad_unit
    movzwl (%rdx,%r10,2), %r11d
    subl $0xdc00, %r11d
    cmpl $0x3ff, %r11d
    ja .Lwide_bad_unit
    incl %r10d
    subl $0xd800, %edi
    shll $10, %edi
    addl %r11d, %edi
    addl $0x10000, %edi
.Lwide_decoded:
    clc
    ret
.Lwide_bad_unit:
    stc
    ret

    .globl door_win_current_process
door_win_current_process:
    movq $-1, %rax  /* Current-process pseudohandle, never a kernel pointer. */
    ret
    .globl door_win_exit_code_process
door_win_exit_code_process:
    /* Only the currently executing lab task exists here. No host lookup. */
    cmpq $-1, %rcx
    jne .Lwin_query_handle
    testq %rdx, %rdx
    jz .Lwin_query_param
    movl $DOOR_WIN_STILL_ACTIVE, (%rdx) /* The output store stays in ring 3. */
    movl $1, %eax
    ret
    .globl door_win_current_thread
door_win_current_thread:
    movq $-2, %rax
    ret
    .globl door_win_current_process_id
door_win_current_process_id:
    movl $DOOR_WIN_LAB_PROCESS, %eax
    ret
    .globl door_win_current_thread_id
door_win_current_thread_id:
    movl $DOOR_WIN_LAB_THREAD, %eax
    ret
    .globl door_win_file_apis_ansi
door_win_file_apis_ansi:
    /* The lab keeps the default file API code-page selection (ACP). */
    movl $1, %eax
    ret
    .globl door_win_is_thread_fiber
door_win_is_thread_fiber:
    /* The single Win64 thread is never converted to a fiber. */
    xorl %eax, %eax
    ret
    .globl door_win_user_lcid
door_win_user_lcid:
    movl $DOOR_WIN_LAB_LCID, %eax
    ret

    .globl door_win_is_valid_locale
door_win_is_valid_locale:
    /* Report the fixed guest profile for LCID_SUPPORTED only. The lab
       does not provide the full language support implied by LCID_INSTALLED. */
    xorl %eax, %eax
    cmpl $2, %edx
    jne .Lvalid_locale_done
    cmpl $DOOR_WIN_LAB_LCID, %ecx
    je .Lvalid_locale_yes
    cmpl $0x0400, %ecx             /* LOCALE_USER_DEFAULT */
    je .Lvalid_locale_yes
    cmpl $0x0800, %ecx             /* LOCALE_SYSTEM_DEFAULT */
    jne .Lvalid_locale_done
.Lvalid_locale_yes:
    movl $1, %eax
.Lvalid_locale_done:
    ret

    .globl door_win_locale_info_w
door_win_locale_info_w:
    /* Fixed guest locale, no host settings or user overrides. Limit types
       to values actually supplied, and write a bounded length in ring 3. */
    testl %r9d, %r9d
    js .Llocale_param
    cmpl $DOOR_WIN_LAB_LCID, %ecx
    je .Llocale_flags
    cmpl $0x0400, %ecx             /* LOCALE_USER_DEFAULT */
    je .Llocale_flags
    cmpl $0x0800, %ecx             /* LOCALE_SYSTEM_DEFAULT */
    jne .Llocale_param
.Llocale_flags:
    movl %edx, %r11d
    andl $0x7fffffff, %edx         /* LOCALE_NOUSEROVERRIDE: already fixed. */
    testl $0x5fff0000, %edx        /* Only LOCALE_RETURN_NUMBER is accepted. */
    jnz .Llocale_bad_flags
    andl $0xffff, %edx
    cmpl $0x0001, %edx             /* LOCALE_ILANGUAGE */
    je .Llocale_lang
    cmpl $0x1004, %edx             /* LOCALE_IDEFAULTANSICODEPAGE */
    je .Llocale_acp
    testl $0x20000000, %r11d
    jnz .Llocale_bad_flags
    cmpl $0x005c, %edx             /* LOCALE_SNAME */
    jne 1f
    leaq .Llocale_name(%rip), %r10
    movl $6, %eax
    jmp .Llocale_string
1:  movl $2, %eax
    cmpl $0x000e, %edx             /* LOCALE_SDECIMAL */
    jne 2f
    leaq .Llocale_dot(%rip), %r10
    jmp .Llocale_string
2:  cmpl $0x000f, %edx             /* LOCALE_STHOUSAND */
    jne .Llocale_bad_flags
    leaq .Llocale_comma(%rip), %r10
    jmp .Llocale_string
.Llocale_lang:
    leaq .Llocale_langstr(%rip), %r10
    movl $DOOR_WIN_LAB_LCID, %ecx
    movl $5, %eax
    jmp .Llocale_kind
.Llocale_acp:
    leaq .Llocale_utf8(%rip), %r10
    movl $DOOR_WIN_CP_UTF8, %ecx
    movl $6, %eax
.Llocale_kind:
    testl $0x20000000, %r11d
    jz .Llocale_string
    movl $2, %eax                 /* DWORD fits in two WCHAR slots. */
    testl %r9d, %r9d
    jz .Llocale_return
    testq %r8, %r8
    jz .Llocale_short
    cmpl %eax, %r9d
    jb .Llocale_short
    movl %ecx, (%r8)
    ret
.Llocale_string:
    testl %r9d, %r9d
    jz .Llocale_return
    testq %r8, %r8
    jz .Llocale_short
    cmpl %eax, %r9d
    jb .Llocale_short
    xorl %ecx, %ecx
.Llocale_copy:
    movzwl (%r10,%rcx,2), %edx
    movw %dx, (%r8,%rcx,2)
    incl %ecx
    cmpl %eax, %ecx
    jb .Llocale_copy
.Llocale_return:
    ret
.Llocale_param:
    door_last_error DOOR_WIN_ERROR_PARAM
    xorl %eax, %eax
    ret
.Llocale_short:
    door_last_error DOOR_WIN_ERROR_BUFFER
    xorl %eax, %eax
    ret
.Llocale_bad_flags:
    door_last_error 1004           /* ERROR_INVALID_FLAGS */
    xorl %eax, %eax
    ret
.Llocale_name:    .short 'e', 'n', '-', 'U', 'S', 0
.Llocale_dot:     .short '.', 0
.Llocale_comma:   .short ',', 0
.Llocale_langstr: .short '0', '4', '0', '9', 0
.Llocale_utf8:    .short '6', '5', '0', '0', '1', 0

    .globl door_win_startup
door_win_startup:
    /* The one laboratory process has no inherited startup options. */
    testq %rcx, %rcx
    jz .Lwin_startup_return
    pushq %rdi
    movq %rcx, %rdi
    xorl %eax, %eax
    movl $(DOOR_WIN_STARTUP_BYTES / 8), %ecx
    cld
    rep stosq
    movl $DOOR_WIN_STARTUP_BYTES, -DOOR_WIN_STARTUP_BYTES(%rdi)
    popq %rdi
.Lwin_startup_return:
    ret
    .globl door_win_system_info
door_win_system_info:
    /* Win64 SYSTEM_INFO, 48 bytes. Only the Door guest and its mapped slot. */
    testq %rcx, %rcx
    jz .Lwin_sysinfo_return
    movl $9, 0(%rcx)       /* PROCESSOR_ARCHITECTURE_AMD64, reserved zero. */
    movl $4096, 4(%rcx)
    movabsq $DOOR_USER_TEXT, %rax
    movq %rax, 8(%rcx)
    movabsq $(DOOR_USER_PE_STACK_TOP - 1), %rax
    movq %rax, 16(%rcx)
    movq $1, 24(%rcx)      /* Door's one active logical processor. */
    movl $1, 32(%rcx)
    movl $8664, 36(%rcx)   /* PROCESSOR_AMD_X8664 */
    movl $DOOR_PE_LAB_STRIDE, 40(%rcx)
    movq %rcx, %r8
    pushq %rbx             /* The Win64 ABI preserves RBX. */
    movl $1, %eax
    cpuid
    popq %rbx
    movl %eax, %ecx
    shrl $8, %ecx
    andl $15, %ecx         /* Base family. */
    movl %eax, %edx
    shrl $4, %edx
    andl $15, %edx         /* Base model. */
    cmpl $15, %ecx
    jne .Lwin_sysinfo_extended_model
    movl %eax, %r9d
    shrl $20, %r9d
    andl $255, %r9d
    addl %r9d, %ecx
    jmp .Lwin_sysinfo_model
.Lwin_sysinfo_extended_model:
    cmpl $6, %ecx
    jne .Lwin_sysinfo_revision
.Lwin_sysinfo_model:
    movl %eax, %r9d
    shrl $12, %r9d
    andl $0xf0, %r9d
    orl %r9d, %edx
.Lwin_sysinfo_revision:
    movw %cx, 44(%r8)
    shll $8, %edx
    andl $15, %eax
    orl %eax, %edx
    movw %dx, 46(%r8)
.Lwin_sysinfo_return:
    ret
    .globl door_win_codepage
door_win_codepage:
    movl $DOOR_WIN_CP_UTF8, %eax
    ret

    /* One installed code page. Unlike conversions and GetCPInfo, this
       predicate tests explicit identifiers, not ACP/OEM/thread aliases. */
    .globl door_win_is_valid_codepage
door_win_is_valid_codepage:
    xorl %eax, %eax
    cmpl $DOOR_WIN_CP_UTF8, %ecx
    sete %al
    ret

    .globl door_win_cpinfo
door_win_cpinfo:
    /* The lab has one UTF-8 code page; ACP, OEMCP and thread ACP alias it. */
    testq %rdx, %rdx
    jz .Lwin_cpinfo_bad
    cmpl $DOOR_WIN_CP_UTF8, %ecx
    je .Lwin_cpinfo_good
    cmpl $3, %ecx
    ja .Lwin_cpinfo_bad
    cmpl $2, %ecx  /* No CP_MACCP. */
    je .Lwin_cpinfo_bad
.Lwin_cpinfo_good:
    movl $4, (%rdx)
    movw $0x003f, 4(%rdx)
    movq $0, 6(%rdx)
    movl $0, 14(%rdx)
    movl $1, %eax
    ret
.Lwin_cpinfo_bad:
    movabsq $DOOR_USER_PE_LASTERR, %rax
    movl $DOOR_WIN_ERROR_PARAM, (%rax)
    xorl %eax, %eax
    ret
    .globl door_win_mb_to_wide
door_win_mb_to_wide:
    /* MultiByteToWideChar(CP_UTF8, flags, src, bytes, dst, units).
       Decode twice so parameter, Unicode and size errors leave dst untouched. */
    cmpl $DOOR_WIN_CP_UTF8, %ecx
    je .Lmb_page_ok
    cmpl $3, %ecx
    ja .Lmb_early_param
    cmpl $2, %ecx
    je .Lmb_early_param
.Lmb_page_ok:
    testl $~8, %edx
    jnz .Lmb_early_flags
    testq %r8, %r8
    jz .Lmb_early_param
    movq 40(%rsp), %r10
    movl 48(%rsp), %r11d
    testl %r11d, %r11d
    js .Lmb_early_param
    jz .Lmb_args_ok
    testq %r10, %r10
    jz .Lmb_early_buffer
.Lmb_args_ok:
    pushq %rbx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %r8, %r12
    movq %r10, %r14
    movl %r11d, %r15d
    movl %edx, %ebx
    cmpl $-1, %r9d
    jne .Lmb_explicit
    xorl %r9d, %r9d
.Lmb_find_null:
    cmpl $DOOR_WIN_CONVERT_LIMIT, %r9d
    jae .Lmb_param
    cmpb $0, (%r12,%r9)
    leal 1(%r9), %r9d
    jne .Lmb_find_null
.Lmb_explicit:
    decl %r9d
    cmpl $(DOOR_WIN_CONVERT_LIMIT-1), %r9d
    ja .Lmb_param
    leaq 1(%r9), %rsi
    addq %r12, %rsi
    jc .Lmb_param
    movq %r12, %rdi
    xorl %ebp, %ebp
.Lmb_count:
    call .Lmb_decode
    jnc .Lmb_count_valid
    testl $8, %ebx
    jnz .Lmb_unicode
    movl $0xfffd, %eax
.Lmb_count_valid:
    incl %ebp
    cmpl $0x10000, %eax
    jb .Lmb_count_next
    incl %ebp
.Lmb_count_next:
    cmpq %rsi, %rdi
    jb .Lmb_count
    testl %r15d, %r15d
    jz .Lmb_success
    cmpl %ebp, %r15d
    jb .Lmb_buffer
    leaq (%rbp,%rbp), %r13
    addq %r14, %r13
    jc .Lmb_param
    /* Do not mutate still-to-be-read bytes even when pointers differ. */
    cmpq %rsi, %r14
    jae .Lmb_write_begin
    cmpq %r12, %r13
    ja .Lmb_param
.Lmb_write_begin:
    movq %r12, %rdi
.Lmb_write:
    call .Lmb_decode
    jnc .Lmb_write_valid
    movl $0xfffd, %eax
.Lmb_write_valid:
    cmpl $0x10000, %eax
    jb .Lmb_word
    subl $0x10000, %eax
    movl %eax, %ecx
    shrl $10, %ecx
    addl $0xd800, %ecx
    movw %cx, (%r14)
    addq $2, %r14
    andl $0x3ff, %eax
    addl $0xdc00, %eax
.Lmb_word:
    movw %ax, (%r14)
    addq $2, %r14
    cmpq %rsi, %rdi
    jb .Lmb_write
.Lmb_success:
    movl %ebp, %eax
    jmp .Lmb_restore
.Lmb_param:
    movl $DOOR_WIN_ERROR_PARAM, %ecx
    jmp .Lmb_error
.Lmb_buffer:
    movl $DOOR_WIN_ERROR_BUFFER, %ecx
    jmp .Lmb_error
.Lmb_unicode:
    movl $1113, %ecx
.Lmb_error:
    movabsq $DOOR_USER_PE_LASTERR, %rax
    movl %ecx, (%rax)
    xorl %eax, %eax
.Lmb_restore:
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rbx
    ret
.Lmb_early_param:
    movl $DOOR_WIN_ERROR_PARAM, %ecx
    jmp .Lmb_early_error
.Lmb_early_buffer:
    movl $DOOR_WIN_ERROR_BUFFER, %ecx
    jmp .Lmb_early_error
.Lmb_early_flags:
    movl $1004, %ecx
.Lmb_early_error:
    movabsq $DOOR_USER_PE_LASTERR, %rax
    movl %ecx, (%rax)
    xorl %eax, %eax
    ret

/* RDI input, RSI exclusive end, RAX scalar, CF malformed. Invalid
   continuations are not consumed; a valid but truncated prefix is consumed. */
.Lmb_decode:
    movzbl (%rdi), %eax
    incq %rdi
    cmpl $0x7f, %eax
    jbe .Lmb_decoded
    cmpl $0xc2, %eax
    jb .Lmb_bad
    movl $0x80, %r10d
    movl $0xbf, %r11d
    cmpl $0xdf, %eax
    ja .Lmb_three
    andl $0x1f, %eax
    movl $1, %edx
    jmp .Lmb_cont
.Lmb_three:
    cmpl $0xef, %eax
    ja .Lmb_four
    cmpl $0xe0, %eax
    jne .Lmb_three_ed
    movl $0xa0, %r10d
.Lmb_three_ed:
    cmpl $0xed, %eax
    jne .Lmb_three_bits
    movl $0x9f, %r11d
.Lmb_three_bits:
    andl $0xf, %eax
    movl $2, %edx
    jmp .Lmb_cont
.Lmb_four:
    cmpl $0xf4, %eax
    ja .Lmb_bad
    jne .Lmb_four_f0
    movl $0x8f, %r11d
.Lmb_four_f0:
    cmpl $0xf0, %eax
    jne .Lmb_four_bits
    movl $0x90, %r10d
.Lmb_four_bits:
    andl $7, %eax
    movl $3, %edx
.Lmb_cont:
    cmpq %rsi, %rdi
    jae .Lmb_bad
    movzbl (%rdi), %r9d
    cmpl %r10d, %r9d
    jb .Lmb_bad
    cmpl %r11d, %r9d
    ja .Lmb_bad
    incq %rdi
    andl $0x3f, %r9d
    shll $6, %eax
    orl %r9d, %eax
    movl $0x80, %r10d
    movl $0xbf, %r11d
    decl %edx
    jnz .Lmb_cont
.Lmb_decoded:
    clc
    ret
.Lmb_bad:
    stc
    ret
    .globl door_win_wide_to_mb
door_win_wide_to_mb:
    /* WideCharToMultiByte, UTF-8 and the lab's three UTF-8 aliases. */
    cmpl $DOOR_WIN_CP_UTF8, %ecx
    je .Lwmb_page_ok
    cmpl $3, %ecx
    ja .Lwmb_early_param
    cmpl $2, %ecx
    je .Lwmb_early_param
.Lwmb_page_ok:
    testl $~0x80, %edx
    jnz .Lwmb_early_flags
    testq %r8, %r8
    jz .Lwmb_early_param
    cmpq $0, 56(%rsp)
    jne .Lwmb_early_param
    cmpq $0, 64(%rsp)
    jne .Lwmb_early_param
    movq 40(%rsp), %r10
    movl 48(%rsp), %r11d
    testl %r11d, %r11d
    js .Lwmb_early_param
    jz .Lwmb_args_ok
    testq %r10, %r10
    jz .Lwmb_early_buffer
.Lwmb_args_ok:
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %r10, %r13       /* Original destination. */
    movl %r11d, %r14d     /* Output capacity. */
    movl %edx, %r15d      /* Flags. */
    movq %r8, %rdx        /* Reuse the UTF-16 scalar decoder. */
    cmpl $-1, %r9d
    jne .Lwmb_explicit
    xorl %r9d, %r9d
.Lwmb_find_null:
    cmpl $DOOR_WIN_CONVERT_LIMIT, %r9d
    jae .Lwmb_param
    cmpw $0, (%rdx,%r9,2)
    leal 1(%r9), %r9d
    jne .Lwmb_find_null
.Lwmb_explicit:
    leal -1(%r9), %eax
    cmpl $(DOOR_WIN_CONVERT_LIMIT-1), %eax
    ja .Lwmb_param
    movl %r9d, %r8d
    leaq (%r8,%r8), %rcx
    addq %rdx, %rcx
    jc .Lwmb_param
    movq %rcx, %r9       /* End of source. */
    xorl %r12d, %r12d    /* No writes during sizing. */
.Lwmb_begin:
    xorl %r10d, %r10d
    xorl %ebp, %ebp
.Lwmb_pass:
    call .Lwide_decode
    jnc .Lwmb_scalar
    testl $0x80, %r15d
    jnz .Lwmb_unicode
    movl $0xfffd, %edi
.Lwmb_scalar:
    movl $1, %esi
    cmpl $0x80, %edi
    jb .Lwmb_width
    incl %esi
    cmpl $0x800, %edi
    jb .Lwmb_width
    incl %esi
    cmpl $0x10000, %edi
    jb .Lwmb_width
    incl %esi
.Lwmb_width:
    addl %esi, %ebp
    testq %r12, %r12
    jz .Lwmb_next
    cmpl $1, %esi
    je .Lwmb_ascii
    movl %edi, %eax
    movl %esi, %ecx
.Lwmb_tail_loop:
    decl %ecx
    movl %eax, %r11d
    andl $0x3f, %r11d
    orl $0x80, %r11d
    movb %r11b, (%r12,%rcx)
    shrl $6, %eax
    cmpl $1, %ecx
    jne .Lwmb_tail_loop
    cmpl $2, %esi
    je .Lwmb_lead2
    cmpl $3, %esi
    je .Lwmb_lead3
    orl $0xf0, %eax
    jmp .Lwmb_first
.Lwmb_lead3:
    orl $0xe0, %eax
    jmp .Lwmb_first
.Lwmb_lead2:
    orl $0xc0, %eax
    jmp .Lwmb_first
.Lwmb_ascii:
    movl %edi, %eax
.Lwmb_first:
    movb %al, (%r12)
    addq %rsi, %r12
.Lwmb_next:
    cmpl %r8d, %r10d
    jb .Lwmb_pass
    testq %r12, %r12
    jnz .Lwmb_success
    testl %r14d, %r14d
    jz .Lwmb_success
    cmpl %ebp, %r14d
    jb .Lwmb_buffer
    movq %r13, %rax
    addq %rbp, %rax
    jc .Lwmb_param
    cmpq %r9, %r13
    jae .Lwmb_write
    cmpq %rdx, %rax
    ja .Lwmb_param
.Lwmb_write:
    movq %r13, %r12
    jmp .Lwmb_begin
.Lwmb_success:
    movl %ebp, %eax
    jmp .Lwmb_restore
.Lwmb_param:
    movl $DOOR_WIN_ERROR_PARAM, %ecx
    jmp .Lwmb_error
.Lwmb_buffer:
    movl $DOOR_WIN_ERROR_BUFFER, %ecx
    jmp .Lwmb_error
.Lwmb_unicode:
    movl $1113, %ecx
.Lwmb_error:
    movabsq $DOOR_USER_PE_LASTERR, %rax
    movl %ecx, (%rax)
    xorl %eax, %eax
.Lwmb_restore:
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rdi
    popq %rsi
    popq %rbp
    ret
.Lwmb_early_param:
    door_last_error DOOR_WIN_ERROR_PARAM
    xorl %eax, %eax
    ret
.Lwmb_early_buffer:
    door_last_error DOOR_WIN_ERROR_BUFFER
    xorl %eax, %eax
    ret
.Lwmb_early_flags:
    door_last_error 1004
    xorl %eax, %eax
    ret
    .globl door_win_command_a
door_win_command_a:
    movabsq $DOOR_USER_PE_ARGS_A, %rax
    ret

    /* Deliberately empty guest environment, no inheritance from the host.
       Each snapshot owns a bounded slot in the private RW/NX metadata block. */
    .globl door_win_env_get
door_win_env_get:
    movabsq $DOOR_USER_PE_ENV_MASK, %r10
    movl (%r10), %eax
    notl %eax
    andl $((1 << DOOR_WIN_ENV_BLOCKS) - 1), %eax
    jz .Lwin_env_full
    bsfl %eax, %ecx
    btsl %ecx, (%r10)
    movabsq $DOOR_USER_PE_ENV, %rax
    leaq (%rax,%rcx,4), %rax
    movl $0, (%rax)
    ret
.Lwin_env_full:
    door_last_error DOOR_WIN_ERROR_MEMORY
    xorl %eax, %eax
    ret

    .globl door_win_env_free
door_win_env_free:
    movabsq $DOOR_USER_PE_ENV, %r10
    subq %r10, %rcx
    cmpq $(DOOR_WIN_ENV_BLOCKS * DOOR_WIN_ENV_BYTES), %rcx
    jae .Lwin_env_bad
    testq $(DOOR_WIN_ENV_BYTES - 1), %rcx
    jnz .Lwin_env_bad
    shrq $DOOR_WIN_ENV_SHIFT, %rcx
    movabsq $DOOR_USER_PE_ENV_MASK, %r10
    btrl %ecx, (%r10)
    jnc .Lwin_env_bad
    movl $1, %eax
    ret
.Lwin_env_bad:
    door_last_error DOOR_WIN_ERROR_PARAM
    xorl %eax, %eax
    ret
    /* The single read-only FAT16 launch volume is D: in the lab namespace. */
    .globl door_win_cwd_w
door_win_cwd_w:
    cmpl $(DOOR_WIN_ROOT_UNITS + 1), %ecx
    jb .Lwin_cwd_size
    testq %rdx, %rdx
    jz .Lwin_path_badparam
    movw $DOOR_WIN_DRIVE, 0(%rdx)
    movw $DOOR_WIN_COLON, 2(%rdx)
    movw $DOOR_WIN_BACKSLASH, 4(%rdx)
    movw $0, 6(%rdx)
    movl $DOOR_WIN_ROOT_UNITS, %eax
    ret
.Lwin_cwd_size:
    movl $(DOOR_WIN_ROOT_UNITS + 1), %eax
    ret

    .globl door_win_module_handle_w
door_win_module_handle_w:
    testq %rcx, %rcx
    jz .Lwin_module_base
    movabsq $DOOR_USER_PE_MODULE, %r10
    movzwl (%r10), %r9d
    addq $2, %r10
    /* Compare the complete guest path first, then its last component.
     * The stored path bounds all comparison reads; no host or kernel lookup. */
    callq .Lwin_module_compare
    testl %eax, %eax
    jnz .Lwin_module_base
.Lwin_module_basename:
    testl %r9d, %r9d
    jz .Lwin_module_missing
    decl %r9d
    cmpw $DOOR_WIN_BACKSLASH, (%r10,%r9,2)
    je .Lwin_module_name
    cmpw $47, (%r10,%r9,2)
    jne .Lwin_module_basename
.Lwin_module_name:
    leaq 2(%r10,%r9,2), %r10
    callq .Lwin_module_compare
    testl %eax, %eax
    jnz .Lwin_module_base
.Lwin_module_missing:
    door_last_error DOOR_WIN_ERROR_MOD_NOT_FOUND
    xorl %eax, %eax
    ret
.Lwin_module_base:
    movabsq $DOOR_USER_PE_IMAGE_BASE, %rax
    movq (%rax), %rax
    ret
.Lwin_module_compare:
    xorl %r8d, %r8d
.Lwin_module_unit:
    movzwl (%r10,%r8,2), %eax
    movzwl (%rcx,%r8,2), %edx
    cmpw $47, %ax
    jne .Lwin_module_expected_case
    movw $DOOR_WIN_BACKSLASH, %ax
.Lwin_module_expected_case:
    cmpw $65, %ax
    jb .Lwin_module_input_separator
    cmpw $90, %ax
    ja .Lwin_module_input_separator
    addw $32, %ax
.Lwin_module_input_separator:
    cmpw $47, %dx
    jne .Lwin_module_input_case
    movw $DOOR_WIN_BACKSLASH, %dx
.Lwin_module_input_case:
    cmpw $65, %dx
    jb .Lwin_module_units_equal
    cmpw $90, %dx
    ja .Lwin_module_units_equal
    addw $32, %dx
.Lwin_module_units_equal:
    cmpw %ax, %dx
    jne .Lwin_module_unequal
    testw %ax, %ax
    jz .Lwin_module_equal
    incl %r8d
    jmp .Lwin_module_unit
.Lwin_module_equal:
    movl $1, %eax
    ret
.Lwin_module_unequal:
    xorl %eax, %eax
    ret

    .globl door_win_module_handle_ex_w
door_win_module_handle_ex_w:
    /* The main image stays resident. The lab supports only unchanged
       references: by name/null (2), or by an image-section address (6). */
    testq %r8, %r8
    jz .Lmodule_ex_param
    cmpl $2, %ecx
    je .Lmodule_ex_name
    cmpl $6, %ecx
    jne .Lmodule_ex_bad_flags
    testq %rdx, %rdx
    jz .Lmodule_ex_bad_flags
    movabsq $DOOR_USER_PE_IMAGE_BASE, %r9
    movq (%r9), %r9
    subq %r9, %rdx
    jb .Lmodule_ex_missing
    movabsq $DOOR_USER_PE_IMAGE_RANGES, %r10
    movl $DOOR_WIN_IMAGE_RANGES_COUNT, %ecx
.Lmodule_ex_ranges:
    movl (%r10), %eax
    movq %rdx, %r11
    subq %rax, %r11
    jb .Lmodule_ex_next
    movl 4(%r10), %eax
    cmpq %rax, %r11
    jb .Lmodule_ex_found
.Lmodule_ex_next:
    addq $8, %r10
    decl %ecx
    jnz .Lmodule_ex_ranges
.Lmodule_ex_missing:
    movq $0, (%r8)
    door_last_error DOOR_WIN_ERROR_MOD_NOT_FOUND
    xorl %eax, %eax
    ret
.Lmodule_ex_found:
    movq %r9, (%r8)
    movl $1, %eax
    ret
.Lmodule_ex_name:
    pushq %rbx
    subq $32, %rsp
    movq %r8, %rbx
    movq %rdx, %rcx
    callq door_win_module_handle_w
    movq %rax, (%rbx)
    addq $32, %rsp
    popq %rbx
    testq %rax, %rax
    setnz %al
    movzbl %al, %eax
    ret
.Lmodule_ex_bad_flags:
    movq $0, (%r8)
.Lmodule_ex_param:
    door_last_error DOOR_WIN_ERROR_PARAM
    xorl %eax, %eax
    ret

    .globl door_win_module_path_w
door_win_module_path_w:
    testq %rcx, %rcx
    jz .Lwin_module_path_handle_ok
    movabsq $DOOR_USER_PE_IMAGE_BASE, %rax
    cmpq (%rax), %rcx
    jne .Lwin_path_handle
.Lwin_module_path_handle_ok:
    testl %r8d, %r8d
    jz .Lwin_path_size_zero
    testq %rdx, %rdx
    jz .Lwin_path_badparam
    movabsq $DOOR_USER_PE_MODULE, %r10
    movzwl (%r10), %r9d
    cmpl %r8d, %r9d
    jb .Lwin_path_copy_start
    leal -1(%r8), %r9d
.Lwin_path_copy_start:
    xorl %eax, %eax
.Lwin_path_copy:
    cmpl %r9d, %eax
    jae .Lwin_path_finish
    movzwl 2(%r10,%rax,2), %r11d
    movw %r11w, (%rdx,%rax,2)
    incl %eax
    jmp .Lwin_path_copy
.Lwin_path_finish:
    movw $0, (%rdx,%rax,2)
    cmpw (%r10), %ax
    je .Lwin_path_ret
    door_last_error DOOR_WIN_ERROR_BUFFER
    movl %r8d, %eax
.Lwin_path_ret:
    ret
.Lwin_path_handle:
    door_last_error DOOR_WIN_ERROR_HANDLE
    xorl %eax, %eax
    ret
.Lwin_path_size_zero:
    door_last_error DOOR_WIN_ERROR_BUFFER
    xorl %eax, %eax
    ret
.Lwin_path_badparam:
    door_last_error DOOR_WIN_ERROR_PARAM
    xorl %eax, %eax
    ret
    .globl door_win_file_attr_w
door_win_file_attr_w:
    movl $DOOR_SYSCALL_PE_FILE_ATTR, %r9d
    jmp .Lwin_attr_begin
    .globl door_win_file_attr_ex_w
door_win_file_attr_ex_w:
    movl $DOOR_SYSCALL_PE_FILE_META, %r9d
    testl %edx, %edx
    jnz .Lwin_attr_param
    testq %r8, %r8
    jz .Lwin_attr_param
    jmp .Lwin_attr_begin

    .globl door_win_file_open
door_win_file_open:
    cmpl $DOOR_WIN_GENERIC_READ, %edx
    jne .Lwin_open_access
    /* No write/delete sharing, security, creation, special flags or template. */
    cmpl $1, %r8d
    ja .Lwin_open_param
    testq %r9, %r9
    jnz .Lwin_open_param
    cmpl $DOOR_WIN_OPEN_EXISTING, 40(%rsp)
    jne .Lwin_open_access
    movl 48(%rsp), %eax
    testl $~DOOR_WIN_NORMAL_ATTRIBUTE, %eax
    jnz .Lwin_open_param
    cmpq $0, 56(%rsp)
    jne .Lwin_open_param
    movl $DOOR_SYSCALL_PE_FILE_OPEN, %r9d
    jmp .Lwin_attr_begin
.Lwin_open_access:
    door_last_error 5
    movq $-1, %rax
    ret
.Lwin_open_param:
    door_last_error DOOR_WIN_ERROR_PARAM
    movq $-1, %rax
    ret

    .globl door_win_file_close
door_win_file_close:
    movl $DOOR_SYSCALL_PE_FILE_CLOSE, %r9d
    jmp .Lwin_attr_query

    .globl door_win_find_close
door_win_find_close:
    movl $DOOR_SYSCALL_PE_FIND_CLOSE, %r9d
    jmp .Lwin_attr_query
    /* Standard and Basic share the short-name-only FAT16 result structure.
       Only name matching, no filter pointer and no additional flags. */
    .globl door_win_find_first_ex
door_win_find_first_ex:
    cmpl $1, %edx
    ja .Lwin_find_first_ex_param
    testl %r9d, %r9d
    jnz .Lwin_find_first_ex_param
    cmpq $0, 40(%rsp)
    jne .Lwin_find_first_ex_param
    cmpl $0, 48(%rsp)
    jne .Lwin_find_first_ex_param
    movq %r8, %rdx
    jmp door_win_find_first
.Lwin_find_first_ex_param:
    movl $DOOR_SYSCALL_PE_FIND_FIRST, %r9d
    jmp .Lwin_attr_param

    .globl door_win_find_first
door_win_find_first:
    movl $DOOR_SYSCALL_PE_FIND_FIRST, %r9d
    movq %rdx, %r8
    testq %r8, %r8
    jz .Lwin_attr_param
    jmp .Lwin_attr_begin
    .globl door_win_find_next
door_win_find_next:
    movl $DOOR_SYSCALL_PE_FIND_NEXT, %r9d
    movq %rdx, %r8
    testq %r8, %r8
    jz .Lwin_attr_param
    movabsq $DOOR_USER_PE_FILE_PATH, %r10
    jmp .Lwin_attr_query

.Lwin_attr_begin:
    testq %rcx, %rcx
    jz .Lwin_attr_param
    movabsq $DOOR_USER_PE_FILE_PATH, %r10
    xorl %edx, %edx
.Lwin_attr_copy:
    movzwl (%rcx,%rdx,2), %eax
    movw %ax, (%r10,%rdx,2)
    testw %ax, %ax
    jz .Lwin_attr_query
    incl %edx
    cmpl $DOOR_WIN_FILE_PATH_UNITS, %edx
    jb .Lwin_attr_copy
    door_last_error DOOR_WIN_ERROR_FILENAME_RANGE
    jmp .Lwin_attr_failure
.Lwin_attr_query:
    movl %r9d, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    testl %eax, %eax
    js .Lwin_attr_error
    cmpl $DOOR_SYSCALL_PE_FIND_FIRST, %r9d
    je .Lwin_find_output
    cmpl $DOOR_SYSCALL_PE_FIND_NEXT, %r9d
    je .Lwin_find_output
    cmpl $DOOR_SYSCALL_PE_FILE_META, %r9d
    jne .Lwin_attr_result
    /* Stage all 36 bytes before the first store, including overlapping outputs. */
    movdqu (%r10), %xmm0
    movdqu 16(%r10), %xmm1
    movl 32(%r10), %eax
    movdqu %xmm0, (%r8)
    movdqu %xmm1, 16(%r8)
    movl %eax, 32(%r8)
    movl $1, %eax
.Lwin_attr_result:
    ret
.Lwin_find_output:
    /* Stage the prefix before touching the destination (which may overlap).
       Finish the UTF-16 path and the alternate short name with zeros. */
    movdqu 0(%r10), %xmm0
    movdqu 16(%r10), %xmm1
    movdqu 32(%r10), %xmm2
    movdqu 48(%r10), %xmm3
    movdqu 64(%r10), %xmm4
    movl %eax, %r11d
    pushq %rdi
    leaq DOOR_WIN_FIND_STAGE_BYTES(%r8), %rdi
    xorl %eax, %eax
    movl $((DOOR_WIN_FIND_DATA_BYTES - DOOR_WIN_FIND_STAGE_BYTES) / 8), %ecx
    cld
    rep stosq
    popq %rdi
    movdqu %xmm0, 0(%r8)
    movdqu %xmm1, 16(%r8)
    movdqu %xmm2, 32(%r8)
    movdqu %xmm3, 48(%r8)
    movdqu %xmm4, 64(%r8)
    movl %r11d, %eax
    ret
.Lwin_attr_error:
    andl $0x7fffffff, %eax
    movabsq $DOOR_USER_PE_LASTERR, %r11
    movl %eax, (%r11)
    jmp .Lwin_attr_failure
.Lwin_attr_param:
    door_last_error DOOR_WIN_ERROR_PARAM
.Lwin_attr_failure:
    xorl %eax, %eax
    cmpl $DOOR_SYSCALL_PE_FILE_OPEN, %r9d
    je .Lwin_open_invalid
    cmpl $DOOR_SYSCALL_PE_FIND_FIRST, %r9d
    je .Lwin_open_invalid
    cmpl $DOOR_SYSCALL_PE_FILE_ATTR, %r9d
    jne .Lwin_attr_result
    decl %eax
    ret
.Lwin_open_invalid:
    decq %rax
    ret
    .globl door_win_file_read
door_win_file_read:
    /* Only synchronous reads; all application output stores stay in ring 3. */
    testq %r9, %r9
    jz .Lwin_read_param
    movl $0, (%r9)
    cmpq $0, 40(%rsp)
    jne .Lwin_read_param
    cmpl $DOOR_WIN_FILE_READ_BYTES, %r8d
    ja .Lwin_read_param
    testl %r8d, %r8d
    jz .Lwin_read_request
    testq %rdx, %rdx
    jz .Lwin_read_param
.Lwin_read_request:
    movabsq $DOOR_USER_PE_FILE_PATH, %r10
    movl %r8d, (%r10)
    movl $DOOR_SYSCALL_PE_FILE_READ, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    testl %eax, %eax
    js .Lwin_read_error
    jz .Lwin_read_done
    /* Copy safely even if the application's destination overlaps the mailbox. */
    movq %rdx, %r11
    subq %r10, %r11
    cmpq %rax, %r11
    jb .Lwin_read_reverse
    xorl %r8d, %r8d
.Lwin_read_forward_loop:
    movb (%r10,%r8), %cl
    movb %cl, (%rdx,%r8)
    incl %r8d
    cmpl %eax, %r8d
    jb .Lwin_read_forward_loop
    jmp .Lwin_read_done
.Lwin_read_reverse:
    movl %eax, %r8d
.Lwin_read_reverse_loop:
    decl %r8d
    movb (%r10,%r8), %cl
    movb %cl, (%rdx,%r8)
    jnz .Lwin_read_reverse_loop
.Lwin_read_done:
    movl %eax, (%r9)
    movl $1, %eax
    ret
.Lwin_read_error:
    andl $0x7fffffff, %eax
    movabsq $DOOR_USER_PE_LASTERR, %r11
    movl %eax, (%r11)
    xorl %eax, %eax
    ret
.Lwin_read_param:
    door_last_error DOOR_WIN_ERROR_PARAM
    xorl %eax, %eax
    ret
    .globl door_win_file_size
door_win_file_size:
    testq %rdx, %rdx
    jz .Lwin_read_param
    movq %rdx, %r8
    movabsq $DOOR_USER_PE_FILE_PATH, %r10
    movl $DOOR_SYSCALL_PE_FILE_SIZE, %eax
    jmp .Lwin_file_u64

    .globl door_win_file_seek
door_win_file_seek:
    movabsq $DOOR_USER_PE_FILE_PATH, %r10
    movq %rdx, (%r10)
    movl %r9d, 8(%r10)
    movl $DOOR_SYSCALL_PE_FILE_SEEK, %eax
.Lwin_file_u64:
    int $DOOR_USER_SYSCALL_VECTOR
    testl %eax, %eax
    js .Lwin_read_error
    testq %r8, %r8
    jz .Lwin_file_u64_done
    movq (%r10), %r11
    movq %r11, (%r8)
.Lwin_file_u64_done:
    movl $1, %eax
    ret
    .globl door_win_file_time
door_win_file_time:
    movabsq $DOOR_USER_PE_FILE_PATH, %r10
    movl $DOOR_SYSCALL_PE_FILE_TIME, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    testl %eax, %eax
    js .Lwin_read_error
    /* Optional FILETIME outputs: only user code dereferences these pointers. */
    testq %rdx, %rdx
    jz .Lwin_time_access
    movq (%r10), %r11
    movq %r11, (%rdx)
.Lwin_time_access:
    testq %r8, %r8
    jz .Lwin_time_write
    movq 8(%r10), %r11
    movq %r11, (%r8)
.Lwin_time_write:
    testq %r9, %r9
    jz .Lwin_file_u64_done
    movq 16(%r10), %r11
    movq %r11, (%r9)
    jmp .Lwin_file_u64_done
    .globl door_win_time_zone_info
door_win_time_zone_info:
    /* Only guest UTC is supported: zero bias and no daylight transitions.
       TIME_ZONE_INFORMATION is 172 bytes. The write stays in ring 3. */
    testq %rcx, %rcx
    jz .Lwin_time_zone_null
    xorl %eax, %eax
    xorl %r10d, %r10d
.Lwin_time_zone_zero:
    movl %eax, (%rcx,%r10)
    addl $4, %r10d
    cmpl $172, %r10d
    jb .Lwin_time_zone_zero
    movl $0x00540055, 4(%rcx)       /* UTF-16 StandardName: UTC. */
    movw $0x0043, 8(%rcx)
    ret                           /* TIME_ZONE_ID_UNKNOWN (no transitions). */
.Lwin_time_zone_null:
    movabsq $DOOR_USER_PE_LASTERR, %r10
    movl $87, (%r10)
    movl $-1, %eax                /* TIME_ZONE_ID_INVALID. */
    ret

    /* Compare the full unsigned count, with caller memory read in ring 3. */
    .globl door_win_compare_file_time
door_win_compare_file_time:
    testq %rcx, %rcx
    jz .Lwin_read_param
    testq %rdx, %rdx
    jz .Lwin_read_param
    xorl %eax, %eax
    movq (%rcx), %r10
    cmpq (%rdx), %r10
    je .Lwin_compare_file_time_done
    movl $1, %eax
    jnc .Lwin_compare_file_time_done
    negl %eax
.Lwin_compare_file_time_done:
    ret
    /* FILETIME is 100 ns since 1601-01-01 (Monday). The conversion
       touches guest pointers in ring 3 only and does not access a clock. */
    .globl door_win_filetime_to_system
door_win_filetime_to_system:
    testq %rcx, %rcx
    jz .Lwin_read_param
    testq %rdx, %rdx
    jz .Lwin_read_param
    movq (%rcx), %rax
    testq %rax, %rax
    js .Lwin_read_param
    pushq %rbx
    pushq %rsi
    movq %rdx, %r9                  /* SYSTEMTIME */
    xorl %edx, %edx
    movl $10000, %ecx
    divq %rcx                       /* Truncate sub-millisecond ticks. */
    xorl %edx, %edx
    movl $86400000, %ecx
    divq %rcx                       /* Whole days fit in 32 bits. */
    movl %edx, %r11d               /* Milliseconds within day. */
    movl %eax, %r10d
    incl %eax
    xorl %edx, %edx
    movl $7, %ecx
    divl %ecx
    movw %dx, 4(%r9)                /* Sunday = 0, Monday = 1. */
    movl %r10d, %eax
    xorl %edx, %edx
    movl $146097, %ecx              /* Eliminate full Gregorian cycles. */
    divl %ecx
    imull $400, %eax, %ebx
    addl $1601, %ebx
    movl %edx, %r10d
.Lwincal_year:
    xorl %r8d, %r8d
    testl $3, %ebx
    jnz .Lwincal_year_days
    movl %ebx, %eax
    xorl %edx, %edx
    movl $100, %ecx
    divl %ecx
    testl %edx, %edx
    jnz .Lwincal_leap
    testl $3, %eax                  /* If divisible by 100, also by 400. */
    jnz .Lwincal_year_days
.Lwincal_leap:
    movl $1, %r8d
.Lwincal_year_days:
    leal 365(%r8), %eax
    cmpl %eax, %r10d
    jb .Lwincal_month_start
    subl %eax, %r10d
    incl %ebx
    jmp .Lwincal_year
.Lwincal_month_start:
    movw %bx, (%r9)
    xorl %esi, %esi
    leaq .Lwincal_month_lengths(%rip), %rbx
.Lwincal_month:
    movzbl (%rbx,%rsi), %eax
    cmpl $1, %esi
    jne .Lwincal_month_days
    addl %r8d, %eax
.Lwincal_month_days:
    incl %esi
    cmpl %eax, %r10d
    jb .Lwincal_day
    subl %eax, %r10d
    jmp .Lwincal_month
.Lwincal_day:
    movw %si, 2(%r9)
    incl %r10d
    movw %r10w, 6(%r9)
    movl %r11d, %eax
    xorl %edx, %edx
    movl $3600000, %ecx
    divl %ecx
    movw %ax, 8(%r9)
    movl %edx, %eax
    xorl %edx, %edx
    movl $60000, %ecx
    divl %ecx
    movw %ax, 10(%r9)
    movl %edx, %eax
    xorl %edx, %edx
    movl $1000, %ecx
    divl %ecx
    movw %ax, 12(%r9)
    movw %dx, 14(%r9)
    popq %rsi
    popq %rbx
    movl $1, %eax
    ret
.Lwincal_month_lengths:
    .byte 31,28,31,30,31,30,31,31,30,31,30,31

    /* Calendar input is UTC, with millisecond precision. The weekday
       field is deliberately ignored. Publish only a validated result. */
    .globl door_win_system_to_filetime
door_win_system_to_filetime:
    testq %rcx, %rcx
    jz .Lwin_read_param
    testq %rdx, %rdx
    jz .Lwin_read_param
    pushq %rbx
    pushq %rsi
    movq %rcx, %r8
    movq %rdx, %r9
    movzwl (%r8), %ebx
    cmpl $1601, %ebx
    jb .Lwinfromcal_invalid
    cmpl $30827, %ebx
    ja .Lwinfromcal_invalid
    /* Days in complete years since 1601; remove the 388 leap days
       before the epoch from the proleptic Gregorian count. */
    leal -1601(%rbx), %eax
    imull $365, %eax, %r10d
    leal -1(%rbx), %esi
    movl %esi, %eax
    shrl $2, %eax
    leal -388(%r10,%rax), %r10d
    movl %esi, %eax
    xorl %edx, %edx
    movl $100, %ecx
    divl %ecx
    subl %eax, %r10d
    shrl $2, %eax
    addl %eax, %r10d
    xorl %r11d, %r11d
    testl $3, %ebx
    jnz .Lwinfromcal_month
    movl %ebx, %eax
    xorl %edx, %edx
    divl %ecx
    testl %edx, %edx
    jnz .Lwinfromcal_leap
    testl $3, %eax
    jnz .Lwinfromcal_month
.Lwinfromcal_leap:
    movl $1, %r11d
.Lwinfromcal_month:
    movzwl 2(%r8), %ebx
    decl %ebx
    cmpl $11, %ebx
    ja .Lwinfromcal_invalid
    leaq .Lwincal_month_lengths(%rip), %rsi
    xorl %ecx, %ecx
.Lwinfromcal_count_month:
    movzbl (%rsi,%rcx), %eax
    cmpl $1, %ecx
    jne .Lwinfromcal_check_month
    addl %r11d, %eax
.Lwinfromcal_check_month:
    cmpl %ebx, %ecx
    je .Lwinfromcal_day
    addl %eax, %r10d
    incl %ecx
    jmp .Lwinfromcal_count_month
.Lwinfromcal_day:
    movzwl 6(%r8), %ecx
    decl %ecx
    cmpl %eax, %ecx
    jae .Lwinfromcal_invalid
    addl %ecx, %r10d
    movzwl 8(%r8), %eax
    cmpl $23, %eax
    ja .Lwinfromcal_invalid
    movzwl 10(%r8), %ecx
    cmpl $59, %ecx
    ja .Lwinfromcal_invalid
    imull $60, %eax, %eax
    addl %ecx, %eax
    movzwl 12(%r8), %ecx
    cmpl $59, %ecx
    ja .Lwinfromcal_invalid
    imull $60, %eax, %eax
    addl %ecx, %eax
    movzwl 14(%r8), %ecx
    cmpl $999, %ecx
    ja .Lwinfromcal_invalid
    imull $1000, %eax, %eax
    addl %ecx, %eax
    imulq $10000, %rax, %rax
    movabsq $864000000000, %rcx
    imulq %rcx, %r10
    addq %r10, %rax
    movq %rax, (%r9)
    popq %rsi
    popq %rbx
    movl $1, %eax
    ret
.Lwinfromcal_invalid:
    popq %rsi
    popq %rbx
    jmp .Lwin_read_param

    .globl door_win_utc_to_local
door_win_utc_to_local:
    /* Null zone is the guest's UTC. Explicit zones may use a fixed Bias,
       without daylight rules or the two seasonal adjustments. */
    testq %rdx, %rdx
    jz .Lwin_read_param
    testq %r8, %r8
    jz .Lwin_read_param
    xorl %r10d, %r10d
    testq %rcx, %rcx
    jz .Lwintz_stage
    cmpw $0, 70(%rcx)              /* StandardDate.wMonth */
    jne .Lwin_read_param
    cmpw $0, 154(%rcx)             /* DaylightDate.wMonth */
    jne .Lwin_read_param
    cmpl $0, 84(%rcx)              /* StandardBias */
    jne .Lwin_read_param
    cmpl $0, 168(%rcx)             /* DaylightBias */
    jne .Lwin_read_param
    movslq (%rcx), %r10            /* UTC = local + Bias (minutes). */
    cmpq $1440, %r10
    jg .Lwin_read_param
    cmpq $-1440, %r10
    jl .Lwin_read_param
.Lwintz_stage:
    /* Keep 32 bytes of Win64 shadow space. Stage both conversions so
       rejection does not partially update the output, even if aliased. */
    subq $72, %rsp
    movq %r10, 64(%rsp)
    movq %r8, 40(%rsp)
    movq %rdx, %rcx
    leaq 32(%rsp), %rdx
    call door_win_system_to_filetime
    testl %eax, %eax
    jz .Lwintz_return
    movq 64(%rsp), %r10
    imulq $600000000, %r10, %r10
    subq %r10, 32(%rsp)
    js .Lwintz_boundary
    leaq 32(%rsp), %rcx
    leaq 48(%rsp), %rdx
    call door_win_filetime_to_system
    testl %eax, %eax
    jz .Lwintz_return
    cmpw $30827, 48(%rsp)
    ja .Lwintz_boundary
    movq 40(%rsp), %r10
    movq 48(%rsp), %r11
    movq %r11, (%r10)
    movq 56(%rsp), %r11
    movq %r11, 8(%r10)
.Lwintz_return:
    addq $72, %rsp
    ret
.Lwintz_boundary:
    addq $72, %rsp
    jmp .Lwin_read_param

    .globl door_win_date_format_w
door_win_date_format_w:
    /* en-US M/d/yyyy, explicit date only. Never read the guest or host clock. */
    cmpl $DOOR_WIN_LAB_LCID, %ecx
    je .Lwindate_locale_ok
    cmpl $0x0400, %ecx
    je .Lwindate_locale_ok
    cmpl $0x0800, %ecx
    jne .Lwin_read_param
.Lwindate_locale_ok:
    cmpl $1, %edx                  /* DATE_SHORTDATE or default. */
    ja .Lwin_read_param
    testq %r9, %r9                 /* No user-supplied format patterns. */
    jnz .Lwin_read_param
    testq %r8, %r8
    jz .Lwin_read_param
    movl 48(%rsp), %r11d           /* int cchDate */
    testl %r11d, %r11d
    js .Lwin_read_param
    movq 40(%rsp), %r10            /* LPWSTR lpDateStr */
    jz .Lwindate_stage
    testq %r10, %r10
    jz .Lwin_read_param
.Lwindate_stage:
    subq $104, %rsp
    movq %r10, 88(%rsp)
    movl %r11d, 96(%rsp)
    movq (%r8), %rax              /* Date fields; day-of-week is ignored. */
    movq %rax, 32(%rsp)
    movq $0, 40(%rsp)             /* Ignore original time fields. */
    leaq 32(%rsp), %rcx
    leaq 48(%rsp), %rdx
    call door_win_system_to_filetime
    testl %eax, %eax
    jz .Lwindate_return
    leaq 56(%rsp), %r9
    movzwl 34(%rsp), %eax
    call .Lwindate_digits
    movw $47, (%r9)
    addq $2, %r9
    movzwl 38(%rsp), %eax
    call .Lwindate_digits
    movw $47, (%r9)
    addq $2, %r9
    movzwl 32(%rsp), %eax
    call .Lwindate_digits
    movw $0, (%r9)
    leaq 56(%rsp), %r8
    subq %r8, %r9
    shrq $1, %r9
    leal 1(%r9), %eax              /* Number of WCHARs, including NUL. */
    movl 96(%rsp), %ecx
    testl %ecx, %ecx
    jz .Lwindate_return
    cmpl %eax, %ecx
    jb .Lwindate_short
    movq 88(%rsp), %r10
    xorl %ecx, %ecx
.Lwindate_copy:
    movw (%r8,%rcx,2), %dx
    movw %dx, (%r10,%rcx,2)
    incl %ecx
    cmpl %eax, %ecx
    jb .Lwindate_copy
.Lwindate_return:
    addq $104, %rsp
    ret
.Lwindate_short:
    door_last_error DOOR_WIN_ERROR_BUFFER
    xorl %eax, %eax
    jmp .Lwindate_return

.Lwindate_digits:                  /* Positive decimal EAX; append to R9. */
    movl $10, %ecx
    xorl %r10d, %r10d
.Lwindate_divide:
    xorl %edx, %edx
    divl %ecx
    pushq %rdx
    incl %r10d
    testl %eax, %eax
    jnz .Lwindate_divide
.Lwindate_digit:
    popq %rdx
    addl $48, %edx
    movw %dx, (%r9)
    addq $2, %r9
    decl %r10d
    jnz .Lwindate_digit
    ret

    .globl door_win_processor_feature
door_win_processor_feature:
    /* Only the enforced guest baseline: SSE (6), PAE (9), SSE2 (10), NX (12). */
    xorl %eax, %eax
    cmpl $12, %ecx
    ja .Lwinfeature_done
    movl $0x1640, %edx
    btl %ecx, %edx
    setc %al
.Lwinfeature_done:
    ret

    .globl door_win_time_format_w
door_win_time_format_w:
    /* en-US h:mm:ss tt from an explicit SYSTEMTIME, never a clock read. */
    cmpl $DOOR_WIN_LAB_LCID, %ecx
    je .Lwinfmt_locale
    cmpl $0x0400, %ecx
    je .Lwinfmt_locale
    cmpl $0x0800, %ecx
    jne .Lwin_read_param
.Lwinfmt_locale:
    testq %r8, %r8
    jz .Lwin_read_param
    testq %r9, %r9
    jnz .Lwin_read_param
    testl %edx, %edx
    jnz .Lwinfmt_flags
    movl 48(%rsp), %eax
    testl %eax, %eax
    js .Lwin_read_param
    jz .Lwinfmt_read
    cmpq $0, 40(%rsp)
    je .Lwinfmt_short
.Lwinfmt_read:
    movq 8(%r8), %r10              /* Ignore date and milliseconds. */
    movzwl %r10w, %eax
    cmpl $23, %eax
    ja .Lwin_read_param
    movq %r10, %rdx
    shrq $16, %rdx
    cmpw $59, %dx
    ja .Lwin_read_param
    shrq $16, %rdx
    cmpw $59, %dx
    ja .Lwin_read_param
    subq $24, %rsp                  /* Private UTF-16 staging, at most 12 WCHARs. */
    movq %rsp, %r8
    movl $65, %r9d                  /* A */
    cmpl $12, %eax
    jb .Lwinfmt_hour
    subl $12, %eax
    movl $80, %r9d                  /* P */
.Lwinfmt_hour:
    testl %eax, %eax
    jnz .Lwinfmt_hour_digits
    movl $12, %eax
.Lwinfmt_hour_digits:
    cmpl $10, %eax
    jb .Lwinfmt_hour_units
    movw $49, (%r8)
    addq $2, %r8
    subl $10, %eax
.Lwinfmt_hour_units:
    addl $48, %eax
    movw %ax, (%r8)
    addq $2, %r8
    movl $10, %ecx
    movl $2, %r11d
.Lwinfmt_pair:
    movw $58, (%r8)
    shrq $16, %r10
    movzwl %r10w, %eax
    xorl %edx, %edx
    divl %ecx
    addl $48, %eax
    addl $48, %edx
    movw %ax, 2(%r8)
    movw %dx, 4(%r8)
    addq $6, %r8
    decl %r11d
    jnz .Lwinfmt_pair
    movw $32, (%r8)
    movw %r9w, 2(%r8)
    movw $77, 4(%r8)
    movw $0, 6(%r8)
    subq %rsp, %r8
    shrq $1, %r8
    leal 4(%r8), %eax
    movl 72(%rsp), %ecx
    testl %ecx, %ecx
    jz .Lwinfmt_return
    cmpl %eax, %ecx
    jb .Lwinfmt_short_staged
    movq 64(%rsp), %r10
    xorl %ecx, %ecx
.Lwinfmt_copy:
    movw (%rsp,%rcx,2), %dx
    movw %dx, (%r10,%rcx,2)
    incl %ecx
    cmpl %eax, %ecx
    jb .Lwinfmt_copy
.Lwinfmt_return:
    addq $24, %rsp
    ret
.Lwinfmt_short_staged:
    addq $24, %rsp
.Lwinfmt_short:
    door_last_error DOOR_WIN_ERROR_BUFFER
    xorl %eax, %eax
    ret
.Lwinfmt_flags:
    door_last_error 1004            /* ERROR_INVALID_FLAGS */
    xorl %eax, %eax
    ret

    /* Lexical normalization in ring 3. The current directory is always D:\.
       Stage before writing so that input and output may be the same buffer. */
    .globl door_win_full_path_w
door_win_full_path_w:
    pushq %rbx
    pushq %rsi
    pushq %rdi
    subq $DOOR_WIN_FULL_PATH_SCRATCH, %rsp
    testq %rcx, %rcx
    jz .Lwin_full_param
    cmpw $0, (%rcx)
    je .Lwin_full_name
    xorl %esi, %esi                  /* Input index, bounded before each read. */
    cmpw $DOOR_WIN_COLON, 2(%rcx)
    jne .Lwin_full_leading
    movzwl (%rcx), %eax
    orl $32, %eax
    cmpw $0x64, %ax
    jne .Lwin_full_drive
    movl $2, %esi
.Lwin_full_leading:
    movzwl (%rcx,%rsi,2), %eax
    cmpw $DOOR_WIN_BACKSLASH, %ax
    je .Lwin_full_skip
    cmpw $0x2f, %ax
    jne .Lwin_full_start
.Lwin_full_skip:
    incl %esi
.Lwin_full_start:
    movw $DOOR_WIN_DRIVE, (%rsp)
    movw $DOOR_WIN_COLON, 2(%rsp)
    movw $DOOR_WIN_BACKSLASH, 4(%rsp)
    movl $DOOR_WIN_ROOT_UNITS, %ebx   /* Output length excluding NUL. */
    movl %ebx, %edi                  /* Current component start. */
.Lwin_full_next:
    cmpl $DOOR_WIN_FILE_PATH_UNITS, %esi
    jae .Lwin_full_long
    movzwl (%rcx,%rsi,2), %eax
    incl %esi
    testw %ax, %ax
    jz .Lwin_full_component
    cmpw $0x2f, %ax
    je .Lwin_full_separator
    cmpw $DOOR_WIN_BACKSLASH, %ax
    je .Lwin_full_separator
    cmpw $0x21, %ax
    jb .Lwin_full_name
    cmpw $0x7e, %ax
    ja .Lwin_full_name
    cmpw $0x3a, %ax
    je .Lwin_full_name
    cmpw $0x2a, %ax
    je .Lwin_full_name
    cmpw $0x3f, %ax
    je .Lwin_full_name
    cmpw $0x22, %ax
    je .Lwin_full_name
    cmpw $0x3c, %ax
    je .Lwin_full_name
    cmpw $0x3e, %ax
    je .Lwin_full_name
    cmpw $0x7c, %ax
    je .Lwin_full_name
    movw %ax, (%rsp,%rbx,2)
    incl %ebx
    jmp .Lwin_full_next
.Lwin_full_separator:
    cmpl %edi, %ebx
    je .Lwin_full_name               /* No UNC or doubled separators. */
.Lwin_full_component:
    /* The Door lab does not resolve dot/traversal components or trailing dots. */
    cmpl %edi, %ebx
    je .Lwin_full_finish
    cmpw $0x2e, -2(%rsp,%rbx,2)
    je .Lwin_full_name
    testw %ax, %ax
    jz .Lwin_full_finish
    movw $DOOR_WIN_BACKSLASH, (%rsp,%rbx,2)
    incl %ebx
    movl %ebx, %edi
    jmp .Lwin_full_next
.Lwin_full_finish:
    movw $0, (%rsp,%rbx,2)
    leal 1(%rbx), %eax
    cmpl %eax, %edx
    jb .Lwin_full_return             /* Required units include NUL; no stores. */
    testq %r8, %r8
    jz .Lwin_full_param
    xorl %esi, %esi
.Lwin_full_copy:
    movw (%rsp,%rsi,2), %r10w
    movw %r10w, (%r8,%rsi,2)
    incl %esi
    cmpl %ebx, %esi
    jbe .Lwin_full_copy
    movl %ebx, %eax
    testq %r9, %r9
    jz .Lwin_full_return
    xorl %edx, %edx
    cmpl %ebx, %edi
    je .Lwin_full_part               /* Root or an explicit trailing separator. */
    leaq (%r8,%rdi,2), %rdx
.Lwin_full_part:
    movq %rdx, (%r9)
    jmp .Lwin_full_return
.Lwin_full_param:
    door_last_error DOOR_WIN_ERROR_PARAM
    jmp .Lwin_full_error
.Lwin_full_long:
    door_last_error DOOR_WIN_ERROR_FILENAME_RANGE
    jmp .Lwin_full_error
.Lwin_full_drive:
    door_last_error 15
    jmp .Lwin_full_error
.Lwin_full_name:
    door_last_error 123
.Lwin_full_error:
    xorl %eax, %eax
.Lwin_full_return:
    addq $DOOR_WIN_FULL_PATH_SCRATCH, %rsp
    popq %rdi
    popq %rsi
    popq %rbx
    ret
    /* GetFileSize and GetFileSizeEx share the same bounded scalar query.
       A valid low word of all ones is disambiguated with LastError == 0. */
    .globl door_win_file_size_legacy
door_win_file_size_legacy:
    movabsq $DOOR_USER_PE_FILE_PATH, %r10
    movl $DOOR_SYSCALL_PE_FILE_SIZE, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    testl %eax, %eax
    js .Lwin_file_size_legacy_error
    movl (%r10), %eax
    testq %rdx, %rdx
    jz .Lwin_file_size_legacy_result
    movl 4(%r10), %r11d
    movl %r11d, (%rdx)
.Lwin_file_size_legacy_result:
    cmpl $-1, %eax
    jne .Lwin_file_size_legacy_done
    door_last_error 0
.Lwin_file_size_legacy_done:
    ret
.Lwin_file_size_legacy_error:
    andl $0x7fffffff, %eax
    movabsq $DOOR_USER_PE_LASTERR, %r11
    movl %eax, (%r11)
    movl $-1, %eax
    ret
    .globl door_win_file_info
door_win_file_info:
    cmpl $DOOR_WIN_FILE_BASIC_CLASS, %edx
    je .Lwin_file_info_basic
    cmpl $DOOR_WIN_FILE_STANDARD_CLASS, %edx
    jne .Lwin_file_info_class
    cmpl $DOOR_WIN_FILE_STANDARD_BYTES, %r9d
    jb .Lwin_file_info_buffer
    testq %r8, %r8
    jz .Lwin_read_param
    movabsq $DOOR_USER_PE_FILE_PATH, %r10
    movl $DOOR_SYSCALL_PE_FILE_STANDARD, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    testl %eax, %eax
    js .Lwin_read_error
    /* Stage the entire result before copying to caller memory in ring 3. */
    movdqu (%r10), %xmm0
    movq 16(%r10), %r11
    movdqu %xmm0, (%r8)
    movq %r11, 16(%r8)
    movl $1, %eax
    ret
.Lwin_file_info_basic:
    cmpl $DOOR_WIN_FILE_BASIC_BYTES, %r9d
    jb .Lwin_file_info_buffer
    testq %r8, %r8
    jz .Lwin_read_param
    movabsq $DOOR_USER_PE_FILE_PATH, %r10
    movl $DOOR_SYSCALL_PE_FILE_BASIC, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    testl %eax, %eax
    js .Lwin_read_error
    /* Caller memory is written only in ring 3; exactly 40 bytes. */
    movdqu (%r10), %xmm0
    movdqu 16(%r10), %xmm1
    movq 32(%r10), %r11
    movdqu %xmm0, (%r8)
    movdqu %xmm1, 16(%r8)
    movq %r11, 32(%r8)
    movl $1, %eax
    ret
.Lwin_file_info_class:
    door_last_error 50
    xorl %eax, %eax
    ret
.Lwin_file_info_buffer:
    door_last_error DOOR_WIN_ERROR_BUFFER
    xorl %eax, %eax
    ret
    .globl door_win_file_identity
door_win_file_identity:
    testq %rdx, %rdx
    jz .Lwin_read_param
    movabsq $DOOR_USER_PE_FILE_PATH, %r10
    movl $DOOR_SYSCALL_PE_FILE_IDENTITY, %eax
    int $DOOR_USER_SYSCALL_VECTOR
    testl %eax, %eax
    js .Lwin_read_error
    /* BY_HANDLE_FILE_INFORMATION contains exactly 13 DWORDs. */
    movdqu (%r10), %xmm0
    movdqu 16(%r10), %xmm1
    movdqu 32(%r10), %xmm2
    movl 48(%r10), %r11d
    movdqu %xmm0, (%rdx)
    movdqu %xmm1, 16(%rdx)
    movdqu %xmm2, 32(%rdx)
    movl %r11d, 48(%rdx)
    movl $1, %eax
    ret
    /* The Win64 loader already mounted this guest's read-only launch volume.
       These queries describe only the lab's own namespace; no I/O or host data. */
    .globl door_win_drives
door_win_drives:
    movl $DOOR_WIN_DRIVE_MASK, %eax
    ret

    .globl door_win_drive_type
door_win_drive_type:
    testq %rcx, %rcx
    jz .Lwin_drive_fixed
    movzwl (%rcx), %eax
    orl $32, %eax
    cmpw $(DOOR_WIN_DRIVE + 32), %ax
    jne .Lwin_drive_invalid
    cmpw $DOOR_WIN_COLON, 2(%rcx)
    jne .Lwin_drive_invalid
    cmpw $DOOR_WIN_BACKSLASH, 4(%rcx)
    jne .Lwin_drive_invalid
    cmpw $0, 6(%rcx)
    jne .Lwin_drive_invalid
.Lwin_drive_fixed:
    movl $DOOR_WIN_DRIVE_FIXED, %eax
    ret
.Lwin_drive_invalid:
    movl $DOOR_WIN_DRIVE_NO_ROOT, %eax
    ret

    .globl door_win_drive_strings
door_win_drive_strings:
    cmpl $(DOOR_WIN_ROOT_UNITS + 2), %ecx
    jb .Lwin_drive_strings_size
    testq %rdx, %rdx
    jz .Lwin_path_badparam
    movw $DOOR_WIN_DRIVE, (%rdx)
    movw $DOOR_WIN_COLON, 2(%rdx)
    movw $DOOR_WIN_BACKSLASH, 4(%rdx)
    movl $0, 6(%rdx)                 /* Drive NUL plus list NUL. */
    movl $(DOOR_WIN_ROOT_UNITS + 1), %eax
    ret
.Lwin_drive_strings_size:
    movl $(DOOR_WIN_ROOT_UNITS + 2), %eax
    ret
door_win_exit_blob_end:
#endif
