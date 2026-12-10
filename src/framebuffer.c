#include "framebuffer.h"

bool door_frame_span(const DoorFrame *f, uint64_t *bytes) {
    const uint64_t limit = UINT64_C(1) << 32;
    if (!f->base || (f->base & 3u) || f->base >= limit ||
        f->width < 320 || f->height < 240 || f->width > 4096 || f->height > 2160 ||
        f->stride < f->width || f->stride > 8192 || f->format > DOOR_PIXEL_BGR)
        return false;
    const uint64_t need = (uint64_t)f->stride * f->height * 4;
    if (need > f->bytes || need > limit - f->base) return false;
    *bytes = need;
    return true;
}

typedef struct { uint32_t x0, y0, x1, y1; } Rect;

static uint32_t pixel(const DoorFrame *f, uint32_t color) {
    if (f->format == DOOR_PIXEL_BGR) return color;
    return ((color & 0xffu) << 16) | (color & 0xff00u) | ((color >> 16) & 0xffu);
}

static void fill(const DoorFrame *f, Rect r, uint32_t rgb) {
    volatile uint32_t *const video = (volatile uint32_t *)(uintptr_t)f->base;
    const uint32_t color = pixel(f, rgb);
    for (uint32_t y = r.y0; y < r.y1; ++y) {
        volatile uint32_t *row = video + (uint64_t)y * f->stride;
        for (uint32_t x = r.x0; x < r.x1; ++x) row[x] = color;
    }
}

/* Rows are five bits wide, most significant pixel on the left. */
static const unsigned char letters[26][7] = {
    {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30}, {14,17,16,16,16,17,14},
    {30,17,17,17,17,17,30}, {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16},
    {14,17,16,23,17,17,15}, {17,17,17,31,17,17,17}, {14,4,4,4,4,4,14},
    {7,2,2,2,18,18,12},     {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17}, {17,25,21,19,17,17,17}, {14,17,17,17,17,17,14},
    {30,17,17,30,16,16,16}, {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17},
    {15,16,16,14,1,1,30},   {31,4,4,4,4,4,4},      {17,17,17,17,17,17,14},
    {17,17,17,17,17,10,4},  {17,17,17,21,21,21,10}, {17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4},     {31,1,2,4,8,16,31},
};

static void label_at(const DoorFrame *f, uint32_t left, uint32_t top, uint32_t scale,
                     const char *text, uint32_t count, uint32_t color) {
    for (uint32_t n = 0; n < count; ++n, left += 6 * scale) {
        const char c = text[n];
        if (c < 'A' || c > 'Z') continue;
        for (uint32_t y = 0; y < 7; ++y) {
            const unsigned row = letters[(unsigned)(c - 'A')][y];
            for (uint32_t x = 0; x < 5; ++x) {
                if (!(row & (16u >> x))) continue;
                const uint32_t px = left + x * scale, py = top + y * scale;
                fill(f, (Rect){px, py, px + scale, py + scale}, color);
            }
        }
    }
}

static void label(const DoorFrame *f, uint32_t top, uint32_t scale,
                  const char *text, uint32_t color) {
    uint32_t count = 0;
    while (count < 32 && text[count]) ++count;
    if (!count || count == 32 || !scale || scale > 32 || top > f->height) return;
    const uint32_t width = (count * 6 - 1) * scale;
    if (width > f->width || 7 * scale > f->height - top) return;
    label_at(f, (f->width - width) / 2, top, scale, text, count, color);
}

void door_frame_draw(const DoorFrame *f) {
    const uint32_t w = f->width, h = f->height;
    const uint32_t unit = h / 32;
    const uint32_t u = unit < w / 20 ? unit : w / 20, cx = w / 2, cy = h / 2;
    fill(f, (Rect){0, 0, w, h}, 0x101b2d);
    fill(f, (Rect){0, 0, w, h / 48}, 0x42e2c3);
    fill(f, (Rect){cx - 5*u, cy - 7*u, cx + 5*u, cy + 7*u}, 0x42e2c3);
    fill(f, (Rect){cx - 4*u, cy - 6*u, cx + 4*u, cy + 7*u}, 0x101b2d);
    fill(f, (Rect){cx - 3*u, cy - 5*u, cx + 3*u, cy + 7*u}, 0x28618a);
    fill(f, (Rect){cx + u, cy + u, cx + 2*u, cy + 2*u}, 0xf4cb62);
    fill(f, (Rect){cx - 7*u, cy + 7*u, cx + 7*u, cy + 8*u}, 0x42e2c3);
    label(f, cy + 9*u, u / 4, "DOOR", 0xe7f6ff);
    label(f, cy + 12*u, u / 6, "KERNEL ATIVO", 0x89abc7);
}

#ifdef DOOR_VM_DESKTOP
#include "desktop_labels.h"

static void round_box(const DoorFrame *f, unsigned x, unsigned y, unsigned w,
                      unsigned h, unsigned r, uint32_t color) {
    for (unsigned row = 0; row < h; ++row) {
        const unsigned edge = row < h - 1 - row ? row : h - 1 - row;
        unsigned inset = 0;
        if (edge < r) {
            const unsigned dy = r - edge;
            while (inset < r && (r - inset) * (r - inset) + dy * dy > r * r) ++inset;
        }
        fill(f, (Rect){x + inset, y + row, x + w - inset, y + row + 1}, color);
    }
}

static uint32_t ink_over(uint32_t bg, uint32_t fg, unsigned alpha) {
    uint32_t result = 0;
    for (unsigned shift = 0; shift < 24; shift += 8) {
        const unsigned b = (bg >> shift) & 255u, f = (fg >> shift) & 255u;
        result |= ((b * (15 - alpha) + f * alpha + 7) / 15) << shift;
    }
    return result;
}

static void desk_text(const DoorFrame *f, unsigned x, unsigned y, const DeskLabel *label,
                      uint32_t color) {
    if (!label->width || !label->height || x > f->width || y > f->height ||
        label->width > f->width - x || label->height > f->height - y) return;
    volatile uint32_t *const video = (volatile uint32_t *)(uintptr_t)f->base;
    const uint32_t ink = pixel(f, color);
    const unsigned area = label->width * label->height;
    unsigned index = 0;
    for (unsigned i = 0; i < label->length; ++i) {
        const uint8_t run = label->runs[i];
        const unsigned n = (run >> 4) + 1, alpha = run & 15u;
        if (n > area - index) return;
        if (!alpha) { index += n; continue; }
        for (unsigned j = 0; j < n; ++j, ++index) {
            const unsigned row = index / label->width, col = index % label->width;
            volatile uint32_t *dot = video + (uint64_t)(y + row) * f->stride + x + col;
            *dot = alpha == 15 ? ink : ink_over(*dot, ink, alpha);
        }
    }
}

/* A native framebuffer preview. Every input and repaint runs under Door,
 * but this is not yet a compositor or a window manager. */
bool door_frame_desktop(const DoorFrame *f, unsigned page) {
    if (f->width < 800 || f->height < 560 || page > 1) return false;
    const unsigned x = (f->width - 768) / 2, y = (f->height - 472) / 2;
    for (unsigned row = 0; row < f->height; ++row) {
        const uint32_t shade = 18 - 8 * row / f->height;
        const uint32_t color = ((shade + 2) << 16) | ((shade + 1) << 8) | (shade + 14);
        fill(f, (Rect){0, row, f->width, row + 1}, color);
    }

    const uint32_t light = 0xf3efff, muted = 0xa4a3bc, lilac = 0xc1acff;
    round_box(f, x, y, 768, 56, 18, 0x24233a);
    round_box(f, x + 16, y + 13, 30, 30, 8, lilac);
    fill(f, (Rect){x+26, y+20, x+37, y+38}, 0x302454);
    fill(f, (Rect){x+28, y+22, x+35, y+38}, 0x8f76db);
    desk_text(f, x + 58, y + 21, &label_brand, light);
    round_box(f, x + 594, y + 15, 158, 26, 10, 0x303349);
    round_box(f, x + 606, y + 23, 10, 10, 4, 0x92e4c2);
    desk_text(f, x + 625, y + 22, &label_session, light);

    round_box(f, x, y + 72, 164, 336, 18, 0x24233a);
    desk_text(f, x + 16, y + 98, &label_workspace, muted);
    round_box(f, x + 12, y + (page ? 159 : 116), 140, 36, 9, 0x514073);
    desk_text(f, x + 21, y + 127, &label_overview, page ? muted : light);
    desk_text(f, x + 21, y + 171, &label_system, page ? light : muted);

    round_box(f, x + 180, y + 72, 588, 336, 20, 0x302745);
    if (!page) {
        /* Nested door contours give the workspace a visual signature. */
        for (unsigned i = 0; i < 5; ++i) {
            const unsigned start = 510 + i * 16;
            const uint32_t color = 0x493866 + i * 0x0b0a10;
            round_box(f, x + start, y + 110 + i * 17, 208 - i * 31,
                      238 - i * 27, 24 - i * 3, color);
        }
        round_box(f, x + 650, y + 242, 9, 9, 4, 0xe6d8ff);
        desk_text(f, x + 213, y + 126, &label_eyebrow, lilac);
        desk_text(f, x + 209, y + 164, &label_title, light);
        desk_text(f, x + 213, y + 235, &label_tagline, light);
        desk_text(f, x + 213, y + 275, &label_hint, muted);
    } else {
        desk_text(f, x + 213, y + 122, &label_page_system, light);
        round_box(f, x + 213, y + 177, 522, 63, 12, 0x3e3458);
        desk_text(f, x + 229, y + 191, &label_kernel, lilac);
        desk_text(f, x + 229, y + 209, &label_native, light);
        round_box(f, x + 213, y + 253, 522, 63, 12, 0x3e3458);
        desk_text(f, x + 229, y + 267, &label_environment, lilac);
        desk_text(f, x + 229, y + 284, &label_virtual, light);
    }

    round_box(f, x, y + 426, 768, 46, 15, 0x24233a);
    round_box(f, x + 15, y + 436, 24, 26, 7, 0x3b3259);
    round_box(f, x + 194, y + 436, 24, 26, 7, 0x3b3259);
    round_box(f, x + 360, y + 436, 24, 26, 7, 0x3b3259);
    desk_text(f, x + 24, y + 443, &label_key_i, light);
    desk_text(f, x + 202, y + 443, &label_key_s, light);
    desk_text(f, x + 368, y + 443, &label_key_t, light);
    desk_text(f, x + 50, y + 442, &label_overview, muted);
    desk_text(f, x + 229, y + 443, &label_system, muted);
    desk_text(f, x + 395, y + 442, &label_terminal, muted);
    round_box(f, x + 531, y + 436, 24, 26, 7, 0x3b3259);
    desk_text(f, x + 539, y + 443, &label_key_c, light);
    desk_text(f, x + 567, y + 442, &label_calculator, muted);
    __asm__ volatile("sfence" ::: "memory");
    return true;
}
enum { CURSOR_WIDTH = 12, CURSOR_HEIGHT = 17 };
static struct {
    unsigned x, y, width, height;
    bool visible;
    uint32_t saved[CURSOR_HEIGHT][CURSOR_WIDTH];
} cursor;

void door_frame_pointer_hide(const DoorFrame *f) {
    if (!cursor.visible) return;
    volatile uint32_t *const video = (volatile uint32_t *)(uintptr_t)f->base;
    for (unsigned dy = 0; dy < cursor.height; ++dy) {
        volatile uint32_t *row = video + (uint64_t)(cursor.y + dy) * f->stride + cursor.x;
        for (unsigned dx = 0; dx < cursor.width; ++dx) row[dx] = cursor.saved[dy][dx];
    }
    cursor.visible = false;
    __asm__ volatile("sfence" ::: "memory");
}

void door_frame_pointer_show(const DoorFrame *f, unsigned x, unsigned y) {
    static const char *const shape[CURSOR_HEIGHT] = {
        "#", "##", "#.#", "#..#", "#...#", "#....#", "#.....#", "#......#",
        "#.......#", "#........#", "#.........#", "#......#####",
        "#.#...#", "## #...#", "#  #...#", "    #...#", "    ####",
    };
    door_frame_pointer_hide(f);
    if (x >= f->width || y >= f->height) return;
    cursor.x = x;
    cursor.y = y;
    cursor.width = f->width - x < CURSOR_WIDTH ? f->width - x : CURSOR_WIDTH;
    cursor.height = f->height - y < CURSOR_HEIGHT ? f->height - y : CURSOR_HEIGHT;
    volatile uint32_t *const video = (volatile uint32_t *)(uintptr_t)f->base;
    const uint32_t light = pixel(f, 0xffffff), dark = pixel(f, 0x0b0814);
    for (unsigned dy = 0; dy < cursor.height; ++dy) {
        volatile uint32_t *row = video + (uint64_t)(y + dy) * f->stride + x;
        bool drawn = true;
        for (unsigned dx = 0; dx < cursor.width; ++dx) {
            cursor.saved[dy][dx] = row[dx];
            if (drawn) {
                const char c = shape[dy][dx];
                if (!c) drawn = false;
                else if (c == '#' || c == '.') row[dx] = c == '#' ? dark : light;
            }
        }
    }
    cursor.visible = true;
    __asm__ volatile("sfence" ::: "memory");
}

/* Keyboard focus is distinct from the currently displayed page. */
void door_frame_desktop_focus(const DoorFrame *f, unsigned control) {
    if (control > 3) return;
    const unsigned x = (f->width - 768) / 2;
    const unsigned y = (f->height - 472) / 2;
    const unsigned left = x + (control == 3 ? 522 : control == 2 ? 352 : 8);
    const unsigned top = y + (control >= 2 ? 430 : control == 1 ? 156 : 113);
    const unsigned width = control >= 2 ? 161 : 148;
    const unsigned height = control >= 2 ? 37 : 42;
    const unsigned right = left + width, bottom = top + height;
    const uint32_t ring = 0xd6c5ff;
    fill(f, (Rect){left+3,top,right-3,top+2}, ring);
    fill(f, (Rect){left+3,bottom-2,right-3,bottom}, ring);
    fill(f, (Rect){left,top+3,left+2,bottom-3}, ring);
    fill(f, (Rect){right-2,top+3,right,bottom-3}, ring);
    __asm__ volatile("sfence" ::: "memory");
}

int door_frame_desktop_hit(const DoorFrame *f, unsigned x, unsigned y) {
    const unsigned left = (f->width - 768) / 2, top = (f->height - 472) / 2;
    if (x < left || y < top) return -1;
    x -= left;
    y -= top;
    if (x >= 12 && x < 152) {
        if (y >= 116 && y < 152) return 0;
        if (y >= 159 && y < 195) return 1;
    }
    if (y >= 426 && y < 472) {
        if (x < 180) return 0;
        if (x < 348) return 1;
        if (x < 520) return 2;
        if (x < 690) return 3;
    }
    return -1;
}
#endif

#ifdef DOOR_VM_KEYBOARD

enum { TERM_COLS = 80, TERM_ROWS = 20, TERM_MARGIN = 8,
       TERM_BACK = 0x101b2d, TERM_FORE = 0xe7f6ff };

static struct {
    const DoorFrame *frame;
    unsigned x, y, scale, cols, rows, col, row;
    char cells[TERM_ROWS][TERM_COLS];
} term;

static unsigned glyph_bits(char c, unsigned y) {
    static const unsigned char digits[10][7] = {
        {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14}, {14,17,1,2,4,8,31},
        {30,1,1,14,1,1,30}, {2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
        {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8}, {14,17,17,14,17,17,14},
        {14,17,17,15,1,1,14},
    };
    static const unsigned char question[7] = {14,17,2,4,4,0,4};
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z') return letters[(unsigned)(c - 'A')][y];
    if (c >= '0' && c <= '9') return digits[(unsigned)(c - '0')][y];
    switch (c) {
    case ' ': return 0;
    case '-': return y == 3 ? 31 : 0;
    case '_': return y == 6 ? 31 : 0;
    case '.': return y >= 5 ? 4 : 0;
    case ':': return y == 2 || y == 5 ? 4 : 0;
    case '/': return 1u << (y > 4 ? 4 : y);
    case '\\': return 16u >> (y > 4 ? 4 : y);
    case '>': return 16u >> (y > 3 ? 6 - y : y);
    case '<': return 1u << (y > 3 ? 6 - y : y);
    case '|': return 4;
    case '(': return y == 0 || y == 6 ? 2 : 4;
    case ')': return y == 0 || y == 6 ? 8 : 4;
    default: return question[y];
    }
}

static void draw_cell(unsigned x, unsigned y) {
    const unsigned s = term.scale;
    const unsigned left = term.x + 6 * x * s, top = term.y + 8 * y * s;
    fill(term.frame, (Rect){left, top, left + 6*s, top + 8*s}, TERM_BACK);
    const char c = term.cells[y][x];
    for (unsigned gy = 0; gy < 7; ++gy) {
        const unsigned bits = glyph_bits(c, gy);
        for (unsigned gx = 0; gx < 5; ++gx) {
            if (!(bits & (16u >> gx))) continue;
            const unsigned px = left + gx*s, py = top + gy*s;
            fill(term.frame, (Rect){px, py, px+s, py+s}, TERM_FORE);
        }
    }
}

static void advance_row(void) {
    if (++term.row < term.rows) return;
    term.row = term.rows - 1;
    for (unsigned y = 0; y < term.rows; ++y) {
        for (unsigned x = 0; x < term.cols; ++x) {
            const char c = y == term.row ? ' ' : term.cells[y + 1][x];
            if (c != term.cells[y][x]) {
                term.cells[y][x] = c;
                draw_cell(x, y);
            }
        }
    }
}

void door_frame_console_write(const char *text) {
    if (!term.frame) return;
    for (; *text; ++text) {
        const char c = *text;
        if (c == '\r') { term.col = 0; continue; }
        if (c == '\n') { term.col = 0; advance_row(); continue; }
        if (c == '\b') {
            if (term.col) --term.col;
            else if (term.row) { --term.row; term.col = term.cols - 1; }
            continue;
        }
        if (c != '\t' && (c < 32 || c > 126)) continue;
        if (term.col == term.cols) { term.col = 0; advance_row(); }
        term.cells[term.row][term.col] = c == '\t' ? ' ' : c;
        draw_cell(term.col, term.row);
        ++term.col;
    }
    __asm__ volatile("sfence" ::: "memory");
}

static void console_at(const DoorFrame *f, Rect box) {
    const unsigned width = box.x1 - box.x0, height = box.y1 - box.y0;
    term.frame = f;
    term.x = box.x0 + TERM_MARGIN;
    term.y = box.y0 + TERM_MARGIN;
    term.col = term.row = 0;
    term.scale = f->width >= 640 ? 2u : 1u;
    const unsigned cols = (width - 2*TERM_MARGIN) / (6*term.scale);
    const unsigned rows = (height - 2*TERM_MARGIN) / (8*term.scale);
    term.cols = cols < TERM_COLS ? cols : TERM_COLS;
    term.rows = rows < TERM_ROWS ? rows : TERM_ROWS;
    for (unsigned y = 0; y < term.rows; ++y)
        for (unsigned x = 0; x < term.cols; ++x)
            term.cells[y][x] = ' ';
    fill(f, box, TERM_BACK);
    door_frame_console_write("DOOR CONSOLE\r\ndoor> ");
}

void door_frame_console_start(const DoorFrame *f) {
    if (!term.frame) console_at(f, (Rect){0, 0, f->width, f->height});
}

#ifdef DOOR_VM_DESKTOP
enum { WINDOW_W = 608, WINDOW_H = 316, CALC_W = 380, CALC_H = 368 };
void door_frame_window_center(const DoorFrame *f, DoorWindow *win, bool calculator) {
    win->w = calculator ? CALC_W : WINDOW_W;
    win->h = calculator ? CALC_H : WINDOW_H;
    win->x = (f->width - win->w) / 2;
    win->y = (f->height - win->h) / 2;
}

bool door_frame_window_move(const DoorFrame *f, DoorWindow *win, int x, int y) {
    /* Keep the whole window, including its shadow and close button, on screen. */
    const unsigned maxx = f->width - win->w - 8, maxy = f->height - win->h - 16;
    const unsigned a = x < 8 ? 8 : (unsigned)x > maxx ? maxx : (unsigned)x;
    const unsigned b = y < 8 ? 8 : (unsigned)y > maxy ? maxy : (unsigned)y;
    if (a == win->x && b == win->y) return false;
    win->x = a;
    win->y = b;
    return true;
}

bool door_frame_window_title_hit(const DoorWindow *win, unsigned x, unsigned y) {
    return x >= win->x+8 && x < win->x+win->w-46 &&
           y >= win->y+5 && y < win->y+45;
}

bool door_frame_window_close_hit(const DoorWindow *win, unsigned x, unsigned y) {
    return x >= win->x+win->w-46 && x < win->x+win->w-10 &&
           y >= win->y+8 && y < win->y+40;
}

static void app_chrome(const DoorFrame *f, unsigned x, unsigned y, unsigned w, unsigned h,
                       const DeskLabel *title) {
    round_box(f, x, y + 8, w, h, 18, 0x141021);
    round_box(f, x, y, w, h, 16, 0xb89ff9);
    round_box(f, x+2, y+2, w-4, h-4, 14, 0x292239);
    desk_text(f, x+20, y+24-title->height/2, title, 0xf3efff);
    round_box(f, x+w-46, y+8, 36, 32, 9, 0x4a3964);
    for (unsigned i = 0; i < 10; ++i) {
        const unsigned a = x+w-33+i, b = y+19+i, c = y+28-i;
        fill(f, (Rect){a,b,a+2,b+2}, 0xf3efff);
        fill(f, (Rect){a,c,a+2,c+2}, 0xf3efff);
    }
}

static Rect terminal_box(const DoorWindow *win) {
    return (Rect){win->x+12, win->y+50, win->x+win->w-12, win->y+win->h-12};
}

void door_frame_terminal_open(const DoorFrame *f, const DoorWindow *win) {
    app_chrome(f, win->x, win->y, win->w, win->h, &label_terminal);
    console_at(f, terminal_box(win));
}

void door_frame_terminal_repaint(const DoorFrame *f, const DoorWindow *win) {
    if (!term.frame) return;
    app_chrome(f, win->x, win->y, win->w, win->h, &label_terminal);
    const Rect box = terminal_box(win);
    fill(f, box, TERM_BACK);
    term.x = box.x0 + TERM_MARGIN;
    term.y = box.y0 + TERM_MARGIN;
    for (unsigned y = 0; y < term.rows; ++y)
        for (unsigned x = 0; x < term.cols; ++x)
            if (term.cells[y][x] != ' ') draw_cell(x, y);
    __asm__ volatile("sfence" ::: "memory");
}

void door_frame_terminal_close(void) { term.frame = 0; }

enum { KEYPAD_X = 16, KEYPAD_Y = 128, KEY_W = 80, KEY_H = 49, KEY_GAP = 9 };
static const char calc_keys[] = "789/456*123-C0=+";
static const DeskLabel *calc_glyph(char key) {
    static const DeskLabel *const labels[] = {
        &label_calc_0, &label_calc_1, &label_calc_2, &label_calc_3, &label_calc_4,
        &label_calc_5, &label_calc_6, &label_calc_7, &label_calc_8, &label_calc_9,
        &label_calc_10, &label_calc_11, &label_calc_12, &label_calc_13,
        &label_calc_14, &label_calc_15,
    };
    if (key >= '0' && key <= '9') return labels[key-'0'];
    switch (key) {
    case '+': return labels[10]; case '-': return labels[11]; case '*': return labels[12];
    case '/': return labels[13]; case '=': return labels[14]; case 'C': return labels[15];
    default: return &label_calc_error;
    }
}

void door_frame_calc_paint(const DoorFrame *f, const DoorWindow *win) {
    const unsigned x = win->x, y = win->y;
    app_chrome(f, x, y, win->w, win->h, &label_calc_title);
    for (unsigned i = 0; i < 16; ++i) {
        const unsigned a = x+KEYPAD_X+(i%4)*(KEY_W+KEY_GAP);
        const unsigned b = y+KEYPAD_Y+(i/4)*(KEY_H+KEY_GAP);
        const char key = calc_keys[i];
        const bool equals = key == '=';
        const uint32_t bg = equals ? 0xc1acff : i%4 == 3 ? 0x453557 : 0x393047;
        round_box(f, a, b, KEY_W, KEY_H, 11, bg);
        const DeskLabel *label = calc_glyph(key);
        desk_text(f, a+(KEY_W-label->width)/2, b+(KEY_H-label->height)/2,
                  label, equals ? 0x20162d : 0xf3efff);
    }
}

void door_frame_calc_display(const DoorFrame *f, const DoorWindow *win,
                             const char *digits, char op) {
    const unsigned x = win->x, y = win->y;
    round_box(f, x+16, y+52, CALC_W-32, 62, 12, 0x181525);
    if (op) {
        const DeskLabel *label = calc_glyph(op);
        desk_text(f, x+30, y+83-label->height/2, label, 0xc1acff);
    }
    unsigned left = x+CALC_W-30, count = 0;
    if (*digits == 'E') {
        const DeskLabel *label = &label_calc_error;
        desk_text(f, left-label->width, y+83-label->height/2, label, 0xffb8c5);
    } else {
        while (count < 10 && digits[count]) ++count;
        while (count) {
            const DeskLabel *label = calc_glyph(digits[--count]);
            left -= label->width;
            desk_text(f, left, y+83-label->height/2, label, 0xf3efff);
            left -= 4;
        }
    }
    __asm__ volatile("sfence" ::: "memory");
}

int door_frame_calc_hit(const DoorWindow *win, unsigned x, unsigned y) {
    const unsigned left = win->x, top = win->y;
    if (door_frame_window_close_hit(win, x, y)) return 27;
    if (x < left+KEYPAD_X || y < top+KEYPAD_Y) return -1;
    x -= left+KEYPAD_X;
    y -= top+KEYPAD_Y;
    const unsigned col = x/(KEY_W+KEY_GAP), row = y/(KEY_H+KEY_GAP);
    if (col >= 4 || row >= 4 || x%(KEY_W+KEY_GAP) >= KEY_W || y%(KEY_H+KEY_GAP) >= KEY_H)
        return -1;
    return calc_keys[row*4+col];
}

#endif
#endif
