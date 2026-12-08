#ifndef DOOR_PAGING_H
#define DOOR_PAGING_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Separate from the general-purpose bootstrap pool. */
#define DOOR_TABLE_PAGES 2048u
bool door_install_paging_and_test(uintptr_t table_arena, size_t *used_frames);
/* Inspect the live four-level hierarchy before touching newly claimed RAM. */
bool door_writable_identity_range(uintptr_t first, unsigned pages);
#endif
