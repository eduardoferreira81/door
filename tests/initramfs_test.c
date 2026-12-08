#include "../src/initramfs.h"
#include <assert.h>
#include <string.h>

int main(void) {
    unsigned char archive[] = {
        'D','O','O','R','F','S','1',0, 2,0,0,0,
        1,0, 3,0,0,0, 'a','o','n','e',
        1,0, 3,0,0,0, 'b','t','w','o'
    };
    DoorArchive db = {archive, sizeof archive};
    DoorBootFile file;
    assert(door_archive_valid(db));
    assert(door_archive_at(db, 0, &file));
    assert(strcmp(file.name, "a") == 0 && file.size == 3 && memcmp(file.data, "one", 3) == 0);
    assert(!door_archive_at(db, 2, &file));
    assert(!door_archive_find(db, "", &file));
    assert(!door_archive_find(db, "ax", &file));
    assert(door_archive_find(db, "b", &file));
    assert(file.size == 3 && memcmp(file.data, "two", 3) == 0);
    archive[28] = 'a'; /* duplicate name */
    assert(!door_archive_valid(db));
    archive[28] = '/'; /* paths are not supported */
    assert(!door_archive_valid(db));
    archive[28] = 'b';
    for (size_t partial = 0; partial < sizeof archive; ++partial) {
        DoorArchive truncated = {archive, partial};
        assert(!door_archive_valid(truncated));
        assert(!door_archive_find(truncated, "a", &file));
    }
    return 0;
}
