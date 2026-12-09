#include "../src/page_pool.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    PagePool pool;
    const uintptr_t start = UINT32_C(0x10000);
    const uintptr_t end = start + DOOR_POOL_PAGES * DOOR_PAGE_SIZE;
    assert(!pool_init(&pool, 0));
    assert(!pool_init(&pool, start + 1));
    assert(pool_alloc(&pool) == 0);
    assert(!pool_init(&pool, UINTPTR_MAX));
    assert(pool_init(&pool, start));
    assert(!pool_free(&pool, start));
    assert(!pool_free(&pool, start - DOOR_PAGE_SIZE));
    assert(!pool_free(&pool, end));
    for (unsigned i = 0; i < DOOR_POOL_PAGES; ++i)
        assert(pool_alloc(&pool) == start + i * DOOR_PAGE_SIZE);
    assert(pool_alloc(&pool) == 0);
    assert(!pool_free(&pool, start + 1));
    assert(pool_free(&pool, start));
    assert(!pool_free(&pool, start));
    assert(pool_alloc(&pool) == start);
    assert(pool_alloc(&pool) == 0);
    assert(pool_free(&pool, end - DOOR_PAGE_SIZE));
    assert(pool_alloc(&pool) == end - DOOR_PAGE_SIZE);
    assert(!pool_init_sized(&pool, start, 0));
    assert(!pool_init_sized(&pool, start, DOOR_LAB_POOL_PAGES + 1));
    assert(pool_init_sized(&pool, start, 65));
    for (unsigned i = 0; i < 65; ++i)
        assert(pool_alloc(&pool) == start + i * DOOR_PAGE_SIZE);
    assert(!pool_alloc(&pool));
    assert(!pool_free(&pool, start + 65 * DOOR_PAGE_SIZE));
    assert(pool_init_sized(&pool, start, DOOR_CONVENTIONAL_POOL_PAGES));
    for (unsigned i = 0; i < DOOR_CONVENTIONAL_POOL_PAGES; ++i)
        assert(pool_alloc(&pool) == start + i * DOOR_PAGE_SIZE);
    const uintptr_t last = start + 63u * DOOR_PAGE_SIZE;
    assert(pool_alloc(&pool) == 0);
    assert(pool_free(&pool, last));
    assert(!pool_free(&pool, last));
    assert(pool_alloc(&pool) == last);
    assert(pool_init_sized(&pool, start, DOOR_LAB_POOL_PAGES));
    PagePoolBitmap saved;
    pool_snapshot(&pool, &saved);
    for (unsigned i = 0; i < DOOR_LAB_POOL_PAGES; ++i)
        assert(pool_alloc(&pool) == start + i * DOOR_PAGE_SIZE);
    assert(!pool_alloc(&pool) && !pool_unchanged(&pool, &saved));
    for (unsigned i = DOOR_LAB_POOL_PAGES; i > 0; --i)
        assert(pool_free(&pool, start + (i - 1) * DOOR_PAGE_SIZE));
    assert(pool_unchanged(&pool, &saved));
    puts("Page pool host tests passed, including 2048 pages.");
    return 0;
}
