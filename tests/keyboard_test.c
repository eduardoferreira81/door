#include "../src/keyboard.h"
#include <assert.h>

int main(void) {
    DoorKeyboard kb = {0};
    assert(door_keyboard_decode(&kb, 0x17) == 'i');
    assert(door_keyboard_decode(&kb, 0x97) == -1);
    assert(door_keyboard_decode(&kb, 0x0e) == '\b');
    assert(door_keyboard_decode(&kb, 0x1c) == '\r');
    assert(door_keyboard_decode(&kb, 0x2a) == -1);
    assert(door_keyboard_decode(&kb, 0x36) == -1);
    assert(door_keyboard_decode(&kb, 0xaa) == -1);
    assert(door_keyboard_decode(&kb, 0x13) == 'R');
    assert(door_keyboard_decode(&kb, 0xb6) == -1);
    assert(door_keyboard_decode(&kb, 0x13) == 'r');
    const uint8_t ignored[] = {0xe0,0x2a,0xe0,0x37,0xe0,0xb7,0xe0,0xaa,
                               0xe1,0x1d,0x45,0xe1,0x9d,0xc5,0xff};
    for (unsigned i = 0; i < sizeof ignored; ++i)
        assert(door_keyboard_decode(&kb, ignored[i]) == -1);
    assert(door_keyboard_decode(&kb, 0x35) == '/');
    assert(door_keyboard_decode(&kb, 0x0b) == '0');
#ifdef DOOR_VM_DESKTOP
    assert(door_keyboard_decode(&kb, 0x3b) == DOOR_KEY_F1);
    assert(door_keyboard_decode(&kb, 0xbb) == -1);
    assert(door_keyboard_decode(&kb, 0xe0) == -1);
    assert(door_keyboard_decode(&kb, 0x5b) == DOOR_KEY_SUPER);
    assert(door_keyboard_decode(&kb, 0xe0) == -1);
    assert(door_keyboard_decode(&kb, 0xdb) == -1);
    assert(door_keyboard_decode(&kb, 0xe0) == -1);
    assert(door_keyboard_decode(&kb, 0x5c) == DOOR_KEY_SUPER);
    assert(door_keyboard_decode(&kb, 0xe0) == -1);
    assert(door_keyboard_decode(&kb, 0xdc) == -1);
    assert(door_keyboard_decode(&kb, 0x41) == DOOR_KEY_F7);
    assert(door_keyboard_decode(&kb, 0x42) == DOOR_KEY_F8);
    assert(door_keyboard_decode(&kb, 0x44) == DOOR_KEY_F10);
    assert(door_keyboard_decode(&kb, 0x57) == DOOR_KEY_F11);
    assert(door_keyboard_decode(&kb, 0xd7) == -1);
    assert(door_keyboard_decode(&kb, 0xc4) == -1);
    assert(door_keyboard_decode(&kb, 0xc2) == -1);
    assert(door_keyboard_decode(&kb, 0xc1) == -1);
    assert(door_keyboard_decode(&kb, 0x38) == -1); /* left Alt make */
    assert(door_keyboard_decode(&kb, 0x0f) == DOOR_KEY_ALT_TAB);
    assert(door_keyboard_decode(&kb, 0x0f) == -1);
    assert(door_keyboard_decode(&kb, 0x8f) == -1);
    assert(door_keyboard_decode(&kb, 0x3e) == DOOR_KEY_ALT_F4);
    assert(door_keyboard_decode(&kb, 0x3e) == -1);
    assert(door_keyboard_decode(&kb, 0x17) == -1); /* no Alt text leak */
    assert(door_keyboard_decode(&kb, 0xb8) == -1); /* release Alt first */
    assert(door_keyboard_decode(&kb, 0x3e) == -1); /* held F4 does not minimize */
    assert(door_keyboard_decode(&kb, 0xbe) == -1);
    assert(door_keyboard_decode(&kb, 0x3e) == DOOR_KEY_F4);
    assert(door_keyboard_decode(&kb, 0xbe) == -1);
    assert(door_keyboard_decode(&kb, 0x0f) == '\t');
    assert(door_keyboard_decode(&kb, 0x8f) == -1);
    assert(door_keyboard_decode(&kb, 0xe0) == -1);
    assert(door_keyboard_decode(&kb, 0x38) == -1); /* right Alt is not a shortcut modifier */
    assert(door_keyboard_decode(&kb, 0x0f) == '\t');
    assert(door_keyboard_decode(&kb, 0x8f) == -1);
    assert(door_keyboard_decode(&kb, 0xe0) == -1);
    assert(door_keyboard_decode(&kb, 0xb8) == -1);
    const uint8_t arrows[] = {0x48, 0x50, 0x4b, 0x4d};
    const int keys[] = {DOOR_KEY_UP, DOOR_KEY_DOWN, DOOR_KEY_LEFT, DOOR_KEY_RIGHT};
    for (unsigned i = 0; i < sizeof arrows; ++i) {
        assert(door_keyboard_decode(&kb, arrows[i]) == keys[i]); /* Num Lock starts off. */
        assert(door_keyboard_decode(&kb, 0xe0) == -1);
        assert(door_keyboard_decode(&kb, arrows[i]) == keys[i]);
        assert(door_keyboard_decode(&kb, 0xe0) == -1);
        assert(door_keyboard_decode(&kb, arrows[i] | 0x80) == -1);
    }
    for (unsigned i = 0; i < 2; ++i) {
        const uint8_t code = i ? 0x51 : 0x49;
        const int page = i ? DOOR_KEY_PAGE_DOWN : DOOR_KEY_PAGE_UP;
        const int scroll = i ? DOOR_KEY_SCROLL_DOWN : DOOR_KEY_SCROLL_UP;
        assert(door_keyboard_decode(&kb, code) == page); /* Num Lock off. */
        assert(door_keyboard_decode(&kb, 0xe0) == -1);
        assert(door_keyboard_decode(&kb, code) == page);
        assert(door_keyboard_decode(&kb, 0xe0) == -1);
        assert(door_keyboard_decode(&kb, code | 0x80) == -1);
        assert(door_keyboard_decode(&kb, 0x2a) == -1);
        assert(door_keyboard_decode(&kb, 0xe0) == -1);
        assert(door_keyboard_decode(&kb, code) == scroll);
        assert(door_keyboard_decode(&kb, 0xaa) == -1);
    }
    for (unsigned i = 0; i < 2; ++i) {
        const uint8_t code = i ? 0x4f : 0x47;
        const int plain = i ? DOOR_KEY_END : DOOR_KEY_HOME;
        const int edge = i ? DOOR_KEY_SCROLL_LIVE : DOOR_KEY_SCROLL_FIRST;
        assert(door_keyboard_decode(&kb, code) == plain);
        assert(door_keyboard_decode(&kb, 0xe0) == -1);
        assert(door_keyboard_decode(&kb, code) == plain);
        assert(door_keyboard_decode(&kb, 0x36) == -1);
        assert(door_keyboard_decode(&kb, code) == edge);
        assert(door_keyboard_decode(&kb, 0xe0) == -1);
        assert(door_keyboard_decode(&kb, code) == edge);
        assert(door_keyboard_decode(&kb, 0xe0) == -1);
        assert(door_keyboard_decode(&kb, code | 0x80) == -1);
        assert(door_keyboard_decode(&kb, 0xb6) == -1);
    }
    assert(door_keyboard_decode(&kb, 0x45) == -1 && kb.num_lock);
    assert(door_keyboard_decode(&kb, 0x45) == -1 && kb.num_lock); /* repeated make */
    for (unsigned i = 0; i < 13; ++i) {
        assert(door_keyboard_decode(&kb, (uint8_t)(0x47 + i)) == "789-456+1230."[i]);
        assert(door_keyboard_decode(&kb, (uint8_t)(0xc7 + i)) == -1);
    }
    assert(door_keyboard_decode(&kb, 0xe0) == -1);
    assert(door_keyboard_decode(&kb, 0x48) == DOOR_KEY_UP); /* dedicated arrow unchanged */
    assert(door_keyboard_decode(&kb, 0xe0) == -1);
    assert(door_keyboard_decode(&kb, 0x1c) == '\r');
    assert(door_keyboard_decode(&kb, 0xe0) == -1);
    assert(door_keyboard_decode(&kb, 0x35) == '/');
    assert(door_keyboard_decode(&kb, 0x37) == '*');
    assert(door_keyboard_decode(&kb, 0xc5) == -1 && kb.num_lock);
    assert(door_keyboard_decode(&kb, 0x45) == -1 && !kb.num_lock);
    assert(door_keyboard_decode(&kb, 0xc5) == -1 && !kb.num_lock);
    assert(door_keyboard_decode(&kb, 0x53) == DOOR_KEY_DELETE);
#endif
    DoorMouse mouse = {0};
    DoorMouseEvent event;
    assert(!door_mouse_decode(&mouse, 0, &event));
    assert(!door_mouse_decode(&mouse, 0x19, &event));
    assert(!door_mouse_decode(&mouse, 200, &event));
    assert(door_mouse_decode(&mouse, 30, &event));
    assert(event.left && event.dx == -56 && event.dy == -30);
    assert(!door_mouse_decode(&mouse, 0x28, &event));
    assert(!door_mouse_decode(&mouse, 12, &event));
    assert(door_mouse_decode(&mouse, 245, &event));
    assert(!event.left && event.dx == 12 && event.dy == 11);
    assert(!door_mouse_decode(&mouse, 0xc8, &event));
    assert(!door_mouse_decode(&mouse, 10, &event));
    assert(door_mouse_decode(&mouse, 10, &event));
    assert(event.dx == 0 && event.dy == 0);
    return 0;
}
