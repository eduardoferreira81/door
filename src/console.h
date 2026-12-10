#ifndef DOOR_CONSOLE_H
#define DOOR_CONSOLE_H
#include <stdint.h>
#include "initramfs.h"
#include "page_pool.h"

typedef struct {
    uint64_t conventional_pages;
    uint64_t paging_frames;
    unsigned pool_pages;
    DoorArchive archive;
    PagePool *pool;
} DoorConsoleInfo;

enum { DOOR_CONSOLE_CANCEL_LINE = 256 };
/* read_byte returns -1 with no input, or CANCEL_LINE when its view is closed. */
_Noreturn void door_console_run(const DoorConsoleInfo *info,
                                int (*read_byte)(void), void (*write)(const char *));
#endif
