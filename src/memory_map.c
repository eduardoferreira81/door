#include "memory_map.h"
#include "page_pool.h"

enum {
    EFI_DESCRIPTOR_VERSION = 1, EFI_DESCRIPTOR_BYTES = 40,
    EFI_LOADER_DATA = 2, EFI_CONVENTIONAL_MEMORY = 7
};
#define EFI_MEMORY_RUNTIME (UINT64_C(1) << 63)
#define X86_MAX_PA (UINT64_C(1) << 52)

static uint64_t read_le(const unsigned char *bytes, unsigned count) {
    uint64_t value = 0;
    for (unsigned i = 0; i < count; ++i)
        value |= (uint64_t)bytes[i] << (i * 8);
    return value;
}

bool door_memory_map_summary(const void *map, size_t size, size_t stride,
                             uint32_t version, uint64_t arena, size_t arena_pages,
                             DoorMemorySummary *output) {
    if (!map || !output || !size || version != EFI_DESCRIPTOR_VERSION ||
        stride < EFI_DESCRIPTOR_BYTES || stride % 8 || size % stride ||
        !arena || arena % DOOR_PAGE_SIZE || !arena_pages ||
        arena >= X86_MAX_PA || arena_pages > (X86_MAX_PA - arena) / DOOR_PAGE_SIZE)
        return false;

    const unsigned char *bytes = map;
    DoorMemorySummary summary = {0, size / stride, 0};
    bool contains_arena = false;
    const uint64_t arena_end = arena + (uint64_t)arena_pages * DOOR_PAGE_SIZE;

    for (size_t offset = 0; offset < size; offset += stride) {
        const unsigned char *row = bytes + offset;
        const uint64_t type = read_le(row, 4);
        const uint64_t start = read_le(row + 8, 8);
        const uint64_t pages = read_le(row + 24, 8);
        const uint64_t attributes = read_le(row + 32, 8);
        if (start % DOOR_PAGE_SIZE || start >= X86_MAX_PA || !pages ||
            pages > (X86_MAX_PA - start) / DOOR_PAGE_SIZE)
            return false;
        const uint64_t end = start + pages * DOOR_PAGE_SIZE;
        /* The pool must appear exactly once and never as firmware-owned
           or conventional memory. Ordering of descriptors is immaterial. */
        if (start < arena_end && end > arena) {
            if (contains_arena || type != EFI_LOADER_DATA ||
                (attributes & EFI_MEMORY_RUNTIME) || start > arena || end < arena_end)
                return false;
            contains_arena = true;
        }
        if (type == EFI_CONVENTIONAL_MEMORY && !(attributes & EFI_MEMORY_RUNTIME)) {
            if (UINT64_MAX - summary.conventional_pages < pages) return false;
            summary.conventional_pages += pages;
            ++summary.conventional_ranges;
        }
    }
    if (!contains_arena) return false;
    *output = summary;
    return true;
}
