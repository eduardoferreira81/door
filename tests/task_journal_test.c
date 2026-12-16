#include "../src/task_journal.h"
#include <assert.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static void check_full_width_export(void) {
    /* Exercise the console's 1 KiB budget at the decimal limits of V1. */
    DoorTaskSnapshot widest = { .count = DOOR_TASK_JOURNAL_LIMIT };
    widest.boot = (DoorTaskRecord){ .id = UINT64_MAX - DOOR_TASK_JOURNAL_LIMIT,
        .source = DOOR_TASK_BOOT_PROBE, .outcome = DOOR_TASK_UNCONFIRMED };
    for (unsigned i = 0; i < widest.count; ++i) {
        widest.recent[i] = (DoorTaskRecord){ .id = widest.boot.id + 1 + i,
            .source = DOOR_TASK_NATIVE_LAB, .outcome = DOOR_TASK_EXITED,
            .exit_status = UINT32_MAX, .prepared_pages = UINT_MAX };
    }
    char out[1024], expected[1024];
    int n = snprintf(expected, sizeof expected, "DOOR_TASKS_V1\nboot=unconfirmed id=%" PRIu64 "\n",
                     widest.boot.id);
    assert(n > 0 && (size_t)n < sizeof expected);
    size_t length = (size_t)n;
    for (unsigned i = 0; i < widest.count; ++i) {
        n = snprintf(expected + length, sizeof expected - length,
                     "task id=%" PRIu64 " scope=native exit status=%" PRIu32
                     " launch-pages=%u cleanup=unconfirmed\n",
                     widest.recent[i].id, UINT32_MAX, UINT_MAX);
        assert(n > 0 && (size_t)n < sizeof expected - length);
        length += (size_t)n;
    }
    memset(out, '!', sizeof out);
    assert(!door_task_export_v1(&widest, out, length));
    for (size_t i = 0; i < sizeof out; ++i) assert(out[i] == '!');
    assert(door_task_export_v1(&widest, out, length + 1) == length);
    assert(!memcmp(out, expected, length + 1) && out[length + 1] == '!');
}

int main(void) {
    check_full_width_export();
    DoorTaskSnapshot entry, before;
    assert(!door_task_snapshot(NULL));
    assert(door_task_snapshot(&entry));
    assert(entry.count == 0 && entry.boot.id == 0);

    assert(!door_task_begin((DoorTaskSource)99));
    const uint64_t first = door_task_begin(DOOR_TASK_NATIVE_LAB);
    assert(first == 1 && !door_task_begin(DOOR_TASK_PE_LAB));
    assert(!door_task_finish(first + 1, DOOR_TASK_EXITED, 99, true, 0));
    assert(!door_task_finish(0, DOOR_TASK_EXITED, 99, true, 0));
    assert(door_task_snapshot(&entry) && entry.count == 0);
    assert(door_task_finish(first, DOOR_TASK_BOOT_VERIFIED, 25, false, 0));
    assert(!door_task_finish(first, DOOR_TASK_EXITED, 99, true, 0));
    assert(door_task_snapshot(&entry));
    assert(entry.count == 1 && entry.boot.id == 0);
    assert(entry.recent[0].outcome == DOOR_TASK_UNCONFIRMED && entry.recent[0].exit_status == 0 &&
           !entry.recent[0].cleanup_verified);
    const uint64_t boot = door_task_begin(DOOR_TASK_BOOT_PROBE);
    assert(boot == 2 && !door_task_finish(first, DOOR_TASK_EXITED, 99, true, 0));
    assert(door_task_finish(boot, DOOR_TASK_BOOT_VERIFIED, 7, true, 99));
    assert(!door_task_begin(DOOR_TASK_BOOT_PROBE));
    assert(door_task_snapshot(&before));
    assert(before.count == 2 && before.boot.id == 2);
    assert(before.recent[1].id == 2 && before.recent[1].source == DOOR_TASK_BOOT_PROBE);
    assert(before.recent[1].outcome == DOOR_TASK_BOOT_VERIFIED && before.recent[1].exit_status == 0);

    const DoorTaskOutcome outcomes[] = {
        DOOR_TASK_EXITED, DOOR_TASK_FAULTED, DOOR_TASK_TIMED_OUT, DOOR_TASK_YIELDED,
        DOOR_TASK_FAULTED, (DoorTaskOutcome)100
    };
    for (unsigned i = 0; i < 3 * DOOR_TASK_JOURNAL_LIMIT; ++i) {
        const uint64_t id = door_task_begin(i % 2 ? DOOR_TASK_PE_LAB : DOOR_TASK_NATIVE_LAB);
        assert(id == i + 3);
        assert(door_task_finish(id, outcomes[i % 6], i + 100, i % 3 != 0, i + 6));
    }

    assert(door_task_snapshot(&entry));
    assert(entry.count == DOOR_TASK_JOURNAL_LIMIT);
    for (unsigned i = 0; i < entry.count; ++i) {
        const unsigned j = 2 * DOOR_TASK_JOURNAL_LIMIT + i;
        const DoorTaskRecord record = entry.recent[i];
        assert(record.id == j + 3);
        assert(record.source == (j % 2 ? DOOR_TASK_PE_LAB : DOOR_TASK_NATIVE_LAB));
        const DoorTaskOutcome expected = j % 6 == 5 ? DOOR_TASK_UNCONFIRMED : outcomes[j % 6];
        assert(record.outcome == expected);
        assert(record.prepared_pages == j + 6);
        assert(record.cleanup_verified == (j % 3 != 0));
        assert(record.exit_status == (expected == DOOR_TASK_EXITED ? j + 100 : 0));
    }
    assert(entry.boot.id == 2 && entry.boot.source == DOOR_TASK_BOOT_PROBE);
    assert(entry.boot.outcome == DOOR_TASK_BOOT_VERIFIED && entry.boot.exit_status == 0 && entry.boot.prepared_pages == 0);
    assert(before.count == 2 && before.recent[0].id == 1 && before.recent[1].id == 2);
    entry.boot.id = entry.recent[0].id = 500;
    assert(door_task_snapshot(&entry) && entry.boot.id == 2 && entry.recent[0].id == 19);
    assert(door_task_history_index(&entry, 1) == 0);
    assert(entry.recent[door_task_history_index(&entry, 21)].id == 21);
    assert(entry.recent[door_task_history_index(&entry, 0)].id == 26);
    assert(entry.recent[door_task_history_index(&entry, UINT64_MAX)].id == 26);
    DoorTaskSnapshot detached;
    assert(door_task_snapshot(&detached) && detached.count == DOOR_TASK_JOURNAL_LIMIT);
    char captured[1024], after_rotation[1024];
    const size_t captured_size = door_task_export_v1(&detached, captured, sizeof captured);
    assert(captured_size > 0 && captured_size == strlen(captured));
    assert(strstr(captured, "\ntask id=19 ") && strstr(captured, "\ntask id=26 "));
    const uint64_t added = door_task_begin(DOOR_TASK_NATIVE_LAB);
    assert(added == 27 && door_task_finish(added, DOOR_TASK_EXITED, 0, true, 0));
    assert(door_task_snapshot(&entry));
    assert(entry.recent[door_task_history_index(&entry, 19)].id == 20);
    assert(entry.recent[door_task_history_index(&entry, 21)].id == 21);
    const DoorTaskSnapshot empty = {0};
    assert(door_task_history_index(&empty, 21) == 0);
    char report[1024], exact[1024];
    size_t size = door_task_export_v1(&entry, report, sizeof report);
    assert(size > 0 && strlen(report) == size);
    assert(strstr(report, "DOOR_TASKS_V1\nboot=verified id=2\n") == report);
    assert(strstr(report, "task id=20 scope=pe-lab unknown launch-pages=23 cleanup=verified\n"));
    assert(strstr(report, "task id=27 scope=native exit status=0 launch-pages=unknown cleanup=verified\n"));
    assert(door_task_export_v1(&detached, after_rotation, sizeof after_rotation) == captured_size);
    assert(memcmp(captured, after_rotation, captured_size + 1) == 0);
    assert(!strstr(after_rotation, "\ntask id=27 "));
    assert(!strstr(report, "task id=19") && !strstr(report, "task id=2 "));
    assert(door_task_export_v1(&entry, exact, size + 1) == size);
    assert(strcmp(exact, report) == 0);
    memset(exact, '!', sizeof exact);
    assert(!door_task_export_v1(&entry, exact, size));
    for (size_t i = 0; i < sizeof exact; ++i) assert(exact[i] == '!');
    DoorTaskSnapshot invalid = entry;
    invalid.recent[1].id = invalid.recent[0].id;
    assert(!door_task_export_v1(&invalid, exact, sizeof exact) && exact[0] == '!');
    invalid.count = DOOR_TASK_JOURNAL_LIMIT + 1;
    assert(!door_task_export_v1(&invalid, exact, sizeof exact));
    assert(door_task_export_v1(&empty, exact, sizeof exact) && strcmp(exact, "DOOR_TASKS_V1\n") == 0);
    assert(door_task_export_v1(&before, exact, sizeof exact) &&
           strcmp(exact, "DOOR_TASKS_V1\nboot=verified id=2\n"
                  "task id=1 scope=native unknown launch-pages=unknown cleanup=unconfirmed\n") == 0);
    DoorTaskSnapshot uncertain = before;
    uncertain.boot.outcome = uncertain.recent[1].outcome = DOOR_TASK_UNCONFIRMED;
    assert(door_task_export_v1(&uncertain, exact, sizeof exact) &&
           strcmp(exact, "DOOR_TASKS_V1\nboot=unconfirmed id=2\n"
                  "task id=1 scope=native unknown launch-pages=unknown cleanup=unconfirmed\n") == 0);
    uncertain.recent[1].outcome = DOOR_TASK_BOOT_VERIFIED;
    assert(!door_task_export_v1(&uncertain, exact, sizeof exact));
    puts("Bounded task journal snapshots and boot evidence verified.");
    return 0;
}
