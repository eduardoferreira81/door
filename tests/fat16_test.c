#include "../src/fat16.h"
#include <assert.h>
#include <string.h>

enum { ROOT = 17, DATA = 18, SECTORS = 4112 };
static unsigned char bpb[512], fat[512], root[512], first[512], last[512], subdir[512], output[4096];
static unsigned char sub_tail[512];
static uint32_t unreadable = UINT32_MAX;
static unsigned root_reads, failed_reads;
static bool long_directory;

static void put16(unsigned char *p, uint16_t x) {
    p[0] = (unsigned char)x;
    p[1] = (unsigned char)(x >> 8);
}

static bool read_sector(void *ctx, uint32_t lba, unsigned char *out) {
    (void)ctx;
    if (lba == unreadable) {
        /* Model a block transport that modifies its destination before failure. */
        memset(out, 0xdd, 512);
        ++failed_reads;
        return false;
    }
    if (lba >= SECTORS) return false;
    const unsigned char *in = NULL;
    switch (lba) {
    case 0: in = bpb; break;
    case 1: in = fat; break;
    case ROOT: ++root_reads; in = root; break;
    case DATA: in = first; break;
    case DATA + 3: in = last; break;
    case DATA + 4: in = subdir; break;
    case DATA + 5: in = sub_tail; break;
    }
    if (long_directory && lba >= DATA + 4 && lba <= DATA + 68) memset(out, 0xe5, 512);
    else if (in) memcpy(out, in, 512);
    else memset(out, 0, 512);
    return true;
}

static void list(void *ctx, const char *name, bool directory) {
    unsigned *count = ctx;
    static const char *const names[] = {"HELLO.TXT", "EMPTY.TXT", "FOLDER"};
    assert(*count < 3 && directory == (*count == 2));
    assert(!strcmp(name, names[*count]));
    ++*count;
}

static void list_subdir(void *ctx, const char *name, bool directory) {
    unsigned *count = ctx;
    assert(!directory && !strcmp(name, "NESTED.TXT"));
    ++*count;
}

static void check_directory_iterator(const DoorFat16 *fs) {
    DoorFatDirectory one, two;
    DoorFatDirEntry entry = {0};
    const unsigned before = root_reads;
    assert(door_fat_directory_open(fs, NULL, &one) == DOOR_FAT_OK);
    assert(root_reads == before); /* Root opens lazily. */
    unreadable = DATA; /* Returning metadata never reads file data. */
    assert(door_fat_directory_next(&one, &entry) == DOOR_FAT_OK);
    assert(!strcmp(entry.name, "HELLO.TXT") && entry.meta.size == 515);
    assert(entry.meta.created_fraction == 71 && entry.meta.modified_date == 0x5b8c);
    assert(entry.file_id == (uint64_t)ROOT * 16);

    assert(door_fat_directory_open(fs, "", &two) == DOOR_FAT_OK);
    assert(door_fat_directory_next(&two, &entry) == DOOR_FAT_OK);
    assert(!strcmp(entry.name, "HELLO.TXT"));
    assert(door_fat_directory_next(&one, &entry) == DOOR_FAT_OK);
    assert(!strcmp(entry.name, "EMPTY.TXT") && entry.meta.size == 0);
    assert(entry.file_id == (uint64_t)ROOT * 16 + 3);
    assert(door_fat_directory_next(&one, &entry) == DOOR_FAT_OK);
    assert(!strcmp(entry.name, "FOLDER") && entry.meta.attributes == DOOR_FAT_ATTR_DIRECTORY);
    assert(door_fat_directory_next(&one, &entry) == DOOR_FAT_MISSING);
    assert(door_fat_directory_next(&one, &entry) == DOOR_FAT_MISSING);
    assert(!strcmp(entry.name, "FOLDER"));
    assert(root_reads == before + 2); /* One disk read per cursor, not per entry. */
    unreadable = UINT32_MAX;

    assert(door_fat_directory_open(fs, "HELLO.TXT", &one) == DOOR_FAT_NOT_DIR);
    assert(door_fat_directory_next(&one, &entry) == DOOR_FAT_FORMAT);
    assert(door_fat_directory_open(fs, "FOLDER/..", &one) == DOOR_FAT_NAME);

    /* Full first sector, another cluster and an explicit end marker. */
    memset(subdir + 96, 0xe5, sizeof subdir - 96);
    memcpy(sub_tail, "NEXT    BIN", 11);
    put16(fat + 12, 7);
    put16(fat + 14, 0xffff);
    assert(door_fat_directory_open(fs, "folder", &one) == DOOR_FAT_OK);
    assert(door_fat_directory_next(&one, &entry) == DOOR_FAT_OK);
    assert(!strcmp(entry.name, "NESTED.TXT") && entry.meta.size == 3);
    assert(door_fat_directory_next(&one, &entry) == DOOR_FAT_OK);
    assert(!strcmp(entry.name, "NEXT.BIN") && entry.file_id == (uint64_t)(DATA + 5) * 16);
    assert(door_fat_directory_next(&one, &entry) == DOOR_FAT_MISSING);

    assert(door_fat_directory_open(fs, "FOLDER", &one) == DOOR_FAT_OK);
    assert(door_fat_directory_next(&one, &entry) == DOOR_FAT_OK);
    unreadable = DATA + 5;
    assert(door_fat_directory_next(&one, &entry) == DOOR_FAT_IO);
    unreadable = UINT32_MAX;
    assert(door_fat_directory_next(&one, &entry) == DOOR_FAT_IO);
    assert(!strcmp(entry.name, "NESTED.TXT"));

    put16(fat + 12, 6);
    assert(door_fat_directory_open(fs, "FOLDER", &one) == DOOR_FAT_OK);
    assert(door_fat_directory_next(&one, &entry) == DOOR_FAT_OK);
    assert(door_fat_directory_next(&one, &entry) == DOOR_FAT_FORMAT);
    assert(!strcmp(entry.name, "NESTED.TXT"));

    long_directory = true;
    for (unsigned i = 6; i < 70; ++i) put16(fat + i * 2, (uint16_t)(i + 1));
    put16(fat + 70 * 2, 0xffff);
    assert(door_fat_directory_open(fs, "FOLDER", &one) == DOOR_FAT_OK);
    assert(door_fat_directory_next(&one, &entry) == DOOR_FAT_TOO_BIG);
    assert(door_fat_directory_next(&one, &entry) == DOOR_FAT_TOO_BIG);
    assert(!strcmp(entry.name, "NESTED.TXT"));
    long_directory = false;

    put16(fat + 12, 0xffff);
    memset(subdir + 96, 0, sizeof subdir - 96);
    put16(subdir + 64 + 26, 1); /* Directory entry refers to an invalid file cluster. */
    assert(door_fat_directory_open(fs, "FOLDER", &one) == DOOR_FAT_OK);
    assert(door_fat_directory_next(&one, &entry) == DOOR_FAT_FORMAT);
    put16(subdir + 64 + 26, 5);
}

static void check_short_search(const DoorFat16 *fs) {
    DoorFatSearch a, b;
    DoorFatDirEntry item;
    assert(door_fat_search_open(fs, "*.tXt", &a) == DOOR_FAT_OK);
    assert(door_fat_search_next(&a, &item) == DOOR_FAT_OK && !strcmp(item.name, "HELLO.TXT"));
    assert(door_fat_search_open(fs, "FoLdEr/n?st*.t?t", &b) == DOOR_FAT_OK);
    assert(door_fat_search_next(&b, &item) == DOOR_FAT_OK && !strcmp(item.name, "NESTED.TXT"));
    assert(item.meta.size == 3);
    assert(door_fat_search_next(&a, &item) == DOOR_FAT_OK && !strcmp(item.name, "EMPTY.TXT"));
    assert(door_fat_search_next(&a, &item) == DOOR_FAT_MISSING);
    assert(!strcmp(item.name, "EMPTY.TXT"));
    assert(door_fat_search_next(&b, &item) == DOOR_FAT_MISSING);

    assert(door_fat_search_open(fs, "*.*", &a) == DOOR_FAT_OK);
    unsigned matched = 0;
    while (door_fat_search_next(&a, &item) == DOOR_FAT_OK) ++matched;
    assert(matched == 3 && !strcmp(item.name, "FOLDER") && !item.name[7]);

    assert(door_fat_search_open(fs, "folder", &a) == DOOR_FAT_OK);
    assert(door_fat_search_next(&a, &item) == DOOR_FAT_OK && !strcmp(item.name, "FOLDER"));
    assert(door_fat_search_next(&a, &item) == DOOR_FAT_MISSING);
    assert(door_fat_search_open(fs, "HELL??TXT", &a) == DOOR_FAT_NAME);
    assert(door_fat_search_open(fs, "HELLO?TX", &a) == DOOR_FAT_OK);
    assert(door_fat_search_next(&a, &item) == DOOR_FAT_MISSING);
    assert(door_fat_search_open(fs, "FOLDER/../*", &a) == DOOR_FAT_NAME);
    assert(door_fat_search_open(fs, "F*/NESTED.TXT", &a) == DOOR_FAT_NAME);
    assert(door_fat_search_open(fs, "FOLDER/", &a) == DOOR_FAT_NAME);
    assert(door_fat_search_open(fs, "/FOLDER/*", &a) == DOOR_FAT_NAME);
    assert(door_fat_search_open(fs, "HELLO.TXT/*", &a) == DOOR_FAT_NOT_DIR);
    assert(door_fat_search_next(&a, &item) == DOOR_FAT_FORMAT);
}

int main(void) {
    bpb[0] = 0xeb; bpb[2] = 0x90;
    put16(bpb + 11, 512);
    bpb[13] = 1; bpb[16] = 1;
    put16(bpb + 14, 1);
    put16(bpb + 17, 16);
    put16(bpb + 19, SECTORS);
    put16(bpb + 22, 16);
    bpb[38] = 0x29;
    put16(bpb + 39, 0xace0);
    put16(bpb + 41, 0x2468);
    put16(bpb + 510, 0xaa55);
    memcpy(root, "HELLO   TXT", 11);
    root[11] = DOOR_FAT_ATTR_ARCHIVE | DOOR_FAT_ATTR_READONLY;
    root[13] = 71;
    put16(root + 14, 0x4832);
    put16(root + 16, 0x5b8a);
    put16(root + 18, 0x5b90);
    put16(root + 22, 0x6127);
    put16(root + 24, 0x5b8c);
    put16(root + 26, 2);
    put16(root + 28, 515);
    root[32] = 0xe5;
    memcpy(root + 64, "IGNORED TXT", 11); root[64 + 11] = 0x0f;
    memcpy(root + 96, "EMPTY   TXT", 11);
    memcpy(root + 128, "FOLDER     ", 11); root[128 + 11] = 0x10;
    put16(root + 128 + 26, 6);
    memcpy(subdir, ".          ", 11); subdir[11] = 0x10;
    memcpy(subdir + 32, "..         ", 11); subdir[32 + 11] = 0x10;
    memcpy(subdir + 64, "NESTED  TXT", 11);
    put16(subdir + 64 + 26, 5);
    put16(subdir + 64 + 28, 3);
    put16(fat + 12, 0xffff);
    put16(fat + 4, 5);
    put16(fat + 10, 0xffff);
    memset(first, 'A', sizeof first);
    memcpy(last, "B!\n", 3);
    DoorFat16 fs;
    size_t size = 123;
    unsigned count = 0;
    assert(door_fat_mount(&fs, read_sector, NULL) == DOOR_FAT_OK);
    assert(fs.serial == 0x2468ace0u);
    assert(door_fat_list(&fs, NULL, list, &count) == DOOR_FAT_OK && count == 3);
    check_directory_iterator(&fs);
    check_short_search(&fs);
    DoorFatMeta meta;
    assert(door_fat_stat(&fs, NULL, &meta) == DOOR_FAT_OK);
    assert(meta.attributes == DOOR_FAT_ATTR_DIRECTORY && !meta.size && !meta.modified_date);
    assert(door_fat_stat(&fs, "FoLdEr", &meta) == DOOR_FAT_OK);
    assert(meta.attributes == DOOR_FAT_ATTR_DIRECTORY && !meta.size);
    assert(door_fat_stat(&fs, "FOLDER/nested.txt", &meta) == DOOR_FAT_OK && meta.size == 3);
    assert(door_fat_stat(&fs, "EMPTY.TXT", &meta) == DOOR_FAT_OK && !meta.size && !meta.attributes);
    unreadable = DATA;
    assert(door_fat_stat(&fs, "hello.txt", &meta) == DOOR_FAT_OK && meta.size == 515);
    assert(meta.attributes == (DOOR_FAT_ATTR_ARCHIVE | DOOR_FAT_ATTR_READONLY));
    assert(meta.created_fraction == 71 && meta.created_time == 0x4832 && meta.created_date == 0x5b8a);
    assert(meta.accessed_date == 0x5b90 && meta.modified_time == 0x6127 && meta.modified_date == 0x5b8c);
    assert(door_fat_stat(&fs, "MISSING.TXT", &meta) == DOOR_FAT_MISSING && meta.size == 515);
    assert(door_fat_stat(&fs, "HELLO.TXT/FILE.TXT", &meta) == DOOR_FAT_NOT_DIR && meta.size == 515);
    assert(door_fat_stat(&fs, "FOLDER/../FILE.TXT", &meta) == DOOR_FAT_NAME && meta.size == 515);
    put16(root + 26, 1);
    assert(door_fat_stat(&fs, "hello.txt", &meta) == DOOR_FAT_FORMAT && meta.size == 515);
    put16(root + 26, 2);
    unreadable = ROOT;
    assert(door_fat_stat(&fs, "hello.txt", &meta) == DOOR_FAT_IO && meta.size == 515);
    unreadable = UINT32_MAX;
    assert(door_fat_read(&fs, "hello.txt", output, sizeof output, &size) == DOOR_FAT_OK);
    assert(size == 515 && !memcmp(output, first, 512) && !memcmp(output + 512, "B!\n", 3));
    assert(door_fat_read(&fs, "EMPTY.TXT", output, sizeof output, &size) == DOOR_FAT_OK && !size);
    assert(door_fat_read(&fs, "MISSING.TXT", output, sizeof output, &size) == DOOR_FAT_MISSING);
    assert(door_fat_read(&fs, "../HELLO.TXT", output, sizeof output, &size) == DOOR_FAT_NAME);
    assert(door_fat_read(&fs, "HELLO.TXT", output, 514, &size) == DOOR_FAT_TOO_BIG);
    count = 0;
    assert(door_fat_list(&fs, "folder", list_subdir, &count) == DOOR_FAT_OK && count == 1);
    assert(door_fat_read(&fs, "folder/nested.txt", output, sizeof output, &size) == DOOR_FAT_OK);
    assert(size == 3 && !memcmp(output, "B!\n", 3));
    assert(door_fat_read(&fs, "FOLDER", output, sizeof output, &size) == DOOR_FAT_IS_DIR);
    assert(door_fat_read(&fs, "FOLDER/../HELLO.TXT", output, sizeof output, &size) == DOOR_FAT_NAME);
    assert(door_fat_list(&fs, "HELLO.TXT", list_subdir, &count) == DOOR_FAT_NOT_DIR);
    assert(door_fat_read(&fs, "HELLO.TXT/NO.TXT", output, sizeof output, &size) == DOOR_FAT_NOT_DIR);
    memset(subdir, 0xe5, sizeof subdir);
    put16(fat + 12, 6);
    assert(door_fat_list(&fs, "FOLDER", list_subdir, &count) == DOOR_FAT_FORMAT);
    uint32_t file_size;
    assert(door_fat_prefix(&fs, "HELLO.TXT", output, 513, &size, &file_size) == DOOR_FAT_OK);
    assert(size == 513 && file_size == 515 && output[512] == 'B');
    put16(root + 28, 8192);
    assert(door_fat_prefix(&fs, "HELLO.TXT", output, 512, &size, &file_size) == DOOR_FAT_OK);
    assert(size == 512 && file_size == 8192 && !memcmp(output, first, 512));
    assert(door_fat_read(&fs, "HELLO.TXT", output, sizeof output, &size) == DOOR_FAT_TOO_BIG);
    put16(root + 28, 515);
    DoorFatFile file;
    assert(door_fat_open(&fs, "hello.txt", &file) == DOOR_FAT_OK && file.size == 515);
    assert(file.file_id == (uint64_t)fs.root * 16);
    const uint64_t first_id = file.file_id;
    assert(door_fat_open(&fs, "EMPTY.TXT", &file) == DOOR_FAT_OK);
    assert(!file.size && file.file_id == first_id + 3);
    assert(door_fat_open(&fs, "HELLO.TXT", &file) == DOOR_FAT_OK);
    assert(file.file_id == first_id);
    uint64_t allocated = 0;
    unreadable = DATA; /* Extents are checked without reading file contents. */
    assert(door_fat_allocation(&file, &allocated) == DOOR_FAT_OK && allocated == 1024);
    unreadable = UINT32_MAX;
    assert(door_fat_read_at(&file, 511, output, 4) == DOOR_FAT_OK);
    assert(!memcmp(output, "AB!\n", 4));
    assert(door_fat_read_at(&file, 0, output, 2) == DOOR_FAT_OK);
    assert(!memcmp(output, "AA", 2));
    assert(door_fat_read_at(&file, 515, output, 1) == DOOR_FAT_FORMAT);
    /* Fail a data-cache refill after copying one byte from the first sector.
     * Explicit retry on this same open file must not return failed-sector data. */
    DoorFatFile independent;
    assert(door_fat_open(&fs, "HELLO.TXT", &independent) == DOOR_FAT_OK);
    assert(door_fat_read_at(&independent, 512, output, 3) == DOOR_FAT_OK);
    const unsigned before_data_failure = failed_reads;
    unreadable = DATA + 3;
    memset(output, 0x69, 6);
    assert(door_fat_read_at(&file, 511, output, 4) == DOOR_FAT_IO);
    assert(failed_reads == before_data_failure + 1 && file.data_tag == UINT32_MAX);
    assert(output[0] == 'A' && output[1] == 0x69 && output[4] == 0x69);
    assert(door_fat_read_at(&independent, 512, output, 3) == DOOR_FAT_OK);
    assert(!memcmp(output, "B!\n", 3)); /* Its already-valid cache remains independent. */
    unreadable = UINT32_MAX;
    assert(door_fat_read_at(&file, 511, output, 4) == DOOR_FAT_OK);
    assert(!memcmp(output, "AB!\n", 4) && output[4] == 0x69);

    /* A failure while downloading a FAT table sector must not grow the index. */
    assert(door_fat_open(&fs, "HELLO.TXT", &file) == DOOR_FAT_OK);
    const unsigned before_table_failure = failed_reads;
    unreadable = fs.fat;
    memset(output, 0x69, 6);
    assert(door_fat_read_at(&file, 511, output, 4) == DOOR_FAT_IO);
    assert(failed_reads == before_table_failure + 1 && file.indexed == 1);
    assert(file.fat_tag == UINT32_MAX && output[0] == 0x69);
    unreadable = UINT32_MAX;
    assert(door_fat_read_at(&file, 511, output, 4) == DOOR_FAT_OK);
    assert(file.indexed == 2 && !memcmp(output, "AB!\n", 4) && output[4] == 0x69);

    put16(root + 30, 17); /* Claim a file larger than the 1 MiB index at 1 sector/cluster. */
    assert(door_fat_open(&fs, "hello.txt", &file) == DOOR_FAT_OK);
    assert(door_fat_read_at(&file, 1024 * 1024, output, 1) == DOOR_FAT_TOO_BIG);
    assert(door_fat_allocation(&file, &allocated) == DOOR_FAT_TOO_BIG && allocated == 1024);
    put16(root + 30, 0);
    const uint16_t invalid[] = {2, 0, 0xfff0, 0xfff7, 0xffff, 6000};
    for (unsigned i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
        put16(fat + 4, invalid[i]);
        assert(door_fat_read(&fs, "HELLO.TXT", output, sizeof output, &size) == DOOR_FAT_FORMAT);
        assert(!size);
        assert(door_fat_open(&fs, "HELLO.TXT", &file) == DOOR_FAT_OK);
        assert(door_fat_allocation(&file, &allocated) == DOOR_FAT_FORMAT && allocated == 1024);
        assert(door_fat_read_at(&file, 512, output, 1) == DOOR_FAT_FORMAT);
    }
    put16(fat + 4, 5);
    unreadable = DATA + 3;
    assert(door_fat_read(&fs, "HELLO.TXT", output, sizeof output, &size) == DOOR_FAT_IO && !size);
    unreadable = SECTORS - 1;
    assert(door_fat_mount(&fs, read_sector, NULL) == DOOR_FAT_IO);
    unreadable = UINT32_MAX;
    put16(bpb + 22, 15);
    assert(door_fat_mount(&fs, read_sector, NULL) == DOOR_FAT_FORMAT);
    put16(bpb + 22, 16);
    bpb[13] = 3;
    assert(door_fat_mount(&fs, read_sector, NULL) == DOOR_FAT_FORMAT);
    bpb[13] = 1;
    put16(bpb + 19, 100);
    assert(door_fat_mount(&fs, read_sector, NULL) == DOOR_FAT_FORMAT);
    return 0;
}
