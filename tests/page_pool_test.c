#include "../src/page_pool.h"
#include <assert.h>
#include <stdio.h>

/* Deterministic reference model for fragmented allocations around bitmap boundaries. */
static void stress(unsigned pages) {
    const uintptr_t base = 0x400000;
    PagePool pool;
    bool occupied[DOOR_LAB_POOL_PAGES] = {false};
    uint32_t state = UINT32_C(0x452801AF) ^ pages;
    assert(pool_init_sized(&pool, base, pages));
    PagePoolSnapshot initial;
    pool_snapshot(&pool, &initial);
    for (unsigned step = 0; step < 30000; ++step) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        if (state & 1u) {
            unsigned i = 0;
            while (i < pages && occupied[i]) ++i;
            const uintptr_t expected = i < pages ? base + (uintptr_t)i * DOOR_PAGE_SIZE : 0;
            assert(pool_alloc(&pool) == expected);
            if (i < pages) occupied[i] = true;
        } else {
            const unsigned i = (state >> 1) % (pages + 1);
            const uintptr_t address = base + (uintptr_t)i * DOOR_PAGE_SIZE;
            const bool expected = i < pages && occupied[i];
            assert(pool_free(&pool, address) == expected);
            if (i < pages) occupied[i] = false;
        }
    }
    for (unsigned i = 0; i < pages; ++i)
        assert(pool_free(&pool, base + (uintptr_t)i * DOOR_PAGE_SIZE) == occupied[i]);
    assert(pool_unchanged(&pool, &initial));
}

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
    PagePoolSnapshot saved;
    pool_snapshot(&pool, &saved);
    for (unsigned i = 0; i < DOOR_LAB_POOL_PAGES; ++i)
        assert(pool_alloc(&pool) == start + i * DOOR_PAGE_SIZE);
    assert(!pool_alloc(&pool) && !pool_unchanged(&pool, &saved));
    for (unsigned i = DOOR_LAB_POOL_PAGES; i > 0; --i)
        assert(pool_free(&pool, start + (i - 1) * DOOR_PAGE_SIZE));
    assert(pool_unchanged(&pool, &saved));
    assert(pool_init_sized(&pool, start + DOOR_PAGE_SIZE, DOOR_LAB_POOL_PAGES));
    assert(!pool_unchanged(&pool, &saved)); /* Same bitmap, different base. */
    assert(pool_init_sized(&pool, start, DOOR_LAB_POOL_PAGES - 1));
    assert(!pool_unchanged(&pool, &saved)); /* Same bitmap, different capacity. */
    assert(pool_init_sized(&pool, start, DOOR_LAB_POOL_PAGES));
    assert(pool_unchanged(&pool, &saved));
    assert(pool_init_sized(&pool, start, 65));
    assert(pool_alloc(&pool) == start); /* held before this execution */
    pool_snapshot(&pool, &saved);
    assert(pool_added_pages(&pool, &saved) == 0);
    for (unsigned i = 1; i < 65; ++i) assert(pool_alloc(&pool));
    assert(pool_added_pages(&pool, &saved) == 64); /* crosses a bitmap word */
    assert(pool_free(&pool, start));
    assert(pool_added_pages(&pool, &saved) == 0); /* lost baseline */
    assert(pool_init_sized(&pool, start + DOOR_PAGE_SIZE, 65));
    assert(pool_added_pages(&pool, &saved) == 0); /* different pool */
    const unsigned sizes[] = {1, 63, 64, 65, 127, 128, 129, 2048};
    for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; ++i) stress(sizes[i]);
    puts("Page pool geometry and 240,000 model-checked operations passed.");
    return 0;
}
