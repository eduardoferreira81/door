#include "../src/fat16.h"
#include <assert.h>
#include <string.h>

enum { ROOT = 17, DATA = 18, SECTORS = 4112 };
static unsigned char bpb[512], fat[512], root[512], first[512], last[512], output[4096];
static uint32_t unreadable = UINT32_MAX;

static void put16(unsigned char *p, uint16_t x) {
    p[0] = (unsigned char)x;
    p[1] = (unsigned char)(x >> 8);
}

static bool read_sector(void *ctx, uint32_t lba, unsigned char *out) {
    (void)ctx;
    if (lba == unreadable || lba >= SECTORS) return false;
    const unsigned char *in = NULL;
    switch (lba) {
    case 0: in = bpb; break;
    case 1: in = fat; break;
    case ROOT: in = root; break;
    case DATA: in = first; break;
    case DATA + 3: in = last; break;
    }
    if (in) memcpy(out, in, 512);
    else memset(out, 0, 512);
    return true;
}

static void list(void *ctx, const char *name) {
    unsigned *count = ctx;
    assert(!strcmp(name, *count ? "EMPTY.TXT" : "HELLO.TXT"));
    ++*count;
}

int main(void) {
    bpb[0] = 0xeb; bpb[2] = 0x90;
    put16(bpb + 11, 512);
    bpb[13] = 1; bpb[16] = 1;
    put16(bpb + 14, 1);
    put16(bpb + 17, 16);
    put16(bpb + 19, SECTORS);
    put16(bpb + 22, 16);
    put16(bpb + 510, 0xaa55);
    memcpy(root, "HELLO   TXT", 11);
    put16(root + 26, 2);
    put16(root + 28, 515);
    root[32] = 0xe5;
    memcpy(root + 64, "IGNORED TXT", 11); root[64 + 11] = 0x0f;
    memcpy(root + 96, "EMPTY   TXT", 11);
    memcpy(root + 128, "FOLDER     ", 11); root[128 + 11] = 0x10;
    put16(fat + 4, 5);
    put16(fat + 10, 0xffff);
    memset(first, 'A', sizeof first);
    memcpy(last, "B!\n", 3);
    DoorFat16 fs;
    size_t size = 123;
    unsigned count = 0;
    assert(door_fat_mount(&fs, read_sector, NULL) == DOOR_FAT_OK);
    assert(door_fat_list(&fs, list, &count) == DOOR_FAT_OK && count == 2);
    assert(door_fat_read(&fs, "hello.txt", output, sizeof output, &size) == DOOR_FAT_OK);
    assert(size == 515 && !memcmp(output, first, 512) && !memcmp(output + 512, "B!\n", 3));
    assert(door_fat_read(&fs, "EMPTY.TXT", output, sizeof output, &size) == DOOR_FAT_OK && !size);
    assert(door_fat_read(&fs, "MISSING.TXT", output, sizeof output, &size) == DOOR_FAT_MISSING);
    assert(door_fat_read(&fs, "../HELLO.TXT", output, sizeof output, &size) == DOOR_FAT_NAME);
    assert(door_fat_read(&fs, "HELLO.TXT", output, 514, &size) == DOOR_FAT_TOO_BIG);
    const uint16_t invalid[] = {2, 0, 0xfff0, 0xfff7, 0xffff, 6000};
    for (unsigned i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
        put16(fat + 4, invalid[i]);
        assert(door_fat_read(&fs, "HELLO.TXT", output, sizeof output, &size) == DOOR_FAT_FORMAT);
        assert(!size);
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
