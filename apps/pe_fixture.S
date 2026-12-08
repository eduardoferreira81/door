/* Read-only inspection fixtures: never executed by Door. */
.text
.globl pe_probe
pe_probe:
#ifdef DOOR_PE_WITH_IMPORTS
    subq $40, %rsp
    callq *__imp_DoorNotice(%rip)
    callq *__imp_DoorOrdinal(%rip)
    addq $40, %rsp
#endif
    xorl %eax, %eax
    retq
    .space 6000, 0x90

#ifdef DOOR_PE_PROVIDER
.globl DoorNotice
DoorNotice:
    retq
.globl DoorOrdinal
DoorOrdinal:
    retq
#endif
