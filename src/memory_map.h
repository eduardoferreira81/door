#ifndef DOOR_MEMORY_MAP_H
#define DOOR_MEMORY_MAP_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint64_t conventional_pages;
    size_t descriptors;
    size_t conventional_ranges;
} DoorMemorySummary;

/* Read the x86 UEFI v1 descriptor prefix using the firmware-provided stride.
   This does not claim or map any pages. The output is written only on success. */
bool door_memory_map_summary(const void *map, size_t size, size_t stride,
                             uint32_t version, uint64_t arena, size_t arena_pages,
                             DoorMemorySummary *output);

/* Only call on a snapshot accepted by door_memory_map_summary.
   Select a write-back extent disjoint from all other descriptors. */
uintptr_t door_memory_pick_extent(const void *map, size_t size, size_t stride,
                                  unsigned requested_pages);
#endif
