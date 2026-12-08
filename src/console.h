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

/* read_byte returns -1 when the UART has no byte available. */
_Noreturn void door_console_run(const DoorConsoleInfo *info,
                                int (*read_byte)(void), void (*write)(const char *));
#endif
