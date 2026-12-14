#include "task_journal.h"

static DoorTaskRecord records[DOOR_TASK_JOURNAL_LIMIT];
static unsigned next, count;
static uint64_t sequence;

void door_task_record(DoorTaskSource source, unsigned result, uint32_t exit_status) {
    records[next].id = ++sequence;
    records[next].source = source;
    records[next].result = result;
    records[next].exit_status = exit_status;
    next = (next + 1) % DOOR_TASK_JOURNAL_LIMIT;
    if (count < DOOR_TASK_JOURNAL_LIMIT) ++count;
}

unsigned door_task_count(void) { return count; }

int door_task_get(unsigned index, DoorTaskRecord *out) {
    if (!out || index >= count) return 0;
    const DoorTaskRecord *record = &records[(next + DOOR_TASK_JOURNAL_LIMIT - count + index) % DOOR_TASK_JOURNAL_LIMIT];
    out->id = record->id;
    out->source = record->source;
    out->result = record->result;
    out->exit_status = record->exit_status;
    return 1;
}
