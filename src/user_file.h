#ifndef DOOR_USER_FILE_H
#define DOOR_USER_FILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DOOR_APP_HEADER_V1 20u
#define DOOR_APP_HEADER_V2 28u
#define DOOR_APP_DATA_MAX 4096u
#define DOOR_APP_MAX_FILE 4096u
typedef struct {
    const unsigned char *code;
    size_t size;
    size_t entry;
    const unsigned char *data;
    size_t data_size, bss_size;
} DoorApp;

bool door_app_parse(const unsigned char *, size_t, DoorApp *);
#endif
