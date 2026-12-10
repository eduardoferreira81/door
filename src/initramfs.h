#ifndef DOOR_INITRAMFS_H
#define DOOR_INITRAMFS_H
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    const unsigned char *data;
    size_t size;
} DoorArchive;

typedef struct {
    char name[32];
    const unsigned char *data;
    size_t size;
} DoorBootFile;

/* Index/finder operate only on a completely validated flat archive. */
bool door_archive_valid(DoorArchive archive);
bool door_archive_at(DoorArchive archive, unsigned index, DoorBootFile *file);
bool door_archive_find(DoorArchive archive, const char *name, DoorBootFile *file);
extern const DoorArchive door_boot_archive;
#endif
