/* Transitional paging for four-level x86-64 on the OVMF target.
   Door owns the root and the test mapping; other branches stay inherited. */
#include "page_pool.h"

enum {
    PAGE_PRESENT = 1, PAGE_WRITE = 2, TABLE_ENTRIES = 512,
    ALIAS_SLOT = 256, CR4_LA57 = 1 << 12, CR4_PCIDE = 1 << 17,
    EFER_MSR = 0xc0000080u, EFER_NXE = 1 << 11,
    CR3_CACHE_BITS = (1 << 3) | (1 << 4)
};
#define PHYSICAL_FRAME_MASK UINT64_C(0x000ffffffffff000)
#define TEST_ALIAS UINT64_C(0xffff800000000000)
#define PAGE_NX (UINT64_C(1) << 63)
#define TEST_FIRST UINT64_C(0x444f4f5250414745)
#define TEST_SECOND UINT64_C(0x0123456789abcdef)
_Static_assert(TABLE_ENTRIES * sizeof(uint64_t) == DOOR_PAGE_SIZE, "table size");
_Static_assert(((TEST_ALIAS >> 39) & 511u) == ALIAS_SLOT, "alias root index");

static uint64_t read_cr3(void) {
    uint64_t value;
    __asm__ volatile("mov %%cr3, %0" : "=r"(value) : : "memory");
    return value;
}

static void write_cr3(uint64_t value) {
    __asm__ volatile("mov %0, %%cr3" : : "r"(value) : "memory");
}

static volatile uint64_t *alloc_frame(PagePool *pool) {
    const uintptr_t frame = pool_alloc(pool);
    return (volatile uint64_t *)frame;
}

static uint64_t entry(volatile uint64_t *frame) {
    return (uintptr_t)frame | PAGE_PRESENT | PAGE_WRITE;
}

bool door_install_paging_and_test(uintptr_t arena) {
    uint64_t cr4;
    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    if (cr4 & (CR4_LA57 | CR4_PCIDE)) return false;
    const uint64_t original = read_cr3();
    const uintptr_t old_base = (uintptr_t)(original & PHYSICAL_FRAME_MASK);
    if (!old_base || (original & ~(PHYSICAL_FRAME_MASK | CR3_CACHE_BITS)))
        return false;
    /* OVMF's CR3 and loader-owned frames remain reachable by identity here. */
    const volatile uint64_t *old_root = (const volatile uint64_t *)old_base;
    if (old_root[ALIAS_SLOT] & PAGE_PRESENT) return false;

    PagePool pool;
    if (!pool_init(&pool, arena)) return false;
    volatile uint64_t *root = alloc_frame(&pool);
    volatile uint64_t *pdpt = alloc_frame(&pool);
    volatile uint64_t *directory = alloc_frame(&pool);
    volatile uint64_t *table = alloc_frame(&pool);
    volatile uint64_t *backing = alloc_frame(&pool);
    if (!root || !pdpt || !directory || !table || !backing) return false;

    for (unsigned i = 0; i < TABLE_ENTRIES; ++i) {
        root[i] = old_root[i];
        pdpt[i] = 0;
        directory[i] = 0;
        table[i] = 0;
        backing[i] = 0;
    }
    uint32_t efer_low, efer_high;
    __asm__ volatile("rdmsr" : "=a"(efer_low), "=d"(efer_high) : "c"(EFER_MSR));
    root[ALIAS_SLOT] = entry(pdpt);
    pdpt[0] = entry(directory);
    directory[0] = entry(table);
    table[0] = entry(backing) | ((efer_low & EFER_NXE) ? PAGE_NX : 0);
    const uint64_t next = (uintptr_t)root | (original & CR3_CACHE_BITS);

    write_cr3(next);
    if ((read_cr3() & PHYSICAL_FRAME_MASK) != (uintptr_t)root) return false;
    volatile uint64_t *alias = (volatile uint64_t *)(uintptr_t)TEST_ALIAS;
    backing[0] = TEST_FIRST;
    if (alias[0] != TEST_FIRST) return false;
    alias[TABLE_ENTRIES - 1] = TEST_SECOND;
    return backing[TABLE_ENTRIES - 1] == TEST_SECOND;
}
