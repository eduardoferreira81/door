#ifndef DOOR_APP_SDK_H
#define DOOR_APP_SDK_H

#include "user_layout.h"
#include <stdint.h>

#define DOOR_STRINGIFY_(value) #value
#define DOOR_STRINGIFY(value) DOOR_STRINGIFY_(value)

static inline int door_putc(unsigned char byte) {
    uint64_t result = DOOR_SYSCALL_OUT_BYTE;
    __asm__ volatile("int $" DOOR_STRINGIFY(DOOR_USER_SYSCALL_VECTOR)
                     : "+a"(result) : "D"((uint64_t)byte) : "memory", "cc");
    return (int)result;
}

static inline int door_print(const char *text) {
    for (; *text; ++text) {
        const int status = door_putc((unsigned char)*text);
        if (status != 0) return status;
    }
    return 0;
}

#endif
