#include "keyboard.h"

int door_keyboard_decode(DoorKeyboard *kb, uint8_t code) {
    static const char normal[64] = {
        [0x02]='1', '2','3','4','5','6','7','8','9','0','-','=', '\b', '\t',
        'q','w','e','r','t','y','u','i','o','p','[',']','\r',
        [0x1e]='a','s','d','f','g','h','j','k','l',';','\'','\x60',
        [0x2b]='\\','z','x','c','v','b','n','m',',','.','/',
        [0x39]=' ',
    };
    static const char shifted[64] = {
        [0x02]='!','@','#','$','%','^','&','*','(',')','_','+','\b','\t',
        'Q','W','E','R','T','Y','U','I','O','P','{','}','\r',
        [0x1e]='A','S','D','F','G','H','J','K','L',':','"','~',
        [0x2b]='|','Z','X','C','V','B','N','M','<','>','?',
        [0x39]=' ',
    };
    if (kb->pause_bytes) { --kb->pause_bytes; return -1; }
    if (code == 0xe1u) { kb->pause_bytes = 5; kb->extended = false; return -1; }
    if (code == 0xe0u) { kb->extended = true; return -1; }
    if (kb->extended) { kb->extended = false; return -1; } /* Includes Print Screen. */
    if (code == 0x2a || code == 0xaa) { kb->left_shift = code == 0x2a; return -1; }
    if (code == 0x36 || code == 0xb6) { kb->right_shift = code == 0x36; return -1; }
    if (code >= sizeof normal || !normal[code]) return -1;
    return kb->left_shift || kb->right_shift ? shifted[code] : normal[code];
}

#ifdef DOOR_VM_KEYBOARD

enum { STATUS = 0x64, DATA = 0x60, OUT_FULL = 1, IN_FULL = 2, AUX = 32,
       BAD = 0xc0, TRANSLATE = 64, PORT1_DISABLED = 16 };
static DoorKeyboard keyboard;
static bool ready;

static uint8_t read_port(uint16_t port) {
    uint8_t byte;
    __asm__ volatile("inb %1,%0" : "=a"(byte) : "Nd"(port));
    return byte;
}

static void write_port(uint16_t port, uint8_t byte) {
    __asm__ volatile("outb %0,%1" :: "a"(byte), "Nd"(port));
}

static bool wait_input_empty(void) {
    for (unsigned i = 0; i < 10000; ++i)
        if (!(read_port(STATUS) & IN_FULL)) return true;
    return false;
}

bool door_keyboard_vm_init(void) {
    /* Receive translated set-1 bytes from the controller initialized by OVMF. */
    for (unsigned i = 0; i < 64 && (read_port(STATUS) & OUT_FULL); ++i)
        (void)read_port(DATA);
    if (!wait_input_empty()) return false;
    write_port(STATUS, 0x20); /* Read controller config. */
    for (unsigned i = 0; i < 10000; ++i) {
        const uint8_t status = read_port(STATUS);
        if (!(status & OUT_FULL)) continue;
        const uint8_t config = read_port(DATA);
        if (status & (BAD | AUX)) return false;
        ready = (config & (TRANSLATE | PORT1_DISABLED)) == TRANSLATE;
        return ready;
    }
    return false;
}

int door_keyboard_vm_poll(void) {
    if (!ready) return -1;
    const uint8_t status = read_port(STATUS);
    if (!(status & OUT_FULL)) return -1;
    const uint8_t code = read_port(DATA);
    if (status & (BAD | AUX)) return -1;
    return door_keyboard_decode(&keyboard, code);
}
#endif
