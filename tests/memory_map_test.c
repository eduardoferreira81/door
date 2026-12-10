#include "../src/memory_map.h"
#include <assert.h>
#include <string.h>

enum { STRIDE = 48 };
static void put(unsigned char *row, unsigned offset, uint64_t value, unsigned count) {
    for (unsigned i = 0; i < count; ++i)
        row[offset + i] = (unsigned char)(value >> (i * 8));
}

static void desc(unsigned char *row, uint32_t type, uint64_t start, uint64_t pages,
                 uint64_t attributes) {
    memset(row, 0, STRIDE);
    memset(row + 40, 0xa5, STRIDE - 40);
    put(row, 0, type, 4);
    put(row, 8, start, 8);
    put(row, 24, pages, 8);
    put(row, 32, attributes, 8);
}

int main(void) {
    unsigned char map[4][STRIDE];
    DoorMemorySummary sum;
    const uint64_t pool = UINT64_C(0x11000);
    desc(map[0], 7, 0x200000, 30, 0);
    desc(map[1], 7, 0x1000, 8, 0);
    desc(map[2], 2, 0x10000, 20, 0);
    desc(map[3], 7, 0x900000, 6, UINT64_C(1) << 63);
    assert(door_memory_map_summary(map, sizeof map, STRIDE, 1, pool, 16, &sum));
    assert(sum.conventional_pages == 38 && sum.conventional_ranges == 2 &&
           sum.descriptors == 4);
    assert(!door_memory_map_summary(map, sizeof map - 1, STRIDE, 1, pool, 16, &sum));
    assert(!door_memory_map_summary(map, sizeof map, 0, 1, pool, 16, &sum));
    assert(!door_memory_map_summary(map, sizeof map, STRIDE, 2, pool, 16, &sum));
    assert(!door_memory_map_summary(map, sizeof map, STRIDE, 1, pool + 1, 16, &sum));
    assert(!door_memory_map_summary(map, sizeof map, STRIDE, 1, pool, 20, &sum));
    desc(map[0], 7, pool, 1, 0);
    assert(!door_memory_map_summary(map, sizeof map, STRIDE, 1, pool, 16, &sum));
    desc(map[0], 7, 0x200000, UINT64_MAX, 0);
    assert(!door_memory_map_summary(map, sizeof map, STRIDE, 1, pool, 16, &sum));
    desc(map[0], 7, 0x200001, 30, 0);
    assert(!door_memory_map_summary(map, sizeof map, STRIDE, 1, pool, 16, &sum));
    desc(map[0], 7, 0x200000, 0, 0);
    assert(!door_memory_map_summary(map, sizeof map, STRIDE, 1, pool, 16, &sum));
    assert(sum.conventional_pages == 38);

    desc(map[0], 7, 0x200000, 64, 8); /* Candidate, overlapping a reserved page. */
    desc(map[1], 0, 0x210000, 1, 0);
    desc(map[3], 7, 0x900000, 64, 8);
    assert(door_memory_map_summary(map, sizeof map, STRIDE, 1, pool, 16, &sum));
    assert(door_memory_pick_extent(map, sizeof map, STRIDE, 64) == 0x900000);
    desc(map[3], 7, UINT64_C(0x100000000), 64, 8); /* Outside the supported window. */
    assert(door_memory_map_summary(map, sizeof map, STRIDE, 1, pool, 16, &sum));
    assert(door_memory_pick_extent(map, sizeof map, STRIDE, 64) == 0);
    desc(map[1], 0, 0x240000, 1, 0); /* Touches the extent, but does not overlap. */
    assert(door_memory_map_summary(map, sizeof map, STRIDE, 1, pool, 16, &sum));
    assert(door_memory_pick_extent(map, sizeof map, STRIDE, 64) == 0x200000);
    return 0;
}
