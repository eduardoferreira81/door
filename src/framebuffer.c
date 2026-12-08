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
