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
}
