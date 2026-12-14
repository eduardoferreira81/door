#include "task_journal.h"

static DoorTaskRecord records[DOOR_TASK_JOURNAL_LIMIT];
static unsigned next, count;
static uint64_t sequence;
static DoorTaskRecord boot_probe;

static void task_copy(DoorTaskRecord *out, const DoorTaskRecord *record) {
    out->id = record->id;
    out->source = record->source;
    out->outcome = record->outcome;
    out->exit_status = record->exit_status;
}

void door_task_record(DoorTaskSource source, DoorTaskOutcome outcome, uint32_t exit_status) {
    records[next].id = ++sequence;
    records[next].source = source;
    if (source == DOOR_TASK_BOOT_PROBE) {
        if (outcome != DOOR_TASK_BOOT_VERIFIED) outcome = DOOR_TASK_UNCONFIRMED;
    } else if (outcome < DOOR_TASK_EXITED || outcome > DOOR_TASK_CLEANUP_UNVERIFIED) {
        outcome = DOOR_TASK_UNCONFIRMED;
    }
    records[next].outcome = outcome;
    records[next].exit_status = outcome == DOOR_TASK_EXITED ? exit_status : 0;
    if (source == DOOR_TASK_BOOT_PROBE) task_copy(&boot_probe, &records[next]);
    next = (next + 1) % DOOR_TASK_JOURNAL_LIMIT;
    if (count < DOOR_TASK_JOURNAL_LIMIT) ++count;
}

unsigned door_task_count(void) { return count; }

int door_task_get(unsigned index, DoorTaskRecord *out) {
    if (!out || index >= count) return 0;
    const DoorTaskRecord *record = &records[(next + DOOR_TASK_JOURNAL_LIMIT - count + index) % DOOR_TASK_JOURNAL_LIMIT];
    task_copy(out, record);
    return 1;
}

int door_task_get_boot_probe(DoorTaskRecord *out) {
    if (!out || !boot_probe.id) return 0;
    task_copy(out, &boot_probe);
    return 1;
}
