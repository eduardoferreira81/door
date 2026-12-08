#ifndef DOOR_KEYBOARD_H
#define DOOR_KEYBOARD_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool extended, left_shift, right_shift;
    uint8_t pause_bytes;
} DoorKeyboard;

int door_keyboard_decode(DoorKeyboard *, uint8_t);
#ifdef DOOR_VM_KEYBOARD
/* Only used in the explicit QEMU experiment image. */
bool door_keyboard_vm_init(void);
int door_keyboard_vm_poll(void);
#endif
#endif
