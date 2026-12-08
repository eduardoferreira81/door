#include <stdbool.h>
#include <stdint.h>

#include "timer.h"
#include "user_layout.h"

/* Exception gates use the Door kernel code segment. */
typedef struct __attribute__((packed)) {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t attributes;
    uint16_t offset_middle;
    uint32_t offset_high;
    uint32_t reserved;
} IdtGate;

typedef struct __attribute__((packed)) {
    uint16_t limit;
    uint64_t base;
} IdtPointer;

_Static_assert(sizeof(IdtGate) == 16, "x86-64 IDT gate size");
_Static_assert(sizeof(IdtPointer) == 10, "x86-64 IDTR operand size");
static _Alignas(16) IdtGate idt[256];
volatile uint32_t door_breakpoint_count;
volatile uint32_t door_emergency_probe_ok;
extern void door_emergency_probe_entry(void);
extern void door_breakpoint_entry(void);
extern const int32_t door_exception_offsets[32];
extern void door_unexpected_vector(void);
extern void door_timer_entry(void);
extern void door_spurious_entry(void);
extern void door_user_exit_entry(void);
extern void door_user_syscall_entry(void);
extern void door_user_yield_entry(void);

static void set_gate(IdtGate *gate, uintptr_t offset, uint16_t selector) {
    gate->offset_low = (uint16_t)offset;
    gate->selector = selector;
    gate->ist = 0;
    gate->attributes = 0x8e; /* Present, ring 0, interrupt gate. */
    gate->offset_middle = (uint16_t)(offset >> 16);
    gate->offset_high = (uint32_t)(offset >> 32);
    gate->reserved = 0;
}

bool door_idt_init_and_test(void) {
    uint16_t selector;
    __asm__ volatile("mov %%cs, %0" : "=r"(selector));
    for (unsigned i = 0; i < 256; ++i)
        set_gate(&idt[i], (uintptr_t)door_unexpected_vector, selector);
    for (unsigned i = 0; i < 32; ++i) {
        uintptr_t entry = (uintptr_t)door_exception_offsets +
                          (uintptr_t)(intptr_t)door_exception_offsets[i];
        set_gate(&idt[i], entry, selector);
    }
    set_gate(&idt[3], (uintptr_t)door_breakpoint_entry, selector);
    idt[8].ist = 1; /* Double fault can arrive with a broken regular stack. */
    set_gate(&idt[0x42], (uintptr_t)door_emergency_probe_entry, selector);
    idt[0x42].ist = 1;
    set_gate(&idt[DOOR_TIMER_VECTOR], (uintptr_t)door_timer_entry, selector);
    set_gate(&idt[DOOR_SPURIOUS_VECTOR], (uintptr_t)door_spurious_entry, selector);
    set_gate(&idt[DOOR_USER_EXIT_VECTOR], (uintptr_t)door_user_exit_entry, selector);
    set_gate(&idt[DOOR_USER_SYSCALL_VECTOR], (uintptr_t)door_user_syscall_entry, selector);
    set_gate(&idt[DOOR_USER_YIELD_VECTOR], (uintptr_t)door_user_yield_entry, selector);

#if defined(DOOR_FAULT_VECTOR) && DOOR_FAULT_VECTOR == 11
    idt[0x41].attributes &= 0x7f;
#endif

    const IdtPointer requested = { (uint16_t)(sizeof idt - 1), (uintptr_t)idt };
    IdtPointer observed;
    __asm__ volatile("lidt %0" : : "m"(requested) : "memory");
    __asm__ volatile("sidt %0" : "=m"(observed));
    if (observed.limit != requested.limit || observed.base != requested.base)
        return false;

    door_breakpoint_count = 0;
    __asm__ volatile("int3" ::: "memory");
    if (door_breakpoint_count != 1) return false;
    __asm__ volatile("int3" ::: "memory");
    if (door_breakpoint_count != 2) return false;

    door_emergency_probe_ok = 0;
    __asm__ volatile("int $0x42" ::: "memory");
    /* The probe vector is not used after boot. */
    set_gate(&idt[0x42], (uintptr_t)door_unexpected_vector, selector);
    return door_emergency_probe_ok == 1;
}

void door_user_gate_arm(bool armed) {
    /* Interrupts remain disabled; only the one-shot probe can enter this gate. */
    idt[DOOR_USER_EXIT_VECTOR].attributes = armed ? 0xee : 0x8e;
    idt[DOOR_USER_SYSCALL_VECTOR].attributes = armed ? 0xee : 0x8e;
    idt[DOOR_USER_YIELD_VECTOR].attributes = armed ? 0xee : 0x8e;
}
