#include "../src/task_journal.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    DoorTaskRecord entry = {0};
    assert(door_task_count() == 0);
    assert(!door_task_get(0, &entry));
    assert(!door_task_get_boot_probe(&entry));
    assert(!door_task_get_boot_probe(NULL));

    door_task_record(DOOR_TASK_NATIVE_LAB, 7, 25);
    assert(!door_task_get_boot_probe(&entry));
    door_task_record(DOOR_TASK_BOOT_PROBE, 1, 0);
    assert(door_task_get(1, &entry));
    assert(entry.id == 2 && entry.source == DOOR_TASK_BOOT_PROBE);
    assert(entry.result == 1 && entry.exit_status == 0);

    for (unsigned i = 0; i < 3 * DOOR_TASK_JOURNAL_LIMIT; ++i) {
        door_task_record(i % 2 ? DOOR_TASK_PE_LAB : DOOR_TASK_NATIVE_LAB, i, i + 100);
    }

    assert(door_task_count() == DOOR_TASK_JOURNAL_LIMIT);
    for (unsigned i = 0; i < DOOR_TASK_JOURNAL_LIMIT; ++i) {
        const unsigned j = 2 * DOOR_TASK_JOURNAL_LIMIT + i;
        assert(door_task_get(i, &entry));
        assert(entry.id == j + 3);
        assert(entry.source == (j % 2 ? DOOR_TASK_PE_LAB : DOOR_TASK_NATIVE_LAB));
        assert(entry.result == j && entry.exit_status == j + 100);
    }
    assert(!door_task_get(DOOR_TASK_JOURNAL_LIMIT, &entry));
    assert(!door_task_get(0, NULL));
    assert(door_task_get_boot_probe(&entry));
    assert(entry.id == 2 && entry.source == DOOR_TASK_BOOT_PROBE);
    assert(entry.result == 1 && entry.exit_status == 0);
    entry.id = 500; /* No caller receives a writable reference to session evidence. */
    assert(door_task_get_boot_probe(&entry) && entry.id == 2);
    puts("Bounded task journal and boot evidence verified.");
    return 0;
}
