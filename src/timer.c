/* Local APIC timer proof on the QEMU/OVMF target, not a calibrated clock. */
#include <stdbool.h>
#include <stdint.h>
#include "timer.h"

enum {
    APIC_BASE_MSR = 0x1b, APIC_BASE_ENABLE = 1 << 11, APIC_BASE_X2 = 1 << 10,
    APIC_VERSION = 0x30, APIC_TPR = 0x80, APIC_SVR = 0xf0,
    APIC_LVT_TIMER = 0x320, APIC_LVT_THERMAL = 0x330,
    APIC_LVT_PERF = 0x340, APIC_LVT_LINT0 = 0x350, APIC_LVT_LINT1 = 0x360,
    APIC_LVT_ERROR = 0x370, APIC_LVT_CMCI = 0x2f0,
    APIC_INITIAL = 0x380, APIC_DIVIDE = 0x3e0,
    APIC_LVT_MASK = 1 << 16, APIC_TIMER_PERIODIC = 1 << 17,
    APIC_SOFTWARE_ENABLE = 1 << 8,
};

volatile uint32_t *door_apic_mmio;
volatile uint32_t door_timer_ticks;
volatile unsigned char door_timer_slice_active;

static void apic_write(unsigned reg, uint32_t value) {
    door_apic_mmio[reg / 4] = value;
}

static void mask_pic(void) {
    __asm__ volatile("outb %%al, $0x21; outb %%al, $0xa1"
                      : : "a"((uint8_t)0xff) : "memory");
}

/* Ring-0 callers hold IF clear until the task's IRET frame enables it. */
bool door_timer_begin_slice(void) {
    if (!door_apic_mmio || door_timer_slice_active) return false;
    door_timer_slice_active = 1;
    apic_write(APIC_LVT_TIMER, DOOR_TIMER_VECTOR); /* One shot. */
    apic_write(APIC_INITIAL, 1000000);
    return true;
}

void door_timer_end_slice(void) {
    door_timer_slice_active = 0;
    apic_write(APIC_LVT_TIMER, APIC_LVT_MASK | DOOR_TIMER_VECTOR);
    apic_write(APIC_INITIAL, 0);
}

bool door_timer_selftest(void) {
    uint32_t a, b, c, d;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "0"(1u));
    if (!(d & (1u << 9))) return false;
    __asm__ volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(APIC_BASE_MSR));
    /* This milestone uses the default identity-mapped xAPIC MMIO window
       under OVMF. Fail explicitly on another configuration. */
    if (d || (a & 0xfffff000u) != 0xfee00000u ||
        (a & (APIC_BASE_ENABLE | APIC_BASE_X2)) != APIC_BASE_ENABLE)
        return false;
    door_apic_mmio = (volatile uint32_t *)(uintptr_t)(a & 0xfffff000u);
    uint32_t max_lvt = (door_apic_mmio[APIC_VERSION / 4] >> 16) & 0xffu;
    if (max_lvt < 3) return false;
    mask_pic();
    apic_write(APIC_LVT_TIMER, APIC_LVT_MASK | DOOR_TIMER_VECTOR);
    apic_write(APIC_INITIAL, 0);
    apic_write(APIC_LVT_LINT0, APIC_LVT_MASK);
    apic_write(APIC_LVT_LINT1, APIC_LVT_MASK);
    apic_write(APIC_LVT_ERROR, APIC_LVT_MASK);
    if (max_lvt >= 4) apic_write(APIC_LVT_PERF, APIC_LVT_MASK);
    if (max_lvt >= 5) apic_write(APIC_LVT_THERMAL, APIC_LVT_MASK);
    if (max_lvt >= 6) apic_write(APIC_LVT_CMCI, APIC_LVT_MASK);
    apic_write(APIC_TPR, 0);
    apic_write(APIC_SVR, APIC_SOFTWARE_ENABLE | DOOR_SPURIOUS_VECTOR);
    door_timer_ticks = 0;
    apic_write(APIC_DIVIDE, 3); /* Divide by 16. */
    apic_write(APIC_LVT_TIMER, APIC_TIMER_PERIODIC | DOOR_TIMER_VECTOR);
    apic_write(APIC_INITIAL, 1000000);
    __asm__ volatile("sti" ::: "memory");
    for (unsigned remaining = 20000000; remaining && door_timer_ticks < 3; --remaining)
        __asm__ volatile("pause");
    __asm__ volatile("cli" ::: "memory");
    apic_write(APIC_LVT_TIMER, APIC_LVT_MASK | DOOR_TIMER_VECTOR);
    apic_write(APIC_INITIAL, 0);
    return door_timer_ticks >= 3;
}
