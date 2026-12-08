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
    return 0;
}
