#include <stddef.h>
#include <stdint.h>
#include "segments.h"

typedef struct __attribute__((packed)) {
    uint32_t reserved0;
    uint64_t rsp[3];
    uint64_t reserved1;
    uint64_t ist[7];
    uint64_t reserved2;
    uint16_t reserved3, io_base;
} Tss64;

typedef struct __attribute__((packed)) {
    uint16_t limit;
    uint64_t base;
} GdtPointer;

_Static_assert(sizeof(Tss64) == 104 && offsetof(Tss64, ist) == 36 &&
               offsetof(Tss64, io_base) == 102, "x86-64 TSS layout");
_Static_assert(sizeof(GdtPointer) == 10, "x86-64 GDTR size");
static _Alignas(16) Tss64 tss;
static _Alignas(16) uint64_t gdt[7];
_Alignas(16) unsigned char door_privilege_stack[DOOR_EMERGENCY_STACK_SIZE];
_Alignas(16) unsigned char door_emergency_stack[DOOR_EMERGENCY_STACK_SIZE];

extern void door_load_segments(const GdtPointer *pointer);

bool door_segments_init(void) {
    tss.rsp[0] = (uintptr_t)(door_privilege_stack + sizeof door_privilege_stack);
    tss.ist[0] = (uintptr_t)(door_emergency_stack + sizeof door_emergency_stack);
    /* The I/O permission map is outside the TSS, thus grants no user I/O. */
    tss.io_base = sizeof tss;

    gdt[0] = 0;
    gdt[1] = UINT64_C(0x00af9a000000ffff); /* Ring 0, 64-bit code. */
    gdt[2] = UINT64_C(0x00cf92000000ffff); /* Ring 0, data. */
    gdt[3] = UINT64_C(0x00cff2000000ffff); /* Ring 3, data (not active yet). */
    gdt[4] = UINT64_C(0x00affa000000ffff); /* Ring 3, 64-bit code. */
    const uint64_t base = (uintptr_t)&tss;
    gdt[5] = (sizeof tss - 1u) | ((base & UINT64_C(0xffffff)) << 16) |
             (UINT64_C(0x89) << 40) | ((base & UINT64_C(0xff000000)) << 32);
    gdt[6] = base >> 32;

    const GdtPointer requested = {sizeof gdt - 1, (uintptr_t)gdt};
    door_load_segments(&requested);
    GdtPointer observed;
    uint16_t task, code, stack;
    __asm__ volatile("sgdt %0" : "=m"(observed));
    __asm__ volatile("str %0" : "=r"(task));
    __asm__ volatile("mov %%cs, %0" : "=r"(code));
    __asm__ volatile("mov %%ss, %0" : "=r"(stack));
    return observed.limit == requested.limit && observed.base == requested.base &&
           task == DOOR_TASK_SELECTOR && code == DOOR_KERNEL_CODE &&
           stack == DOOR_KERNEL_DATA;
}
