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

enum {
    DOOR_CONSOLE_CANCEL_LINE = 256,
    DOOR_CONSOLE_HISTORY_PREVIOUS = 512,
    DOOR_CONSOLE_HISTORY_NEXT
};
/* The graphical view translates Up/Down before passing events to this console. */
_Noreturn void door_console_run(const DoorConsoleInfo *info,
                                int (*read_byte)(void), void (*write)(const char *));
#endif
