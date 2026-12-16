#ifndef DOOR_TASK_JOURNAL_H
#define DOOR_TASK_JOURNAL_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/* Boot-session diagnostic history, not a process table. Use only on the
 * current serial kernel path, never from an interrupt or a second CPU. */
enum { DOOR_TASK_JOURNAL_LIMIT = 8 };
typedef enum { DOOR_TASK_BOOT_PROBE, DOOR_TASK_NATIVE_LAB, DOOR_TASK_PE_LAB } DoorTaskSource;
typedef enum {
    DOOR_TASK_UNCONFIRMED,
    DOOR_TASK_BOOT_VERIFIED,
    DOOR_TASK_EXITED,
    DOOR_TASK_FAULTED,
    DOOR_TASK_TIMED_OUT,
    DOOR_TASK_YIELDED
} DoorTaskOutcome;
typedef struct {
    uint64_t id;
    DoorTaskSource source;
    DoorTaskOutcome outcome;
    /* Meaningful only for DOOR_TASK_EXITED. */
    uint32_t exit_status;
    /* Only the task-image release and scoped allocator check, not all system resources. */
    bool cleanup_verified;
    /* New pages in the execution pool just before dispatch; 0 means not measured. */
    unsigned prepared_pages;
} DoorTaskRecord;

typedef struct {
    unsigned count;
    /* A zero ID means no boot evidence. Kept even after history eviction. */
    DoorTaskRecord boot;
    /* Only [0, count) is populated, oldest first. */
    DoorTaskRecord recent[DOOR_TASK_JOURNAL_LIMIT];
} DoorTaskSnapshot;

/* Reserve an execution ID immediately before entering user mode. 0 means
 * no reservation. Only one observed execution may be in flight. */
uint64_t door_task_begin(DoorTaskSource source);
/* Finish the matching execution only once, after recovery was checked.
 * A begin alone does not yield a completed history record. */
int door_task_finish(uint64_t id, DoorTaskOutcome outcome, uint32_t exit_status,
                     bool cleanup_verified, unsigned prepared_pages);
/* Detached copy for one render/report. Not an interrupt or SMP synchronization primitive. */
int door_task_snapshot(DoorTaskSnapshot *out);

/* Index by ID in a non-null snapshot; 0 selects newest, an evicted ID
 * resolves to the first retained record at or after it. Empty returns 0. */
unsigned door_task_history_index(const DoorTaskSnapshot *snapshot, uint64_t selected_id);

/* Format an immutable detached snapshot as V1 diagnostic text. Result length
 * excludes NUL. Zero means invalid input or no capacity; out is untouched.
 * Snapshot and output buffers must not overlap. No I/O or allocation. */
size_t door_task_export_v1(const DoorTaskSnapshot *snapshot, char *out, size_t capacity);

#endif
