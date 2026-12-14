#ifndef DOOR_TASK_JOURNAL_H
#define DOOR_TASK_JOURNAL_H

#include <stdint.h>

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
    DOOR_TASK_YIELDED,
    DOOR_TASK_CLEANUP_UNVERIFIED
} DoorTaskOutcome;
typedef struct {
    uint64_t id;
    DoorTaskSource source;
    DoorTaskOutcome outcome;
    /* Meaningful only for DOOR_TASK_EXITED. */
    uint32_t exit_status;
} DoorTaskRecord;

typedef struct {
    unsigned count;
    /* A zero ID means no boot evidence. Kept even after history eviction. */
    DoorTaskRecord boot;
    /* Only [0, count) is populated, oldest first. */
    DoorTaskRecord recent[DOOR_TASK_JOURNAL_LIMIT];
} DoorTaskSnapshot;

void door_task_record(DoorTaskSource source, DoorTaskOutcome outcome, uint32_t exit_status);
/* Detached copy for one render/report. Not an interrupt or SMP synchronization primitive. */
int door_task_snapshot(DoorTaskSnapshot *out);

#endif
