#ifndef DOOR_USER_FILE_H
#define DOOR_USER_FILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DOOR_APP_HEADER 20u
#define DOOR_APP_MAX_FILE 4096u
typedef struct {
    const unsigned char *code;
    size_t size;
    size_t entry;
} DoorApp;

bool door_app_parse(const unsigned char *, size_t, DoorApp *);
#endif
