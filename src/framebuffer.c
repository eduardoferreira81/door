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

static void label(const DoorFrame *f, uint32_t top, uint32_t scale,
                  const char *text, uint32_t color) {
    uint32_t count = 0;
    while (count < 32 && text[count]) ++count;
    if (!count || count == 32 || !scale || scale > 32 || top > f->height) return;
    const uint32_t width = (count * 6 - 1) * scale;
    if (width > f->width || 7 * scale > f->height - top) return;
    uint32_t left = (f->width - width) / 2;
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

#ifdef DOOR_VM_KEYBOARD

enum { TERM_COLS = 80, TERM_ROWS = 20, TERM_MARGIN = 8,
       TERM_BACK = 0x101b2d, TERM_FORE = 0xe7f6ff };

static struct {
    const DoorFrame *frame;
    unsigned scale, cols, rows, col, row;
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
    const unsigned left = TERM_MARGIN + 6 * x * s, top = TERM_MARGIN + 8 * y * s;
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

void door_frame_console_start(const DoorFrame *f) {
    if (term.frame) return;
    term.frame = f;
    term.scale = f->width >= 640 ? 2u : 1u;
    const unsigned cols = (f->width - 2*TERM_MARGIN) / (6*term.scale);
    const unsigned rows = (f->height - 2*TERM_MARGIN) / (8*term.scale);
    term.cols = cols < TERM_COLS ? cols : TERM_COLS;
    term.rows = rows < TERM_ROWS ? rows : TERM_ROWS;
    for (unsigned y = 0; y < term.rows; ++y)
        for (unsigned x = 0; x < term.cols; ++x)
            term.cells[y][x] = ' ';
    fill(f, (Rect){0, 0, f->width, f->height}, TERM_BACK);
    door_frame_console_write("DOOR CONSOLE\r\ndoor> ");
}
#endif
