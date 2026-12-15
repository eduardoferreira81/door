#ifndef DOOR_FRAMEBUFFER_H
#define DOOR_FRAMEBUFFER_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

enum { DOOR_PIXEL_RGB = 0, DOOR_PIXEL_BGR = 1 };
typedef struct {
    uint64_t base, bytes;
    uint32_t width, height, stride, format;
#ifdef DOOR_VM_DESKTOP
    /* Optional, half-open draw region. Cursor save/restore uses the full frame. */
    bool clipped;
    unsigned clip_x0, clip_y0, clip_x1, clip_y1;
#endif
} DoorFrame;

bool door_frame_span(const DoorFrame *, uint64_t *bytes);
/* Caller first validates span and mapping. */
void door_frame_draw(const DoorFrame *);
#ifdef DOOR_VM_DESKTOP
#include "system_snapshot.h"
typedef struct { unsigned x, y, w, h; } DoorWindow;
enum {
    DOOR_FILES_ROWS = 7, DOOR_FILES_CAP = 48, DOOR_FILES_PREFIX = 1024,
    DOOR_FILES_TEXT_ROWS = 11, DOOR_FILES_TEXT_COLS = 50,
    DOOR_FILES_LARGE_ROWS = 8, DOOR_FILES_LARGE_COLS = 33,
    DOOR_FILES_ZOOM_X = 506, DOOR_FILES_ZOOM_W = 76,
    DOOR_FILES_WIDTH = 696, DOOR_FILES_HEIGHT = 376,
    DOOR_FILES_SORT_Y = 98, DOOR_FILES_SORT_H = 22,
    DOOR_FILES_SORT_NAME_X = 32, DOOR_FILES_SORT_NAME_W = 90,
    DOOR_FILES_SORT_DATE_X = 368, DOOR_FILES_SORT_DATE_W = 125,
    DOOR_FILES_SORT_SIZE_X = 504, DOOR_FILES_SORT_SIZE_W = 94,
    DOOR_FILES_PATH_X = 55, DOOR_FILES_OPEN_X = 424, DOOR_FILES_OPEN_W = 76,
    DOOR_FILES_ROOT_X = 512, DOOR_FILES_ROOT_Y = 64,
    DOOR_FILES_ROOT_W = 72, DOOR_FILES_ROOT_H = 24,
    DOOR_FILES_PREV_X = 470, DOOR_FILES_NEXT_X = 573,
    DOOR_FILES_TRACK_X = 646, DOOR_FILES_TRACK_Y = 120,
    DOOR_FILES_TRACK_W = 16, DOOR_FILES_TRACK_H = 200,
    DOOR_FILES_PAGE_Y = 342, DOOR_FILES_PAGE_W = 99, DOOR_FILES_PAGE_H = 25,
};
enum DoorFilesOrder { FILES_DISK_ORDER, FILES_NAME_ORDER, FILES_SIZE_ORDER, FILES_DATE_ORDER };
bool door_frame_files_date_valid(uint16_t packed);
enum DoorFilesPreview { FILES_LIST, FILES_TEXT, FILES_UNSUPPORTED, FILES_READ_ERROR };
enum DoorFilesMount { FILES_VOLUME_UNAVAILABLE, FILES_VOLUME_INVALID, FILES_VOLUME_IO, FILES_VOLUME_READY };
typedef struct {
    char name[13];
    uint32_t bytes;
    uint16_t modified_date;
    bool directory;
    unsigned media_order;
} DoorFileRow;
typedef struct {
    char path[52];
    DoorFileRow rows[DOOR_FILES_CAP];
    unsigned count, selected, offset;
    enum DoorFilesPreview preview;
    enum DoorFilesOrder order;
    unsigned char prefix[DOOR_FILES_PREFIX];
    size_t copied, preview_start;
    unsigned preview_top, preview_lines;
    bool more_text, large_text;
    enum DoorFilesMount mount;
    bool readable, limited;
} DoorFilesView;
unsigned door_frame_files_ancestor(const DoorFilesView *, unsigned x);
void door_frame_files_entry(const DoorFrame *);
void door_frame_shortcuts_button(const DoorFrame *);
void door_frame_shortcuts_panel(const DoorFrame *, bool files);
bool door_frame_files_help_hit(const DoorFrame *, unsigned x, unsigned y);
bool door_frame_shortcuts_hit(const DoorFrame *, bool close, unsigned x, unsigned y);
void door_frame_files(const DoorFrame *, const DoorFilesView *);
void door_frame_files_body_damage(const DoorFrame *, DoorFrame *);
unsigned door_files_preview_rows(const DoorFilesView *);
void door_files_toggle_text_zoom(DoorFilesView *);
bool door_files_preview_can_page(const DoorFilesView *, bool down);
bool door_files_prepare_text(DoorFilesView *, size_t copied, uint32_t file_bytes);
void door_frame_window_damage(const DoorFrame *, DoorFrame *draw,
                              const DoorWindow *before, const DoorWindow *after);
void door_frame_window_center(const DoorFrame *, DoorWindow *, bool calculator);
bool door_frame_window_move(const DoorFrame *, DoorWindow *, int x, int y);
void door_frame_window_move_hint(const DoorFrame *, const DoorWindow *);
bool door_frame_window_title_hit(const DoorWindow *, unsigned x, unsigned y);
bool door_frame_window_minimize_hit(const DoorWindow *, unsigned x, unsigned y);
void door_frame_desktop_reveal(const DoorFrame *, bool restoring);
void door_frame_desktop_arrange(const DoorFrame *, bool enabled);
int door_frame_desktop_task_hit(const DoorFrame *, unsigned x, unsigned y);
void door_frame_desktop_hint(const DoorFrame *, unsigned action, bool enabled);
void door_frame_desktop_hint_damage(const DoorFrame *, DoorFrame *);
void door_frame_desktop_task(const DoorFrame *, unsigned action, bool active, bool hidden);
bool door_frame_window_close_hit(const DoorWindow *, unsigned x, unsigned y);
bool door_frame_desktop(const DoorFrame *, unsigned page, const DoorBootFacts *boot,
                        bool keyboard_ready, bool pointer_ready, bool history, uint64_t selected_id);
void door_frame_terminal_open(const DoorFrame *, const DoorWindow *);
void door_frame_terminal_repaint(const DoorFrame *, const DoorWindow *, bool active);
void door_frame_console_store(const char *);
void door_frame_terminal_close(void);
bool door_frame_terminal_scroll(bool older);
bool door_frame_terminal_scroll_edge(bool oldest);
enum { DOOR_FOCUS_FILES = 5, DOOR_FOCUS_SHORTCUTS = 7 };
void door_frame_desktop_focus(const DoorFrame *, unsigned control);
void door_frame_calc_paint(const DoorFrame *, const DoorWindow *, bool active);
void door_frame_calc_display(const DoorFrame *, const DoorWindow *, const char *digits, char op);
int door_frame_calc_hit(const DoorWindow *, unsigned x, unsigned y);
enum { DOOR_START_FILES = 3, DOOR_START_ITEMS = 4 };
void door_frame_start_menu(const DoorFrame *, unsigned selected);
int door_frame_start_hit(const DoorFrame *, unsigned x, unsigned y);
int door_frame_desktop_hit(const DoorFrame *, unsigned x, unsigned y);
void door_frame_pointer_hide(const DoorFrame *);
void door_frame_pointer_show(const DoorFrame *, unsigned x, unsigned y);
#endif
#ifdef DOOR_VM_KEYBOARD
void door_frame_console_start(const DoorFrame *);
void door_frame_console_write(const char *);
#endif
#endif
