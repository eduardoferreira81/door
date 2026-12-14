#ifndef DOOR_SYSTEM_SNAPSHOT_H
#define DOOR_SYSTEM_SNAPSHOT_H
#include <stdint.h>

/* Immutable boot facts, not live counters or total installed memory.
 * Shared by the console and graphical System page for this boot session. */
typedef struct {
    uint64_t conventional_pages;
    unsigned paging_frames;
    unsigned pool_pages;
} DoorBootFacts;
#endif
