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
#endif
