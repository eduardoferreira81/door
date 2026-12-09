#ifndef DOOR_FAT16_H
#define DOOR_FAT16_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DOOR_FAT_SECTOR 512u
#define DOOR_FAT_TEXT_LIMIT 4096u
#define DOOR_FAT_INSPECT_LIMIT 32768u

typedef bool (*DoorFatRead)(void *context, uint32_t lba, unsigned char *sector);
typedef void (*DoorFatList)(void *context, const char *name, bool directory);
typedef enum {
    DOOR_FAT_OK, DOOR_FAT_IO, DOOR_FAT_FORMAT, DOOR_FAT_MISSING,
    DOOR_FAT_TOO_BIG, DOOR_FAT_NAME, DOOR_FAT_NOT_DIR, DOOR_FAT_IS_DIR
} DoorFatStatus;

typedef struct {
    DoorFatRead read;
    void *context;
    uint32_t fat, root, data, clusters;
    uint16_t root_entries;
    uint8_t per_cluster;
} DoorFat16;

/* Read-only FAT16 at sector zero, 512-byte sectors, up to four short-name path components. */
DoorFatStatus door_fat_mount(DoorFat16 *, DoorFatRead, void *);
DoorFatStatus door_fat_list(const DoorFat16 *, const char *, DoorFatList, void *);
DoorFatStatus door_fat_read(const DoorFat16 *, const char *, unsigned char *,
                            size_t capacity, size_t *size);
/* Inspect only the requested prefix, up to 32 KiB, not the unread tail. */
DoorFatStatus door_fat_prefix(const DoorFat16 *, const char *, unsigned char *,
                              size_t capacity, size_t *copied, uint32_t *file_size);
/* Bounded, read-only random access. The index is grown only up to requested data. */
#define DOOR_FAT_RANGE_CLUSTERS 2048u
typedef struct {
    const DoorFat16 *fs;
    uint32_t size, fat_tag, data_tag;
    unsigned indexed;
    uint16_t chain[DOOR_FAT_RANGE_CLUSTERS];
    unsigned char seen[8192], fat_sector[DOOR_FAT_SECTOR], data_sector[DOOR_FAT_SECTOR];
} DoorFatFile;
DoorFatStatus door_fat_open(const DoorFat16 *, const char *, DoorFatFile *);
DoorFatStatus door_fat_read_at(DoorFatFile *, uint32_t offset, unsigned char *, size_t);
#endif
