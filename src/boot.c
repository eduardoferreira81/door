/* Door: x86-64 UEFI handoff and bounded kernel-owned page pool. */
#include "task_journal.h"
#include <stddef.h>
#include <stdint.h>
#include "page_pool.h"
#include "boot_layout.h"
#include "memory_map.h"
#include "paging.h"
#include "segments.h"
#include "user_layout.h"
#include "console.h"
#include "framebuffer.h"
#ifdef DOOR_VM_DESKTOP
#include "desktop_calculator.h"
#include "fat16.h"
#include "virtio_blk.h"
#endif
#ifdef DOOR_VM_KEYBOARD
#include "keyboard.h"
#endif

typedef void *Handle;
typedef uint64_t Status;
typedef uint64_t Uintn;
typedef Status (*AllocatePages)(uint32_t, uint32_t, Uintn, uint64_t *);
typedef Status (*GetMemoryMap)(Uintn *, void *, Uintn *, Uintn *, uint32_t *);
typedef Status (*ExitBootServices)(Handle, Uintn);
typedef Status (*FreePool)(void *);
typedef struct {
    uint32_t a;
    uint16_t b, c;
    uint8_t d[8];
} EfiGuid;
typedef Status (*LocateProtocol)(const EfiGuid *, void *, void **);
typedef struct {
    uint32_t version, width, height, format, masks[4], stride;
} GopInfo;
typedef struct {
    uint32_t max_mode, current;
    const GopInfo *info;
    Uintn info_size, base, frame_size;
} GopMode;
typedef struct Gop Gop;
typedef Status (*GopQueryMode)(Gop *, uint32_t, Uintn *, GopInfo **);
typedef Status (*GopSetMode)(Gop *, uint32_t);
struct Gop {
    GopQueryMode query_mode;
    GopSetMode set_mode;
    void *blt;
    const GopMode *mode;
};
typedef struct {
    unsigned char header[24];
    void *raise_tpl, *restore_tpl;
    AllocatePages allocate_pages;
    void *free_pages;
    GetMemoryMap get_memory_map;
    void *allocate_pool;
    FreePool free_pool;
    void *other_services[19];
    ExitBootServices exit_boot_services;
    void *following_services[10];
    LocateProtocol locate_protocol;
} BootServices;
typedef struct {
    unsigned char prefix[96];
    BootServices *boot;
} SystemTable;
_Static_assert(offsetof(BootServices, allocate_pages) == 40, "UEFI layout");
_Static_assert(offsetof(BootServices, get_memory_map) == 56, "UEFI layout");
_Static_assert(offsetof(BootServices, free_pool) == 72, "UEFI layout");
_Static_assert(offsetof(BootServices, exit_boot_services) == 232, "UEFI layout");
_Static_assert(offsetof(BootServices, locate_protocol) == 320, "UEFI layout");
_Static_assert(offsetof(Gop, mode) == 24 && offsetof(GopMode, base) == 24 &&
               offsetof(GopInfo, stride) == 32, "UEFI GOP layout");
_Static_assert(offsetof(SystemTable, boot) == 96, "UEFI layout");

#define INVALID_PARAMETER UINT64_C(0x8000000000000002)
enum {
    EFI_ALLOCATE_ANY_PAGES = 0, EFI_LOADER_DATA = 2,
    DOOR_ARENA_PAGES = DOOR_POOL_PAGES + DOOR_TABLE_PAGES
};

static _Alignas(16) unsigned char memory_map[256 * 1024];

#if !defined(DOOR_FAULT_VECTOR) && !defined(DOOR_USER_TEST)
static DoorFrame boot_frame;
#ifdef DOOR_VM_KEYBOARD
static bool boot_frame_visible;
#ifdef DOOR_VM_DESKTOP
static bool desktop_active, terminal_open, calc_open, start_open;
static unsigned start_selected;
static bool terminal_hidden, calc_hidden;
static DoorCalculator calculator;
static DoorFilesView files_view;
static DoorFat16 files_volume;
static PagePool *files_pool;
static unsigned files_reads;
enum { DOOR_FILES_DEPTH = 4 };
static unsigned files_parent_offsets[DOOR_FILES_DEPTH];
static bool files_open, files_scroll_drag, shortcuts_open;
enum DoorApp { APP_NONE, APP_TERMINAL, APP_CALC };
static enum DoorApp front_app, reveal_previous;
static unsigned reveal_mask;
static DoorWindow terminal_window, calc_window;
static bool dragging, drag_moved;
static int drag_x, drag_y;
static bool keyboard_move;
static int move_origin_x, move_origin_y;
static unsigned desktop_page, pointer_x, pointer_y;
static bool desktop_history;
static uint64_t desktop_history_id;
static const DoorBootFacts *desktop_boot_facts;
static int desktop_focus = -1;
static bool keyboard_ready, pointer_ready, pointer_left;
#endif
#endif

static bool read_gop_frame(const Gop *gop) {
    const GopMode *mode = gop->mode;
    if (!mode || mode->current >= mode->max_mode || !mode->info ||
        mode->info_size < sizeof(GopInfo) || mode->info->version != 0) return false;
    boot_frame.base = mode->base;
    boot_frame.bytes = mode->frame_size;
    boot_frame.width = mode->info->width;
    boot_frame.height = mode->info->height;
    boot_frame.stride = mode->info->stride;
    boot_frame.format = mode->info->format;
    uint64_t span;
    return door_frame_span(&boot_frame, &span);
}

#ifdef DOOR_DESKTOP_FHD
enum { FHD_WIDTH = 1920, FHD_HEIGHT = 1080, GOP_MODE_SCAN_LIMIT = 256 };

static void prefer_full_hd(BootServices *boot, Gop *gop) {
    if (!gop->mode || !gop->query_mode || !gop->set_mode || !boot->free_pool) return;
    const uint32_t previous = gop->mode->current, count = gop->mode->max_mode;
    const bool previous_valid = read_gop_frame(gop);
    if (previous_valid && boot_frame.width == FHD_WIDTH && boot_frame.height == FHD_HEIGHT) return;
    for (uint32_t index = 0; index < count && index < GOP_MODE_SCAN_LIMIT; ++index) {
        if (index == previous) continue;
        Uintn size = 0;
        GopInfo *info = NULL;
        if (gop->query_mode(gop, index, &size, &info) || !info) continue;
        const bool direct = size >= sizeof(*info) && !info->version &&
            info->width == FHD_WIDTH && info->height == FHD_HEIGHT &&
            info->format <= DOOR_PIXEL_BGR && info->stride >= FHD_WIDTH && info->stride <= 8192;
        if (boot->free_pool(info)) return;
        if (!direct) continue;
        const Status change = gop->set_mode(gop, index);
        if (!change && read_gop_frame(gop) &&
            boot_frame.width == FHD_WIDTH && boot_frame.height == FHD_HEIGHT) return;
        if (previous_valid && gop->mode && gop->mode->current != previous)
            (void)gop->set_mode(gop, previous);
        return;
    }
}
#endif

static void capture_frame(BootServices *boot) {
    static const EfiGuid guid = {0x9042a9de, 0x23dc, 0x4a38,
                                 {0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a}};
    void *interface = NULL;
    if (boot->locate_protocol(&guid, NULL, &interface) || !interface) return;
    Gop *gop = interface;
#ifdef DOOR_DESKTOP_FHD
    prefer_full_hd(boot, gop);
#endif
    if (!read_gop_frame(gop)) boot_frame.base = 0;
}
#endif

enum { COM1 = 0x3f8 };

static void outb(uint16_t port, uint8_t value) {
    __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static uint8_t inb(uint16_t port) {
    uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void serial_init(void) {
    outb(COM1 + 1, 0);
    outb(COM1 + 3, 0x80);
    outb(COM1, 1);
    outb(COM1 + 1, 0);
    outb(COM1 + 3, 3);
    outb(COM1 + 2, 0xc7);
    outb(COM1 + 4, 0x03);
}

#if !defined(DOOR_FAULT_VECTOR) && !defined(DOOR_USER_TEST)
static void serial_write(const char *s);
#ifdef DOOR_VM_DESKTOP
static unsigned pointer_clamp(int pos, unsigned dimension) {
    if (pos <= 0) return 0;
    return (unsigned)pos < dimension ? (unsigned)pos : dimension - 1;
}

static DoorWindow *desktop_window(enum DoorApp app) {
    return app == APP_TERMINAL ? &terminal_window : &calc_window;
}

static void desktop_paint_app(const DoorFrame *draw, enum DoorApp app, bool active) {
    if (app == APP_TERMINAL) {
        door_frame_terminal_repaint(draw, &terminal_window, active);
    } else if (app == APP_CALC) {
        char output[12];
        door_calc_text(&calculator, output);
        door_frame_calc_paint(draw, &calc_window, active);
        door_frame_calc_display(draw, &calc_window, output, calculator.op);
    }
}

enum { ARRANGE_GAP = 24, ARRANGE_MARGIN = 8 };
static bool desktop_can_arrange(void) {
    return !start_open && terminal_open && !terminal_hidden && calc_open && !calc_hidden &&
           boot_frame.width >= terminal_window.w + calc_window.w + ARRANGE_GAP + 2 * ARRANGE_MARGIN;
}

static enum DoorApp desktop_hit_app(unsigned x, unsigned y);

static int desktop_dock_hint(void) {
    if (!pointer_ready || start_open || files_open || shortcuts_open || dragging || keyboard_move ||
        desktop_hit_app(pointer_x, pointer_y) != APP_NONE) return -1;
    const int task = door_frame_desktop_task_hit(&boot_frame, pointer_x, pointer_y);
    return task == 5 || task == 6 ? task : -1;
}

static void desktop_paint(const DoorFrame *draw) {
    door_frame_desktop(draw, desktop_page, desktop_boot_facts, keyboard_ready, pointer_ready,
                       desktop_history, desktop_history_id);
    door_frame_files_entry(draw);
    door_frame_shortcuts_button(draw);
    if (desktop_focus >= 0) door_frame_desktop_focus(draw, (unsigned)desktop_focus);
    if (reveal_mask) door_frame_desktop_reveal(draw, true);
    if (desktop_can_arrange()) door_frame_desktop_arrange(draw, true);
    if (terminal_open) door_frame_desktop_task(draw, 2, front_app == APP_TERMINAL && !start_open, terminal_hidden);
    if (calc_open) door_frame_desktop_task(draw, 3, front_app == APP_CALC && !start_open, calc_hidden);
    const int hint = desktop_dock_hint();
    if (hint >= 0) door_frame_desktop_hint(draw, (unsigned)hint,
                                           hint == 5 ? reveal_mask != 0 : desktop_can_arrange());
    if (terminal_open && !terminal_hidden && front_app != APP_TERMINAL) desktop_paint_app(draw, APP_TERMINAL, false);
    if (calc_open && !calc_hidden && front_app != APP_CALC) desktop_paint_app(draw, APP_CALC, false);
    desktop_paint_app(draw, front_app, !start_open);
    if (keyboard_move) door_frame_window_move_hint(draw, desktop_window(front_app));
    if (start_open) door_frame_start_menu(draw, start_selected);
    if (files_open) door_frame_files(draw, &files_view);
    if (shortcuts_open) door_frame_shortcuts_panel(draw, files_open);
}

static void desktop_refresh_frame(const DoorFrame *draw) {
    door_frame_pointer_hide(&boot_frame);
    desktop_paint(draw);
    if (pointer_ready) door_frame_pointer_show(&boot_frame, pointer_x, pointer_y);
}

static void desktop_refresh(void) { desktop_refresh_frame(&boot_frame); }

static void desktop_refresh_dock_hint(void) {
    DoorFrame dirty;
    door_frame_desktop_hint_damage(&boot_frame, &dirty);
    desktop_refresh_frame(&dirty);
}

static void desktop_arrange(void) {
    if (!desktop_can_arrange() || dragging) {
        serial_write("DOOR_WINDOWS_ARRANGE_UNAVAILABLE\r\n");
        return;
    }
    const unsigned total = terminal_window.w + calc_window.w + ARRANGE_GAP;
    const unsigned tall = terminal_window.h > calc_window.h ? terminal_window.h : calc_window.h;
    const int x = (int)(boot_frame.width - total) / 2, y = (int)(boot_frame.height - tall) / 2;
    /* Update both geometries before painting. Neither focus nor app content changes. */
    const bool left = door_frame_window_move(&boot_frame, &terminal_window, x, y);
    const bool right = door_frame_window_move(&boot_frame, &calc_window,
                                               x + (int)terminal_window.w + ARRANGE_GAP, y);
    if (left || right) desktop_refresh();
    serial_write("DOOR_WINDOWS_ARRANGED\r\n");
}

static bool desktop_position(DoorWindow *win, int x, int y, bool repaint) {
    const DoorWindow before = *win;
    const bool moved = door_frame_window_move(&boot_frame, win, x, y);
    if (repaint || moved) {
        DoorFrame dirty;
        door_frame_window_damage(&boot_frame, &dirty, &before, win);
        desktop_refresh_frame(&dirty);
    }
    return moved;
}

static void desktop_end_keyboard_move(bool cancel) {
    DoorWindow *win = desktop_window(front_app);
    keyboard_move = false;
    desktop_position(win, cancel ? move_origin_x : (int)win->x,
                     cancel ? move_origin_y : (int)win->y, true);
    if (desktop_dock_hint() >= 0) desktop_refresh_dock_hint();
    serial_write(cancel ? "DOOR_KEY_MOVE_CANCELLED\r\n" : "DOOR_KEY_MOVE_CONFIRMED\r\n");
}

static void desktop_keyboard_move(int key) {
    enum { STEP = 24 };
    DoorWindow *win = desktop_window(front_app);
    int x = (int)win->x, y = (int)win->y;
    switch (key) {
    case DOOR_KEY_UP: y -= STEP; break;
    case DOOR_KEY_DOWN: y += STEP; break;
    case DOOR_KEY_LEFT: x -= STEP; break;
    case DOOR_KEY_RIGHT: x += STEP; break;
    case DOOR_KEY_HOME:
        x = (int)(boot_frame.width - win->w) / 2;
        y = (int)(boot_frame.height - win->h) / 2;
        if (desktop_position(win, x, y, false)) serial_write("DOOR_KEY_MOVE_CENTERED\r\n");
        return;
    case DOOR_KEY_PAGE_UP: case DOOR_KEY_PAGE_DOWN:
        /* Use the same bounds as pointer and arrow movement. */
        y = key == DOOR_KEY_PAGE_UP ? 0 : (int)boot_frame.height;
        if (desktop_position(win, x, y, false))
            serial_write(key == DOOR_KEY_PAGE_UP ? "DOOR_KEY_MOVE_TOP\r\n" : "DOOR_KEY_MOVE_BOTTOM\r\n");
        return;
    case 27: desktop_end_keyboard_move(true); return;
    case '\r': case DOOR_KEY_F7: desktop_end_keyboard_move(false); return;
    default: return; /* Do not edit the foreground application while moving it. */
    }
    if (desktop_position(win, x, y, false)) serial_write("DOOR_KEY_MOVE_STEP\r\n");
}

static void desktop_cycle_focus(bool backwards) {
    /* Sidebar controls, dock launchers and the shortcut guide. */
    static const struct { int control; const char *marker; } order[] = {
        {0, "DOOR_DESKTOP_FOCUS_OVERVIEW\r\n"},
        {1, "DOOR_DESKTOP_FOCUS_SYSTEM\r\n"},
        {DOOR_FOCUS_FILES, "DOOR_DESKTOP_FOCUS_FILES\r\n"},
        {2, "DOOR_DESKTOP_FOCUS_TERMINAL\r\n"},
        {3, "DOOR_DESKTOP_FOCUS_CALCULATOR\r\n"},
        {DOOR_FOCUS_SHORTCUTS, "DOOR_DESKTOP_FOCUS_SHORTCUTS\r\n"},
    };
    const unsigned count = sizeof order / sizeof order[0];
    unsigned index = 0;
    while (index < count && order[index].control != desktop_focus) ++index;
    if (index == count) index = backwards ? count - 1 : 0;
    else index = (index + (backwards ? count - 1 : 1)) % count;
    desktop_focus = order[index].control;
    desktop_refresh();
    serial_write(order[index].marker);
}

static void desktop_raise(enum DoorApp app) {
    if (front_app == app) return;
    if (app == APP_TERMINAL) terminal_hidden = false;
    else calc_hidden = false;
    front_app = app;
    dragging = false;
    desktop_refresh();
    serial_write(app == APP_TERMINAL ? "DOOR_APP_FOCUS_TERMINAL\r\n" : "DOOR_APP_FOCUS_CALC\r\n");
}

static void desktop_calc_update(void) {
    char output[12];
    door_calc_text(&calculator, output);
    door_frame_calc_display(&boot_frame, &calc_window, output, calculator.op);
    serial_write("DOOR_CALC_DISPLAY ");
    serial_write(output);
    serial_write("\r\n");
}

static void desktop_calc_key(int key) {
    if (key == 27) {
        calc_open = calc_hidden = dragging = false;
        front_app = terminal_open && !terminal_hidden ? APP_TERMINAL : APP_NONE;
        desktop_refresh();
        serial_write("DOOR_CALC_CLOSED\r\n");
    } else if (door_calc_key(&calculator, key)) {
        door_frame_pointer_hide(&boot_frame);
        desktop_calc_update();
        if (pointer_ready) door_frame_pointer_show(&boot_frame, pointer_x, pointer_y);
    }
}

static void desktop_toggle_start(void) {
    start_open = !start_open;
    dragging = false;
    if (start_open) start_selected = 0;
    desktop_refresh();
    serial_write(start_open ? "DOOR_START_OPEN\r\n" : "DOOR_START_CLOSED\r\n");
}

static void desktop_start_select(unsigned item) {
    if (start_selected == item) return;
    start_selected = item;
    desktop_refresh();
    serial_write("DOOR_START_FOCUS\r\n");
}

static void desktop_action(int action) {
    if (action == 4) { desktop_toggle_start(); return; }
    if (action < 0 || action > 3) return;
    if (action >= 2) reveal_mask = 0;
    const bool menu_was_open = start_open;
    start_open = false;
    if (action == 3 && !calc_open) {
        door_calc_reset(&calculator);
        door_frame_window_center(&boot_frame, &calc_window, true);
        calc_open = true;
        front_app = APP_CALC;
        dragging = false;
        desktop_refresh();
        door_frame_pointer_hide(&boot_frame);
        desktop_calc_update();
        if (pointer_ready) door_frame_pointer_show(&boot_frame, pointer_x, pointer_y);
    } else if (action == 2 && !terminal_open) {
        door_frame_pointer_hide(&boot_frame);
        door_frame_window_center(&boot_frame, &terminal_window, false);
        door_frame_terminal_open(&boot_frame, &terminal_window);
        terminal_open = true;
        front_app = APP_TERMINAL;
        dragging = false;
        desktop_refresh();
        serial_write("DOOR_DESKTOP_TERMINAL\r\n");
    } else if (action >= 2) {
        enum DoorApp app = action == 2 ? APP_TERMINAL : APP_CALC;
        if (menu_was_open && front_app == app) desktop_refresh();
        desktop_raise(app);
    } else if ((unsigned)action != desktop_page || menu_was_open) {
        desktop_page = (unsigned)action;
        desktop_history = false;
        desktop_history_id = 0;
        desktop_refresh();
        serial_write(desktop_page ? "DOOR_DESKTOP_SYSTEM\r\n" : "DOOR_DESKTOP_OVERVIEW\r\n");
    }
}

static void desktop_switch_open_app(void) {
    enum DoorApp target = APP_NONE;
    if (reveal_mask) target = reveal_previous;
    else if (calc_open && front_app != APP_CALC) target = APP_CALC;
    else if (terminal_open && front_app != APP_TERMINAL) target = APP_TERMINAL;
    if (target != APP_NONE) desktop_action(target == APP_TERMINAL ? 2 : 3);
}

static int desktop_close_terminal(void) {
    door_frame_terminal_close();
    terminal_open = terminal_hidden = dragging = false;
    front_app = calc_open && !calc_hidden ? APP_CALC : APP_NONE;
    desktop_refresh();
    serial_write("DOOR_DESKTOP_TERMINAL_CLOSED\r\n");
    return DOOR_CONSOLE_CANCEL_LINE;
}

static bool desktop_inside(const DoorWindow *w, unsigned x, unsigned y) {
    return x >= w->x && x < w->x+w->w && y >= w->y && y < w->y+w->h;
}

static enum DoorApp desktop_hit_app(unsigned x, unsigned y) {
    if (front_app != APP_NONE && desktop_inside(desktop_window(front_app), x, y)) return front_app;
    if (terminal_open && !terminal_hidden && desktop_inside(&terminal_window, x, y)) return APP_TERMINAL;
    if (calc_open && !calc_hidden && desktop_inside(&calc_window, x, y)) return APP_CALC;
    return APP_NONE;
}

static void desktop_minimize(void) {
    if (front_app == APP_TERMINAL) {
        terminal_hidden = true;
        front_app = calc_open && !calc_hidden ? APP_CALC : APP_NONE;
        dragging = false;
        desktop_refresh();
        serial_write("DOOR_APP_MINIMIZED_TERMINAL\r\n");
    } else if (front_app == APP_CALC) {
        calc_hidden = true;
        front_app = terminal_open && !terminal_hidden ? APP_TERMINAL : APP_NONE;
        dragging = false;
        desktop_refresh();
        serial_write("DOOR_APP_MINIMIZED_CALC\r\n");
    }
}

static void desktop_reveal(void) {
    if (reveal_mask) {
        if (reveal_mask & 1u) terminal_hidden = false;
        if (reveal_mask & 2u) calc_hidden = false;
        front_app = reveal_previous;
        reveal_mask = 0;
        desktop_refresh();
        serial_write("DOOR_WORKSPACE_RESTORED\r\n");
    } else {
        const bool terminal_visible = terminal_open && !terminal_hidden;
        const bool calc_visible = calc_open && !calc_hidden;
        if (!(terminal_visible || calc_visible)) return;
        reveal_mask = (terminal_visible ? 1u : 0u) | (calc_visible ? 2u : 0u);
        reveal_previous = front_app;
        if (terminal_visible) terminal_hidden = true;
        if (calc_visible) calc_hidden = true;
        front_app = APP_NONE;
        dragging = false;
        desktop_refresh();
        serial_write("DOOR_WORKSPACE_REVEALED\r\n");
    }
}

static bool files_first_sector_unavailable;

static bool files_read_sector(void *context, uint32_t lba, unsigned char *out) {
    if (!files_reads) return false;
    --files_reads;
    const DoorBlockStatus status = door_block_read(context, lba, out);
    if (lba == 0) files_first_sector_unavailable = status == DOOR_BLOCK_UNAVAILABLE;
    return status == DOOR_BLOCK_OK;
}

static bool files_before(const DoorFileRow *a, const DoorFileRow *b) {
    if (files_view.order == FILES_DISK_ORDER) return a->media_order < b->media_order;
    if (a->directory != b->directory) return a->directory;
    if (files_view.order == FILES_SIZE_ORDER && !a->directory && a->bytes != b->bytes)
        return a->bytes > b->bytes;
    if (files_view.order == FILES_DATE_ORDER && a->modified_date != b->modified_date)
        return a->modified_date > b->modified_date;
    for (unsigned i = 0; i < sizeof a->name; ++i) {
        if (a->name[i] != b->name[i])
            return (unsigned char)a->name[i] < (unsigned char)b->name[i];
        if (!a->name[i]) break;
    }
    return a->media_order < b->media_order;
}

static void files_sort_rows(void) {
    /* Insertion sort over at most 48 local rows. No additional FAT reads. */
    for (unsigned i = 1; i < files_view.count; ++i) {
        const DoorFileRow row = files_view.rows[i];
        unsigned j = i;
        while (j && files_before(&row, &files_view.rows[j-1])) {
            files_view.rows[j] = files_view.rows[j-1];
            --j;
        }
        files_view.rows[j] = row;
    }
}

static void files_list(void) {
    files_view.count = files_view.offset = files_view.selected = 0;
    files_view.limited = false;
    files_view.readable = false;
    if (files_view.mount != FILES_VOLUME_READY) return;
    files_reads = 160;
    DoorFatDirectory dir;
    DoorFatStatus status = door_fat_directory_open(&files_volume, files_view.path, &dir);
    if (status != DOOR_FAT_OK) return;
    DoorFatDirEntry entry;
    while ((status = door_fat_directory_next(&dir, &entry)) == DOOR_FAT_OK) {
        if (files_view.count == DOOR_FILES_CAP) { files_view.limited = true; break; }
        DoorFileRow *row = files_view.rows + files_view.count++;
        row->media_order = files_view.count - 1;
        for (unsigned i = 0; i < sizeof row->name; ++i) row->name[i] = entry.name[i];
        row->directory = (entry.meta.attributes & DOOR_FAT_ATTR_DIRECTORY) != 0;
        row->bytes = entry.meta.size;
        row->modified_date = door_frame_files_date_valid(entry.meta.modified_date)
            ? entry.meta.modified_date : 0;
    }
    files_view.readable = files_view.limited || status == DOOR_FAT_MISSING;
    if (!files_view.readable) files_view.count = 0;
    if (files_view.order != FILES_DISK_ORDER) files_sort_rows();
}

static void files_toggle(void) {
    files_scroll_drag = false;
    if (files_open) {
        files_open = false;
        desktop_refresh();
        serial_write("DOOR_FILES_CLOSED\r\n");
        return;
    }
    if (dragging || keyboard_move || !files_pool) return;
    start_open = false;
    files_open = true;
    files_view.path[0] = 0;
    files_view.preview = FILES_LIST;
    files_view.order = FILES_DISK_ORDER;
    files_reads = 160;
    files_first_sector_unavailable = false;
    const DoorFatStatus status = door_fat_mount(&files_volume, files_read_sector, files_pool);
    files_view.mount = status == DOOR_FAT_OK ? FILES_VOLUME_READY :
                       status == DOOR_FAT_FORMAT ? FILES_VOLUME_INVALID :
                       files_first_sector_unavailable ? FILES_VOLUME_UNAVAILABLE : FILES_VOLUME_IO;
    files_list();
    desktop_refresh();
    serial_write(files_view.mount == FILES_VOLUME_READY
                     ? (files_view.readable ? "DOOR_FILES_ROOT\r\n" : "DOOR_FILES_ROOT_READ_ERROR\r\n") :
                 files_view.mount == FILES_VOLUME_INVALID ? "DOOR_FILES_VOLUME_INVALID\r\n" :
                 files_view.mount == FILES_VOLUME_IO ? "DOOR_FILES_VOLUME_IO\r\n" :
                                                      "DOOR_FILES_NO_VOLUME\r\n");
}

static void files_focus(unsigned row) {
    files_view.selected = row;
    if (row < files_view.offset) files_view.offset = row;
    else if (row >= files_view.offset + DOOR_FILES_ROWS) files_view.offset = row + 1 - DOOR_FILES_ROWS;
}

static void files_change_order(enum DoorFilesOrder order) {
    if (!files_view.count || order == files_view.order) return;
    const unsigned identity = files_view.rows[files_view.selected].media_order;
    files_view.order = order;
    files_sort_rows();
    const unsigned max_offset = files_view.count > DOOR_FILES_ROWS
        ? files_view.count - DOOR_FILES_ROWS : 0;
    if (files_view.offset > max_offset) files_view.offset = max_offset;
    for (unsigned i = 0; i < files_view.count; ++i)
        if (files_view.rows[i].media_order == identity) { files_focus(i); break; }
    desktop_refresh();
    serial_write(order == FILES_NAME_ORDER ? "DOOR_FILES_SORT_NAME\r\n" :
                 order == FILES_SIZE_ORDER ? "DOOR_FILES_SORT_SIZE\r\n" :
                 order == FILES_DATE_ORDER ? "DOOR_FILES_SORT_DATE\r\n" : "DOOR_FILES_SORT_DISK\r\n");
}

enum DoorFilesDestination { FILES_ENTER, FILES_PARENT, FILES_ROOT, FILES_ANCESTOR };

static void files_navigate(enum DoorFilesDestination destination, unsigned ancestor) {
    const bool up = destination != FILES_ENTER;
    unsigned end = 0, level = 0;
    char *path = files_view.path;
    while (path[end]) { if (path[end] == '/') ++level; ++end; }
    char child[sizeof files_view.rows[0].name];
    if (up) {
        if (!end) return;
        unsigned start = end;
        if (destination == FILES_ROOT || destination == FILES_ANCESTOR) {
            // Read just the chosen parent; retain the child and its viewport.
            const unsigned target = destination == FILES_ROOT ? 0 : ancestor;
            if (destination == FILES_ANCESTOR && (!target || target > level)) return;
            level = start = 0;
            while (level < target) {
                while (path[start] != '/') ++start;
                ++start;
                ++level;
            }
            end = start;
            while (path[end] && path[end] != '/') ++end;
        } else {
            while (start && path[start-1] != '/') --start;
        }
        if (end - start >= sizeof child || level >= DOOR_FILES_DEPTH) return;
        for (unsigned i = 0; i < end - start; ++i) child[i] = path[start+i];
        child[end-start] = 0;
        path[start ? start-1 : 0] = 0;
    } else {
        if (files_view.selected >= files_view.count) return;
        const DoorFileRow *row = files_view.rows + files_view.selected;
        const unsigned depth = end ? level + 1 : 0;
        if (!row->directory || depth >= DOOR_FILES_DEPTH) return;
        unsigned len = 0;
        while (row->name[len]) ++len;
        if (end + (end != 0) + len >= sizeof files_view.path) return;
        files_parent_offsets[depth] = files_view.offset;
        if (end) path[end++] = '/';
        for (unsigned i = 0; i <= len; ++i) path[end+i] = row->name[i];
    }
    files_list();
    if (up) {
        // A failed/limited read may not contain the child. Keep the default
        // first row in that case; never restore a stale row index.
        for (unsigned i = 0; i < files_view.count; ++i) {
            const DoorFileRow *row = files_view.rows + i;
            if (!row->directory) continue;
            unsigned j = 0;
            while (child[j] && child[j] == row->name[j]) ++j;
            if (child[j] || row->name[j]) continue;
            const unsigned max_offset = files_view.count > DOOR_FILES_ROWS
                ? files_view.count - DOOR_FILES_ROWS : 0;
            const unsigned previous = files_parent_offsets[level];
            files_view.offset = previous < max_offset ? previous : max_offset;
            files_focus(i);
            break;
        }
    }
    desktop_refresh();
    serial_write(!files_view.readable ? "DOOR_FILES_DIRECTORY_READ_ERROR\r\n" :
                 destination == FILES_ROOT ? "DOOR_FILES_TO_ROOT\r\n" :
                 destination == FILES_ANCESTOR ? "DOOR_FILES_ANCESTOR\r\n" :
                 up ? "DOOR_FILES_PARENT\r\n" : "DOOR_FILES_DIRECTORY\r\n");
}

static void files_refresh_body(void) {
    DoorFrame region;
    door_frame_files_body_damage(&boot_frame, &region);
    door_frame_pointer_hide(&boot_frame);
    door_frame_files(&region, &files_view);
    if (pointer_ready) door_frame_pointer_show(&boot_frame, pointer_x, pointer_y);
}

static void files_select(unsigned row) {
    if (row == files_view.selected) return;
    files_focus(row);
    files_refresh_body();
}

static void files_page(bool down) {
    if (!files_view.count) return;
    const unsigned current = files_view.selected, last = files_view.count - 1;
    const unsigned next = down
        ? (last - current < DOOR_FILES_ROWS ? last : current + DOOR_FILES_ROWS)
        : (current < DOOR_FILES_ROWS ? 0 : current - DOOR_FILES_ROWS);
    if (next != current) files_select(next);
    serial_write(down ? "DOOR_FILES_PAGE_DOWN\r\n" : "DOOR_FILES_PAGE_UP\r\n");
}

static void files_seek(unsigned pixel) {
    if (files_view.count <= DOOR_FILES_ROWS) return;
    const unsigned last = files_view.count - DOOR_FILES_ROWS;
    const unsigned span = DOOR_FILES_TRACK_H - 1;
    const unsigned next = (pixel * last + span / 2) / span;
    if (next == files_view.offset) return;
    files_view.offset = next;
    if (files_view.selected < next) files_view.selected = next;
    else if (files_view.selected >= next + DOOR_FILES_ROWS)
        files_view.selected = next + DOOR_FILES_ROWS - 1;
    files_refresh_body();
    serial_write("DOOR_FILES_LIST_SCROLL\r\n");
}

// Cycle through the visible directory model, not the underlying disk.
static void files_jump_to_letter(int key) {
    unsigned row = files_view.selected;
    const unsigned count = files_view.count;
    if (!count || row >= count) return;
    const int letter = key >= 'a' && key <= 'z' ? key - 'a' + 'A' : key;
    for (unsigned seen = 0; seen < count; ++seen) {
        if (++row == count) row = 0;
        if (files_view.rows[row].name[0] != letter) continue;
        if (row != files_view.selected) files_select(row);
        serial_write("DOOR_FILES_LETTER_MATCH\r\n");
        return;
    }
    serial_write("DOOR_FILES_LETTER_MISS\r\n");
}

static void files_back_from_preview(void) {
    files_view.preview = FILES_LIST;
    desktop_refresh();
    serial_write("DOOR_FILES_PREVIEW_CLOSED\r\n");
}

static void files_set_preview_top(unsigned next) {
    if (next != files_view.preview_top) {
        files_view.preview_top = next;
        files_refresh_body();
    }
    serial_write("DOOR_FILES_PREVIEW_SCROLL\r\n");
}

static void files_zoom_preview(void) {
    if (files_view.preview != FILES_TEXT || !files_view.preview_lines) return;
    door_files_toggle_text_zoom(&files_view);
    desktop_refresh();
    serial_write(files_view.large_text ? "DOOR_FILES_ZOOM_LARGE\r\n" : "DOOR_FILES_ZOOM_NORMAL\r\n");
}

static void files_scroll_preview(int key) {
    const unsigned rows = door_files_preview_rows(&files_view);
    if (files_view.preview != FILES_TEXT || files_view.preview_lines <= rows) return;
    const unsigned last = files_view.preview_lines - rows, old = files_view.preview_top;
    unsigned next = old;
    if (key == DOOR_KEY_HOME) next = 0;
    else if (key == DOOR_KEY_END) next = last;
    else if (key == DOOR_KEY_UP || key == DOOR_KEY_PAGE_UP) {
        const unsigned step = key == DOOR_KEY_UP ? 1 : rows;
        next = old < step ? 0 : old - step;
    } else if (key == DOOR_KEY_DOWN || key == DOOR_KEY_PAGE_DOWN) {
        const unsigned step = key == DOOR_KEY_DOWN ? 1 : rows;
        next = last - old < step ? last : old + step;
    } else return;
    files_set_preview_top(next);
}

/* FAT16 exposes canonical short names here. Only explicit text types
   are eligible; the UTF-8 and control-character checks still apply. */
static bool files_preview_name(const char *name, unsigned len) {
    static const char types[][4] = {"TXT", "LOG", "MD", "CSV", "INI"};
    for (unsigned type = 0; type < sizeof types / sizeof types[0]; ++type) {
        const char *extension = types[type];
        const unsigned width = extension[2] ? 3 : 2;
        if (len <= width + 1 || name[len-width-1] != '.') continue;
        unsigned i = 0;
        while (i < width && name[len-width+i] == extension[i]) ++i;
        if (i == width) return true;
    }
    return false;
}

static void files_open_selected(void) {
    if (files_view.selected >= files_view.count) return;
    const DoorFileRow *row = files_view.rows + files_view.selected;
    if (row->directory) { files_navigate(FILES_ENTER, 0); return; }
    unsigned len = 0;
    while (row->name[len]) ++len;
    files_view.copied = 0;
    files_view.preview_top = files_view.preview_lines = 0;
    files_view.more_text = false;
    /* Keep the accessibility preference in RAM across documents. Only
       the reading position and contents belong to the previous file. */
    files_view.preview = FILES_UNSUPPORTED;
    if (files_preview_name(row->name, len)) {
        char path[sizeof files_view.path + sizeof row->name + 1];
        unsigned n = 0;
        while (files_view.path[n]) { path[n] = files_view.path[n]; ++n; }
        if (n) path[n++] = '/';
        for (unsigned i = 0; i <= len; ++i) path[n+i] = row->name[i];
        files_reads = 160;
        uint32_t bytes = 0;
        size_t copied = 0;
        if (door_fat_prefix(&files_volume, path, files_view.prefix, sizeof files_view.prefix,
                            &copied, &bytes) == DOOR_FAT_OK) {
            if (door_files_prepare_text(&files_view, copied, bytes))
                files_view.preview = FILES_TEXT;
        } else files_view.preview = FILES_READ_ERROR;
    }
    desktop_refresh();
    serial_write(files_view.preview == FILES_TEXT ? "DOOR_FILES_PREVIEW_TEXT\r\n" :
                 files_view.preview == FILES_READ_ERROR ? "DOOR_FILES_PREVIEW_ERROR\r\n" :
                                                          "DOOR_FILES_PREVIEW_UNSUPPORTED\r\n");
}

static bool files_track_hit(unsigned x, unsigned y, unsigned left, unsigned top) {
    const bool scrollable = files_view.preview == FILES_LIST
        ? files_view.count > DOOR_FILES_ROWS
        : files_view.preview == FILES_TEXT &&
          files_view.preview_lines > door_files_preview_rows(&files_view);
    return scrollable && x >= left+DOOR_FILES_TRACK_X &&
        x < left+DOOR_FILES_TRACK_X+DOOR_FILES_TRACK_W &&
        y >= top+DOOR_FILES_TRACK_Y && y < top+DOOR_FILES_TRACK_Y+DOOR_FILES_TRACK_H;
}

static void files_track_seek(unsigned y, bool click) {
    const unsigned start = (boot_frame.height-DOOR_FILES_HEIGHT)/2+DOOR_FILES_TRACK_Y;
    const unsigned span = DOOR_FILES_TRACK_H-1;
    const unsigned pixel = y < start ? 0 : y - start > span ? span : y - start;
    if (files_view.preview == FILES_LIST) files_seek(pixel);
    else if (files_view.preview == FILES_TEXT) {
        const unsigned rows = door_files_preview_rows(&files_view);
        if (files_view.preview_lines <= rows) return;
        const unsigned last = files_view.preview_lines - rows;
        const unsigned next = (pixel * last + span / 2) / span;
        if (click || next != files_view.preview_top) files_set_preview_top(next);
    }
}

static void desktop_start_activate(unsigned item) {
    if (item == DOOR_START_FILES) files_toggle();
    else if (item < DOOR_START_ITEMS) desktop_action(1 + (int)item);
}

static void desktop_toggle_shortcuts(void) {
    if (!shortcuts_open && (start_open || dragging || keyboard_move)) return;
    files_scroll_drag = false;
    shortcuts_open = !shortcuts_open;
    desktop_refresh();
    serial_write(shortcuts_open ? "DOOR_SHORTCUTS_OPEN\r\n" : "DOOR_SHORTCUTS_CLOSED\r\n");
}

static int desktop_click(unsigned x, unsigned y) {
    if (shortcuts_open) {
        if (door_frame_shortcuts_hit(&boot_frame, true, x, y)) desktop_toggle_shortcuts();
        return -1;
    }
    if (files_open) {
        const unsigned left = (boot_frame.width-DOOR_FILES_WIDTH)/2;
        const unsigned top = (boot_frame.height-DOOR_FILES_HEIGHT)/2;
        if (x >= left+616 && x < left+672 && y >= top+17 && y < top+44) files_toggle();
        else if (door_frame_files_help_hit(&boot_frame, x, y)) desktop_toggle_shortcuts();
        else if (files_view.preview == FILES_TEXT && x >= left+DOOR_FILES_ZOOM_X &&
                 x < left+DOOR_FILES_ZOOM_X+DOOR_FILES_ZOOM_W && y >= top+DOOR_FILES_ROOT_Y &&
                 y < top+DOOR_FILES_ROOT_Y+DOOR_FILES_ROOT_H)
            files_zoom_preview();
        else if (files_view.preview == FILES_LIST && files_view.count &&
                 x >= left+DOOR_FILES_OPEN_X && x < left+DOOR_FILES_OPEN_X+DOOR_FILES_OPEN_W &&
                 y >= top+DOOR_FILES_ROOT_Y && y < top+DOOR_FILES_ROOT_Y+DOOR_FILES_ROOT_H)
            files_open_selected();
        else if (files_view.preview == FILES_LIST && x >= left+DOOR_FILES_ROOT_X &&
                 x < left+DOOR_FILES_ROOT_X+DOOR_FILES_ROOT_W && y >= top+DOOR_FILES_ROOT_Y &&
                 y < top+DOOR_FILES_ROOT_Y+DOOR_FILES_ROOT_H) files_navigate(FILES_ROOT, 0);
        else if (x >= left+592 && x < left+664 && y >= top+64 && y < top+88) {
            if (files_view.preview != FILES_LIST) files_back_from_preview();
            else files_navigate(FILES_PARENT, 0);
        } else if (files_view.preview == FILES_LIST && x >= left+DOOR_FILES_PATH_X-2 &&
                   x < left+DOOR_FILES_ROOT_X && y >= top+DOOR_FILES_ROOT_Y &&
                   y < top+DOOR_FILES_ROOT_Y+DOOR_FILES_ROOT_H) {
            const unsigned ancestor = door_frame_files_ancestor(&files_view, x-left);
            if (ancestor) files_navigate(FILES_ANCESTOR, ancestor);
        } else if (files_view.preview == FILES_LIST && y >= top+DOOR_FILES_SORT_Y &&
                   y < top+DOOR_FILES_SORT_Y+DOOR_FILES_SORT_H) {
            if (x >= left+DOOR_FILES_SORT_NAME_X && x < left+DOOR_FILES_SORT_NAME_X+DOOR_FILES_SORT_NAME_W)
                files_change_order(files_view.order == FILES_NAME_ORDER ? FILES_DISK_ORDER : FILES_NAME_ORDER);
            else if (x >= left+DOOR_FILES_SORT_DATE_X && x < left+DOOR_FILES_SORT_DATE_X+DOOR_FILES_SORT_DATE_W)
                files_change_order(files_view.order == FILES_DATE_ORDER ? FILES_DISK_ORDER : FILES_DATE_ORDER);
            else if (x >= left+DOOR_FILES_SORT_SIZE_X && x < left+DOOR_FILES_SORT_SIZE_X+DOOR_FILES_SORT_SIZE_W)
                files_change_order(files_view.order == FILES_SIZE_ORDER ? FILES_DISK_ORDER : FILES_SIZE_ORDER);
        } else if (y >= top+DOOR_FILES_PAGE_Y && y < top+DOOR_FILES_PAGE_Y+DOOR_FILES_PAGE_H) {
            const bool prev = x >= left+DOOR_FILES_PREV_X && x < left+DOOR_FILES_PREV_X+DOOR_FILES_PAGE_W;
            const bool next = x >= left+DOOR_FILES_NEXT_X && x < left+DOOR_FILES_NEXT_X+DOOR_FILES_PAGE_W;
            if (prev || next) {
                if (files_view.preview == FILES_LIST) files_page(next);
                else if (door_files_preview_can_page(&files_view, next))
                    files_scroll_preview(next ? DOOR_KEY_PAGE_DOWN : DOOR_KEY_PAGE_UP);
            }
        } else if (files_track_hit(x, y, left, top)) {
            files_scroll_drag = true;
            files_track_seek(y, true);
        } else if (files_view.preview != FILES_LIST) return -1;
        else if (x >= left+24 &&
                   x < left+(files_view.count > DOOR_FILES_ROWS ? DOOR_FILES_TRACK_X-8 : 672) &&
                   y >= top+120 && y < top+330) {
            const unsigned row = files_view.offset + (y-top-120)/30;
            /* Ignore the gap between rendered rows. A click changes
               focus only; activation uses the explicit Open command. */
            if (row < files_view.count && (y-top-120)%30 < 27) {
                files_select(row);
                serial_write("DOOR_FILES_MOUSE_SELECTED\r\n");
            }
        }
        return -1;
    }
    if (start_open) {
        const int item = door_frame_start_hit(&boot_frame, x, y);
        if (item >= 0) desktop_start_activate((unsigned)item);
        else desktop_toggle_start();
        return -1;
    }
    const enum DoorApp app = desktop_hit_app(x, y);
    if (app == APP_NONE) {
        if (door_frame_shortcuts_hit(&boot_frame, false, x, y)) {
            desktop_toggle_shortcuts();
            return -1;
        }
        const unsigned left = (boot_frame.width-768)/2, top = (boot_frame.height-472)/2;
        if (x >= left+12 && x < left+152 && y >= top+314 && y < top+348) {
            files_toggle();
            return -1;
        }
        const int task = door_frame_desktop_task_hit(&boot_frame, x, y);
        if (task == 6) desktop_arrange();
        else if (task == 5) desktop_reveal();
        else if ((task == 2 && front_app == APP_TERMINAL) ||
                 (task == 3 && front_app == APP_CALC)) desktop_minimize();
        else desktop_action(door_frame_desktop_hit(&boot_frame, x, y));
        return -1;
    }
    desktop_raise(app);
    const DoorWindow *w = desktop_window(app);
    if (door_frame_window_minimize_hit(w, x, y)) desktop_minimize();
    else if (door_frame_window_title_hit(w, x, y)) {
        drag_x = (int)x - (int)w->x;
        drag_y = (int)y - (int)w->y;
        dragging = true;
        drag_moved = false;
    } else if (app == APP_TERMINAL && door_frame_window_close_hit(w, x, y)) {
        return desktop_close_terminal();
    } else if (app == APP_CALC) desktop_calc_key(door_frame_calc_hit(w, x, y));
    return -1;
}
#endif

static int console_read(void) {
    if (inb(COM1 + 5) & 1) return inb(COM1);
#ifdef DOOR_VM_KEYBOARD
    const int key = door_keyboard_vm_poll();
#ifdef DOOR_VM_DESKTOP
    DoorMouseEvent mouse;
    if (door_mouse_vm_take(&mouse) && desktop_active) {
        const unsigned x = pointer_clamp((int)pointer_x + mouse.dx, boot_frame.width);
        const unsigned y = pointer_clamp((int)pointer_y + mouse.dy, boot_frame.height);
        const bool new_position = x != pointer_x || y != pointer_y;
        const int previous_hint = desktop_dock_hint();
        pointer_x = x;
        pointer_y = y;
        const bool click = mouse.left && !pointer_left;
        pointer_left = mouse.left;
        if (files_open && files_scroll_drag) {
            if (new_position) door_frame_pointer_show(&boot_frame, x, y);
            if (!mouse.left) files_scroll_drag = false;
            else if (new_position) files_track_seek(y, false);
        } else if (dragging) {
            DoorWindow *win = desktop_window(front_app);
            if (desktop_position(win, (int)x - drag_x, (int)y - drag_y, false)) {
                drag_moved = true;
            } else if (new_position) door_frame_pointer_show(&boot_frame, x, y);
            if (!mouse.left) {
                dragging = false;
                if (desktop_dock_hint() >= 0) desktop_refresh_dock_hint();
                if (drag_moved) serial_write("DOOR_WINDOW_MOVED\r\n");
            }
        } else {
            if (new_position && previous_hint != desktop_dock_hint()) {
                desktop_refresh_dock_hint();
            } else if (new_position) {
                const int item = start_open ? door_frame_start_hit(&boot_frame, x, y) : -1;
                if (item >= 0 && (unsigned)item != start_selected)
                    desktop_start_select((unsigned)item);
                else door_frame_pointer_show(&boot_frame, x, y);
            }
            if (click && keyboard_move) {
                desktop_end_keyboard_move(true);
            } else if (click) {
                int event = desktop_click(x, y);
                if (event >= 0) return event;
            }
        }
    }
    if (desktop_active && key >= 0) {
        if (keyboard_move) { desktop_keyboard_move(key); return -1; }
        if (shortcuts_open || key == DOOR_KEY_F11) {
            if (key == DOOR_KEY_F11 || key == 27) desktop_toggle_shortcuts();
            return -1;
        }
        if (key == DOOR_KEY_F9) { files_toggle(); return -1; }
        if (files_open) {
            files_scroll_drag = false;
            if (files_view.preview != FILES_LIST) {
                if (key == DOOR_KEY_ALT_F4) files_toggle();
                else if (key == 27 || key == 8 || key == DOOR_KEY_LEFT) files_back_from_preview();
                else if (key == DOOR_KEY_F8) files_zoom_preview();
                else files_scroll_preview(key);
                return -1;
            }
            if (key == 27 || key == DOOR_KEY_ALT_F4) files_toggle();
            else if (key == 8 || key == DOOR_KEY_LEFT) files_navigate(FILES_PARENT, 0);
            else if (key == '/') files_navigate(FILES_ROOT, 0);
            else if (key == DOOR_KEY_F10) files_change_order(files_view.order == FILES_DATE_ORDER ? FILES_DISK_ORDER : (enum DoorFilesOrder)(files_view.order+1));
            else if (key == '\r' || key == DOOR_KEY_RIGHT) files_open_selected();
            else if (files_view.count && (key == DOOR_KEY_HOME || key == DOOR_KEY_END)) {
                const bool last = key == DOOR_KEY_END;
                files_select(last ? files_view.count-1 : 0);
                serial_write(last ? "DOOR_FILES_LAST\r\n" : "DOOR_FILES_FIRST\r\n");
            } else if (key == DOOR_KEY_PAGE_UP || key == DOOR_KEY_PAGE_DOWN)
                files_page(key == DOOR_KEY_PAGE_DOWN);
            else if (key == DOOR_KEY_UP && files_view.selected > 0)
                files_select(files_view.selected-1);
            else if (key == DOOR_KEY_DOWN && files_view.selected + 1 < files_view.count)
                files_select(files_view.selected+1);
            else if ((key >= 'a' && key <= 'z') || (key >= 'A' && key <= 'Z'))
                files_jump_to_letter(key);
            return -1;
        }
        if (key == DOOR_KEY_ALT_TAB || key == DOOR_KEY_ALT_F4) {
            if (start_open || dragging) return -1;
            if (key == DOOR_KEY_ALT_TAB) desktop_switch_open_app();
            else if (front_app == APP_TERMINAL) return desktop_close_terminal();
            else if (front_app == APP_CALC) desktop_calc_key(27);
            return -1;
        }
        if (key == DOOR_KEY_F1 || key == DOOR_KEY_SUPER) {
            if (!dragging) desktop_toggle_start();
            return -1;
        }
        if (key == DOOR_KEY_F7) {
            if (!start_open && !dragging && front_app != APP_NONE) {
                DoorWindow *win = desktop_window(front_app);
                move_origin_x = (int)win->x;
                move_origin_y = (int)win->y;
                const bool had_hint = desktop_dock_hint() >= 0;
                keyboard_move = true;
                desktop_position(win, move_origin_x, move_origin_y, true);
                if (had_hint) desktop_refresh_dock_hint();
                serial_write("DOOR_KEY_MOVE_STARTED\r\n");
            }
            return -1;
        }
        if (key == DOOR_KEY_F8) { desktop_arrange(); return -1; }
        if (key == DOOR_KEY_F2 || key == DOOR_KEY_F3) {
            desktop_action(key == DOOR_KEY_F2 ? 2 : 3);
            return -1;
        }
        if (!start_open && key == DOOR_KEY_F5) { desktop_reveal(); return -1; }
        if (!start_open && key == DOOR_KEY_F4) { desktop_minimize(); return -1; }
        if (key == DOOR_KEY_F6) {
            if (!start_open && terminal_open && !terminal_hidden && calc_open && !calc_hidden)
                desktop_raise(front_app == APP_TERMINAL ? APP_CALC : APP_TERMINAL);
            return -1;
        }
        if (start_open) {
            if (key == 27 || key == 'm' || key == 'M') desktop_toggle_start();
            else if (key == '\r') desktop_start_activate(start_selected);
            else if (key == '\t' || key == DOOR_KEY_DOWN)
                desktop_start_select((start_selected + 1) % DOOR_START_ITEMS);
            else if (key == DOOR_KEY_BACKTAB || key == DOOR_KEY_UP)
                desktop_start_select((start_selected + DOOR_START_ITEMS - 1) % DOOR_START_ITEMS);
            return -1;
        }
        if (key == DOOR_KEY_PAGE_UP || key == DOOR_KEY_PAGE_DOWN) return -1;
        if (key == DOOR_KEY_SCROLL_FIRST || key == DOOR_KEY_SCROLL_LIVE) {
            const bool oldest = key == DOOR_KEY_SCROLL_FIRST;
            if (front_app == APP_TERMINAL && !dragging && door_frame_terminal_scroll_edge(oldest)) {
                desktop_refresh();
                serial_write(oldest ? "DOOR_TERMINAL_SCROLL_FIRST\r\n" :
                                      "DOOR_TERMINAL_SCROLL_LIVE\r\n");
            }
            return -1;
        }
        if (key == DOOR_KEY_SCROLL_UP || key == DOOR_KEY_SCROLL_DOWN) {
            const bool older = key == DOOR_KEY_SCROLL_UP;
            if (front_app == APP_TERMINAL && !dragging && door_frame_terminal_scroll(older)) {
                desktop_refresh();
                serial_write(older ? "DOOR_TERMINAL_SCROLL_UP\r\n" : "DOOR_TERMINAL_SCROLL_DOWN\r\n");
            }
            return -1;
        }
        if (front_app == APP_TERMINAL) {
            switch (key) {
            case DOOR_KEY_UP: return DOOR_CONSOLE_HISTORY_PREVIOUS;
            case DOOR_KEY_DOWN: return DOOR_CONSOLE_HISTORY_NEXT;
            case DOOR_KEY_LEFT: return DOOR_CONSOLE_LEFT;
            case DOOR_KEY_RIGHT: return DOOR_CONSOLE_RIGHT;
            case DOOR_KEY_HOME: return DOOR_CONSOLE_HOME;
            case DOOR_KEY_END: return DOOR_CONSOLE_END;
            case DOOR_KEY_DELETE: return DOOR_CONSOLE_DELETE;
            }
        }
        if (front_app == APP_NONE && desktop_page == 1) {
            if (key == 'h' || key == 'H' || (key == 27 && desktop_history)) {
                desktop_history = !desktop_history;
                desktop_history_id = 0;
                if (desktop_history) {
                    DoorTaskSnapshot snap;
                    door_task_snapshot(&snap);
                    if (snap.count) desktop_history_id = snap.recent[snap.count - 1].id;
                }
                desktop_refresh();
                serial_write(desktop_history ? "DOOR_TASK_VIEW_OPEN\r\n" : "DOOR_TASK_VIEW_CLOSED\r\n");
                return -1;
            }
            if (desktop_history && (key == DOOR_KEY_UP || key == DOOR_KEY_DOWN ||
                                    key == DOOR_KEY_HOME || key == DOOR_KEY_END)) {
                DoorTaskSnapshot snap;
                door_task_snapshot(&snap);
                if (snap.count) {
                    unsigned index = door_task_history_index(&snap, desktop_history_id);
                    if (key == DOOR_KEY_HOME) index = 0;
                    else if (key == DOOR_KEY_END) index = snap.count - 1;
                    else if (key == DOOR_KEY_UP && index) --index;
                    else if (key == DOOR_KEY_DOWN && index + 1 < snap.count) ++index;
                    desktop_history_id = snap.recent[index].id;
                }
                desktop_refresh();
                serial_write("DOOR_TASK_VIEW_NAVIGATED\r\n");
                return -1;
            }
        }
        if ((key >= DOOR_KEY_UP && key <= DOOR_KEY_RIGHT) ||
            (key >= DOOR_KEY_HOME && key <= DOOR_KEY_DELETE)) return -1;
        if (front_app == APP_CALC) { desktop_calc_key(key); return -1; }
        if (front_app == APP_TERMINAL) {
            if (key == 27) return desktop_close_terminal();
            return key == DOOR_KEY_BACKTAB ? -1 : key;
        }
        if (key == 'm' || key == 'M') desktop_toggle_start();
        else if (key == '\t' || key == DOOR_KEY_BACKTAB) desktop_cycle_focus(key == DOOR_KEY_BACKTAB);
        else if (key == '\r' && desktop_focus >= 0) {
            if (desktop_focus == DOOR_FOCUS_FILES) files_toggle();
            else if (desktop_focus == DOOR_FOCUS_SHORTCUTS) desktop_toggle_shortcuts();
            else desktop_action(desktop_focus);
        }
        else if (key == 'c' || key == 'C') desktop_action(3);
        else if (key == 't' || key == 'T') desktop_action(2);
        else if (key == 's' || key == 'S') desktop_action(1);
        else if (key == 'i' || key == 'I') desktop_action(0);
        return -1;
    }
#endif
    if (key == DOOR_KEY_BACKTAB) return -1; /* Not text input for the shell. */
    if (key >= 0 && boot_frame_visible) door_frame_console_start(&boot_frame);
    return key;
#else
    return -1;
#endif
}
#endif

static void serial_write(const char *s) {
    while (*s) {
        unsigned wait = 100000;
        while (!(inb(COM1 + 5) & 0x20) && --wait) {}
        if (!wait) return;
        outb(COM1, (uint8_t)*s++);
    }
}

#if !defined(DOOR_FAULT_VECTOR) && !defined(DOOR_USER_TEST)
static void console_write(const char *s) {
#ifdef DOOR_VM_DESKTOP
    if (terminal_open && (front_app != APP_TERMINAL || start_open || files_open || shortcuts_open)) {
        /* The serial channel shares the shell model, not foreground pixels. */
        door_frame_console_store(s);
        if (!terminal_hidden) desktop_refresh();
        serial_write(s);
        return;
    }
#endif
#ifdef DOOR_VM_KEYBOARD
#ifdef DOOR_VM_DESKTOP
    if (terminal_open && pointer_ready) door_frame_pointer_hide(&boot_frame);
#endif
    door_frame_console_write(s);
#ifdef DOOR_VM_DESKTOP
    if (terminal_open && pointer_ready) door_frame_pointer_show(&boot_frame, pointer_x, pointer_y);
#endif
#endif
    serial_write(s);
}
#endif

static __attribute__((noreturn)) void halt(void) {
    for (;;) __asm__ volatile("cli; hlt" ::: "memory");
}

static void serial_hex(uint64_t value) {
    static const char digits[] = "0123456789abcdef";
    char encoded[17];
    for (unsigned i = 0; i < 16; ++i)
        encoded[i] = digits[(value >> (60u - 4u * i)) & 15u];
    encoded[16] = 0;
    serial_write(encoded);
}

__attribute__((noreturn)) void door_report_exception(uint64_t vector,
                                                      uint64_t error,
                                                      uint64_t rip) {
    serial_write("DOOR_FATAL vector=");
    serial_hex(vector);
    serial_write(" error=");
    serial_hex(error);
    serial_write(" rip=");
    serial_hex(rip);
    if (vector == 14) {
        uint64_t address;
        __asm__ volatile("mov %%cr2, %0" : "=r"(address));
        serial_write(" cr2=");
        serial_hex(address);
    }
    serial_write("\r\n");
    halt();
}

#ifdef DOOR_FAULT_VECTOR
void door_fault_probe(void);
#endif

static PagePool conventional_pool;

static bool kernel_pool_selftest(PagePool *pool, uintptr_t arena, unsigned pages) {
    if (!pool_init_sized(pool, arena, pages)) return false;
    for (unsigned i = 0; i < pages; ++i) {
        uintptr_t frame = pool_alloc(pool);
        if (frame != arena + (uintptr_t)i * DOOR_PAGE_SIZE) return false;
        *(volatile uint64_t *)frame = UINT64_C(0x444f4f5200000000) | i;
    }
    if (pool_alloc(pool) != 0) return false;
    for (unsigned i = 0; i < pages; ++i) {
        uintptr_t frame = arena + (uintptr_t)i * DOOR_PAGE_SIZE;
        if (*(volatile uint64_t *)frame != (UINT64_C(0x444f4f5200000000) | i))
            return false;
        *(volatile uint64_t *)frame = 0;
    }
    if (pool_free(pool, arena + 1) ||
        pool_free(pool, arena + pages * DOOR_PAGE_SIZE) ||
        !pool_free(pool, arena) || pool_free(pool, arena) ||
        pool_alloc(pool) != arena || pool_alloc(pool) != 0)
        return false;
    for (unsigned i = 0; i < pages; ++i)
        if (!pool_free(pool, arena + (uintptr_t)i * DOOR_PAGE_SIZE)) return false;
    return true;
}

_Alignas(16) unsigned char door_stack[DOOR_STACK_SIZE];
__attribute__((noreturn)) void door_enter_kernel(Uintn, Uintn, uint32_t, uint64_t);
bool door_idt_init_and_test(void);
bool door_timer_selftest(void);

__attribute__((noreturn)) void door_kernel_main(Uintn size, Uintn stride,
                                                       uint32_t version,
                                                       uint64_t arena) {
    __asm__ volatile("cli" ::: "memory");
    serial_init();
    volatile uint64_t stack_probe = 0;
    uintptr_t probe = (uintptr_t)&stack_probe;
    uintptr_t low = (uintptr_t)door_stack;
    if (probe < low || probe - low > DOOR_STACK_SIZE - sizeof stack_probe) {
        serial_write("DOOR_BOOT_FAILED kernel stack\r\n");
        halt();
    }
    serial_write("DOOR_KERNEL_STACK_OK 32KiB\r\n");
    DoorMemorySummary memory;
    if (size > sizeof memory_map ||
        !door_memory_map_summary(memory_map, size, stride, version, arena,
                                 DOOR_ARENA_PAGES, &memory) ||
        !memory.conventional_pages) {
        serial_write("DOOR_BOOT_FAILED UEFI memory map\r\n");
        halt();
    }
    serial_write("DOOR_MEMMAP_OK conventional_pages=");
    serial_hex(memory.conventional_pages);
    serial_write("\r\n");
    PagePool bootstrap;
    if (!kernel_pool_selftest(&bootstrap, (uintptr_t)arena, DOOR_POOL_PAGES)) {
        serial_write("DOOR_BOOT_FAILED page pool\r\n");
        halt();
    }
    serial_write("DOOR_PAGE_POOL_OK 16x4KiB\r\n");
    if (!door_segments_init()) {
        serial_write("DOOR_BOOT_FAILED GDT or TSS\r\n");
        halt();
    }
    serial_write("DOOR_SEGMENTS_OK private GDT and TSS\r\n");
    if (!door_idt_init_and_test()) {
        serial_write("DOOR_BOOT_FAILED exception handler\r\n");
        halt();
    }
    serial_write("DOOR_IDT_OK breakpoint returned twice\r\n");
    serial_write("DOOR_IST_OK 16KiB emergency stack\r\n");
    size_t table_frames = 0;
    const uintptr_t table_arena = (uintptr_t)arena + DOOR_POOL_PAGES * DOOR_PAGE_SIZE;
    if (!door_install_paging_and_test(table_arena, &table_frames)) {
        serial_write("DOOR_BOOT_FAILED paging root or alias frames=");
        serial_hex(table_frames);
        serial_write("\r\n");
        halt();
    }
    serial_write("DOOR_PAGING_OK new CR3 and 4KiB alias\r\n");
    serial_write("DOOR_PAGING_OWNED frames=");
    serial_hex(table_frames);
    serial_write("\r\n");
#ifdef DOOR_VM_USER_FILE
    const unsigned reserve_pages = DOOR_LAB_POOL_PAGES;
#else
    const unsigned reserve_pages = DOOR_CONVENTIONAL_POOL_PAGES;
#endif
    const uintptr_t conventional = door_memory_pick_extent(memory_map, size, stride,
                                                            reserve_pages);
    if (!door_writable_identity_range(conventional, reserve_pages) ||
        !kernel_pool_selftest(&conventional_pool, conventional, reserve_pages)) {
        serial_write("DOOR_BOOT_FAILED conventional page pool\r\n");
        halt();
    }
#ifdef DOOR_VM_USER_FILE
    serial_write("DOOR_CONVENTIONAL_POOL_OK 2048x4KiB\r\n");
#else
    serial_write("DOOR_CONVENTIONAL_POOL_OK 64x4KiB\r\n");
#endif
    if (!door_timer_selftest()) {
        serial_write("DOOR_BOOT_FAILED APIC timer\r\n");
        halt();
    }
    serial_write("DOOR_TIMER_OK periodic APIC interrupts\r\n");
#ifdef DOOR_VM_USER_FILE
    if (!door_task_pressure_selftest(&conventional_pool)) {
        serial_write("DOOR_BOOT_FAILED task allocation rollback\r\n");
        halt();
    }
    serial_write("DOOR_TASK_PRESSURE_OK partial allocation reclaimed; user task recovered\r\n");
    serial_write("DOOR_APP_DATA_PRESSURE_OK data mapping rolled back and page cleared\r\n");
    serial_write("DOOR_PE_SECTION_PRESSURE_OK partial section unmapped and pages cleared\r\n");
    serial_write("DOOR_PE_SHORT_READ_OK dirty frames cleared; retry succeeded\r\n");
#endif
    serial_write("DOOR_USER_START ring3 probe\r\n");
    DoorUserFault user_fault;
    PagePoolSnapshot before_probes;
    pool_snapshot(&conventional_pool, &before_probes);
#ifdef DOOR_USER_TEST
    if (door_run_isolated_user_probe(&conventional_pool, true, &user_fault) != DOOR_PROBE_FAULT ||
        !pool_unchanged(&conventional_pool, &before_probes)) {
        serial_write("DOOR_BOOT_FAILED user fault cleanup\r\n");
        halt();
    }
    serial_write("DOOR_USER_FAULT vector=");
    serial_hex(user_fault.vector);
    serial_write(" error=");
    serial_hex(user_fault.error);
    serial_write(" rip=");
    serial_hex(user_fault.rip);
    if (user_fault.vector == 14) {
        serial_write(" cr2=");
        serial_hex(user_fault.address);
    }
    serial_write("\r\n");
#endif
    const uint64_t probe_id = door_task_begin(DOOR_TASK_BOOT_PROBE);
    if (!probe_id || door_run_isolated_user_probe(&conventional_pool, false, &user_fault) != DOOR_PROBE_OK ||
        !pool_unchanged(&conventional_pool, &before_probes) ||
        !door_task_finish(probe_id, DOOR_TASK_BOOT_VERIFIED, 0, true, 0)) {
        serial_write("DOOR_BOOT_FAILED isolated user probe\r\n");
        halt();
    }
    serial_write("DOOR_USER_OK ring3 returned through TSS stack\r\n");
    serial_write("DOOR_USER_REGS_OK clean GPR x87 SSE\r\n");
    serial_write("DOOR_SYSCALL_OK version echo unknown\r\n");
    if (!door_scheduler_selftest(&conventional_pool)) {
        serial_write("DOOR_BOOT_FAILED cooperative scheduler\r\n");
        halt();
    }
    serial_write("DOOR_SCHEDULER_OK round robin and fault cleanup\r\n");
    if (!door_preemption_selftest(&conventional_pool)) {
        serial_write("DOOR_BOOT_FAILED timer preemption\r\n");
        halt();
    }
    serial_write("DOOR_PREEMPTION_OK timer stopped two spinning tasks\r\n");
    serial_write("DOOR_MIXED_RUNQUEUE_OK preempted and cooperative tasks\r\n");
#ifdef DOOR_USER_TEST
    serial_write("DOOR_USER_RECOVERED second task exited\r\n");
#endif
#ifdef DOOR_FAULT_VECTOR
    door_fault_probe();
    serial_write("DOOR_BOOT_FAILED expected fault did not occur\r\n");
#else
#ifndef DOOR_USER_TEST
    if (!door_archive_valid(door_boot_archive)) {
        serial_write("DOOR_BOOT_FAILED initramfs\r\n");
        halt();
    }
    serial_write("DOOR_INITRAMFS_OK validated boot archive\r\n");
    uint64_t span;
    if (door_frame_span(&boot_frame, &span)) {
        const uintptr_t first = (uintptr_t)boot_frame.base & ~(uintptr_t)(DOOR_PAGE_SIZE - 1);
        const uint64_t coverage = boot_frame.base - first + span;
        const unsigned pages = (unsigned)((coverage + DOOR_PAGE_SIZE - 1) / DOOR_PAGE_SIZE);
        if (door_writable_identity_range(first, pages)) {
            door_frame_draw(&boot_frame);
#ifdef DOOR_VM_KEYBOARD
            boot_frame_visible = true;
#endif
            __asm__ volatile("sfence" ::: "memory");
            serial_write("DOOR_GFX_READY kernel framebuffer\r\n");
        } else {
            serial_write("DOOR_GFX_SKIPPED framebuffer not mapped\r\n");
        }
    } else {
        serial_write("DOOR_GFX_SKIPPED unsupported framebuffer\r\n");
    }
#endif
    serial_write("DOOR_KERNEL_READY after ExitBootServices\r\n");
#ifndef DOOR_USER_TEST
    const DoorBootFacts boot_facts = {memory.conventional_pages, (unsigned)table_frames,
                                     conventional_pool.pages};
    const DoorConsoleInfo info = {&boot_facts, door_boot_archive, &conventional_pool};
#ifdef DOOR_VM_KEYBOARD
    const bool ps2_keyboard = door_keyboard_vm_init();
    if (ps2_keyboard) serial_write("DOOR_KBD_READY translated PS/2\r\n");
    else serial_write("DOOR_KBD_SKIPPED PS/2 controller or keyboard handshake failed\r\n");
#ifdef DOOR_VM_DESKTOP
    keyboard_ready = ps2_keyboard;
    files_pool = &conventional_pool;
    desktop_boot_facts = &boot_facts;
    if (boot_frame_visible && boot_frame.width >= 800 && boot_frame.height >= 560) {
        pointer_ready = door_mouse_vm_init();
        desktop_active = door_frame_desktop(&boot_frame, 0, desktop_boot_facts,
                                            keyboard_ready, pointer_ready, false, 0);
        if (desktop_active) {
            door_frame_files_entry(&boot_frame);
            door_frame_shortcuts_button(&boot_frame);
        }
    }
    if (desktop_active) serial_write("DOOR_DESKTOP_READY\r\n");
    if (desktop_active && pointer_ready) {
        pointer_x = boot_frame.width / 2;
        pointer_y = boot_frame.height / 2;
        door_frame_pointer_show(&boot_frame, pointer_x, pointer_y);
        serial_write("DOOR_POINTER_READY translated PS/2\r\n");
    } else if (desktop_active) serial_write("DOOR_POINTER_SKIPPED PS/2 mouse handshake failed\r\n");
#endif
#endif
    door_console_run(&info, console_read, console_write);
#endif
#endif
    halt();
}

Status efi_main(Handle image, SystemTable *system) {
    BootServices *boot = system->boot;
    uint64_t arena = 0;
    Status reserve_status = boot->allocate_pages(EFI_ALLOCATE_ANY_PAGES,
                                                 EFI_LOADER_DATA,
                                                 DOOR_ARENA_PAGES, &arena);
    if (reserve_status) return reserve_status;
#if !defined(DOOR_FAULT_VECTOR) && !defined(DOOR_USER_TEST)
    capture_frame(boot);
#endif
    for (unsigned attempt = 0; attempt != 2; ++attempt) {
        Uintn size = sizeof memory_map, key, descriptor_size;
        uint32_t descriptor_version;
        Status status = boot->get_memory_map(&size, memory_map, &key,
                                              &descriptor_size,
                                              &descriptor_version);
        if (status) {
            if (!attempt) return status;
            break;
        }
        status = boot->exit_boot_services(image, key);
        if (status == 0) door_enter_kernel(size, descriptor_size, descriptor_version, arena);
        if (status != INVALID_PARAMETER) break;
    }
    /* Firmware can have partially shut down after a failed exit. */
    serial_init();
    serial_write("DOOR_BOOT_FAILED\r\n");
    halt();
}
