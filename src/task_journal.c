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

static void export_char(char *out, size_t *len, char ch) {
    if (out) out[*len] = ch;
    ++*len;
}

static void export_text(char *out, size_t *len, const char *s) {
    while (*s) export_char(out, len, *s++);
}

static void export_number(char *out, size_t *len, uint64_t value) {
    char digits[20];
    unsigned used = 0;
    do {
        digits[used++] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    while (used) export_char(out, len, digits[--used]);
}

static const char *export_outcome(DoorTaskOutcome outcome) {
    switch (outcome) {
    case DOOR_TASK_EXITED: return "exit";
    case DOOR_TASK_FAULTED: return "fault";
    case DOOR_TASK_TIMED_OUT: return "timeout";
    case DOOR_TASK_YIELDED: return "yield";
    case DOOR_TASK_UNCONFIRMED: return "unknown";
    default: return NULL;
    }
}

static size_t export_snapshot(const DoorTaskSnapshot *snapshot, char *out) {
    size_t len = 0;
    uint64_t previous = 0;
    export_text(out, &len, "DOOR_TASKS_V1\n");
    if (snapshot->boot.id) {
        if (snapshot->boot.source != DOOR_TASK_BOOT_PROBE ||
            (snapshot->boot.outcome != DOOR_TASK_BOOT_VERIFIED &&
             snapshot->boot.outcome != DOOR_TASK_UNCONFIRMED)) return 0;
        export_text(out, &len, snapshot->boot.outcome == DOOR_TASK_BOOT_VERIFIED ?
                    "boot=verified id=" : "boot=unconfirmed id=");
        export_number(out, &len, snapshot->boot.id);
        export_char(out, &len, '\n');
    }
    for (unsigned i = 0; i < snapshot->count; ++i) {
        const DoorTaskRecord *record = &snapshot->recent[i];
        if (record->id <= previous) return 0;
        previous = record->id;
        if (record->source == DOOR_TASK_BOOT_PROBE) {
            if (record->id != snapshot->boot.id ||
                record->outcome != snapshot->boot.outcome) return 0;
            continue;
        }
        if (record->id == snapshot->boot.id ||
            (record->source != DOOR_TASK_NATIVE_LAB && record->source != DOOR_TASK_PE_LAB)) return 0;
        const char *outcome = export_outcome(record->outcome);
        if (!outcome) return 0;
        export_text(out, &len, "task id=");
        export_number(out, &len, record->id);
        export_text(out, &len, record->source == DOOR_TASK_NATIVE_LAB ? " scope=native " : " scope=pe-lab ");
        export_text(out, &len, outcome);
        if (record->outcome == DOOR_TASK_EXITED) {
            export_text(out, &len, " status=");
            export_number(out, &len, record->exit_status);
        }
        export_text(out, &len, " launch-pages=");
        if (record->prepared_pages) export_number(out, &len, record->prepared_pages);
        else export_text(out, &len, "unknown");
        export_text(out, &len, record->cleanup_verified ? " cleanup=verified\n" : " cleanup=unconfirmed\n");
    }
    return len;
}

size_t door_task_export_v1(const DoorTaskSnapshot *snapshot, char *out, size_t capacity) {
    if (!snapshot || !out || snapshot->count > DOOR_TASK_JOURNAL_LIMIT) return 0;
    /* Preflight both size and validity, with no writes. The API accepts a
     * detached copy that stays immutable during both passes. */
    size_t len = export_snapshot(snapshot, NULL);
    if (!len || len >= capacity) return 0;
    (void)export_snapshot(snapshot, out);
    out[len] = '\0';
    return len;
}
