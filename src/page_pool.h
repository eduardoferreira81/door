#ifndef DOOR_PAGE_POOL_H
#define DOOR_PAGE_POOL_H
#include <stdbool.h>
#include <stdint.h>
#define DOOR_PAGE_SIZE 4096u
#define DOOR_POOL_PAGES 16u
#define DOOR_CONVENTIONAL_POOL_PAGES 64u
typedef struct { uintptr_t base; uint64_t used; unsigned pages; } PagePool;
bool pool_init_sized(PagePool *pool, uintptr_t base, unsigned pages);
bool pool_init(PagePool *pool, uintptr_t base);
uintptr_t pool_alloc(PagePool *pool);
bool pool_free(PagePool *pool, uintptr_t address);
#endif
