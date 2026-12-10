#include "keyboard.h"

int door_keyboard_decode(DoorKeyboard *kb, uint8_t code) {
    static const char normal[64] = {
        [0x01]=27, [0x02]='1', '2','3','4','5','6','7','8','9','0','-','=', '\b', '\t',
        'q','w','e','r','t','y','u','i','o','p','[',']','\r',
        [0x1e]='a','s','d','f','g','h','j','k','l',';','\'','\x60',
        [0x2b]='\\','z','x','c','v','b','n','m',',','.','/',
        [0x39]=' ',
    };
    static const char shifted[64] = {
        [0x01]=27, [0x02]='!','@','#','$','%','^','&','*','(',')','_','+','\b','\t',
        'Q','W','E','R','T','Y','U','I','O','P','{','}','\r',
        [0x1e]='A','S','D','F','G','H','J','K','L',':','"','~',
        [0x2b]='|','Z','X','C','V','B','N','M','<','>','?',
        [0x39]=' ',
    };
    if (kb->pause_bytes) { --kb->pause_bytes; return -1; }
    if (code == 0xe1u) { kb->pause_bytes = 5; kb->extended = false; return -1; }
    if (code == 0xe0u) { kb->extended = true; return -1; }
    if (kb->extended) {
        kb->extended = false;
#ifdef DOOR_VM_DESKTOP
        switch (code) {
        case 0x48: return DOOR_KEY_UP;
        case 0x50: return DOOR_KEY_DOWN;
        case 0x4b: return DOOR_KEY_LEFT;
        case 0x4d: return DOOR_KEY_RIGHT;
        case 0x5b: case 0x5c: return DOOR_KEY_SUPER;
        }
#endif
        return -1; /* Break codes, Print Screen and other extended keys. */
    }
    if (code == 0x2a || code == 0xaa) { kb->left_shift = code == 0x2a; return -1; }
    if (code == 0x36 || code == 0xb6) { kb->right_shift = code == 0x36; return -1; }
    if (code == 0x0fu && (kb->left_shift || kb->right_shift)) return DOOR_KEY_BACKTAB;
#ifdef DOOR_VM_DESKTOP
    if (code == 0x3bu) return DOOR_KEY_F1;
    if (code == 0x3cu) return DOOR_KEY_F2;
    if (code == 0x3du) return DOOR_KEY_F3;
    if (code == 0x3eu) return DOOR_KEY_F4;
    if (code == 0x3fu) return DOOR_KEY_F5;
    if (code == 0x40u) return DOOR_KEY_F6;
    if (code == 0x41u) return DOOR_KEY_F7;
    if (code == 0x42u) return DOOR_KEY_F8;
#endif
    if (code >= sizeof normal || !normal[code]) return -1;
    return kb->left_shift || kb->right_shift ? shifted[code] : normal[code];
}

bool door_mouse_decode(DoorMouse *mouse, uint8_t byte, DoorMouseEvent *event) {
    if (!mouse->count && !(byte & 8u)) return false;
    mouse->bytes[mouse->count++] = byte;
    if (mouse->count != 3) return false;
    mouse->count = 0;
    const uint8_t flags = mouse->bytes[0];
    event->left = (flags & 1u) != 0;
    event->dx = flags & 0x40u ? 0 : (int)mouse->bytes[1] - (flags & 0x10u ? 256 : 0);
    event->dy = flags & 0x80u ? 0 : (flags & 0x20u ? 256 : 0) - (int)mouse->bytes[2];
    return true;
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

#ifdef DOOR_VM_DESKTOP
static DoorMouse mouse;
static DoorMouseEvent pending_mouse;
static bool mouse_ready, mouse_pending;

static bool mouse_command(uint8_t command) {
    if (!wait_input_empty()) return false;
    write_port(STATUS, 0xd4); /* Next byte to the auxiliary port. */
    if (!wait_input_empty()) return false;
    write_port(DATA, command);
    for (unsigned i = 0; i < 50000; ++i) {
        const uint8_t status = read_port(STATUS);
        if (!(status & OUT_FULL)) continue;
        const uint8_t code = read_port(DATA);
        if (status & BAD) return false;
        if (status & AUX) return code == 0xfa;
        (void)door_keyboard_decode(&keyboard, code);
    }
    return false;
}

bool door_mouse_vm_init(void) {
    if (!ready || !wait_input_empty()) return false;
    write_port(STATUS, 0xa8); /* Open auxiliary port, no interrupt handler needed. */
    mouse_ready = mouse_command(0xf6) && mouse_command(0xf4); /* defaults, stream */
    return mouse_ready;
}

bool door_mouse_vm_take(DoorMouseEvent *out) {
    if (!mouse_pending) return false;
    mouse_pending = false;
    out->dx = pending_mouse.dx;
    out->dy = pending_mouse.dy;
    out->left = pending_mouse.left;
    return true;
}
#endif

int door_keyboard_vm_poll(void) {
    if (!ready) return -1;
    const uint8_t status = read_port(STATUS);
    if (!(status & OUT_FULL)) return -1;
    const uint8_t code = read_port(DATA);
    if (status & AUX) {
#ifdef DOOR_VM_DESKTOP
        if (status & BAD) mouse.count = 0;
        else if (mouse_ready && door_mouse_decode(&mouse, code, &pending_mouse)) mouse_pending = true;
#endif
        return -1;
    }
    if (status & BAD) return -1;
    return door_keyboard_decode(&keyboard, code);
}
#endif
