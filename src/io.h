#ifndef DOOR_IO_H
#define DOOR_IO_H
#include <stdint.h>

#define DOOR_PORT_IO(bits, suffix)                                            \
    static inline void door_out##bits(uint16_t port, uint##bits##_t value) {   \
        __asm__ volatile("out" suffix " %0, %1" : : "a"(value), "Nd"(port) : "memory"); \
    }                                                                        \
    static inline uint##bits##_t door_in##bits(uint16_t port) {                 \
        uint##bits##_t value;                                                 \
        __asm__ volatile("in" suffix " %1, %0" : "=a"(value) : "Nd"(port) : "memory"); \
        return value;                                                        \
    }
DOOR_PORT_IO(8, "b")
DOOR_PORT_IO(16, "w")
DOOR_PORT_IO(32, "l")
#undef DOOR_PORT_IO
#endif
