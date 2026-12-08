#include "page_pool.h"
_Static_assert(DOOR_POOL_PAGES > 0 && DOOR_CONVENTIONAL_POOL_PAGES == 64,
               "bitmap capacity");

bool pool_init_sized(PagePool *pool, uintptr_t base, unsigned pages) {
    pool->base = 0;
    pool->used = 0;
    pool->pages = 0;
    if (!pages || pages > 64 || !base || base % DOOR_PAGE_SIZE ||
        base > UINTPTR_MAX - (pages * DOOR_PAGE_SIZE - 1u))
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
    for (unsigned i = 0; i < pool->pages; ++i) {
        uint64_t bit = UINT64_C(1) << i;
        if (!(pool->used & bit)) {
            pool->used |= bit;
            return pool->base + (uintptr_t)i * DOOR_PAGE_SIZE;
        }
    }
    return 0;
}

bool pool_free(PagePool *pool, uintptr_t address) {
    if (!pool->base || address < pool->base) return false;
    uintptr_t offset = address - pool->base;
    if (offset % DOOR_PAGE_SIZE || offset / DOOR_PAGE_SIZE >= pool->pages)
        return false;
    uint64_t bit = UINT64_C(1) << (offset / DOOR_PAGE_SIZE);
    if (!(pool->used & bit)) return false;
    pool->used &= ~bit;
    return true;
}
