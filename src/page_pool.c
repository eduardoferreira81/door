#include "page_pool.h"
_Static_assert(DOOR_POOL_PAGES > 0 && DOOR_POOL_PAGES <= 32, "bitmap capacity");

bool pool_init(PagePool *pool, uintptr_t base) {
    pool->base = 0;
    pool->used = 0;
    if (!base || base % DOOR_PAGE_SIZE ||
        base > UINTPTR_MAX - (DOOR_POOL_PAGES * DOOR_PAGE_SIZE - 1u))
        return false;
    pool->base = base;
    return true;
}

uintptr_t pool_alloc(PagePool *pool) {
    if (!pool->base) return 0;
    for (unsigned i = 0; i < DOOR_POOL_PAGES; ++i) {
        uint32_t bit = UINT32_C(1) << i;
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
    if (offset % DOOR_PAGE_SIZE || offset / DOOR_PAGE_SIZE >= DOOR_POOL_PAGES)
        return false;
    uint32_t bit = UINT32_C(1) << (offset / DOOR_PAGE_SIZE);
    if (!(pool->used & bit)) return false;
    pool->used &= ~bit;
    return true;
}
