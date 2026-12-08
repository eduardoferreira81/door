#ifndef DOOR_PAGE_POOL_H
#define DOOR_PAGE_POOL_H
#include <stdbool.h>
#include <stdint.h>
#define DOOR_PAGE_SIZE 4096u
#define DOOR_POOL_PAGES 16u
typedef struct { uintptr_t base; uint32_t used; } PagePool;
bool pool_init(PagePool *pool, uintptr_t base);
uintptr_t pool_alloc(PagePool *pool);
bool pool_free(PagePool *pool, uintptr_t address);
#endif
