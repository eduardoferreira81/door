#include "page_pool.h"
_Static_assert(DOOR_POOL_PAGES > 0 && DOOR_CONVENTIONAL_POOL_PAGES >= DOOR_POOL_PAGES &&
               DOOR_POOL_WORDS * 64u == DOOR_LAB_POOL_PAGES,
               "bitmap capacity");

bool pool_init_sized(PagePool *pool, uintptr_t base, unsigned pages) {
    pool->base = 0;
    pool->pages = 0;
    /* The freestanding boot image does not link libc memset/memcpy. */
    volatile uint64_t *words = pool->used.words;
    for (unsigned i = 0; i < DOOR_POOL_WORDS; ++i) words[i] = 0;
    if (!pages || pages > DOOR_LAB_POOL_PAGES || !base || base % DOOR_PAGE_SIZE ||
        base > UINTPTR_MAX - ((uintptr_t)pages * DOOR_PAGE_SIZE - 1u))
        return false;
    pool->base = base;
    pool->pages = pages;
    return true;
}

bool pool_init(PagePool *pool, uintptr_t base) {
    return pool_init_sized(pool, base, DOOR_POOL_PAGES);
}

uintptr_t pool_alloc(PagePool *pool) {
    if (!pool->base) return 0;
    const unsigned words = (pool->pages + 63u) / 64u;
    for (unsigned w = 0; w < words; ++w) {
        const uint64_t free_bits = ~pool->used.words[w];
        if (!free_bits) continue;
        const unsigned bit = (unsigned)__builtin_ctzll(free_bits);
        const unsigned page = w * 64u + bit;
        if (page >= pool->pages) return 0;
        pool->used.words[w] |= UINT64_C(1) << bit;
        return pool->base + (uintptr_t)page * DOOR_PAGE_SIZE;
    }
    return 0;
}

bool pool_free(PagePool *pool, uintptr_t address) {
    if (!pool->base || address < pool->base) return false;
    const uintptr_t offset = address - pool->base;
    const uintptr_t page = offset / DOOR_PAGE_SIZE;
    if (offset % DOOR_PAGE_SIZE || page >= pool->pages) return false;
    const uint64_t bit = UINT64_C(1) << (page % 64u);
    if (!(pool->used.words[page / 64u] & bit)) return false;
    pool->used.words[page / 64u] &= ~bit;
    return true;
}

void pool_snapshot(const PagePool *pool, PagePoolSnapshot *snapshot) {
    snapshot->base = pool->base;
    snapshot->pages = pool->pages;
    volatile uint64_t *out = snapshot->used.words;
    for (unsigned i = 0; i < DOOR_POOL_WORDS; ++i) out[i] = pool->used.words[i];
}

bool pool_unchanged(const PagePool *pool, const PagePoolSnapshot *snapshot) {
    if (pool->base != snapshot->base || pool->pages != snapshot->pages) return false;
    for (unsigned i = 0; i < DOOR_POOL_WORDS; ++i)
        if (pool->used.words[i] != snapshot->used.words[i]) return false;
    return true;
}

unsigned pool_added_pages(const PagePool *pool, const PagePoolSnapshot *before) {
    if (!pool->base || pool->base != before->base || pool->pages != before->pages)
        return 0;
    unsigned count = 0;
    for (unsigned i = 0; i < DOOR_POOL_WORDS; ++i) {
        if (before->used.words[i] & ~pool->used.words[i]) return 0;
        uint64_t added = pool->used.words[i] & ~before->used.words[i];
        while (added) {
            ++count;
            added &= added - 1;
        }
    }
    return count;
}
