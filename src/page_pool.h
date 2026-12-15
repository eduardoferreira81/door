#ifndef DOOR_PAGE_POOL_H
#define DOOR_PAGE_POOL_H
#include <stdbool.h>
#include <stdint.h>
#define DOOR_PAGE_SIZE 4096u
#define DOOR_POOL_PAGES 16u
#define DOOR_CONVENTIONAL_POOL_PAGES 64u
#define DOOR_LAB_POOL_PAGES 2048u
#define DOOR_POOL_WORDS (DOOR_LAB_POOL_PAGES / 64u)
typedef struct { uint64_t words[DOOR_POOL_WORDS]; } PagePoolBitmap;
typedef struct { uintptr_t base; PagePoolBitmap used; unsigned pages; } PagePool;
/* Compare pool geometry as well as page ownership. Not an identity or generation token. */
typedef struct { uintptr_t base; PagePoolBitmap used; unsigned pages; } PagePoolSnapshot;
void pool_snapshot(const PagePool *, PagePoolSnapshot *);
/* Count newly occupied pages against the same pool, or 0 when attribution
 * is unavailable. A caller must isolate allocations between the two samples. */
unsigned pool_added_pages(const PagePool *, const PagePoolSnapshot *);
bool pool_unchanged(const PagePool *, const PagePoolSnapshot *);
bool pool_init_sized(PagePool *pool, uintptr_t base, unsigned pages);
bool pool_init(PagePool *pool, uintptr_t base);
uintptr_t pool_alloc(PagePool *pool);
bool pool_free(PagePool *pool, uintptr_t address);
#endif
