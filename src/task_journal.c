#include "task_journal.h"

static DoorTaskRecord records[DOOR_TASK_JOURNAL_LIMIT];
static unsigned next, count;
static uint64_t sequence, active_id;
static DoorTaskSource active_source;
static DoorTaskRecord boot_probe;

static void task_copy(DoorTaskRecord *out, const DoorTaskRecord *record) {
    out->id = record->id;
    out->source = record->source;
    out->outcome = record->outcome;
    out->exit_status = record->exit_status;
    out->cleanup_verified = record->cleanup_verified;
    out->prepared_pages = record->prepared_pages;
}

uint64_t door_task_begin(DoorTaskSource source) {
    if (active_id || sequence == UINT64_MAX ||
        (source != DOOR_TASK_BOOT_PROBE && source != DOOR_TASK_NATIVE_LAB && source != DOOR_TASK_PE_LAB) ||
        (source == DOOR_TASK_BOOT_PROBE && boot_probe.id)) return 0;
    active_source = source;
    active_id = ++sequence;
    return active_id;
}

int door_task_finish(uint64_t id, DoorTaskOutcome outcome, uint32_t exit_status,
                     bool cleanup_verified, unsigned prepared_pages) {
    if (!id || id != active_id) return 0;
    const DoorTaskSource source = active_source;
    records[next].id = id;
    records[next].source = source;
    if (source == DOOR_TASK_BOOT_PROBE) {
        if (outcome != DOOR_TASK_BOOT_VERIFIED || !cleanup_verified) outcome = DOOR_TASK_UNCONFIRMED;
    } else if (outcome < DOOR_TASK_EXITED || outcome > DOOR_TASK_YIELDED) {
        outcome = DOOR_TASK_UNCONFIRMED;
    }
    records[next].outcome = outcome;
    records[next].exit_status = outcome == DOOR_TASK_EXITED ? exit_status : 0;
    records[next].cleanup_verified = cleanup_verified;
    records[next].prepared_pages = source == DOOR_TASK_BOOT_PROBE ? 0 : prepared_pages;
    if (source == DOOR_TASK_BOOT_PROBE) task_copy(&boot_probe, &records[next]);
    next = (next + 1) % DOOR_TASK_JOURNAL_LIMIT;
    if (count < DOOR_TASK_JOURNAL_LIMIT) ++count;
    active_id = 0;
    return 1;
}

int door_task_snapshot(DoorTaskSnapshot *out) {
    if (!out) return 0;
    out->count = count;
    task_copy(&out->boot, &boot_probe);
    const unsigned oldest = (next + DOOR_TASK_JOURNAL_LIMIT - count) % DOOR_TASK_JOURNAL_LIMIT;
    for (unsigned i = 0; i < count; ++i)
        task_copy(&out->recent[i], &records[(oldest + i) % DOOR_TASK_JOURNAL_LIMIT]);
    return 1;
}

unsigned door_task_history_index(const DoorTaskSnapshot *snapshot, uint64_t selected_id) {
    if (!snapshot->count) return 0;
    if (selected_id) {
        for (unsigned i = 0; i < snapshot->count; ++i)
            if (snapshot->recent[i].id >= selected_id) return i;
    }
    return snapshot->count - 1;
}
