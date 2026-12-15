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
    uint32_t serial; /* Extended FAT16 BPB volume ID, or zero if absent. */
} DoorFat16;

/* Read-only FAT16 at sector zero, 512-byte sectors, up to four short-name path components. */
DoorFatStatus door_fat_mount(DoorFat16 *, DoorFatRead, void *);
DoorFatStatus door_fat_list(const DoorFat16 *, const char *, DoorFatList, void *);
enum {
    DOOR_FAT_ATTR_READONLY = 0x01, DOOR_FAT_ATTR_HIDDEN = 0x02,
    DOOR_FAT_ATTR_SYSTEM = 0x04, DOOR_FAT_ATTR_DIRECTORY = 0x10,
    DOOR_FAT_ATTR_ARCHIVE = 0x20
};
typedef struct {
    uint32_t size;
    uint16_t created_date, created_time, accessed_date, modified_date, modified_time;
    uint8_t attributes, created_fraction;
} DoorFatMeta;
/* Caller-owned reader for the immutable mounted volume; one 512-byte cache.
 * Open a directory path (NULL or empty denotes root). On next, MISSING means
 * end. End and read/format/budget errors stay latched until reopened.
 * Output is untouched unless next succeeds. Names are canonical ASCII 8.3. */
#define DOOR_FAT_DIR_SECTORS 64u
typedef struct {
    const DoorFat16 *fs;
    DoorFatStatus status;
    unsigned sector_index, sectors, slot, visited;
    uint32_t lba;
    uint16_t chain[DOOR_FAT_DIR_SECTORS], cluster;
    unsigned char sector[DOOR_FAT_SECTOR];
} DoorFatDirectory;
typedef struct {
    char name[13];
    DoorFatMeta meta;
    uint64_t file_id;
} DoorFatDirEntry;
DoorFatStatus door_fat_directory_open(const DoorFat16 *, const char *, DoorFatDirectory *);
DoorFatStatus door_fat_directory_next(DoorFatDirectory *, DoorFatDirEntry *);

/* Bounded search for canonical short names. Only the final component may
 * contain wildcards: '*' matches any run (including a dot); '?' matches one
 * non-dot character. '*.*' matches all names, including extensionless ones.
 * ASCII case-insensitive, no DOS-specific wildcard extensions or long names. */
typedef struct {
    DoorFatDirectory cursor;
    char pattern[13];
} DoorFatSearch;
DoorFatStatus door_fat_search_open(const DoorFat16 *, const char *, DoorFatSearch *);
DoorFatStatus door_fat_search_next(DoorFatSearch *, DoorFatDirEntry *);

/* Root is NULL or empty. FAT timestamps are raw local values (zero if absent),
 * with creation fractions in 10 ms units. This does not inspect file contents
 * or validate the full data chain. Output is unchanged on error. */
DoorFatStatus door_fat_stat(const DoorFat16 *, const char *, DoorFatMeta *);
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
    uint64_t file_id; /* Directory slot within the mounted read-only volume. */
    DoorFatMeta meta; /* Captured from the same directory entry on open. */
    unsigned indexed;
    uint16_t chain[DOOR_FAT_RANGE_CLUSTERS];
    unsigned char seen[8192], fat_sector[DOOR_FAT_SECTOR], data_sector[DOOR_FAT_SECTOR];
} DoorFatFile;
DoorFatStatus door_fat_open(const DoorFat16 *, const char *, DoorFatFile *);
/* Validate the exact bounded chain using FAT sectors only. Leave output on error. */
DoorFatStatus door_fat_allocation(DoorFatFile *, uint64_t *bytes);
/* Output is valid only on OK: an IO error may leave a copied prefix.
 * A failed sector transfer is not cached. It is safe to retry the range on the
 * same open file after the device recovers, on the same immutable volume. */
DoorFatStatus door_fat_read_at(DoorFatFile *, uint32_t offset, unsigned char *, size_t);
#endif
