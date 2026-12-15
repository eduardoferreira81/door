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

static bool clip_rect(const DoorFrame *f, Rect *r) {
#ifdef DOOR_VM_DESKTOP
    if (f->clipped) {
        if (r->x0 < f->clip_x0) r->x0 = f->clip_x0;
        if (r->y0 < f->clip_y0) r->y0 = f->clip_y0;
        if (r->x1 > f->clip_x1) r->x1 = f->clip_x1;
        if (r->y1 > f->clip_y1) r->y1 = f->clip_y1;
    }
#else
    (void)f;
#endif
    return r->x0 < r->x1 && r->y0 < r->y1;
}

static uint32_t pixel(const DoorFrame *f, uint32_t color) {
    if (f->format == DOOR_PIXEL_BGR) return color;
    return ((color & 0xffu) << 16) | (color & 0xff00u) | ((color >> 16) & 0xffu);
}

static void fill(const DoorFrame *f, Rect r, uint32_t rgb) {
    if (!clip_rect(f, &r)) return;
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

static void fallback_frame(const DoorFrame *f) {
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

extern const unsigned char door_art_boot[];

enum { BOOT_ART_W = 1280, BOOT_ART_H = 720 };

static unsigned mix8(unsigned a, unsigned b, unsigned fraction) {
    return (a * (256u - fraction) + b * fraction + 128u) >> 8;
}

/* Copy exact-size art without interpolation. Clip in destination space first
 * and match the bar/dirty repaint's source origin, including negative offsets. */
static void copy_rgb(const DoorFrame *f, const unsigned char *image,
                     unsigned stride, int x, int y, Rect clip) {
    volatile uint32_t *const video = (volatile uint32_t *)(uintptr_t)f->base;
    const unsigned red_shift = f->format == DOOR_PIXEL_BGR ? 16 : 0;
    const unsigned blue_shift = 16 - red_shift;
    const unsigned start = (unsigned)((int)clip.x0 - x);
    for (unsigned j = clip.y0; j < clip.y1; ++j) {
        const unsigned row = (unsigned)((int)j - y);
        const unsigned char *s = image + 3u * (stride * row + start);
        volatile uint32_t *dst = video + (uint64_t)j * f->stride + clip.x0;
        for (unsigned i = clip.x0; i < clip.x1; ++i, s += 3)
            *dst++ = (uint32_t)s[0] << red_shift | (uint32_t)s[1] << 8 |
                     (uint32_t)s[2] << blue_shift;
    }
}

/* Bilinear sample in source pixel space, clipped to the framebuffer and damage area. */
static void draw_rgb(const DoorFrame *f, const unsigned char *image,
                     unsigned sw, unsigned sh, int x, int y, unsigned w, unsigned h) {
    const int right = x + (int)w, bottom = y + (int)h;
    if (w < 2 || h < 2 || right <= 0 || bottom <= 0 ||
        x >= (int)f->width || y >= (int)f->height) return;
    Rect r = {
        x < 0 ? 0u : (unsigned)x, y < 0 ? 0u : (unsigned)y,
        right > (int)f->width ? f->width : (unsigned)right,
        bottom > (int)f->height ? f->height : (unsigned)bottom
    };
    if (!clip_rect(f, &r)) return;
    if (sw == w && sh == h) {
        copy_rgb(f, image, sw, x, y, r);
        return;
    }
    volatile uint32_t *const video = (volatile uint32_t *)(uintptr_t)f->base;
    const unsigned dx = ((sw - 1) << 16) / (w - 1), dy = ((sh - 1) << 16) / (h - 1);
    const unsigned begin_x = (unsigned)((int)r.x0 - x) * dx;
    unsigned sy = (unsigned)((int)r.y0 - y) * dy;
    for (unsigned j = r.y0; j < r.y1; ++j, sy += dy) {
        const unsigned iy = sy >> 16, fy = (sy >> 8) & 255u;
        const unsigned iy1 = iy + (iy + 1 < sh);
        const unsigned char *const up = image + 3u * sw * iy, *const down = image + 3u * sw * iy1;
        volatile uint32_t *line = video + (uint64_t)j * f->stride;
        unsigned sx = begin_x;
        for (unsigned i = r.x0; i < r.x1; ++i, sx += dx) {
            const unsigned ix = sx >> 16, fx = (sx >> 8) & 255u;
            const unsigned p = ix * 3u, q = p + (ix + 1 < sw ? 3u : 0u);
            uint32_t rgb = 0;
            for (unsigned channel = 0; channel < 3; ++channel) {
                const unsigned top = mix8(up[p+channel], up[q+channel], fx);
                const unsigned bottom_pixel = mix8(down[p+channel], down[q+channel], fx);
                rgb = (rgb << 8) | mix8(top, bottom_pixel, fy);
            }
            line[i] = pixel(f, rgb);
        }
    }
}

void door_frame_draw(const DoorFrame *f) {
    unsigned width = f->width, height = width*9/16;
    if (height > f->height) { height = f->height; width = height*16/9; }
    if (width < 2 || height < 2) { fallback_frame(f); return; }
    fill(f, (Rect){0,0,f->width,f->height}, 0x03040b);
    draw_rgb(f, door_art_boot, BOOT_ART_W, BOOT_ART_H,
             (int)((f->width-width)/2), (int)((f->height-height)/2), width, height);
    __asm__ volatile("sfence" ::: "memory");
}

#ifdef DOOR_VM_DESKTOP
#include "desktop_labels.h"
#include "task_journal.h"
#include "user_layout.h"

static uint32_t blend_ink(uint32_t bg, uint32_t fg, unsigned alpha) {
    uint32_t result = 0;
    for (unsigned shift = 0; shift < 24; shift += 8) {
        const unsigned b = (bg >> shift) & 255u, f = (fg >> shift) & 255u;
        result |= ((b * (15 - alpha) + f * alpha + 7) / 15) << shift;
    }
    return result;
}

extern const unsigned char door_art_wall[], door_art_icon32[], door_art_icon25[], door_art_hero[];
enum { WALLPAPER_WIDTH = 1920, WALLPAPER_HEIGHT = 1080 };

static void desktop_wallpaper(const DoorFrame *f) {
    unsigned w = f->width, h = f->height;
    if (w * WALLPAPER_HEIGHT < h * WALLPAPER_WIDTH)
        w = (h * WALLPAPER_WIDTH + WALLPAPER_HEIGHT - 1) / WALLPAPER_HEIGHT;
    else
        h = (w * WALLPAPER_HEIGHT + WALLPAPER_WIDTH - 1) / WALLPAPER_WIDTH;
    draw_rgb(f, door_art_wall, WALLPAPER_WIDTH, WALLPAPER_HEIGHT,
             -(int)((w-f->width)/2), -(int)((h-f->height)/2), w, h);
}

static void draw_rgba(const DoorFrame *f, const unsigned char *rgba,
                     unsigned x, unsigned y, unsigned width, unsigned height) {
    if (x >= f->width || y >= f->height || width > f->width-x || height > f->height-y) return;
    Rect r = {x, y, x+width, y+height};
    if (!clip_rect(f, &r)) return;
    volatile uint32_t *const video = (volatile uint32_t *)(uintptr_t)f->base;
    for (unsigned j = r.y0; j < r.y1; ++j) {
        volatile uint32_t *line = video + (uint64_t)j * f->stride;
        const unsigned char *s = rgba + 4u * ((j-y)*width + (r.x0-x));
        for (unsigned i = r.x0; i < r.x1; ++i, s += 4) {
            const unsigned alpha = s[3];
            if (!alpha) continue;
            const uint32_t front = pixel(f, (uint32_t)s[0]<<16 | (uint32_t)s[1]<<8 | s[2]);
            if (alpha == 255) { line[i] = front; continue; }
            uint32_t mixed = 0, back = line[i];
            for (unsigned shift = 0; shift < 24; shift += 8) {
                const unsigned a = (back >> shift) & 255u, b = (front >> shift) & 255u;
                mixed |= ((a*(255u-alpha) + b*alpha + 127u)/255u) << shift;
            }
            line[i] = mixed;
        }
    }
}

static void edge_pixel(const DoorFrame *f, const Rect *bounds,
                       unsigned x, unsigned y, uint32_t ink, unsigned alpha) {
    if (x < bounds->x0 || x >= bounds->x1 || y < bounds->y0 || y >= bounds->y1) return;
    volatile uint32_t *const video = (volatile uint32_t *)(uintptr_t)f->base;
    volatile uint32_t *dst = video + (uint64_t)y*f->stride + x;
    *dst = alpha == 15 ? ink : blend_ink(*dst, ink, alpha);
}

static unsigned corner_alpha(unsigned r, unsigned x, unsigned y) {
    /* 4x4 subpixel coverage. Only pixels crossing the arc need all 16 samples. */
    const unsigned lx = (r-x)*8, ly = (r-y)*8, rr = r*r*64;
    if ((lx-1)*(lx-1) + (ly-1)*(ly-1) <= rr) return 15;
    if ((lx-7)*(lx-7) + (ly-7)*(ly-7) > rr) return 0;
    unsigned hits = 0;
    for (unsigned j = 1; j < 8; j += 2)
        for (unsigned i = 1; i < 8; i += 2)
            hits += (lx-i)*(lx-i) + (ly-j)*(ly-j) <= rr;
    return (hits*15+8)/16;
}

static void round_box(const DoorFrame *f, unsigned x, unsigned y, unsigned w,
                      unsigned h, unsigned r, uint32_t color) {
    if (r > w/2) r = w/2;
    if (r > h/2) r = h/2;
    if (x >= f->width || y >= f->height || w > f->width-x || h > f->height-y) return;
    Rect bounds = {x,y,x+w,y+h};
    if (!clip_rect(f, &bounds)) return;
    fill(f, (Rect){x+r,y,x+w-r,y+h}, color);
    if (!r) return;
    fill(f, (Rect){x,y+r,x+r,y+h-r}, color);
    fill(f, (Rect){x+w-r,y+r,x+w,y+h-r}, color);

    const uint32_t ink = pixel(f, color);
    for (unsigned j = 0; j < r; ++j) {
        const unsigned top = y+j, bottom = y+h-1-j;
        if ((top < bounds.y0 || top >= bounds.y1) &&
            (bottom < bounds.y0 || bottom >= bounds.y1)) continue;
        for (unsigned i = 0; i < r; ++i) {
            const unsigned alpha = corner_alpha(r, i, j);
            if (!alpha) continue;
            const unsigned left = x+i, right = x+w-1-i;
            edge_pixel(f, &bounds, left, top, ink, alpha);
            edge_pixel(f, &bounds, right, top, ink, alpha);
            edge_pixel(f, &bounds, left, bottom, ink, alpha);
            edge_pixel(f, &bounds, right, bottom, ink, alpha);
        }
    }
}

static void desk_text(const DoorFrame *f, unsigned x, unsigned y, const DeskLabel *label,
                      uint32_t color) {
    if (!label->width || !label->height || x > f->width || y > f->height ||
        label->width > f->width - x || label->height > f->height - y) return;
    Rect visible = {x, y, x + label->width, y + label->height};
    if (!clip_rect(f, &visible)) return;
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
            const unsigned px = x + index % label->width, py = y + index / label->width;
            if (px < visible.x0 || px >= visible.x1 || py < visible.y0 || py >= visible.y1) continue;
            volatile uint32_t *dot = video + (uint64_t)py * f->stride + px;
            *dot = alpha == 15 ? ink : blend_ink(*dot, ink, alpha);
        }
    }
}

static void app_icon(const DoorFrame *f, unsigned x, unsigned y, unsigned action) {
    round_box(f, x, y, 22, 22, 6, 0x20365a);
    const uint32_t ink = 0x79dcff;
    if (action == 1) {
        round_box(f,x+4,y+4,14,14,3,ink);
        round_box(f,x+7,y+7,8,8,2,0x20365a);
        fill(f,(Rect){x+9,y+9,x+13,y+13},0x00c8ff);
    } else if (action == 2) {
        for (unsigned i=0; i<5; ++i) {
            const unsigned a=x+5+i, b=y+6+i, c=y+14-i;
            fill(f,(Rect){a,b,a+2,b+2},ink);
            fill(f,(Rect){a,c,a+2,c+2},ink);
        }
        fill(f,(Rect){x+12,y+14,x+17,y+16},ink);
    } else if (action == 4) {
        round_box(f,x+4,y+6,8,5,2,ink);
        round_box(f,x+4,y+9,14,8,2,ink);
    } else {
        for (unsigned i=0;i<4;++i) {
            const unsigned a=x+6+(i%2)*6,b=y+6+(i/2)*6;
            round_box(f,a,b,4,4,1,i==3?0x00c8ff:ink);
        }
    }
}

static const DeskLabel *const number_glyphs[10] = {
    &label_calc_0, &label_calc_1, &label_calc_2, &label_calc_3, &label_calc_4,
    &label_calc_5, &label_calc_6, &label_calc_7, &label_calc_8, &label_calc_9,
};

static unsigned desk_number(const DoorFrame *f, unsigned x, unsigned y,
                            uint64_t value, unsigned cell, uint32_t ink) {
    unsigned char digits[20];
    unsigned count = 0;
    do {
        digits[count++] = value % 10;
        value /= 10;
    } while (value);
    for (; count; x += cell) {
        const DeskLabel *glyph = number_glyphs[digits[--count]];
        desk_text(f, x + (cell - glyph->width) / 2, y, glyph, ink);
    }
    return x;
}

static void desktop_input_state(const DoorFrame *f, unsigned x, unsigned y,
                                bool keyboard_ready, bool pointer_ready) {
    const DeskLabel *labels[] = {
        keyboard_ready ? &label_input_kbd_ok : &label_input_kbd_fail,
        pointer_ready ? &label_input_mouse_ok : &label_input_mouse_fail,
    };
    desk_text(f, x+16, y+220, &label_input_title, 0xa9badb);
    for (unsigned i = 0; i < 2; ++i) {
        const bool ready = i ? pointer_ready : keyboard_ready;
        const unsigned top = y+242+i*26;
        round_box(f, x+12, top, 140, 22, 7, ready ? 0x20365a : 0x3c2c46);
        round_box(f, x+19, top+8, 6, 6, 3, ready ? 0x92e4c2 : 0xffbf79);
        desk_text(f, x+30, top+(22-labels[i]->height)/2, labels[i], 0xf3efff);
    }
}

static const DeskLabel *desktop_task_source(DoorTaskSource source) {
    switch (source) {
    case DOOR_TASK_BOOT_PROBE: return &label_task_boot;
    case DOOR_TASK_NATIVE_LAB: return &label_task_native;
    case DOOR_TASK_PE_LAB: return &label_task_pe;
    }
    return &label_task_unknown_source;
}

static const DeskLabel *desktop_task_outcome(DoorTaskOutcome outcome) {
    switch (outcome) {
    case DOOR_TASK_BOOT_VERIFIED: return &label_task_verified;
    case DOOR_TASK_EXITED: return &label_task_exit;
    case DOOR_TASK_FAULTED: return &label_task_fault;
    case DOOR_TASK_TIMED_OUT: return &label_task_timeout;
    case DOOR_TASK_YIELDED: return &label_task_yield;
    case DOOR_TASK_UNCONFIRMED: break;
    }
    return &label_task_unconfirmed;
}

static void desktop_latest_task(const DoorFrame *f, unsigned x, unsigned y,
                                const DoorTaskSnapshot *session) {
    const uint32_t muted = 0xa9badb, light = 0xf3efff;
    desk_text(f, x + 365, y + 97, &label_task_history_hint, muted);
    desk_text(f, x + 365, y + 117, &label_task_latest, muted);
    if (!session->count) {
        desk_text(f, x + 365, y + 137, &label_task_missing, light);
        return;
    }
    const DoorTaskRecord record = session->recent[session->count - 1];
    desk_text(f, x + 365, y + 137, desktop_task_source(record.source), light);
    desk_text(f, x + 475, y + 137, record.cleanup_verified ? desktop_task_outcome(record.outcome) :
              &label_task_cleanup, light);
    if (record.cleanup_verified && record.outcome == DOOR_TASK_EXITED)
        desk_number(f, x + 527, y + 132, record.exit_status, 18, light);
}

static void desktop_task_history(const DoorFrame *f, unsigned x, unsigned y,
                                 const DoorTaskSnapshot *session, uint64_t selected_id) {
    const uint32_t muted = 0xa9badb, light = 0xf3efff, cyan = 0x79dcff;
    const unsigned left = x + 213, top = y + 177;
    desk_text(f, left, y + 151, &label_task_history_title, cyan);
    round_box(f, left, top, 522, 181, 12, 0x20365a);
    desk_text(f, left, y + 376, &label_task_history_keys, muted);
    if (!session->count) {
        desk_text(f, left + 16, top + 15, &label_task_missing, light);
        return;
    }
    const unsigned index = door_task_history_index(session, selected_id);
    const DoorTaskRecord record = session->recent[index];
    desk_text(f, left + 16, top + 18, &label_task_history_id, muted);
    desk_number(f, left + 176, top + 12, record.id, 16, light);
    desk_text(f, left + 16, top + 56, &label_task_history_source, muted);
    desk_text(f, left + 176, top + 56, desktop_task_source(record.source), light);
    desk_text(f, left + 16, top + 94, &label_task_history_result, muted);
    desk_text(f, left + 176, top + 94, desktop_task_outcome(record.outcome), light);
    if (record.outcome == DOOR_TASK_EXITED)
        desk_number(f, left + 230, top + 90, record.exit_status, 18, light);
    if (record.source != DOOR_TASK_BOOT_PROBE) {
        desk_text(f, left + 16, top + 132, &label_task_history_scope, muted);
        desk_text(f, left + 176, top + 132, record.cleanup_verified ?
                  &label_task_history_confirmed : &label_task_cleanup, light);
        if (record.prepared_pages) {
            desk_text(f, left + 16, top + 154, &label_task_launch_pages, muted);
            desk_number(f, left + 176, top + 151, record.prepared_pages, 16, light);
        }
    }
}

static void desktop_boot_diagnostic(const DoorFrame *f, unsigned left, unsigned top,
                                    const DoorTaskSnapshot *session) {
    const bool verified = session->boot.id && session->boot.outcome == DOOR_TASK_BOOT_VERIFIED;
    round_box(f, left, top, 374, 28, 8, 0x1b2f51);
    desk_text(f, left + 16, top + 8, &label_boot_diagnostic, 0xa9badb);
    desk_text(f, left + 196, top + 8,
              verified ? &label_boot_probe_verified : &label_boot_probe_unavailable,
              verified ? 0x92e4c2 : 0xf3efff);
    /* This is bounded diagnostic history, not a count of active processes. */
    round_box(f, left + 384, top, 138, 28, 8, 0x1b2f51);
    desk_text(f, left + 394, top + 8, &label_task_recent, 0xa9badb);
    desk_number(f, left + 493, top + 4, session->count, 18, 0xf3efff);
}

/* A native framebuffer preview. Every input and repaint runs under Door,
 * but this is not yet a compositor or a window manager. */
enum { DESKTOP_WIDTH = 768, DESKTOP_HEIGHT = 472, DOCK_HEIGHT = 46,
       DOCK_TALL_VIEW = 900, DOCK_BOTTOM_GUTTER = 54,
       DOCK_HINT_TOP = 53, DOCK_HINT_HEIGHT = 28 };

/* Preserve the compact layout; use the extra height to separate the dock
 * from the workspace without changing the size of controls or text. */
static unsigned desktop_dock_top(const DoorFrame *f) {
    return f->height >= DOCK_TALL_VIEW ? f->height - DOCK_HEIGHT - DOCK_BOTTOM_GUTTER
         : (f->height - DESKTOP_HEIGHT) / 2 + DESKTOP_HEIGHT - DOCK_HEIGHT;
}

bool door_frame_desktop(const DoorFrame *f, unsigned page, const DoorBootFacts *boot,
                        bool keyboard_ready, bool pointer_ready, bool history, uint64_t selected_id) {
    if (f->width < 800 || f->height < 560 || page > 1) return false;
    const unsigned x = (f->width - 768) / 2, y = (f->height - 472) / 2;
    desktop_wallpaper(f);

    const uint32_t light = 0xf3efff, muted = 0xa9badb, lilac = 0x79dcff;
    round_box(f, x, y, 768, 56, 18, 0x111e37);
    round_box(f, x + 11, y + 7, 124, 42, 11, 0x20365a);
    draw_rgba(f, door_art_icon32, x + 15, y + 12, 32, 32);
    desk_text(f, x + 58, y + 21, &label_brand, light);
    for (unsigned i=0;i<5;++i) {
        fill(f,(Rect){x+112+i,y+25+i,x+114+i,y+27+i},lilac);
        fill(f,(Rect){x+120-i,y+25+i,x+122-i,y+27+i},lilac);
    }
    round_box(f, x + 594, y + 15, 158, 26, 10, 0x303349);
    round_box(f, x + 606, y + 23, 10, 10, 4, 0x92e4c2);
    desk_text(f, x + 625, y + 22, &label_session, light);

    round_box(f, x, y + 72, 164, 336, 18, 0x111e37);
    desk_text(f, x + 16, y + 98, &label_workspace, muted);
    round_box(f, x + 12, y + (page ? 159 : 116), 140, 36, 9, 0x244878);
    desk_text(f, x + 21, y + 127, &label_overview, page ? muted : light);
    desk_text(f, x + 21, y + 171, &label_system, page ? light : muted);
    if (page || !keyboard_ready || !pointer_ready)
        desktop_input_state(f, x, y, keyboard_ready, pointer_ready);

    round_box(f, x + 180, y + 72, 588, 336, 20, 0x17284a);
    if (!page) {
        round_box(f, x + 524, y + 110, 200, 246, 28, 0x111c3d);
        round_box(f, x + 540, y + 126, 168, 214, 24, 0x152448);
        draw_rgba(f, door_art_hero, x + 548, y + 156, 152, 151);
        desk_text(f, x + 213, y + 126, &label_eyebrow, lilac);
        desk_text(f, x + 209, y + 164, &label_title, light);
        desk_text(f, x + 213, y + 235, &label_tagline, light);
        desk_text(f, x + 213, y + 275, &label_hint, muted);
    } else {
        desk_text(f, x + 213, y + 122, &label_page_system, light);
        DoorTaskSnapshot session;
        door_task_snapshot(&session);
        if (history) desktop_task_history(f, x, y, &session, selected_id);
        else {
            desktop_latest_task(f, x, y, &session);
            /* Give the measured values priority over the static build context. */
            const unsigned left = x + 213, right = x + 513, metrics = y + 173, context = y + 280;
            const uint32_t tile = 0x20365a;
            round_box(f, left, metrics, 286, 94, 12, tile);
            round_box(f, right, metrics, 222, 94, 12, tile);
            desk_text(f, left + 16, metrics + 17, &label_memory_boot, lilac);
            desk_text(f, right + 16, metrics + 17, &label_display_size, lilac);

            /* This is the conventional memory in the boot map, not current free RAM.
             * Even the maximum uint64_t page count fits using tighter digit cells. */
            const uint64_t mib = boot->conventional_pages >> 8;
            const bool large = mib >= UINT64_C(1000000000);
            const uint64_t ram = large ? mib >> 10 : mib;
            const unsigned unit_x = desk_number(f, left + 16, metrics + 43, ram,
                                                ram >= UINT64_C(1000000000000) ? 16 : 18, light);
            desk_text(f, unit_x + 5, metrics + 50, large ? &label_unit_gib : &label_unit_mib, muted);
            const unsigned sign_x = desk_number(f, right + 16, metrics + 43, f->width, 18, light);
            desk_text(f, sign_x + 5, metrics + 47, &label_calc_12, muted);
            desk_number(f, sign_x + 24, metrics + 43, f->height, 18, light);

            round_box(f, left, context, 286, 77, 12, 0x1b2f51);
            round_box(f, right, context, 222, 77, 12, 0x1b2f51);
            desk_text(f, left + 16, context + 12, &label_pool_capacity, muted);
            desk_text(f, right + 16, context + 12, &label_paging_frames, muted);
            const unsigned pool_unit = desk_number(f, left + 16, context + 36,
                                                   boot->pool_pages, 16, light);
            const unsigned paging_unit = desk_number(f, right + 16, context + 36,
                                                     boot->paging_frames, 16, light);
            desk_text(f, pool_unit + 5, context + 43, &label_unit_kib_pages, muted);
            desk_text(f, paging_unit + 5, context + 43, &label_unit_kib_pages, muted);
            desktop_boot_diagnostic(f, left, y + 368, &session);
        }
    }

    const unsigned dock = desktop_dock_top(f);
    round_box(f, x, dock, DESKTOP_WIDTH, DOCK_HEIGHT, 15, 0x111e37);
    round_box(f, x + 15, dock + 10, 24, 26, 7, 0x21446f);
    round_box(f, x + 194, dock + 10, 24, 26, 7, 0x21446f);
    round_box(f, x + 360, dock + 10, 24, 26, 7, 0x21446f);
    desk_text(f, x + 24, dock + 17, &label_key_i, light);
    desk_text(f, x + 202, dock + 17, &label_key_s, light);
    desk_text(f, x + 368, dock + 17, &label_key_t, light);
    desk_text(f, x + 50, dock + 16, &label_overview, muted);
    desk_text(f, x + 229, dock + 17, &label_system, muted);
    desk_text(f, x + 395, dock + 16, &label_terminal, muted);
    round_box(f, x + 531, dock + 10, 24, 26, 7, 0x21446f);
    desk_text(f, x + 539, dock + 17, &label_key_c, light);
    desk_text(f, x + 567, dock + 16, &label_calculator, muted);
    app_icon(f,x+309,dock + 12,1);
    app_icon(f,x+475,dock + 12,2);
    app_icon(f,x+662,dock + 12,3);
    door_frame_desktop_arrange(f,false);
    door_frame_desktop_reveal(f,false);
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

static Rect shortcuts_button(const DoorFrame *f, bool close);

/* Keyboard focus is distinct from the currently displayed page. */
void door_frame_desktop_focus(const DoorFrame *f, unsigned control) {
    const bool shortcuts = control == DOOR_FOCUS_SHORTCUTS;
    if (control > 3 && control != DOOR_FOCUS_FILES && !shortcuts) return;
    const Rect shortcut = shortcuts ? shortcuts_button(f, false) : (Rect){0,0,0,0};
    const unsigned x = (f->width - 768) / 2;
    const unsigned y = (f->height - 472) / 2;
    const bool files = control == DOOR_FOCUS_FILES;
    const bool dock = control == 2 || control == 3;
    const unsigned left = shortcuts ? shortcut.x0-3 : x + (control == 3 ? 522 : control == 2 ? 352 : 8);
    const unsigned top = shortcuts ? shortcut.y0-3 : (dock ? desktop_dock_top(f) + 4 : y + (files ? 311 : control == 1 ? 156 : 113));
    const unsigned width = shortcuts ? shortcut.x1-shortcut.x0+6 : dock ? 161 : 148;
    const unsigned height = shortcuts ? shortcut.y1-shortcut.y0+6 : files ? 40 : dock ? 37 : 42;
    const unsigned right = left + width, bottom = top + height;
    const uint32_t ring = 0x00c8ff;
    fill(f, (Rect){left+3,top,right-3,top+2}, ring);
    fill(f, (Rect){left+3,bottom-2,right-3,bottom}, ring);
    fill(f, (Rect){left,top+3,left+2,bottom-3}, ring);
    fill(f, (Rect){right-2,top+3,right,bottom-3}, ring);
    __asm__ volatile("sfence" ::: "memory");
}

void door_frame_start_menu(const DoorFrame *f, unsigned selected) {
    const unsigned x = (f->width-768)/2+11, y = (f->height-472)/2+61;
    const unsigned height = 55 + DOOR_START_ITEMS * 40;
    round_box(f,x,y,238,height,13,0x244878);
    round_box(f,x+1,y+1,236,height-2,12,0x111e37);
    draw_rgba(f,door_art_icon25,x+12,y+8,25,25);
    desk_text(f,x+49,y+14,&label_workspace,0xf3efff);
    static const DeskLabel *const labels[DOOR_START_ITEMS] = {
        &label_system, &label_terminal, &label_calculator, &label_files,
    };
    for (unsigned n=0;n<DOOR_START_ITEMS;++n) {
        unsigned row=y+41+n*40;
        round_box(f,x+8,row,222,35,8,n==selected?0x244878:0x17284a);
        app_icon(f,x+17,row+6,n+1);
        desk_text(f,x+51,row+11,labels[n],0xf3efff);
        if (n == DOOR_START_FILES) desk_text(f,x+193,row+11,&label_key_f9,0xa9badb);
    }
    __asm__ volatile("sfence" ::: "memory");
}

int door_frame_start_hit(const DoorFrame *f, unsigned x, unsigned y) {
    const unsigned left=(f->width-768)/2+11, top=(f->height-472)/2+61;
    if (x<left+8 || x>=left+230 || y<top+41 || y>=top+41+DOOR_START_ITEMS*40) return -1;
    y-=top+41;
    return y%40<35 ? (int)(y/40) : -1;
}

void door_frame_desktop_reveal(const DoorFrame *f, bool restoring) {
    const unsigned x=(f->width-768)/2+726, y=desktop_dock_top(f)+7;
    const uint32_t background = restoring ? 0x244878 : 0x20365a;
    round_box(f,x,y,28,32,8,background);
    round_box(f,x+5,y+8,18,15,3,0x79dcff);
    round_box(f,x+7,y+10,14,11,2,background);
    fill(f,(Rect){x+8,y+18,x+20,y+20},restoring?0x00c8ff:0x79dcff);
}

void door_frame_desktop_arrange(const DoorFrame *f, bool enabled) {
    const unsigned x=(f->width-768)/2+693, y=desktop_dock_top(f)+7;
    const uint32_t background = enabled ? 0x20365a : 0x172843;
    const uint32_t symbol = enabled ? 0x79dcff : 0x69819f;
    round_box(f,x,y,28,32,8,background);
    round_box(f,x+5,y+8,8,15,2,symbol);
    round_box(f,x+15,y+8,8,15,2,symbol);
    fill(f,(Rect){x+7,y+10,x+11,y+21},background);
    fill(f,(Rect){x+17,y+10,x+21,y+21},background);
}

void door_frame_desktop_hint(const DoorFrame *f, unsigned action, bool enabled) {
    const unsigned left = (f->width - DESKTOP_WIDTH) / 2, top = desktop_dock_top(f);
    const DeskLabel *label = action == 5 ? (enabled ? &label_dock_restore : &label_dock_show)
                                       : (enabled ? &label_dock_arrange : &label_dock_arrange_disabled);
    const unsigned width = label->width + 24, right = action == 5 ? 754 : 721;
    const unsigned x = left + right - width, y = top + DOCK_HINT_TOP;
    round_box(f, x, y, width, DOCK_HINT_HEIGHT, 10, 0x36517a);
    round_box(f, x+1, y+1, width-2, DOCK_HINT_HEIGHT-2, 9, 0x111e37);
    desk_text(f, x+12, y+(DOCK_HINT_HEIGHT-label->height)/2, label, 0xf3efff);
}

void door_frame_desktop_hint_damage(const DoorFrame *f, DoorFrame *draw) {
    const unsigned left = (f->width - DESKTOP_WIDTH) / 2, top = desktop_dock_top(f);
    *draw = *f;
    draw->clipped = true;
    draw->clip_x0 = left + 350;
    draw->clip_x1 = left + DESKTOP_WIDTH;
    draw->clip_y0 = top + DOCK_HINT_TOP;
    draw->clip_y1 = top + DOCK_HINT_TOP + DOCK_HINT_HEIGHT;
}

int door_frame_desktop_task_hit(const DoorFrame *f, unsigned x, unsigned y) {
    const unsigned left=(f->width-DESKTOP_WIDTH)/2, top=desktop_dock_top(f);
    if (y<top || y>=top+DOCK_HEIGHT || x<left) return -1;
    x-=left;
    if (x>=348 && x<520) return 2;
    if (x>=520 && x<690) return 3;
    if (x>=693 && x<721) return 6;
    if (x>=726 && x<754) return 5;
    return -1;
}

int door_frame_desktop_hit(const DoorFrame *f, unsigned x, unsigned y) {
    const unsigned left = (f->width - 768) / 2, top = (f->height - 472) / 2;
    if (x < left || y < top) return -1;
    x -= left;
    y -= top;
    if (x >= 11 && x < 135 && y >= 7 && y < 49) return 4;
    if (x >= 12 && x < 152) {
        if (y >= 116 && y < 152) return 0;
        if (y >= 159 && y < 195) return 1;
    }
    const unsigned dock = desktop_dock_top(f) - top;
    if (y >= dock && y < dock + DOCK_HEIGHT) {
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

#ifdef DOOR_VM_DESKTOP
enum { TERM_SCROLL_ROWS = 64 };
static struct {
    unsigned next, count, offset;
    char cells[TERM_SCROLL_ROWS][TERM_COLS];
} scrollback;
#endif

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
    case '+': return y == 3 ? 31 : y >= 1 && y <= 5 ? 4 : 0;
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

static void draw_cell_value(const DoorFrame *f, unsigned x, unsigned y, char c) {
    const unsigned s = term.scale;
    const unsigned left = term.x + 6 * x * s, top = term.y + 8 * y * s;
    fill(f, (Rect){left, top, left + 6*s, top + 8*s}, TERM_BACK);
    for (unsigned gy = 0; gy < 7; ++gy) {
        const unsigned bits = glyph_bits(c, gy);
        for (unsigned gx = 0; gx < 5; ++gx) {
            if (!(bits & (16u >> gx))) continue;
            const unsigned px = left + gx*s, py = top + gy*s;
            fill(f, (Rect){px, py, px+s, py+s}, TERM_FORE);
        }
    }
}

static void draw_cell(const DoorFrame *f, unsigned x, unsigned y) {
    draw_cell_value(f, x, y, term.cells[y][x]);
}

static void advance_row(bool paint) {
    if (++term.row < term.rows) return;
    term.row = term.rows - 1;
#ifdef DOOR_VM_DESKTOP
    for (unsigned x = 0; x < term.cols; ++x)
        scrollback.cells[scrollback.next][x] = term.cells[0][x];
    scrollback.next = (scrollback.next + 1) % TERM_SCROLL_ROWS;
    if (scrollback.count < TERM_SCROLL_ROWS) ++scrollback.count;
#endif
    for (unsigned y = 0; y < term.rows; ++y) {
        for (unsigned x = 0; x < term.cols; ++x) {
            const char c = y == term.row ? ' ' : term.cells[y + 1][x];
            if (c != term.cells[y][x]) {
                term.cells[y][x] = c;
                if (paint) draw_cell(term.frame, x, y);
            }
        }
    }
}

#ifdef DOOR_VM_DESKTOP
static void terminal_caret(const DoorFrame *f, uint32_t color) {
    if (term.col >= term.cols) return;
    const unsigned s = term.scale;
    const unsigned x = term.x + 6 * term.col * s;
    const unsigned y = term.y + (8 * term.row + 7) * s;
    fill(f, (Rect){x, y, x + 5*s, y + s}, color);
}

/* Display the saved rows without moving the live input caret or editing its cells. */
static void terminal_view(const DoorFrame *f) {
    const unsigned offset = scrollback.offset;
    const unsigned cells_height = 8 * term.rows * term.scale;
    fill(f, (Rect){term.x-6, term.y, term.x+6*term.cols*term.scale,
                   term.y+cells_height}, TERM_BACK);
    for (unsigned y = 0; y < term.rows; ++y) {
        const char *line = y < offset
            ? scrollback.cells[(scrollback.next + TERM_SCROLL_ROWS + y - offset) % TERM_SCROLL_ROWS]
            : term.cells[y-offset];
        for (unsigned x = 0; x < term.cols; ++x)
            if (line[x] != ' ') draw_cell_value(f, x, y, line[x]);
    }
    if (offset) {
        const unsigned total = scrollback.count + term.rows;
        const unsigned bar_y = term.y + cells_height * (scrollback.count - offset) / total;
        const unsigned bar_h = cells_height * term.rows / total;
        fill(f, (Rect){term.x-6, term.y, term.x-4, term.y+cells_height}, 0x304765);
        fill(f, (Rect){term.x-6, bar_y, term.x-4, bar_y+bar_h}, 0x79dcff);
    }
}

bool door_frame_terminal_scroll_edge(bool oldest) {
    if (!term.frame) return false;
    const unsigned next = oldest ? scrollback.count : 0;
    if (next == scrollback.offset) return false;
    scrollback.offset = next;
    return true;
}

bool door_frame_terminal_scroll(bool older) {
    if (!term.frame) return false;
    const unsigned offset = scrollback.offset;
    if (older) {
        const unsigned next = offset + term.rows;
        scrollback.offset = next < scrollback.count ? next : scrollback.count;
    } else {
        scrollback.offset = offset > term.rows ? offset - term.rows : 0;
    }
    return scrollback.offset != offset;
}
#endif

static void console_apply(const char *text, bool paint) {
    if (!term.frame) return;
#ifdef DOOR_VM_DESKTOP
    if (scrollback.offset && *text) {
        scrollback.offset = 0;
        if (paint) terminal_view(term.frame);
    }
    if (paint && !scrollback.offset) terminal_caret(term.frame, TERM_BACK);
#endif
    for (; *text; ++text) {
        const char c = *text;
        if (c == '\r') { term.col = 0; continue; }
        if (c == '\n') { term.col = 0; advance_row(paint); continue; }
        if (c == '\b') {
            if (term.col) --term.col;
            else if (term.row) { --term.row; term.col = term.cols - 1; }
            continue;
        }
        if (c != '\t' && (c < 32 || c > 126)) continue;
        if (term.col == term.cols) { term.col = 0; advance_row(paint); }
        term.cells[term.row][term.col] = c == '\t' ? ' ' : c;
        if (paint) draw_cell(term.frame, term.col, term.row);
        ++term.col;
    }
#ifdef DOOR_VM_DESKTOP
    if (paint && !scrollback.offset) terminal_caret(term.frame, 0x00c8ff);
#endif
    __asm__ volatile("sfence" ::: "memory");
}

void door_frame_console_write(const char *text) { console_apply(text, true); }
#ifdef DOOR_VM_DESKTOP
void door_frame_console_store(const char *text) { console_apply(text, false); }
#endif

static void console_at(const DoorFrame *f, Rect box) {
    const unsigned width = box.x1 - box.x0, height = box.y1 - box.y0;
    term.frame = f;
    term.x = box.x0 + TERM_MARGIN;
    term.y = box.y0 + TERM_MARGIN;
    term.col = term.row = 0;
#ifdef DOOR_VM_DESKTOP
    scrollback.next = scrollback.count = scrollback.offset = 0;
#endif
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
enum {
    WINDOW_W = 608, WINDOW_H = 316, CALC_W = 380, CALC_H = 368,
    WINDOW_SHADOW_X = 10, WINDOW_SHADOW_Y = 16, WINDOW_CORNER = 16
};

void door_frame_window_damage(const DoorFrame *f, DoorFrame *draw,
                              const DoorWindow *before, const DoorWindow *after) {
    const unsigned bx = before->x + before->w + WINDOW_SHADOW_X;
    const unsigned ax = after->x + after->w + WINDOW_SHADOW_X;
    const unsigned by = before->y + before->h + WINDOW_SHADOW_Y;
    const unsigned ay = after->y + after->h + WINDOW_SHADOW_Y;
    const unsigned left = before->x < after->x ? before->x : after->x;
    draw->base = f->base;
    draw->bytes = f->bytes;
    draw->width = f->width;
    draw->height = f->height;
    draw->stride = f->stride;
    draw->format = f->format;
    draw->clipped = true;
    draw->clip_x0 = left > WINDOW_SHADOW_X ? left - WINDOW_SHADOW_X : 0;
    draw->clip_y0 = before->y < after->y ? before->y : after->y;
    draw->clip_x1 = bx > ax ? bx : ax;
    draw->clip_y1 = by > ay ? by : ay;
    if (draw->clip_x1 > f->width) draw->clip_x1 = f->width;
    if (draw->clip_y1 > f->height) draw->clip_y1 = f->height;
}
void door_frame_window_center(const DoorFrame *f, DoorWindow *win, bool calculator) {
    win->w = calculator ? CALC_W : WINDOW_W;
    win->h = calculator ? CALC_H : WINDOW_H;
    win->x = (f->width - win->w) / 2;
    win->y = (f->height - win->h) / 2;
}

bool door_frame_window_move(const DoorFrame *f, DoorWindow *win, int x, int y) {
    /* Keep the complete client window visible; its feather may clip at an edge. */
    const unsigned maxx = f->width - win->w - 8, maxy = f->height - win->h - 16;
    const unsigned a = x < 8 ? 8 : (unsigned)x > maxx ? maxx : (unsigned)x;
    const unsigned b = y < 8 ? 8 : (unsigned)y > maxy ? maxy : (unsigned)y;
    if (a == win->x && b == win->y) return false;
    win->x = a;
    win->y = b;
    return true;
}

bool door_frame_window_title_hit(const DoorWindow *win, unsigned x, unsigned y) {
    return x >= win->x+8 && x < win->x+win->w-88 &&
           y >= win->y+5 && y < win->y+45;
}

bool door_frame_window_minimize_hit(const DoorWindow *win, unsigned x, unsigned y) {
    return x >= win->x+win->w-86 && x < win->x+win->w-50 &&
           y >= win->y+8 && y < win->y+40;
}

bool door_frame_window_close_hit(const DoorWindow *win, unsigned x, unsigned y) {
    return x >= win->x+win->w-46 && x < win->x+win->w-10 &&
           y >= win->y+8 && y < win->y+40;
}

void door_frame_desktop_task(const DoorFrame *f, unsigned action, bool active, bool hidden) {
    /* A line marks a visible window; a small muted dot marks a minimized one. */
    const unsigned x = (f->width-768)/2 + (action == 2 ? 486 : 673);
    const unsigned y = desktop_dock_top(f) + 37;
    const unsigned half = hidden ? 2 : 10;
    fill(f, (Rect){x-half,y,x+half,y+2},active ? 0x00c8ff : hidden ? 0x8b9ebd : 0x4d86ff);
}

static void window_shadow(const DoorFrame *f, unsigned x, unsigned y, unsigned w, unsigned h) {
    enum { START = 6, RISE = 16, STRENGTH = 144 };
    const unsigned right = x+w, bottom = y+h;
    Rect bounds = {
        x > WINDOW_SHADOW_X ? x - WINDOW_SHADOW_X : 0, y+START,
        right + WINDOW_SHADOW_X, bottom + WINDOW_SHADOW_Y
    };
    if (bounds.x1 > f->width) bounds.x1 = f->width;
    if (bounds.y1 > f->height) bounds.y1 = f->height;
    if (!clip_rect(f, &bounds)) return;
    const uint32_t ink = pixel(f, 0x030616);
    volatile uint32_t *const video = (volatile uint32_t *)(uintptr_t)f->base;
    for (unsigned j = bounds.y0; j < bounds.y1; ++j) {
        const unsigned v = j >= bottom ? (bottom+WINDOW_SHADOW_Y-j)*256/WINDOW_SHADOW_Y :
                           j < y+START+RISE ? (j-y-START)*256/RISE : 256;
        const unsigned v2 = v*v >> 8;
        volatile uint32_t *row = video + (uint64_t)j*f->stride;
        for (unsigned i = bounds.x0; i < bounds.x1; ++i) {
            /* Skip the opaque interior to avoid a full second pass over a window. */
            if (i >= x && i < right && j < bottom &&
                ((j >= y+WINDOW_CORNER && j < bottom-WINDOW_CORNER) ||
                 (i >= x+WINDOW_CORNER && i < right-WINDOW_CORNER))) continue;
            const unsigned horizontal = i < x ? (WINDOW_SHADOW_X-(x-i))*256/WINDOW_SHADOW_X :
                               i >= right ? (right+WINDOW_SHADOW_X-i-1)*256/WINDOW_SHADOW_X : 256;
            const unsigned alpha = (v2 * (horizontal*horizontal >> 8) * STRENGTH) >> 16;
            if (!alpha) continue;
            const uint32_t back = row[i];
            uint32_t shade = 0;
            for (unsigned s = 0; s < 24; s += 8)
                shade |= mix8((back >> s) & 255u, (ink >> s) & 255u, alpha) << s;
            row[i] = shade;
        }
    }
}

static void file_glyph(const DoorFrame *f, unsigned x, unsigned y, char c,
                       unsigned scale, uint32_t color, const unsigned char *shape) {
    for (unsigned row = 0; row < 7; ++row) {
        const unsigned bits = shape ? shape[row] : glyph_bits(c, row);
        for (unsigned n = 0; n < 5; ++n) {
            if (!(bits & (16u >> n))) continue;
            const unsigned a = x + n * scale, b = y + row * scale;
            fill(f, (Rect){a,b,a+scale,b+scale}, color);
        }
    }
}

static void file_text(const DoorFrame *f, unsigned x, unsigned y, const char *s,
                      unsigned scale, uint32_t color) {
    for (; *s; ++s, x += 6 * scale) file_glyph(f,x,y,*s,scale,color,NULL);
}
/* FAT stores a bounded 32-bit byte count in the directory entry. */
static const char *files_size(uint32_t n, char out[11]) {
    unsigned i = 10;
    out[i] = 0;
    do { out[--i] = (char)('0' + n % 10); n /= 10; } while (n);
    return out+i;
}

/* FAT records a local calendar date, not an instant with a time zone. */
bool door_frame_files_date_valid(uint16_t packed) {
    static const unsigned char days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    const unsigned day = packed & 31u, month = (packed >> 5) & 15u;
    const unsigned year = 1980 + (packed >> 9);
    if (!month || month > 12 || !day) return false;
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return day <= days[month-1] + (unsigned)(month == 2 && leap);
}


static bool files_date(uint16_t packed, char out[11]) {
    if (!door_frame_files_date_valid(packed)) return false;
    const unsigned day = packed & 31u, month = (packed >> 5) & 15u;
    const unsigned year = 1980 + (packed >> 9);
    out[0] = (char)('0' + day/10);
    out[1] = (char)('0' + day%10);
    out[2] = '/';
    out[3] = (char)('0' + month/10);
    out[4] = (char)('0' + month%10);
    out[5] = '/';
    out[6] = (char)('0' + year/1000);
    out[7] = (char)('0' + year/100%10);
    out[8] = (char)('0' + year/10%10);
    out[9] = (char)('0' + year%10);
    out[10] = 0;
    return true;
}

void door_frame_files_entry(const DoorFrame *f) {
    const unsigned x = (f->width-768)/2, y = (f->height-472)/2;
    round_box(f, x+12, y+314, 140, 34, 9, 0x20365a);
    file_text(f, x+24, y+328, "ARQUIVOS   F9", 1, 0xf3efff);
}
enum { SHORTCUTS_W = 548, SHORTCUTS_H = 322 };
static Rect shortcuts_button(const DoorFrame *f, bool close) {
    const unsigned x = close ? (f->width-SHORTCUTS_W)/2+446 : (f->width-768)/2+460;
    const unsigned y = close ? (f->height-SHORTCUTS_H)/2+20 : (f->height-472)/2+13;
    return (Rect){x,y,x+(close ? 82 : 118),y+30};
}

bool door_frame_shortcuts_hit(const DoorFrame *f, bool close, unsigned x, unsigned y) {
    const Rect b = shortcuts_button(f, close);
    return x >= b.x0 && x < b.x1 && y >= b.y0 && y < b.y1;
}

static void shortcuts_action(const DoorFrame *f, bool close) {
    const Rect b = shortcuts_button(f, close);
    round_box(f, b.x0, b.y0, b.x1-b.x0, b.y1-b.y0, 8, 0x20365a);
    file_text(f, b.x0+12, b.y0+12, close ? "FECHAR ESC" : "F11  ATALHOS", 1, 0xf3efff);
}

void door_frame_shortcuts_button(const DoorFrame *f) {
    shortcuts_action(f, false);
}

void door_frame_shortcuts_panel(const DoorFrame *f, bool files) {
    const unsigned x = (f->width-SHORTCUTS_W)/2, y = (f->height-SHORTCUTS_H)/2;
    static const char *const key[2][6] = {
        {"F1 / SUPER", "TAB / ENTER", "F9", "F2 / F3", "ALT+TAB", "ALT+F4"},
        {"F4", "F5", "F7", "F8", "SHIFT+PGUP/DN", "SHIFT+HOME/END"},
    };
    static const char *const action[2][6] = {
        {"ABRIR INICIAR", "NAVEGAR E ABRIR", "ABRIR ARQUIVOS", "TERMINAL / CALCULADORA",
         "TROCAR DE JANELA", "FECHAR JANELA ATIVA"},
        {"MINIMIZAR", "MOSTRAR A AREA", "MOVER JANELA", "COLOCAR LADO A LADO",
         "TERMINAL: ROLAR", "TERMINAL: EXTREMOS"},
    };
    static const char *const files_key[2][6] = {
        {"CIMA / BAIXO", "ENTER / DIR", "BACKSPACE", "PGUP / PGDN", "HOME / END", "F10"},
        {"CIMA / BAIXO", "PGUP / PGDN", "HOME / END", "F8", "ESC", "F9"},
    };
    static const char *const files_action[2][6] = {
        {"SELECIONAR ITEM", "ABRIR ITEM", "SUBIR UMA PASTA", "PAGINAR A LISTA", "PRIMEIRO / ULTIMO", "MUDAR ORDENACAO"},
        {"ROLAR POR LINHA", "ROLAR POR PAGINA", "INICIO / FIM DO TRECHO", "MUDAR TAMANHO DO TEXTO", "VOLTAR PARA A LISTA", "FECHAR ARQUIVOS"},
    };
    round_box(f, x, y, SHORTCUTS_W, SHORTCUTS_H, 16, 0x4d86ff);
    round_box(f, x+2, y+2, SHORTCUTS_W-4, SHORTCUTS_H-4, 14, 0x111e37);
    file_text(f, x+22, y+27, files ? "ATALHOS DE ARQUIVOS" : "ATALHOS DO TECLADO", 2, 0xf3efff);
    shortcuts_action(f, true);
    for (unsigned col=0; col<2; ++col) {
        const unsigned left=x+20+col*260;
        file_text(f,left,y+68,files ? (col ? "PREVIA DE TEXTO" : "LISTA E PASTAS") :
                          (col ? "JANELAS E TERMINAL" : "NAVEGACAO E APPS"),1,0x79dcff);
        for (unsigned row=0; row<6; ++row) {
            const unsigned top=y+86+row*31;
            round_box(f,left,top,248,26,6,0x17284a);
            file_text(f,left+8,top+10,(files ? files_key : key)[col][row],1,0x79dcff);
            file_text(f,left+100,top+10,(files ? files_action : action)[col][row],1,0xf3efff);
        }
    }
    file_text(f,x+22,y+289,"F11 OU ESC: VOLTAR SEM ALTERAR O APLICATIVO ATUAL",1,0xa9badb);
}

enum Utf8Step { UTF8_OK, UTF8_INCOMPLETE, UTF8_INVALID };

/* Strict scalar-value UTF-8; do not reinterpret another encoding as text. */
static enum Utf8Step files_scalar(const unsigned char *s, size_t n,
                                  uint32_t *out, unsigned *width) {
    if (!n) return UTF8_INCOMPLETE;
    const unsigned char first = s[0];
    if (first < 128) { *out=first; *width=1; return UTF8_OK; }
    if (first < 0xc2 || first > 0xf4) return UTF8_INVALID;
    const unsigned bytes = first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
    uint32_t cp = first & (0x7fu >> bytes);
    for (unsigned i = 1; i < bytes; ++i) {
        if (i >= n) return UTF8_INCOMPLETE;
        const unsigned c = s[i];
        if (c < 0x80 || c > 0xbf || (i == 1 &&
            ((first == 0xe0 && c < 0xa0) || (first == 0xed && c > 0x9f) ||
             (first == 0xf0 && c < 0x90) || (first == 0xf4 && c > 0x8f))))
            return UTF8_INVALID;
        cp = (cp << 6) | (c & 0x3f);
    }
    *out=cp; *width=bytes;
    return UTF8_OK;
}

/* Measure and draw using one iterator. Newlines never eat a display
   column, and UTF-8 scalars are never split across two display lines. */
static size_t files_preview_line(const DoorFilesView *v, size_t pos, uint32_t *line) {
    unsigned col = 0;
    const unsigned columns = v->large_text ? DOOR_FILES_LARGE_COLS : DOOR_FILES_TEXT_COLS;
    while (pos < v->copied) {
        uint32_t c;
        unsigned width;
        if (files_scalar(v->prefix+pos, v->copied-pos, &c, &width) != UTF8_OK) {
            if (line) line[col] = 0;
            return v->copied;
        }
        if (c == '\n' || c == '\r') {
            pos += width;
            if (c == '\r' && pos < v->copied && v->prefix[pos] == '\n') ++pos;
            break;
        }
        if (col == columns) break;
        if (c == '\t') {
            /* Fill to the next four-column stop, without crossing a row. */
            const unsigned stop = (col & ~3u) + 4;
            do {
                if (line) line[col] = ' ';
                ++col;
            } while (col < stop && col < columns);
        } else {
            if (line) line[col] = c;
            ++col;
        }
        pos += width;
    }
    if (line) line[col] = 0;
    return pos;
}

bool door_files_prepare_text(DoorFilesView *v, size_t copied, uint32_t file_bytes) {
    if (copied > sizeof v->prefix || copied > file_bytes) return false;
    const size_t start = copied >= 3 && v->prefix[0] == 0xef &&
        v->prefix[1] == 0xbb && v->prefix[2] == 0xbf ? 3 : 0;
    size_t pos = start;
    for (; pos < copied;) {
        uint32_t c;
        unsigned width;
        const enum Utf8Step state = files_scalar(v->prefix+pos, copied-pos, &c, &width);
        if (state == UTF8_INCOMPLETE && copied == sizeof v->prefix && file_bytes > copied) break;
        if (state != UTF8_OK || ((c < 32 || (c >= 127 && c <= 159)) &&
                                c != '\r' && c != '\n' && c != '\t')) return false;
        pos += width;
    }
    v->preview_start = start;
    v->copied = pos;
    v->more_text = file_bytes > pos;
    v->preview_lines = 0;
    for (pos = start; pos < v->copied; ++v->preview_lines)
        pos = files_preview_line(v, pos, NULL);
    return true;
}

unsigned door_files_preview_rows(const DoorFilesView *v) {
    return v->large_text ? DOOR_FILES_LARGE_ROWS : DOOR_FILES_TEXT_ROWS;
}

void door_files_toggle_text_zoom(DoorFilesView *v) {
    size_t anchor = v->preview_start;
    for (unsigned row = 0; row < v->preview_top && anchor < v->copied; ++row)
        anchor = files_preview_line(v, anchor, NULL);
    v->large_text = !v->large_text;
    v->preview_lines = v->preview_top = 0;
    for (size_t pos = v->preview_start; pos < v->copied; ++v->preview_lines) {
        if (pos <= anchor) v->preview_top = v->preview_lines;
        pos = files_preview_line(v, pos, NULL);
    }
    const unsigned rows = door_files_preview_rows(v);
    const unsigned last = v->preview_lines > rows ? v->preview_lines - rows : 0;
    if (v->preview_top > last) v->preview_top = last;
}

/* Preserve case in the document without changing the desktop's UI font.
   Precomposed Portuguese accents are rendered above or below the same cell. */
static void file_preview_text(const DoorFrame *f, unsigned x, unsigned y,
                              const uint32_t *line, unsigned scale, uint32_t color) {
    static const unsigned char lowercase[26][7] = {
        {0,0,14,1,15,17,15},  {16,16,22,25,17,17,30}, {0,0,14,16,16,17,14},
        {1,1,13,19,17,17,15}, {0,0,14,17,31,16,14},    {6,8,8,30,8,8,8},
        {0,0,15,17,15,1,14},  {16,16,22,25,17,17,17}, {4,0,12,4,4,4,14},
        {2,0,6,2,2,18,12},    {16,16,18,20,24,20,18}, {12,4,4,4,4,4,14},
        {0,0,26,21,21,17,17}, {0,0,22,25,17,17,17},   {0,0,14,17,17,17,14},
        {0,0,30,17,30,16,16}, {0,0,15,17,15,1,1},     {0,0,22,25,16,16,16},
        {0,0,15,16,14,1,30},  {8,8,30,8,8,9,6},        {0,0,17,17,17,19,13},
        {0,0,17,17,17,10,4},  {0,0,17,17,21,21,10},    {0,0,17,10,4,10,17},
        {0,0,17,17,15,1,14},  {0,0,31,2,4,8,31},
    };
    static const struct { char symbol; unsigned char rows[7]; } punctuation[] = {
        {'!',{4,4,4,4,4,0,4}}, {'"',{10,10,10,0,0,0,0}},
        {'#',{10,10,31,10,31,10,10}}, {'$',{4,15,20,14,5,30,4}},
        {'%',{24,25,2,4,8,19,3}}, {'&',{12,18,20,8,21,18,13}},
        {'\'',{4,4,8,0,0,0,0}}, {'*',{0,4,21,14,21,4,0}},
        {'+',{0,4,4,31,4,4,0}}, {',',{0,0,0,0,4,4,8}},
        {';',{0,4,0,0,4,4,8}}, {'=',{0,0,31,0,31,0,0}},
        {'@',{14,17,23,21,23,16,14}}, {'[',{14,8,8,8,8,8,14}},
        {']',{14,2,2,2,2,2,14}}, {'^',{4,10,17,0,0,0,0}},
        {'`',{8,4,2,0,0,0,0}}, {'{',{6,8,8,16,8,8,6}},
        {'}',{12,2,2,1,2,2,12}}, {'~',{0,0,0,9,22,0,0}},
    };
    static const struct { uint16_t scalar; char base, mark; } accented[] = {
        {0xc0,'A','?'},{0xc1,'A','/'},{0xc2,'A','^'},{0xc3,'A','~'},{0xc4,'A',':'},
        {0xc7,'C',','},{0xc9,'E','/'},{0xca,'E','^'},{0xcd,'I','/'},
        {0xd3,'O','/'},{0xd4,'O','^'},{0xd5,'O','~'},{0xda,'U','/'},{0xdc,'U',':'},
    };
    for (; *line; ++line, x += 6*scale) {
        uint32_t c = *line;
        char letter = c < 128 ? (char)c : '?', mark = 0;
        const bool lower_accent = c >= 0xe0 && c <= 0xfc;
        if (lower_accent) c -= 32;
        for (unsigned i = 0; i < sizeof accented / sizeof accented[0]; ++i) {
            if (c != accented[i].scalar) continue;
            letter = (char)(accented[i].base + (lower_accent ? 'a'-'A' : 0));
            mark = accented[i].mark;
            break;
        }
        const unsigned char *shape = letter >= 'a' && letter <= 'z'
            ? lowercase[(unsigned)(letter-'a')] : NULL;
        if (!shape && !mark) {
            for (unsigned i = 0; i < sizeof punctuation / sizeof punctuation[0]; ++i)
                if (letter == punctuation[i].symbol) { shape = punctuation[i].rows; break; }
        }
        file_glyph(f,x,y,letter,scale,color,shape);
        if (mark == ',') fill(f,(Rect){x+2*scale,y+7*scale,x+4*scale-1,y+7*scale+1},color);
        const unsigned bearing = x+2*(scale-2);
        if (mark == '?') {
            fill(f,(Rect){bearing+3,y-2,bearing+5,y-1},color);
            fill(f,(Rect){bearing+5,y-2,bearing+7,y},color);
        }
        if (mark == '/') {
            fill(f,(Rect){bearing+5,y-2,bearing+8,y-1},color);
            fill(f,(Rect){bearing+3,y-2,bearing+6,y},color);
        }
        if (mark == '^') {
            fill(f,(Rect){bearing+4,y-2,bearing+6,y-1},color);
            fill(f,(Rect){bearing+2,y-2,bearing+4,y},color);
            fill(f,(Rect){bearing+6,y-2,bearing+8,y},color);
        }
        if (mark == '~' || mark == ':') {
            fill(f,(Rect){bearing+2,y-2,bearing+4,y-1},color);
            fill(f,(Rect){bearing+6,y-2,bearing+8,y},color);
            if (mark == '~') fill(f,(Rect){bearing+4,y-1,bearing+6,y},color);
        }
    }
}

static void file_text_number4(char out[4], unsigned n) {
    for (unsigned i = 4; i > 0; n /= 10) out[--i] = (char)('0' + n % 10);
}

bool door_files_preview_can_page(const DoorFilesView *v, bool down) {
    return v->preview == FILES_TEXT &&
        (down ? v->preview_lines > v->preview_top + door_files_preview_rows(v)
              : v->preview_top != 0);
}

static void files_page_controls(const DoorFrame *f, unsigned x, unsigned y,
                                bool prev, bool next) {
    const unsigned py = y + DOOR_FILES_PAGE_Y;
    round_box(f, x+DOOR_FILES_PREV_X, py, DOOR_FILES_PAGE_W, DOOR_FILES_PAGE_H, 6,
              prev ? 0x234879 : 0x1b3154);
    round_box(f, x+DOOR_FILES_NEXT_X, py, DOOR_FILES_PAGE_W, DOOR_FILES_PAGE_H, 6,
              next ? 0x234879 : 0x1b3154);
    file_text(f, x+DOOR_FILES_PREV_X+26, py+9, "ANTERIOR", 1, prev ? 0xf3efff : 0x879abb);
    file_text(f, x+DOOR_FILES_NEXT_X+26, py+9, "SEGUINTE", 1, next ? 0xf3efff : 0x879abb);
}

/* The track describes only entries or text already loaded. */
static void files_track(const DoorFrame *f, unsigned x, unsigned y,
                        unsigned offset, unsigned total, unsigned visible) {
    if (total <= visible) return;
    const unsigned last = total - visible;
    const unsigned track = DOOR_FILES_TRACK_H;
    unsigned height = track * visible / total;
    if (height < 18) height = 18;
    const unsigned top = offset * (track-height) / last;
    const unsigned left = x + DOOR_FILES_TRACK_X;
    const unsigned baseline = y + DOOR_FILES_TRACK_Y;
    round_box(f, left, baseline, DOOR_FILES_TRACK_W, track, 6, 0x142545);
    round_box(f, left+3, baseline+top, DOOR_FILES_TRACK_W-6, height, 5, 0x79dcff);
}

static void files_preview(const DoorFrame *f, const DoorFilesView *v, unsigned x, unsigned y) {
    const DoorFileRow *entry = v->rows + v->selected;
    file_text(f, x+37, y+71, entry->name, 1, 0xf3efff);
    /* Metadata is from the same row as the preview. Size is the whole
       file, not the number of bytes loaded into the bounded text buffer. */
    char size[11], date[11];
    file_text(f, x+217, y+71, files_size(entry->bytes, size), 1, 0xf3efff);
    file_text(f, x+285, y+71, "BYTES", 1, 0xa9badb);
    file_text(f, x+357, y+71, "MODIFICADO", 1, 0xa9badb);
    const bool has_date = files_date(entry->modified_date, date);
    file_text(f, x+425, y+71, has_date ? date : "-", 1, has_date ? 0xf3efff : 0xa9badb);
    round_box(f, x+592, y+64, 72, 24, 6, 0x234879);
    file_text(f, x+607, y+72, "VOLTAR", 1, 0xf3efff);
    round_box(f, x+24, y+111, 648, 218, 8, 0x20365a);
    if (v->preview != FILES_TEXT || !v->preview_lines) {
        const char *note = v->preview == FILES_READ_ERROR ? "NAO FOI POSSIVEL LER O ARQUIVO" :
                           v->preview == FILES_UNSUPPORTED ? "SEM PREVIA PARA ESTE FORMATO OU CONTEUDO" :
                           "ARQUIVO VAZIO";
        file_text(f, x+38, y+127, note, 2, 0xf3efff);
        if (v->preview == FILES_UNSUPPORTED)
            file_text(f, x+38, y+151, "TEXTO UTF-8: TXT, LOG, MD, CSV, INI", 1, 0xa9badb);
    } else {
        const unsigned rows = door_files_preview_rows(v), scale = v->large_text ? 3 : 2;
        round_box(f, x+DOOR_FILES_ZOOM_X, y+DOOR_FILES_ROOT_Y,
                  DOOR_FILES_ZOOM_W, DOOR_FILES_ROOT_H, 6, 0x234879);
        file_text(f, x+DOOR_FILES_ZOOM_X+10, y+72, v->large_text ? "MENOR F8" : "MAIOR F8", 1, 0xf3efff);
        size_t pos = v->preview_start;
        for (unsigned row = 0; row < v->preview_top && pos < v->copied; ++row)
            pos = files_preview_line(v, pos, NULL);
        for (unsigned row = 0; row < rows && pos < v->copied; ++row) {
            uint32_t line[DOOR_FILES_TEXT_COLS+1];
            pos = files_preview_line(v, pos, line);
            file_preview_text(f, x+38, y+127+row*(scale == 3 ? 25 : 17), line, scale, 0xf3efff);
        }
        if (v->preview_lines > rows) {
            const unsigned page_end = v->preview_top + rows;
            char range[] = "LINHAS 0000-0000/0000";
            file_text_number4(range+7, v->preview_top+1);
            file_text_number4(range+12, page_end);
            file_text_number4(range+17, v->preview_lines);
            file_text(f, x+343, y+337, range, 1, 0x79dcff);
            file_text(f, x+25, y+337, "SETAS, PGUP/PGDN, HOME/END OU BARRA", 1, 0xa9badb);
            files_track(f, x, y, v->preview_top, v->preview_lines, rows);
            files_page_controls(f, x, y, door_files_preview_can_page(v, false),
                                door_files_preview_can_page(v, true));
        }
    }
    file_text(f, x+25, y+352, "ESC OU BACKSPACE: VOLTAR A LISTA", 1, 0xa9badb);
    if (v->preview == FILES_TEXT && v->more_text)
        file_text(f, x+349, y+352, "LIMITE: 1024 BYTES", 1, 0x79dcff);
}

/* Selection and preview scrolling touch only the opaque body. Keep the
   wallpaper, shadow, title and path untouched even during key repeat. */
void door_frame_files_body_damage(const DoorFrame *f, DoorFrame *draw) {
    const unsigned x = (f->width-DOOR_FILES_WIDTH)/2, y = (f->height-DOOR_FILES_HEIGHT)/2;
    *draw = *f;
    draw->clipped = true;
    draw->clip_x0 = x+24;
    draw->clip_x1 = x+672;
    draw->clip_y0 = y+100;
    draw->clip_y1 = y+DOOR_FILES_PAGE_Y+DOOR_FILES_PAGE_H;
}

/* Shared by rendering and mouse hit testing. The final name is not a button. */
static unsigned files_path_breadcrumbs(const DoorFrame *f, const DoorFilesView *v,
                                       unsigned x, unsigned y, unsigned point) {
    const char *path = v->path;
    for (unsigned i = 0, start = 0, level = 1; i < sizeof v->path; ++i) {
        if (path[i] && path[i] != '/') continue;
        const bool link = path[i] == '/';
        const unsigned left = DOOR_FILES_PATH_X + start*6;
        const unsigned width = (i-start)*6;
        if (link && !f && point >= left-2 && point < left+width+1) return level;
        if (f) {
            char name[sizeof v->path];
            for (unsigned n = 0; n < i-start; ++n) name[n] = path[start+n];
            name[i-start] = 0;
            if (link) round_box(f, x+left-2, y+DOOR_FILES_ROOT_Y, width+3,
                                DOOR_FILES_ROOT_H, 4, 0x234879);
            file_text(f, x+left, y+71, name, 1, link ? 0x79dcff : 0xf3efff);
            if (link) file_text(f, x+left+width, y+71, "/", 1, 0xa9badb);
        }
        if (!link) break;
        start = i+1;
        ++level;
    }
    return 0;
}

unsigned door_frame_files_ancestor(const DoorFilesView *v, unsigned x) {
    return files_path_breadcrumbs(NULL, v, 0, 0, x);
}

static Rect files_help_button(const DoorFrame *f) {
    const unsigned x = (f->width-DOOR_FILES_WIDTH)/2, y = (f->height-DOOR_FILES_HEIGHT)/2;
    return (Rect){x+501,y+17,x+606,y+44};
}

bool door_frame_files_help_hit(const DoorFrame *f, unsigned x, unsigned y) {
    const Rect b = files_help_button(f);
    return x >= b.x0 && x < b.x1 && y >= b.y0 && y < b.y1;
}

void door_frame_files(const DoorFrame *f, const DoorFilesView *v) {
    const unsigned x = (f->width-DOOR_FILES_WIDTH)/2, y = (f->height-DOOR_FILES_HEIGHT)/2;
    window_shadow(f, x, y, DOOR_FILES_WIDTH, DOOR_FILES_HEIGHT);
    round_box(f, x, y, DOOR_FILES_WIDTH, DOOR_FILES_HEIGHT, 20, 0x4d86ff);
    round_box(f, x+2, y+2, DOOR_FILES_WIDTH-4, DOOR_FILES_HEIGHT-4, 18, 0x142545);
    file_text(f, x+24, y+24, "ARQUIVOS", 2, 0xf3efff);
    file_text(f, x+162, y+28, "SO LEITURA", 1, 0x79dcff);
    const Rect help = files_help_button(f);
    round_box(f, help.x0, help.y0, help.x1-help.x0, help.y1-help.y0, 8, 0x20365a);
    file_text(f, help.x0+16, help.y0+10, "F11  ATALHOS", 1, 0xf3efff);
    round_box(f, x+616, y+17, 56, 27, 8, 0x234879);
    file_text(f, x+629, y+27, "FECHAR", 1, 0xf3efff);
    round_box(f, x+24, y+59, 648, 34, 8, 0x20365a);
    if (v->preview != FILES_LIST) { files_preview(f, v, x, y); return; }
    if (v->mount == FILES_VOLUME_READY) file_text(f, x+37, y+71, "D:/", 1, 0x79dcff);
    files_path_breadcrumbs(f, v, x, y, 0);
    if (v->count) {
        round_box(f, x+DOOR_FILES_OPEN_X, y+DOOR_FILES_ROOT_Y,
                  DOOR_FILES_OPEN_W, DOOR_FILES_ROOT_H, 6, 0x234879);
        file_text(f, x+DOOR_FILES_OPEN_X+23, y+DOOR_FILES_ROOT_Y+8, "ABRIR", 1, 0xf3efff);
    }
    if (v->path[0]) {
        round_box(f, x+DOOR_FILES_ROOT_X, y+DOOR_FILES_ROOT_Y,
                  DOOR_FILES_ROOT_W, DOOR_FILES_ROOT_H, 6, 0x234879);
        file_text(f, x+DOOR_FILES_ROOT_X+13, y+DOOR_FILES_ROOT_Y+8, "RAIZ /", 1, 0xf3efff);
        round_box(f, x+592, y+64, 72, 24, 6, 0x234879);
        file_text(f, x+607, y+72, "VOLTAR", 1, 0xf3efff);
    }
    file_text(f, x+38, y+104, v->order == FILES_NAME_ORDER ? "NOME A-Z" : "NOME",
              1, v->order == FILES_NAME_ORDER ? 0x79dcff : 0xa9badb);
    file_text(f, x+376, y+104, v->order == FILES_DATE_ORDER ? "MAIS RECENTE" : "MODIFICADO",
              1, v->order == FILES_DATE_ORDER ? 0x79dcff : 0xa9badb);
    file_text(f, x+511, y+104, v->order == FILES_SIZE_ORDER ? "MAIOR TAMANHO" : "TAMANHO",
              1, v->order == FILES_SIZE_ORDER ? 0x79dcff : 0xa9badb);
    if (v->mount != FILES_VOLUME_READY || !v->readable || !v->count) {
        const char *notice = v->mount == FILES_VOLUME_UNAVAILABLE ? "SEM DISCO VIRTUAL DISPONIVEL" :
                             v->mount == FILES_VOLUME_INVALID ? "VOLUME SEM FAT16 COMPATIVEL" :
                             v->mount == FILES_VOLUME_IO ? "FALHA DE LEITURA DO VOLUME" :
                             !v->readable ? "NAO FOI POSSIVEL LER A PASTA" : "PASTA VAZIA";
        file_text(f, x+39, y+155, notice, 2, 0xf3efff);
    }
    for (unsigned i = 0; i < DOOR_FILES_ROWS && v->offset+i < v->count; ++i) {
        const unsigned index = v->offset + i, top = y + 120 + i*30;
        const DoorFileRow *row = v->rows + index;
        round_box(f, x+24, top, v->count > DOOR_FILES_ROWS ? DOOR_FILES_TRACK_X-32 : 648, 27, 6,
                  index == v->selected ? 0x244878 : 0x1b3154);
        if (index == v->selected) fill(f, (Rect){x+27,top+6,x+29,top+21}, 0x00c8ff);
        const uint32_t accent = row->directory ? 0x79dcff : 0x98aef8;
        if (row->directory) fill(f,(Rect){x+39,top+6,x+46,top+9},accent);
        round_box(f, x+38, top+8, 16, 12, 3, accent);
        file_text(f, x+68, top+7, row->name, 2, 0xf3efff);
        char date[11];
        const bool has_date = files_date(row->modified_date, date);
        file_text(f, x+376, top+11, has_date ? date : "-", 1, has_date ? 0xf3efff : 0xa9badb);
        if (row->directory) {
            file_text(f, x+511, top+11, "PASTA", 1, 0xa9badb);
        } else {
            char size[11];
            file_text(f, x+511, top+11, files_size(row->bytes, size), 1, 0xf3efff);
            file_text(f, x+582, top+11, "BYTES", 1, 0xa9badb);
        }
    }
    files_track(f, x, y, v->offset, v->count, DOOR_FILES_ROWS);
    file_text(f, x+25, y+340, "CIMA/BAIXO: SELECIONAR  DIREITA: ABRIR  ESQUERDA: VOLTAR  ESC: FECHAR", 1, 0xa9badb);
    if (v->count) {
        /* At most two digits apiece: DOOR_FILES_CAP is 48. */
        const unsigned first = v->offset + 1;
        const unsigned end = v->offset + DOOR_FILES_ROWS;
        const unsigned last = end < v->count ? end : v->count;
        const char range[] = {
            (char)('0'+first/10), (char)('0'+first%10), '-',
            (char)('0'+last/10), (char)('0'+last%10), '/',
            (char)('0'+v->count/10), (char)('0'+v->count%10),
            v->limited ? '+' : ' ', 0,
        };
        file_text(f, x+610, y+104, range, 1, 0x79dcff);
        file_text(f, x+25, y+355, "A-Z: IR AO NOME  HOME/END: EXTREMOS", 1, 0xa9badb);
        file_text(f, x+254, y+355, "F10: ORDENAR", 1, 0xa9badb);
        const bool prev = v->selected != 0;
        const bool next = v->selected + 1 < v->count;
        files_page_controls(f, x, y, prev, next);
    }
    if (v->limited) file_text(f, x+363, y+355, "LISTAGEM LIMITADA", 1, 0x79dcff);
}

static void app_chrome(const DoorFrame *f, unsigned x, unsigned y, unsigned w, unsigned h,
                       const DeskLabel *title, bool active) {
    window_shadow(f, x, y, w, h);
    round_box(f, x, y, w, h, WINDOW_CORNER, active ? 0x4d86ff : 0x314064);
    round_box(f, x+2, y+2, w-4, h-4, 14, 0x142545);
    desk_text(f, x+20, y+24-title->height/2, title, 0xf3efff);
    round_box(f, x+w-86, y+8, 36, 32, 9, 0x234879);
    fill(f, (Rect){x+w-74,y+24,x+w-62,y+26},0xf3efff);
    round_box(f, x+w-46, y+8, 36, 32, 9, 0x234879);
    for (unsigned i = 0; i < 10; ++i) {
        const unsigned a = x+w-33+i, b = y+19+i, c = y+28-i;
        fill(f, (Rect){a,b,a+2,b+2}, 0xf3efff);
        fill(f, (Rect){a,c,a+2,c+2}, 0xf3efff);
    }
}

void door_frame_window_move_hint(const DoorFrame *f, const DoorWindow *win) {
    const unsigned x = win->x + win->w - 204, y = win->y;
    fill(f, (Rect){win->x+20,y,win->x+win->w-20,y+2}, 0x00c8ff);
    round_box(f, x, y+8, 110, 37, 7, 0x194466);
    file_text(f, x+8, y+15, "HOME: CENTRAR", 1, 0x79dcff);
    file_text(f, x+8, y+25, "PGUP/DN: BORDA", 1, 0x79dcff);
    file_text(f, x+8, y+35, "ENTER / ESC", 1, 0xf3efff);
}

static Rect terminal_box(const DoorWindow *win) {
    return (Rect){win->x+12, win->y+50, win->x+win->w-12, win->y+win->h-12};
}

void door_frame_terminal_open(const DoorFrame *f, const DoorWindow *win) {
    app_chrome(f, win->x, win->y, win->w, win->h, &label_terminal, true);
    console_at(f, terminal_box(win));
}

void door_frame_terminal_repaint(const DoorFrame *f, const DoorWindow *win, bool active) {
    if (!term.frame) return;
    app_chrome(f, win->x, win->y, win->w, win->h, &label_terminal, active);
    const Rect box = terminal_box(win);
    fill(f, box, TERM_BACK);
    term.x = box.x0 + TERM_MARGIN;
    term.y = box.y0 + TERM_MARGIN;
    terminal_view(f);
    if (active && !scrollback.offset) terminal_caret(f, 0x00c8ff);
    __asm__ volatile("sfence" ::: "memory");
}

void door_frame_terminal_close(void) { term.frame = 0; }

enum { KEYPAD_X = 16, KEYPAD_Y = 128, KEY_W = 80, KEY_H = 49, KEY_GAP = 9 };
static const char calc_keys[] = "789/456*123-C0=+";
static const DeskLabel *calc_glyph(char key) {
    static const DeskLabel *const labels[] = {
        &label_calc_10, &label_calc_11, &label_calc_12, &label_calc_13,
        &label_calc_14, &label_calc_15,
    };
    if (key >= '0' && key <= '9') return number_glyphs[key-'0'];
    switch (key) {
    case '+': return labels[0]; case '-': return labels[1]; case '*': return labels[2];
    case '/': return labels[3]; case '=': return labels[4]; case 'C': return labels[5];
    default: return &label_calc_error;
    }
}

void door_frame_calc_paint(const DoorFrame *f, const DoorWindow *win, bool active) {
    const unsigned x = win->x, y = win->y;
    app_chrome(f, x, y, win->w, win->h, &label_calc_title, active);
    round_box(f, x+16, y+52, CALC_W-32, 62, 12, 0x181525);
    for (unsigned i = 0; i < 16; ++i) {
        const unsigned a = x+KEYPAD_X+(i%4)*(KEY_W+KEY_GAP);
        const unsigned b = y+KEYPAD_Y+(i/4)*(KEY_H+KEY_GAP);
        const char key = calc_keys[i];
        const bool equals = key == '=';
        const uint32_t bg = equals ? 0x79dcff : i%4 == 3 ? 0x453557 : 0x393047;
        round_box(f, a, b, KEY_W, KEY_H, 11, bg);
        const DeskLabel *label = calc_glyph(key);
        desk_text(f, a+(KEY_W-label->width)/2, b+(KEY_H-label->height)/2,
                  label, equals ? 0x20162d : 0xf3efff);
    }
}

void door_frame_calc_display(const DoorFrame *f, const DoorWindow *win,
                             const char *digits, char op) {
    const unsigned x = win->x, y = win->y;
    /* Updating digits must not blend the display rim a second time. */
    fill(f, (Rect){x+20,y+65,x+CALC_W-20,y+101}, 0x181525);
    if (op) {
        const DeskLabel *label = calc_glyph(op);
        desk_text(f, x+30, y+83-label->height/2, label, 0x79dcff);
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
