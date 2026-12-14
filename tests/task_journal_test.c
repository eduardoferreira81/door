#include "../src/task_journal.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    DoorTaskRecord entry = {0};
    assert(door_task_count() == 0);
    assert(!door_task_get(0, &entry));
    assert(!door_task_get_boot_probe(&entry));
    assert(!door_task_get_boot_probe(NULL));

    door_task_record(DOOR_TASK_NATIVE_LAB, DOOR_TASK_BOOT_VERIFIED, 25);
    assert(!door_task_get_boot_probe(&entry));
    assert(door_task_get(0, &entry));
    assert(entry.outcome == DOOR_TASK_UNCONFIRMED && entry.exit_status == 0);
    door_task_record(DOOR_TASK_BOOT_PROBE, DOOR_TASK_BOOT_VERIFIED, 7);
    assert(door_task_get(1, &entry));
    assert(entry.id == 2 && entry.source == DOOR_TASK_BOOT_PROBE);
    assert(entry.outcome == DOOR_TASK_BOOT_VERIFIED && entry.exit_status == 0);

    const DoorTaskOutcome outcomes[] = {
        DOOR_TASK_EXITED, DOOR_TASK_FAULTED, DOOR_TASK_TIMED_OUT, DOOR_TASK_YIELDED,
        DOOR_TASK_CLEANUP_UNVERIFIED, (DoorTaskOutcome)100
    };
    for (unsigned i = 0; i < 3 * DOOR_TASK_JOURNAL_LIMIT; ++i) {
        door_task_record(i % 2 ? DOOR_TASK_PE_LAB : DOOR_TASK_NATIVE_LAB, outcomes[i % 6], i + 100);
    }

    assert(door_task_count() == DOOR_TASK_JOURNAL_LIMIT);
    for (unsigned i = 0; i < DOOR_TASK_JOURNAL_LIMIT; ++i) {
        const unsigned j = 2 * DOOR_TASK_JOURNAL_LIMIT + i;
        assert(door_task_get(i, &entry));
        assert(entry.id == j + 3);
        assert(entry.source == (j % 2 ? DOOR_TASK_PE_LAB : DOOR_TASK_NATIVE_LAB));
        const DoorTaskOutcome expected = j % 6 == 5 ? DOOR_TASK_UNCONFIRMED : outcomes[j % 6];
        assert(entry.outcome == expected);
        assert(entry.exit_status == (expected == DOOR_TASK_EXITED ? j + 100 : 0));
    }
    assert(!door_task_get(DOOR_TASK_JOURNAL_LIMIT, &entry));
    assert(!door_task_get(0, NULL));
    assert(door_task_get_boot_probe(&entry));
    assert(entry.id == 2 && entry.source == DOOR_TASK_BOOT_PROBE);
    assert(entry.outcome == DOOR_TASK_BOOT_VERIFIED && entry.exit_status == 0);
    entry.id = 500; /* No caller receives a writable reference to session evidence. */
    assert(door_task_get_boot_probe(&entry) && entry.id == 2);
    puts("Bounded task journal and boot evidence verified.");
    return 0;
}
