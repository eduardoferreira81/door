#ifndef DOOR_PAGING_H
#define DOOR_PAGING_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "page_pool.h"
/* Separate from the general-purpose bootstrap pool. */
#define DOOR_TABLE_PAGES 2048u
bool door_install_paging_and_test(uintptr_t table_arena, size_t *used_frames);
/* Inspect the live four-level hierarchy before touching newly claimed RAM. */
bool door_writable_identity_range(uintptr_t first, unsigned pages);
typedef struct {
    uint64_t vector, error, rip, address;
} DoorUserFault;
unsigned door_run_isolated_user_probe(PagePool *pool, bool fault_image,
                                       DoorUserFault *fault);
bool door_scheduler_selftest(PagePool *pool);
bool door_preemption_selftest(PagePool *pool);
#ifdef DOOR_VM_USER_FILE
bool door_task_pressure_selftest(PagePool *pool);
#include "user_file.h"
#include "fat16.h"
#include "pe_info.h"
#include "user_layout.h"
typedef struct {
    size_t count;
    uint32_t exit_status;
    char text[DOOR_APP_OUTPUT_MAX];
} DoorAppOutput;
unsigned door_run_user_file(PagePool *, const DoorApp *, const DoorPeLab *,
                             const uint16_t *, size_t, const DoorFat16 *, DoorAppOutput *);
#endif
#endif
