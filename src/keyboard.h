#ifndef DOOR_KEYBOARD_H
#define DOOR_KEYBOARD_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool extended, left_shift, right_shift;
    uint8_t pause_bytes;
    bool left_alt, alt_tab_down, alt_f4_down;
    bool num_lock, num_lock_down;
} DoorKeyboard;

enum {
    DOOR_KEY_BACKTAB = 257, DOOR_KEY_F2, DOOR_KEY_F3, DOOR_KEY_F4,
    DOOR_KEY_F5, DOOR_KEY_F6, DOOR_KEY_F7, DOOR_KEY_F8,
    DOOR_KEY_UP, DOOR_KEY_DOWN, DOOR_KEY_LEFT, DOOR_KEY_RIGHT,
    DOOR_KEY_F1, DOOR_KEY_SUPER, DOOR_KEY_HOME, DOOR_KEY_END, DOOR_KEY_DELETE,
    DOOR_KEY_SCROLL_UP, DOOR_KEY_SCROLL_DOWN,
    DOOR_KEY_ALT_TAB, DOOR_KEY_ALT_F4, DOOR_KEY_F9, DOOR_KEY_F10,
    DOOR_KEY_PAGE_UP, DOOR_KEY_PAGE_DOWN, DOOR_KEY_SCROLL_FIRST, DOOR_KEY_SCROLL_LIVE, DOOR_KEY_F11
};
int door_keyboard_decode(DoorKeyboard *, uint8_t);
typedef struct { uint8_t count, bytes[3]; } DoorMouse;
typedef struct { int dx, dy; bool left; } DoorMouseEvent;
bool door_mouse_decode(DoorMouse *, uint8_t, DoorMouseEvent *);
#ifdef DOOR_VM_KEYBOARD
/* Only used in the explicit QEMU experiment image. */
bool door_keyboard_vm_init(void);
int door_keyboard_vm_poll(void);
#ifdef DOOR_VM_DESKTOP
bool door_mouse_vm_init(void);
bool door_mouse_vm_take(DoorMouseEvent *);
#endif
#endif
#endif
