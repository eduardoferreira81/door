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
        if (kb->left_alt) return -1;
        switch (code) {
        case 0x1c: return '\r'; /* Keypad Enter. */
        case 0x35: return '/';  /* Keypad divide. */
        case 0x48: return DOOR_KEY_UP;
        case 0x50: return DOOR_KEY_DOWN;
        case 0x4b: return DOOR_KEY_LEFT;
        case 0x4d: return DOOR_KEY_RIGHT;
        case 0x47: return kb->left_shift || kb->right_shift ? DOOR_KEY_SCROLL_FIRST : DOOR_KEY_HOME;
        case 0x4f: return kb->left_shift || kb->right_shift ? DOOR_KEY_SCROLL_LIVE : DOOR_KEY_END;
        case 0x53: return DOOR_KEY_DELETE;
        case 0x49: return kb->left_shift || kb->right_shift ? DOOR_KEY_SCROLL_UP : DOOR_KEY_PAGE_UP;
        case 0x51: return kb->left_shift || kb->right_shift ? DOOR_KEY_SCROLL_DOWN : DOOR_KEY_PAGE_DOWN;
        case 0x5b: case 0x5c: return DOOR_KEY_SUPER;
        }
#endif
        return -1; /* Break codes, Print Screen and other extended keys. */
    }
    if (code == 0x2a || code == 0xaa) { kb->left_shift = code == 0x2a; return -1; }
    if (code == 0x36 || code == 0xb6) { kb->right_shift = code == 0x36; return -1; }
#ifdef DOOR_VM_DESKTOP
    /* Left Alt only: keep right Alt available for a future AltGr layout.
       Take one action per press, even if the controller repeats the make. */
    if (code == 0x38 || code == 0xb8) { kb->left_alt = code == 0x38; return -1; }
    if (code == 0x8f) { kb->alt_tab_down = false; return -1; }
    if (code == 0xbe) { kb->alt_f4_down = false; return -1; }
    if (code == 0x0f && (kb->left_alt || kb->alt_tab_down)) {
        if (kb->alt_tab_down) return -1;
        kb->alt_tab_down = true;
        return DOOR_KEY_ALT_TAB;
    }
    if (code == 0x3e && (kb->left_alt || kb->alt_f4_down)) {
        if (kb->alt_f4_down) return -1;
        kb->alt_f4_down = true;
        return DOOR_KEY_ALT_F4;
    }
    if (code == 0xc5u) { kb->num_lock_down = false; return -1; }
    if (code == 0x45u) {
        if (!kb->num_lock_down) kb->num_lock = !kb->num_lock;
        kb->num_lock_down = true;
        return -1;
    }
    if (kb->left_alt) return -1;
    if (code >= 0x47u && code <= 0x53u) {
        static const char numeric[] = "789-456+1230.";
        switch (code) {
        case 0x4a: return '-';
        case 0x4e: return '+';
        }
        if (kb->num_lock) return numeric[code - 0x47u];
        switch (code) {
        case 0x47: return kb->left_shift || kb->right_shift ? DOOR_KEY_SCROLL_FIRST : DOOR_KEY_HOME;
        case 0x48: return DOOR_KEY_UP;
        case 0x49: return kb->left_shift || kb->right_shift ? DOOR_KEY_SCROLL_UP : DOOR_KEY_PAGE_UP;
        case 0x4b: return DOOR_KEY_LEFT;
        case 0x4d: return DOOR_KEY_RIGHT;
        case 0x4f: return kb->left_shift || kb->right_shift ? DOOR_KEY_SCROLL_LIVE : DOOR_KEY_END;
        case 0x50: return DOOR_KEY_DOWN;
        case 0x51: return kb->left_shift || kb->right_shift ? DOOR_KEY_SCROLL_DOWN : DOOR_KEY_PAGE_DOWN;
        case 0x53: return DOOR_KEY_DELETE;
        default: return -1; /* Keypad center, Insert. */
        }
    }
    if (code == 0x37u) return '*';
#endif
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
    if (code == 0x43u) return DOOR_KEY_F9;
    if (code == 0x44u) return DOOR_KEY_F10;
    if (code == 0x57u) return DOOR_KEY_F11;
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
       BAD = 0xc0, TRANSLATE = 64, PORT1_IRQ = 1, PORT2_IRQ = 2,
       COMMAND_BUDGET = 100000 };
static DoorKeyboard keyboard;
static bool ready, controller_ready;

static uint8_t read_port(uint16_t port) {
    uint8_t byte;
    __asm__ volatile("inb %1,%0" : "=a"(byte) : "Nd"(port));
    return byte;
}

static void write_port(uint16_t port, uint8_t byte) {
    __asm__ volatile("outb %0,%1" :: "a"(byte), "Nd"(port));
}

static bool wait_input_empty(void) {
    for (unsigned i = 0; i < COMMAND_BUDGET; ++i)
        if (!(read_port(STATUS) & IN_FULL)) return true;
    return false;
}

static bool controller_command(uint8_t command) {
    if (!wait_input_empty()) return false;
    write_port(STATUS, command);
    return true;
}

static bool device_command(bool auxiliary, uint8_t command) {
    /* A device may request one resend. Ignore stale data, not whole timeouts. */
    for (unsigned attempt = 0; attempt < 2; ++attempt) {
        if (auxiliary && !controller_command(0xd4)) return false;
        if (!wait_input_empty()) return false;
        write_port(DATA, command);
        bool resend = false;
        for (unsigned i = 0; i < COMMAND_BUDGET; ++i) {
            const uint8_t status = read_port(STATUS);
            if (!(status & OUT_FULL)) continue;
            const uint8_t value = read_port(DATA);
            if ((status & BAD) || ((status & AUX) != 0) != auxiliary) continue;
            if (value == 0xfa) return true;
            if (value == 0xfe) { resend = true; break; }
            if (value == 0xfc || value == 0xfd) return false;
        }
        if (!resend) return false;
    }
    return false;
}

bool door_keyboard_vm_init(void) {
    /* Own the 8042 instead of assuming the firmware enabled translation or scanning.
       Keep its IRQs off: this preview polls both ports through the same FIFO. */
    ready = controller_ready = false;
    if (!controller_command(0xad) || !controller_command(0xa7) || !wait_input_empty()) return false;
    for (unsigned i = 0; i < 64 && (read_port(STATUS) & OUT_FULL); ++i) (void)read_port(DATA);
    if (!controller_command(0x20)) return false;
    uint8_t config = 0;
    bool got_config = false;
    for (unsigned i = 0; i < COMMAND_BUDGET; ++i) {
        const uint8_t status = read_port(STATUS);
        if (!(status & OUT_FULL)) continue;
        config = read_port(DATA);
        if (!(status & (BAD | AUX))) { got_config = true; break; }
    }
    if (!got_config || !controller_command(0x60) || !wait_input_empty()) return false;
    config = (uint8_t)((config & ~(PORT1_IRQ | PORT2_IRQ)) | TRANSLATE);
    write_port(DATA, config);
    controller_ready = true;
    if (!controller_command(0xae)) return false; /* Clock on for the keyboard. */
    /* Turn scanning off, request native set 2, then feed translated set 1 to the decoder. */
    ready = device_command(false, 0xf5) && device_command(false, 0xf0) &&
            device_command(false, 2) && device_command(false, 0xf4);
    return ready;
}

#ifdef DOOR_VM_DESKTOP
static DoorMouse mouse;
static DoorMouseEvent pending_mouse;
static bool mouse_ready, mouse_pending;

bool door_mouse_vm_init(void) {
    if (!controller_ready || !controller_command(0xa8)) return false;
    mouse_ready = device_command(true, 0xf6) && device_command(true, 0xf4);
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
    if (!controller_ready) return -1;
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
    if (!ready || (status & BAD)) return -1;
    return door_keyboard_decode(&keyboard, code);
}
#endif
