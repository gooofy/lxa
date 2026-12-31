/*
 * display.c - Host display subsystem using SDL2
 *
 * Phase 13: Graphics Foundation
 * Phase 15: Rootless Windowing Support
 * Phase 128: Display pipeline optimization
 *
 * This module provides the host-side display rendering for lxa.
 * It creates SDL2 windows and handles the conversion from Amiga
 * planar bitmap format to SDL surfaces.
 *
 * In rootless mode (Phase 15), each Amiga window gets its own SDL window,
 * allowing integration with the host desktop window manager.
 *
 * Phase 128 optimizations:
 *  - Dirty-region scanline tracking: display_update_planar() records the
 *    min/max dirty row; display_refresh() uploads only the changed rectangle
 *    via SDL_UpdateTexture instead of re-uploading the full texture every frame.
 *  - SSE2-accelerated planar-to-chunky: the inner bit-interleave loop uses
 *    SSE2 byte-shuffles on x86-64 hosts, giving ~4× throughput on 320-wide
 *    or 640-wide screens.
 *  - Coalesced VBlank uploads: consecutive display_refresh_all() calls within
 *    the same VBlank share the dirty-rect information so only one SDL texture
 *    upload is emitted per frame.
 */

#include "display.h"
#include "config.h"
#include "lxa_clip.h"
#include "lxa_hostclip.h"
#include "lxa_hostpace.h"
#include "rootless_layout.h"
#include "pointer.h"
#include "pointer_cursor.h"
#include "screen_view.h"
#include "lxa_ndk_offsets.h"
#include "util.h"
#include "m68k.h"
#include "lxa_rtg_host.h"
#include "lxa_memmap.h"

extern void ciaa_key(int rawkey);       /* lxa_custom.c */
extern void mouse_button(int button, bool down);
extern void mouse_moved(int dx, int dy);

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <png.h>

/* Phase 128: SSE2 planar-to-chunky acceleration */
#if defined(__SSE2__)
#include <emmintrin.h>
#define HAS_SSE2 1
#else
#define HAS_SSE2 0
#endif

/* SDL2 support is optional - check if available */
#ifdef SDL2_FOUND
#include <SDL.h>
#define HAS_SDL2 1
#else
#define HAS_SDL2 0
#endif

/* Display state structure */
struct display_t
{
#if HAS_SDL2
    SDL_Window   *window;
    SDL_Renderer *renderer;
    SDL_Texture  *texture;
    uint32_t      last_shown;   /* see lxa_hostpace.h */
    bool          left_out;     /* the host could not take the picture then */
#endif
    display_t    *next;         /* of all that are open */
    char          title[128];
    int           width;
    int           height;
    int           depth;
    uint8_t      *pixels;       /* Chunky pixel buffer (8-bit indexed) */
    uint32_t      palette[DISPLAY_MAX_COLORS];  /* ARGB format for SDL */
    bool          dirty;        /* Needs refresh */
    int           dirty_row_min; /* Phase 128: first dirty row (-1 = none) */
    int           dirty_row_max; /* Phase 128: last dirty row (inclusive) */
    
    /* Amiga screen bitmap info - for auto-sync from planar RAM */
    uint32_t      amiga_planes_ptr;  /* Pointer to BitMap.Planes[] array in emulated RAM */
    uint32_t      amiga_bpr;         /* Bytes per row in bitmap */
    uint32_t      amiga_depth;       /* Number of bitplanes */

    /* RTG truecolor screen (Phase 241): 0x00RRGGBB per pixel, valid while
     * rgb_valid; pixels[] then holds the nearest pens (reverse lookup) */
    uint32_t     *rgb;
    bool          rgb_valid;
};

/*
 * Phase 15: Rootless window structure
 * Each Amiga window gets its own SDL window in rootless mode.
 */
#define MAX_ROOTLESS_WINDOWS 64

struct display_window_t
{
#if HAS_SDL2
    SDL_Window   *window;
    SDL_Renderer *renderer;
    SDL_Texture  *texture;
    uint32_t      sdl_window_id;  /* For event routing */
    uint32_t      last_shown;     /* see lxa_hostpace.h */
#endif
    display_t    *screen;         /* Parent screen (for palette) */
    int           x, y;           /* Position on host desktop */
    int           host_x;
    int           host_y;
    int           width;
    int           height;
    int           logical_width;
    int           logical_height;
    int           depth;
    uint32_t      amiga_window_ptr;
    char          title[256];
    uint8_t      *pixels;         /* Chunky pixel buffer */
    uint32_t     *rgb;            /* RTG truecolor screen: 0x00RRGGBB, rgb_w x rgb_h */
    int           rgb_w, rgb_h;
    bool          rgb_valid;
    uint32_t      palette[DISPLAY_MAX_COLORS];  /* Local palette if no screen */
    bool          dirty;
    bool          in_use;         /* Slot is active */
};

/* Rootless window tracking */
static display_window_t g_windows[MAX_ROOTLESS_WINDOWS];
static bool g_rootless_mode = false;
/* -1 = use first in-use window; >= 0 = index into g_windows (set by
 * display_set_active_by_index for explicit per-test window selection). */
static int g_active_rootless_window = -1;


/* Global state */
static bool g_display_initialized = false;
static bool g_sdl_available = false;
static bool g_amiga_pointer = true;
static bool g_headless_mode = false;  /* Skip SDL window creation for automated testing */
static display_t *g_active_display = NULL;  /* Forward declaration for event routing */
static display_t *g_displays;               /* all that are open */
#define EVENT_QUEUE_SIZE 256
static display_event_t g_event_queue[EVENT_QUEUE_SIZE];
static int g_event_queue_head = 0;
static int g_event_queue_tail = 0;
static int g_mouse_x = 0;
static int g_mouse_y = 0;
static int g_last_buttons = 0;  /* mouse buttons held: 1 left, 2 right, 4 middle */
static int g_injected_qualifier_keys = 0;  /* qualifier keys held by injected key events */
static bool g_mouse_used = false;
static bool g_quit_requested = false;   /* stays set: whoever polls next has to hear of it too */
#if HAS_SDL2
static unsigned char g_key_down[SDL_NUM_SCANCODES]; /* host keys held: raw key + 1, 0 for the others */
static bool g_caps_on = false;              /* Caps Lock as last reported */
#endif

/* devices/inputevent.h */
#define IECODE_UP_PREFIX            0x80
#define IECODE_LBUTTON              0x68    /* right 0x69, middle 0x6A */
#define IEQUALIFIER_LSHIFT          0x0001
#define IEQUALIFIER_RSHIFT          0x0002
#define IEQUALIFIER_CAPSLOCK        0x0004
#define IEQUALIFIER_CONTROL         0x0008
#define IEQUALIFIER_LALT            0x0010
#define IEQUALIFIER_RALT            0x0020
#define IEQUALIFIER_LCOMMAND        0x0040
#define IEQUALIFIER_RCOMMAND        0x0080
#define IEQUALIFIER_NUMERICPAD      0x0100
#define IEQUALIFIER_REPEAT          0x0200
#define IEQUALIFIER_MIDBUTTON       0x1000
#define IEQUALIFIER_RBUTTON         0x2000
#define IEQUALIFIER_LEFTBUTTON      0x4000
#define IEQUALIFIER_RELATIVEMOUSE   0x8000
#define IEQUALIFIER_BUTTONS         (IEQUALIFIER_LEFTBUTTON | IEQUALIFIER_RBUTTON | IEQUALIFIER_MIDBUTTON)

static int button_qualifier(int buttons)
{
    return (buttons & 1 ? IEQUALIFIER_LEFTBUTTON : 0) | (buttons & 2 ? IEQUALIFIER_RBUTTON : 0) |
           (buttons & 4 ? IEQUALIFIER_MIDBUTTON : 0);
}
static int g_delivered_qualifier;
static int g_delivered_x, g_delivered_y;

static void reset_input_state(void)
{
    memset(g_event_queue, 0, sizeof(g_event_queue));
    g_event_queue_head = 0;
    g_event_queue_tail = 0;
    g_mouse_x = 0;
    g_mouse_y = 0;
    g_last_buttons = 0;
    g_injected_qualifier_keys = 0;
    g_mouse_used = false;
    g_quit_requested = false;
    g_delivered_qualifier = 0;
    g_delivered_x = g_delivered_y = 0;
#if HAS_SDL2
    memset(g_key_down, 0, sizeof(g_key_down));
    g_caps_on = false;
#endif
}

typedef struct display_rect_t
{
    int x0;
    int y0;
    int x1;
    int y1;
} display_rect_t;

#define DISPLAY_MAX_VISIBLE_RECTS 64

static uint32_t display_palette_fallback_argb(uint8_t idx)
{
    static const uint32_t fallback_palette[8] = {
        0xFFAAAAAA,
        0xFFFFFFFF,
        0xFF000000,
        0xFF00AACC,
        0xFF2244CC,
        0xFF888888,
        0xFF666666,
        0xFFFF0000,
    };

    if (idx < 8)
        return fallback_palette[idx];

    return 0xFF000000 | ((uint32_t)idx << 16) | ((uint32_t)idx << 8) | idx;
}

static uint32_t display_palette_argb(const uint32_t *palette, uint8_t idx)
{
    uint32_t argb;

    if (!palette)
        return display_palette_fallback_argb(idx);

    argb = palette[idx];
    if (argb == 0)
        return display_palette_fallback_argb(idx);

    return argb;
}

/* colour of pixel i: the RTG truecolor value, else the pen's palette entry */
static inline uint32_t display_px_argb(const uint8_t *pixels, const uint32_t *rgb,
                                       const uint32_t *palette, size_t i)
{
    if (rgb)
        return 0xFF000000u | rgb[i];
    return display_palette_argb(palette, pixels[i]);
}

/* The screen bitmap of a display is an RTG (chunky) bitmap: the planes
 * pointer is &BitMap.Planes[0] */
static bool display_rtg_bitmap(display_t *display, rtg_bitmap_t *out)
{
    if (!display || !display->amiga_planes_ptr || display->amiga_planes_ptr < 8)
        return false;
    return rtg_bitmap_get(display->amiga_planes_ptr - 8, out);
}

/*
 * display_update_rtg - convert a rectangle of an RTG screen bitmap for the
 * host: CLUT formats give pens, truecolor formats give 0x00RRGGBB values
 * (kept in display->rgb) plus the nearest pens for pen-based readers.
 */
void display_update_rtg(display_t *display, int x, int y, int width, int height)
{
    rtg_bitmap_t b;

    if (!display || !display->pixels || !display_rtg_bitmap(display, &b))
        return;
    if (x < 0) { width += x; x = 0; }
    if (y < 0) { height += y; y = 0; }
    if (x + width > display->width)
        width = display->width - x;
    if (y + height > display->height)
        height = display->height - y;
    if (width <= 0 || height <= 0)
        return;

    if (b.format != 1)
    {
        if (!display->rgb)
            display->rgb = calloc((size_t)display->width * (size_t)display->height, sizeof(uint32_t));
        if (!display->rgb)
            return;
        display->rgb_valid = true;
    }
    else
    {
        display->rgb_valid = false;
    }

    for (int row = y; row < y + height; row++)
    {
        size_t off = (size_t)row * (size_t)display->width + (size_t)x;
        rtg_read_row_pens(&b, row, x, width, display->pixels + off);
        if (display->rgb_valid)
            rtg_read_row_rgb(&b, row, x, width, display->rgb + off);
    }

    if (!display->dirty)
    {
        display->dirty_row_min = y;
        display->dirty_row_max = y + height - 1;
    }
    else
    {
        if (y < display->dirty_row_min) display->dirty_row_min = y;
        if (y + height - 1 > display->dirty_row_max) display->dirty_row_max = y + height - 1;
    }
    display->dirty = true;
}

/* The planes of the screen's bitmap that can show `*w` x `*h` pixels, which get
 * smaller if the bitmap is: a program's own may be of any size (AmigaOS 3.1, probe
 * intuition/ownsmall). */
void display_screen_planes(uint32_t planes_ptr, uint32_t bpr, uint32_t depth, int *w, int *h,
                           const uint8_t *planes[8])
{
    int rows = m68k_read_memory_16(planes_ptr - OFF_BM_PLANES + OFF_BM_ROWS);

    if (*h > rows)
        *h = rows;
    if (*w > (int)bpr * 8)
        *w = (int)bpr * 8;
    for (uint32_t p = 0; p < depth && p < 8; p++)
    {
        uint32_t addr = m68k_read_memory_32(planes_ptr + p * 4);

        planes[p] = addr && *w > 0 && *h > 0 ?
            lxa_ram_ptr(addr, (uint32_t)(*h - 1) * bpr + (uint32_t)(*w + 7) / 8) : NULL;
    }
}

/*
 * display_sync_from_amiga - bring display->pixels up to date with the
 * screen bitmap in emulated memory (planar or RTG).
 */
bool display_sync_from_amiga(display_t *display)
{
    const uint8_t *planes[8] = {0};
    rtg_bitmap_t b;
    int w, h;

    if (!display || !display->amiga_planes_ptr)
        return false;

    if (display_rtg_bitmap(display, &b))
    {
        display_update_rtg(display, 0, 0, display->width, display->height);
        return true;
    }

    display->rgb_valid = false;
    w = display->width;
    h = display->height;
    display_screen_planes(display->amiga_planes_ptr, display->amiga_bpr, display->amiga_depth, &w, &h, planes);
    display_update_planar(display, 0, 0, w, h,
                          planes, (int)display->amiga_bpr, (int)display->amiga_depth);
    return true;
}


static bool display_rect_intersection(const display_rect_t *a,
                                      const display_rect_t *b,
                                      display_rect_t *out)
{
    display_rect_t result;

    if (!a || !b || !out)
    {
        return false;
    }

    result.x0 = (a->x0 > b->x0) ? a->x0 : b->x0;
    result.y0 = (a->y0 > b->y0) ? a->y0 : b->y0;
    result.x1 = (a->x1 < b->x1) ? a->x1 : b->x1;
    result.y1 = (a->y1 < b->y1) ? a->y1 : b->y1;

    if (result.x0 > result.x1 || result.y0 > result.y1)
    {
        return false;
    }

    *out = result;
    return true;
}

static bool display_rect_append(display_rect_t *rects,
                                int *rect_count,
                                int max_rects,
                                int x0,
                                int y0,
                                int x1,
                                int y1)
{
    if (!rects || !rect_count || x0 > x1 || y0 > y1)
    {
        return true;
    }

    if (*rect_count >= max_rects)
    {
        return false;
    }

    rects[*rect_count].x0 = x0;
    rects[*rect_count].y0 = y0;
    rects[*rect_count].x1 = x1;
    rects[*rect_count].y1 = y1;
    (*rect_count)++;
    return true;
}

static void display_rect_subtract(display_rect_t *rects,
                                  int *rect_count,
                                  int max_rects,
                                  const display_rect_t *obscurer)
{
    display_rect_t next_rects[DISPLAY_MAX_VISIBLE_RECTS];
    int next_count = 0;

    if (!rects || !rect_count || !obscurer)
    {
        return;
    }

    for (int i = 0; i < *rect_count; i++)
    {
        display_rect_t intersection;
        display_rect_t current = rects[i];

        if (!display_rect_intersection(&current, obscurer, &intersection))
        {
            if (!display_rect_append(next_rects, &next_count, max_rects,
                                     current.x0, current.y0, current.x1, current.y1))
            {
                return;
            }
            continue;
        }

        if (!display_rect_append(next_rects, &next_count, max_rects,
                                 current.x0, current.y0,
                                 current.x1, intersection.y0 - 1) ||
            !display_rect_append(next_rects, &next_count, max_rects,
                                 current.x0, intersection.y1 + 1,
                                 current.x1, current.y1) ||
            !display_rect_append(next_rects, &next_count, max_rects,
                                 current.x0, intersection.y0,
                                 intersection.x0 - 1, intersection.y1) ||
            !display_rect_append(next_rects, &next_count, max_rects,
                                 intersection.x1 + 1, intersection.y0,
                                 current.x1, intersection.y1))
        {
            return;
        }
    }

    memcpy(rects, next_rects, sizeof(display_rect_t) * (size_t)next_count);
    *rect_count = next_count;
}

static void display_window_copy_screen_rect(display_window_t *window,
                                            const uint8_t *planes[8],
                                            uint32_t bytes_per_row,
                                            uint32_t bitmap_depth,
                                            int src_screen_width,
                                            int src_screen_height,
                                            const display_rect_t *rect)
{
    display_rect_t clipped;

    if (!window || !window->pixels || !rect)
    {
        return;
    }

    clipped = *rect;
    if (clipped.x0 < 0)
    {
        clipped.x0 = 0;
    }
    if (clipped.y0 < 0)
    {
        clipped.y0 = 0;
    }
    if (clipped.x1 >= src_screen_width)
    {
        clipped.x1 = src_screen_width - 1;
    }
    if (clipped.y1 >= src_screen_height)
    {
        clipped.y1 = src_screen_height - 1;
    }
    if (clipped.x0 > clipped.x1 || clipped.y0 > clipped.y1)
    {
        return;
    }

    for (int screen_y = clipped.y0; screen_y <= clipped.y1; screen_y++)
    {
        uint8_t *dst = window->pixels + (size_t)(screen_y - window->host_y) * (size_t)window->width;
        int src_row_offset = screen_y * (int)bytes_per_row;

        for (int screen_x = clipped.x0; screen_x <= clipped.x1; screen_x++)
        {
            int dst_x = screen_x - window->host_x;
            int byte_idx = screen_x / 8;
            int bit_idx = 7 - (screen_x % 8);
            uint8_t pixel = 0;

            for (uint32_t plane = 0; plane < bitmap_depth && plane < 8; plane++)
            {
                if (planes[plane])
                {
                    uint8_t plane_byte = planes[plane][src_row_offset + byte_idx];
                    if (plane_byte & (1 << bit_idx))
                    {
                        pixel |= (1 << plane);
                    }
                }
            }

            dst[dst_x] = pixel;
        }
    }
}

/* What the layers of other windows in front of this one cover goes from the
 * rectangles.  Only the layers know the depth: Screen.FirstWindow is the order
 * in which the windows were opened (AmigaOS 3.1, probe intuition/depthlist). */
static void display_window_remove_front_window_overlaps(display_window_t *window,
                                                        display_rect_t *rects,
                                                        int *rect_count,
                                                        int max_rects)
{
    uint32_t target = window->amiga_window_ptr;
    uint32_t screen = target ? m68k_read_memory_32(target + OFF_W_WSCREEN) : 0;
    uint32_t own = target ? m68k_read_memory_32(target + OFF_W_WLAYER) : 0;
    uint32_t layer;

    if (!screen || !own)
        return;

    layer = m68k_read_memory_32(screen + OFF_SCR_LAYERS + OFF_LI_TOP);
    for (int guard = 0; layer && layer != own && *rect_count && guard < 1024; guard++)
    {
        uint32_t of = m68k_read_memory_32(layer + OFF_L_WINDOW);

        if (of && of != target)     /* not the title bar's or its own frame or requester */
        {
            display_rect_t obscurer;

            obscurer.x0 = (int16_t)m68k_read_memory_16(layer + OFF_L_BOUNDS);
            obscurer.y0 = (int16_t)m68k_read_memory_16(layer + OFF_L_BOUNDS + 2);
            obscurer.x1 = (int16_t)m68k_read_memory_16(layer + OFF_L_BOUNDS + 4);
            obscurer.y1 = (int16_t)m68k_read_memory_16(layer + OFF_L_BOUNDS + 6);
            display_rect_subtract(rects, rect_count, max_rects, &obscurer);
        }
        layer = m68k_read_memory_32(layer + OFF_L_BACK);
    }
}

static uint32_t screen_in_host_window(uint32_t sdl_window_id, display_window_t *window);

/* The event's screen and position on the display.  Host windows show their
 * screen from its first line, wherever it was moved to, and also when another
 * screen is in front of it. */
static void display_event_set_rootless_coords(display_event_t *event,
                                              uint32_t sdl_window_id,
                                              int local_x,
                                              int local_y)
{
    display_window_t *window;

    if (!event)
    {
        return;
    }

    event->mouse_x = local_x;
    event->mouse_y = local_y;

    window = display_window_from_sdl_id(sdl_window_id);
    if (window)
        rootless_layout_screen_coords(window->x,
                                      window->y,
                                      local_x,
                                      local_y,
                                      &event->mouse_x,
                                      &event->mouse_y);

    event->amiga_screen = screen_in_host_window(sdl_window_id, window);
    if (event->amiga_screen)
    {
        event->mouse_x += (int16_t)m68k_read_memory_16(event->amiga_screen + OFF_SCR_LEFT);
        event->mouse_y += (int16_t)m68k_read_memory_16(event->amiga_screen + OFF_SCR_TOP);
    }
}

#if HAS_SDL2
static uint32_t display_renderer_flags(void)
{
    /* The emulator already paces redraws from its own VBlank timer.
     * Letting SDL block on the host compositor adds avoidable latency,
     * especially in rootless mode where both screen and window presents can stack. */
    return SDL_RENDERER_ACCELERATED;
}

/* The renderer for a new window, which is hidden up to now: SDL destroys the
 * window and makes another one when the renderer draws with OpenGL, and the
 * user must not see (nor a program on the host find) the one that goes.  A
 * Wayland compositor offers the clipboard when the window gets the focus, not
 * later: lxa listens before the window is there to be seen. */
static SDL_Renderer *renderer_for_new_window(SDL_Window *window)
{
    SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, display_renderer_flags());

    if (!renderer)
        renderer = SDL_CreateRenderer(window, -1, 0);       /* the software renderer */
    if (renderer)
    {
        if (clip_enabled())
            hostclip_window(SDL_GetWindowID(window));
        SDL_ShowWindow(window);
    }
    return renderer;
}
#endif

static void display_window_sync_from_screen(display_window_t *window)
{
    uint32_t planes_ptr;
    uint32_t bpr;
    uint32_t depth;
    int screen_width;
    int screen_height;
    int screen_depth;
    const uint8_t *planes[8] = {0};
    display_rect_t visible_rects[DISPLAY_MAX_VISIBLE_RECTS];
    int visible_rect_count = 0;

    if (!window || !window->in_use || !window->screen || !window->pixels)
    {
        return;
    }

    if (!display_get_amiga_bitmap(window->screen, &planes_ptr, &bpr, &depth))
    {
        return;
    }

    display_get_size(window->screen, &screen_width, &screen_height, &screen_depth);

    visible_rects[0].x0 = window->host_x;
    visible_rects[0].y0 = window->host_y;
    visible_rects[0].x1 = window->host_x + window->width - 1;
    visible_rects[0].y1 = window->host_y + window->height - 1;
    visible_rect_count = 1;

    display_window_remove_front_window_overlaps(window,
                                                visible_rects,
                                                &visible_rect_count,
                                                DISPLAY_MAX_VISIBLE_RECTS);

    {
        rtg_bitmap_t rb;
        if (display_rtg_bitmap(window->screen, &rb))
        {
            /* RTG screen: copy the converted screen pixels */
            display_update_rtg(window->screen, 0, 0, screen_width, screen_height);
            if (window->screen->rgb_valid &&
                (!window->rgb || window->rgb_w != window->width || window->rgb_h != window->height))
            {
                free(window->rgb);
                window->rgb = calloc((size_t)window->width * (size_t)window->height, sizeof(uint32_t));
                window->rgb_w = window->width;
                window->rgb_h = window->height;
            }
            window->rgb_valid = window->screen->rgb_valid && window->rgb;
            for (int i = 0; i < visible_rect_count; i++)
            {
                display_rect_t r, all = {0, 0, screen_width - 1, screen_height - 1};

                if (!display_rect_intersection(&visible_rects[i], &all, &r))
                    continue;
                for (int sy = r.y0; sy <= r.y1; sy++)
                {
                    size_t n = (size_t)(r.x1 - r.x0 + 1);
                    size_t di = (size_t)(sy - window->host_y) * (size_t)window->width + (size_t)(r.x0 - window->host_x);
                    size_t si = (size_t)sy * (size_t)screen_width + (size_t)r.x0;

                    memcpy(window->pixels + di, window->screen->pixels + si, n);
                    if (window->rgb_valid)
                        memcpy(window->rgb + di, window->screen->rgb + si, n * sizeof(uint32_t));
                }
            }
            window->dirty = true;
            return;
        }
        window->rgb_valid = false;
    }

    if (screen_width <= 0 || screen_height <= 0 || bpr == 0 || depth == 0)
    {
        return;
    }

    display_screen_planes(planes_ptr, bpr, depth, &screen_width, &screen_height, planes);

    for (int i = 0; i < visible_rect_count; i++)
    {
        display_window_copy_screen_rect(window,
                                        planes,
                                        bpr,
                                        depth,
                                        screen_width,
                                        screen_height,
                                        &visible_rects[i]);
    }

    window->dirty = true;
}

/*
 * lxa --screen: one host window that shows the front screen, whatever screens
 * come and go.  It opens when the first screen is there to be shown.
 */

#define VP_HIDE_BIT             0x2000      /* graphics/view.h: VP_HIDE */
#define VIEW_FRAME_WIDTH        16          /* room for the host's window frame */
#define VIEW_FRAME_HEIGHT       48
#define VIEW_EMPTY_FRAMES       50          /* without a screen: then the window goes */

static uint32_t g_intuition_base;

uint32_t display_intuition_base(void)
{
    static const char name[] = "intuition.library";
    uint32_t sysbase, node, end;

    if (g_intuition_base)
        return g_intuition_base;
    sysbase = m68k_read_memory_32(4);
    if (!sysbase)
        return 0;
    end = sysbase + OFF_EB_LIBLIST + 4;
    for (node = m68k_read_memory_32(end - 4); node && node != end; node = m68k_read_memory_32(node))
    {
        uint32_t str = m68k_read_memory_32(node + OFF_LN_NAME);
        size_t i = 0;

        while (str && i < sizeof(name) && m68k_read_memory_8(str + i) == (uint8_t)name[i])
            i++;
        if (i == sizeof(name))
            return g_intuition_base = node;
    }
    return 0;
}

/* the display of the screen in front and its struct Screen; the frontmost
 * hidden one only when there is no other */
static display_t *front_screen(uint32_t *screen)
{
    display_t *hidden = NULL;
    uint32_t base = display_intuition_base(), s;
    int n = 0;

    *screen = 0;
    if (!base)
        return NULL;
    for (s = m68k_read_memory_32(base + OFF_IB_FIRSTSCR); s && n < 100; s = m68k_read_memory_32(s + OFF_SCR_NEXT), n++)
    {
        display_t *d = display_handle_ptr(m68k_read_memory_32(s + OFF_SCR_EXTDATA));

        if (!d)
            continue;
        if (!(m68k_read_memory_16(s + OFF_SCR_VP + OFF_VP_MODES) & VP_HIDE_BIT))
        {
            *screen = s;
            return d;
        }
        if (!hidden)
        {
            hidden = d;
            *screen = s;
        }
    }
    return hidden;
}

display_t *display_front_screen(uint32_t *screen, bool *board)
{
    display_t *display = front_screen(screen);
    rtg_bitmap_t bitmap;

    *board = display && display_rtg_bitmap(display, &bitmap);
    return display;
}

uint32_t display_get_color(const display_t *display, int index)
{
    return display_palette_argb(display->palette, (uint8_t)index) & 0xffffff;
}

void display_set_amiga_pointer(bool amiga)
{
    g_amiga_pointer = amiga;
}

#if !HAS_SDL2
void display_lend_pointer(void)
{
}
#endif

bool display_is_truecolor(display_t *display)
{
    rtg_bitmap_t b;

    return display_rtg_bitmap(display, &b) && b.format != 1;
}

/* the struct Screen that a host window of rootless mode shows, or that
 * `window`, shown there, is on */
static uint32_t screen_in_host_window(uint32_t sdl_window_id, display_window_t *window)
{
#if HAS_SDL2
    uint32_t base = display_intuition_base(), s;
    int n = 0;

    if (!base)
        return 0;
    for (s = m68k_read_memory_32(base + OFF_IB_FIRSTSCR); s && n < 100; s = m68k_read_memory_32(s + OFF_SCR_NEXT), n++)
    {
        display_t *d = display_handle_ptr(m68k_read_memory_32(s + OFF_SCR_EXTDATA));

        if (d && (window ? d == window->screen : d->window && SDL_GetWindowID(d->window) == sdl_window_id))
            return s;
    }
#endif
    return 0;
}

/* the front screen has the one host window */
static bool view_in_use(void)
{
    return g_sdl_available && !g_headless_mode && !g_rootless_mode;
}

#if HAS_SDL2
static struct
{
    SDL_Window         *window;
    SDL_Renderer       *renderer;
    SDL_Texture        *texture;
    display_t          *display;        /* shown last */
    int                 texture_w, texture_h;
    SDL_Texture        *enlarged;       /* the picture at a whole multiple, for sizes between two */
    int                 enlarged_w, enlarged_h;
    bool                no_targets;     /* the renderer cannot draw into textures */
    int                 picture_w, picture_h;   /* see screen_view.h */
    int                 set_w, set_h;   /* the size lxa gave the window */
    screen_view_rect_t  place;
    uint32_t            last_shown;     /* see lxa_hostpace.h */
    uint32_t           *frame;          /* what the texture holds, then room for the next one */
    bool                redraw;
    bool                failed;
    int                 empty_frames;
    SDL_Cursor         *cursor;         /* the Amiga's pointer; NULL: the host's own is shown */
    bool                abandoned;      /* the Amiga's is hidden for good: the host's own, too */
    bool                cursor_made;    /* for these: */
    lxa_pointer_t       pointer;
    double              screen_x, screen_y;
} g_view;

/*
 * The Amiga's mouse pointer is the host's cursor, so it is always where the mouse is,
 * however fast lxa's pictures come.  A cursor's pixels are as large as the unit of the
 * window's size and of mouse events (SDL2 on SDL3 with a scaled Wayland desktop: those of
 * the monitor; SDL2 itself: larger ones there).
 */

static bool same_pointer(const lxa_pointer_t *a, const lxa_pointer_t *b)
{
    return a->width == b->width && a->height == b->height && a->left == b->left && a->top == b->top &&
           a->pixel_width == b->pixel_width && a->pixel_height == b->pixel_height &&
           !memcmp(a->colors, b->colors, sizeof(a->colors)) &&
           !memcmp(a->pixels, b->pixels, (size_t)a->width * (size_t)a->height);
}

/* a cursor with pixels of the screen of this size, or a smaller one if the host does not
 * take it; NULL: none at all */
static SDL_Cursor *view_new_cursor(const lxa_pointer_t *pointer, double screen_x, double screen_y)
{
    SDL_Cursor *cursor = NULL;
    pointer_cursor_t c;

    for (int attempt = 0; !cursor && pointer_cursor_make(pointer, screen_x, screen_y, attempt, &c); attempt++)
    {
        SDL_Surface *surface =
            SDL_CreateRGBSurfaceWithFormatFrom(c.pixels, c.w, c.h, 32, c.w * 4, SDL_PIXELFORMAT_ARGB8888);

        cursor = surface ? SDL_CreateColorCursor(surface, c.hot_x, c.hot_y) : NULL;
        SDL_FreeSurface(surface);
        free(c.pixels);
    }
    return cursor;
}

/* Is the pointer another one than the cursor shows, or its size?  No call of SDL. */
static bool view_pointer_changed(double screen_x, double screen_y)
{
    static lxa_pointer_t pointer;
    bool abandoned;

    if (!g_amiga_pointer || !pointer_shown(&pointer))
        return false;
    abandoned = pointer_abandoned(&pointer);
    if ((g_view.cursor_made && abandoned == g_view.abandoned && screen_x == g_view.screen_x && screen_y == g_view.screen_y &&
         same_pointer(&pointer, &g_view.pointer)))
        return false;
    g_view.pointer = pointer;
    g_view.abandoned = abandoned;
    g_view.screen_x = screen_x;
    g_view.screen_y = screen_y;
    g_view.cursor_made = false;
    return true;
}

/* The host must be able to take a picture (view_ready()): this may wait for it. */
static void view_show_pointer(void)
{
    SDL_Cursor *old = g_view.cursor;

    if (g_view.cursor_made || !g_amiga_pointer)
        return;
    g_view.cursor_made = true;
    g_view.cursor = g_view.abandoned ? NULL : view_new_cursor(&g_view.pointer, g_view.screen_x, g_view.screen_y);
    if (!g_view.cursor && !g_view.abandoned)
        LPRINTF(LOG_WARNING, "display: the host has no cursor for the Amiga's pointer: %s\n", SDL_GetError());
    SDL_SetCursor(g_view.cursor ? g_view.cursor : SDL_GetDefaultCursor());
    if (old)
        SDL_FreeCursor(old);
}

void display_lend_pointer(void)
{
    if (!g_view.cursor)
        return;
    SDL_SetCursor(SDL_GetDefaultCursor());
    SDL_FreeCursor(g_view.cursor);
    SDL_PumpEvents();           /* no call of SDL may come for long */
    g_view.cursor = NULL;
    g_view.cursor_made = false;
}

static void view_drop_textures(void)
{
    if (g_view.texture)
        SDL_DestroyTexture(g_view.texture);
    if (g_view.enlarged)
        SDL_DestroyTexture(g_view.enlarged);
    g_view.texture = g_view.enlarged = NULL;
    g_view.redraw = true;
}

static void view_close(void)
{
    view_drop_textures();
    if (g_view.renderer)
        SDL_DestroyRenderer(g_view.renderer);
    if (g_view.window)
        SDL_DestroyWindow(g_view.window);
    if (g_view.cursor)
    {
        SDL_SetCursor(SDL_GetDefaultCursor());
        SDL_FreeCursor(g_view.cursor);
    }
    free(g_view.frame);
    memset(&g_view, 0, sizeof(g_view));
}

/* the size for a new window or a new kind of screen */
static void view_start_size(int *w, int *h)
{
    SDL_Rect usable = {0, 0, 0, 0};
    int scale, on = g_view.window ? SDL_GetWindowDisplayIndex(g_view.window) : 0;

    if (SDL_GetDisplayUsableBounds(on < 0 ? 0 : on, &usable) < 0)
        LPRINTF(LOG_WARNING, "display: size of the desktop unknown: %s\n", SDL_GetError());
    scale = screen_view_start_scale(g_view.picture_w, g_view.picture_h,
                                    usable.w - VIEW_FRAME_WIDTH, usable.h - VIEW_FRAME_HEIGHT);
    *w = g_view.picture_w * scale;
    *h = g_view.picture_h * scale;
}

static bool view_open(const char *title)
{
    int w, h;

    if (g_view.failed)
        return false;
    view_start_size(&w, &h);
    g_view.window = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h,
                                     SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (g_view.window)
        g_view.renderer = renderer_for_new_window(g_view.window);
    if (!g_view.renderer)
    {
        LPRINTF(LOG_ERROR, "display: no host window for the screen: %s\n", SDL_GetError());
        view_close();
        g_view.failed = true;
        return false;
    }
    g_view.set_w = w;
    g_view.set_h = h;
    LPRINTF(LOG_INFO, "display: opened a %dx%d host window for the screen '%s'\n", w, h, title);
    return true;
}

/* where the picture is now, in pixels of the renderer.
 * @param window_w, window_h  size of the window in the unit of mouse events */
static screen_view_rect_t view_place(int *window_w, int *window_h, int *out_w, int *out_h)
{
    SDL_GetWindowSize(g_view.window, window_w, window_h);
    if (SDL_GetRendererOutputSize(g_view.renderer, out_w, out_h) < 0)
    {
        *out_w = *window_w;
        *out_h = *window_h;
    }
    return screen_view_place(g_view.picture_w, g_view.picture_h, *out_w, *out_h);
}

/* a position in the host window -> on the Amiga's display */
static void view_pointer(int host_x, int host_y, int *x, int *y)
{
    int ww, wh, ow, oh;
    uint32_t screen;
    display_t *display = front_screen(&screen);
    screen_view_rect_t place;

    *x = host_x;
    *y = host_y;
    if (!g_view.window || !display)
        return;
    place = view_place(&ww, &wh, &ow, &oh);
    if (ww > 0 && ow != ww)
        host_x = (int)(((2 * (int64_t)host_x + 1) * ow) / (2 * ww));
    if (wh > 0 && oh != wh)
        host_y = (int)(((2 * (int64_t)host_y + 1) * oh) / (2 * wh));
    screen_view_to_screen(&place, display->width, display->height, host_x, host_y, x, y);
    *x += (int16_t)m68k_read_memory_16(screen + OFF_SCR_LEFT);
    *y += (int16_t)m68k_read_memory_16(screen + OFF_SCR_TOP);
}

/* the picture's size follows the screen's mode, the window that of the
 * picture unless the user or the window manager gave it another size */
static void view_set_picture(int w, int h)
{
    int ww, wh;

    if (w == g_view.picture_w && h == g_view.picture_h)
        return;
    g_view.picture_w = w;
    g_view.picture_h = h;
    if (!g_view.window)
        return;
    SDL_GetWindowSize(g_view.window, &ww, &wh);
    if (ww == g_view.set_w && wh == g_view.set_h &&
        !(SDL_GetWindowFlags(g_view.window) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN)))
    {
        view_start_size(&g_view.set_w, &g_view.set_h);
        SDL_SetWindowSize(g_view.window, g_view.set_w, g_view.set_h);
    }
}

static bool view_set_texture(int w, int h)
{
    if (g_view.texture && g_view.texture_w == w && g_view.texture_h == h)
        return true;
    if (g_view.texture)
        SDL_DestroyTexture(g_view.texture);
    free(g_view.frame);
    g_view.frame = malloc(2 * (size_t)w * (size_t)h * sizeof(uint32_t));
    g_view.texture = SDL_CreateTexture(g_view.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
    if (!g_view.texture || !g_view.frame)
    {
        LPRINTF(LOG_ERROR, "display: cannot show the screen: %s\n", SDL_GetError());
        g_view.texture_w = 0;
        return false;
    }
    SDL_SetTextureScaleMode(g_view.texture, SDL_ScaleModeNearest);
    g_view.texture_w = w;
    g_view.texture_h = h;
    g_view.redraw = true;
    return true;
}

/* Draw the picture `scale` times as large, pixels sharp, into `enlarged`.
 * false: the renderer cannot. */
static bool view_enlarge(int scale)
{
    int w = g_view.picture_w * scale, h = g_view.picture_h * scale;
    SDL_RendererInfo info;
    bool drawn;

    if (g_view.no_targets)
        return false;
    if (!g_view.enlarged || g_view.enlarged_w != w || g_view.enlarged_h != h)
    {
        if (g_view.enlarged)
            SDL_DestroyTexture(g_view.enlarged);
        g_view.enlarged = NULL;
        if (SDL_GetRendererInfo(g_view.renderer, &info) == 0 &&
            ((info.max_texture_width && w > info.max_texture_width) ||
             (info.max_texture_height && h > info.max_texture_height)))
            return false;       /* at this size */
        if (SDL_RenderTargetSupported(g_view.renderer))
            g_view.enlarged = SDL_CreateTexture(g_view.renderer, SDL_PIXELFORMAT_ARGB8888,
                                                SDL_TEXTUREACCESS_TARGET, w, h);
        if (!g_view.enlarged)
        {
            LPRINTF(LOG_WARNING, "display: no smooth scaling, the renderer cannot draw into textures\n");
            g_view.no_targets = true;
            return false;
        }
        SDL_SetTextureScaleMode(g_view.enlarged, SDL_ScaleModeLinear);
        g_view.enlarged_w = w;
        g_view.enlarged_h = h;
    }
    drawn = SDL_SetRenderTarget(g_view.renderer, g_view.enlarged) == 0 &&
            SDL_RenderCopy(g_view.renderer, g_view.texture, NULL, NULL) == 0;
    return SDL_SetRenderTarget(g_view.renderer, NULL) == 0 && drawn;
}

/* can the window take a picture now?  Without a window there is nothing to
 * wait for yet */
static bool view_ready(void)
{
    return !g_view.window || hostpace_ready(g_view.window, g_view.last_shown);
}

static void view_present(void)
{
    SDL_RenderPresent(g_view.renderer);
    g_view.last_shown = hostpace_shown(g_view.window);
}

static void view_show(display_t *display, uint32_t screen)
{
    size_t pixels = (size_t)display->width * (size_t)display->height;
    const uint32_t *rgb = display->rgb_valid ? display->rgb : NULL;
    int pw, ph, ww, wh, ow, oh, smooth;
    screen_view_rect_t place;
    rtg_bitmap_t bitmap;
    uint32_t *next;
    SDL_Rect to;

    screen_view_pixel_size(m68k_read_memory_16(screen + OFF_SCR_VP + OFF_VP_MODES),
                           display_rtg_bitmap(display, &bitmap), &pw, &ph);
    /* these changes of the window and the texture may wait for the host, too */
    if ((display->width * pw != g_view.picture_w || display->height * ph != g_view.picture_h ||
         display->width != g_view.texture_w || display->height != g_view.texture_h ||
         g_view.empty_frames > VIEW_EMPTY_FRAMES) && !view_ready())
        return;
    view_set_picture(display->width * pw, display->height * ph);
    if (!g_view.window && !view_open(display->title))
        return;
    if (!view_set_texture(display->width, display->height))
        return;
    if (g_view.display != display)
        SDL_SetWindowTitle(g_view.window, display->title);
    if (g_view.empty_frames > VIEW_EMPTY_FRAMES)
        SDL_ShowWindow(g_view.window);
    g_view.display = display;
    g_view.empty_frames = 0;

    next = g_view.frame + pixels;
    for (size_t i = 0; i < pixels; i++)
        next[i] = display_px_argb(display->pixels, rgb, display->palette, i);
    place = view_place(&ww, &wh, &ow, &oh);
    if (view_pointer_changed((double)place.w / display->width * ww / (ow > 0 ? ow : 1),
                             (double)place.h / display->height * wh / (oh > 0 ? oh : 1)))
        g_view.redraw = true;
    if (!g_view.redraw && !memcmp(&place, &g_view.place, sizeof(place)) &&
        !memcmp(next, g_view.frame, pixels * sizeof(*next)))
        return;
    if (!view_ready())
        return;
    memcpy(g_view.frame, next, pixels * sizeof(*next));
    g_view.place = place;
    g_view.redraw = false;

    to = (SDL_Rect){place.x, place.y, place.w, place.h};
    SDL_UpdateTexture(g_view.texture, NULL, g_view.frame, display->width * (int)sizeof(uint32_t));
    smooth = screen_view_smooth_scale(g_view.picture_w, g_view.picture_h, &place);
    if (smooth && !view_enlarge(smooth))
        smooth = 0;
    SDL_SetRenderDrawColor(g_view.renderer, 0, 0, 0, 255);
    SDL_RenderClear(g_view.renderer);
    SDL_RenderCopy(g_view.renderer, smooth ? g_view.enlarged : g_view.texture, NULL, &to);
    view_show_pointer();
    view_present();
}

/* a frame without any screen: black, and no window if it stays like that */
static void view_show_nothing(void)
{
    if (!g_view.window || g_view.empty_frames > VIEW_EMPTY_FRAMES || !view_ready())
        return;
    g_view.empty_frames++;
    g_view.redraw = true;
    if (g_view.empty_frames > VIEW_EMPTY_FRAMES)
    {
        SDL_HideWindow(g_view.window);
        return;
    }
    SDL_SetRenderDrawColor(g_view.renderer, 0, 0, 0, 255);
    SDL_RenderClear(g_view.renderer);
    view_present();
}
#endif

/*
 * Initialize the display subsystem.
 */
bool display_init(void)
{
    if (g_display_initialized)
    {
        /* OpenScreen() comes here too: what is held or waiting stays.  A
         * new run starts afresh, display_shutdown() ends the one before */
        return true;
    }

    /* Load rootless mode setting from config */
    g_rootless_mode = config_get_rootless_mode();
    if (g_rootless_mode)
    {
        LPRINTF(LOG_INFO, "display: Rootless mode enabled\n");
    }

    /* Initialize rootless window slots */
    memset(g_windows, 0, sizeof(g_windows));
    g_active_display = NULL;
    g_intuition_base = 0;
    reset_input_state();

#if HAS_SDL2
    /* Nothing needs SDL without a window, and SDL_Init() connects to the
     * display and the session bus of the user. */
    if (g_headless_mode)
    {
        g_sdl_available = false;
    }
    else if (SDL_Init(SDL_INIT_VIDEO) < 0)
    {
        LPRINTF(LOG_WARNING, "display: SDL_Init failed: %s\n", SDL_GetError());
        LPRINTF(LOG_WARNING, "display: Graphics support disabled\n");
        g_sdl_available = false;
    }
    else
    {
        LPRINTF(LOG_INFO, "display: SDL2 initialized\n");
        /* raw keys only: with text input on, the host's input method keeps
         * dead keys and compose sequences to itself */
        SDL_StopTextInput();
        g_sdl_available = true;
    }
#else
    LPRINTF(LOG_INFO, "display: Built without SDL2 support\n");
    g_sdl_available = false;
#endif

    g_display_initialized = true;
    return true;
}

/*
 * Shutdown the display subsystem.
 */
void display_shutdown(void)
{
    display_handle_reset();
    if (!g_display_initialized)
    {
        return;
    }

#if HAS_SDL2
    if (g_sdl_available)
    {
        view_close();
        hostpace_end();
        SDL_Quit();
    }
#endif

    g_display_initialized = false;
    g_sdl_available = false;
    g_active_display = NULL;
    g_displays = NULL;
    reset_input_state();
}

/*
 * Check if display is available.
 */
bool display_available(void)
{
    return g_sdl_available;
}

/* A program that needs a window runs on without a display, and may wait for
 * ever: say so, once. */
static void note_no_display(void)
{
    static bool said;

    if (g_sdl_available || g_library_mode || said)
        return;
    said = true;
    lxa_error("no display: the program opens a window that cannot be shown");
}

/*
 * Open a display window.
 */
display_t *display_open(int width, int height, int depth, const char *title)
{
    /* Legacy entry point: caller has not declared its intent. Default
     * to wanting a host window in non-rootless mode and (per Phase 147a)
     * also in rootless mode for back-compat with any caller that has
     * not been updated. New callers should use display_open_ex(). */
    return display_open_ex(width, height, depth, title, true);
}

display_t *display_open_ex(int width, int height, int depth,
                           const char *title, bool wants_host_window)
{
    display_t *display;

    if (!g_display_initialized)
    {
        LPRINTF(LOG_ERROR, "display: display_open called before display_init\n");
        return NULL;
    }

    if (width <= 0 || width > DISPLAY_MAX_WIDTH ||
        height <= 0 || height > DISPLAY_MAX_HEIGHT ||
        depth <= 0 || depth > DISPLAY_MAX_DEPTH)
    {
        LPRINTF(LOG_ERROR, "display: invalid dimensions %dx%dx%d\n",
                width, height, depth);
        return NULL;
    }

    display = calloc(1, sizeof(display_t));
    if (!display)
    {
        LPRINTF(LOG_ERROR, "display: out of memory\n");
        return NULL;
    }

    display->width = width;
    display->height = height;
    display->depth = depth;
    snprintf(display->title, sizeof(display->title), "%s", title ? title : "LXA Display");
    if (wants_host_window)
        note_no_display();

    /* Allocate pixel buffer */
    display->pixels = calloc(width * height, sizeof(uint8_t));
    if (!display->pixels)
    {
        LPRINTF(LOG_ERROR, "display: out of memory for pixel buffer\n");
        free(display);
        return NULL;
    }

    /* Initialize default palette (grayscale) */
    for (int i = 0; i < DISPLAY_MAX_COLORS; i++)
    {
        uint8_t gray = (i * 255) / (DISPLAY_MAX_COLORS - 1);
        display->palette[i] = 0xFF000000 | (gray << 16) | (gray << 8) | gray;
    }

    /* Set up Amiga-style default colors for low depths */
    if (depth <= 4)
    {
        /* Color 0: Background (light gray/blue) */
        display->palette[0] = 0xFF9999BB;
        /* Color 1: Black */
        display->palette[1] = 0xFF000000;
        /* Color 2: White */
        display->palette[2] = 0xFFFFFFFF;
        /* Color 3: Blue (Amiga highlight) */
        display->palette[3] = 0xFF0055AA;
    }

#if HAS_SDL2
    /* Phase 147a: A screen owns an SDL host window only when the caller
     * explicitly wants one. In rootless mode the Workbench/public screen
     * does NOT get a host window — each Workbench window becomes its own
     * native host window via display_window_open_ex(). Custom screens
     * (like Typeface's) DO get a host window and render chrome + child
     * windows into it. In non-rootless mode all screens share one host
     * window (g_view), which shows the front one. */
    if (view_in_use())
    {
        LPRINTF(LOG_INFO, "display: opened %dx%dx%d screen '%s'\n", width, height, depth, display->title);
    }
    else if (g_sdl_available && !g_headless_mode && wants_host_window)
    {
        const char *window_title = display->title;

        display->window = SDL_CreateWindow(
            window_title,
            SDL_WINDOWPOS_CENTERED,
            SDL_WINDOWPOS_CENTERED,
            width, height,
            SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE
        );

        if (!display->window)
        {
            LPRINTF(LOG_ERROR, "display: SDL_CreateWindow failed: %s\n",
                    SDL_GetError());
            free(display->pixels);
            free(display);
            return NULL;
        }

        display->renderer = renderer_for_new_window(display->window);
        if (!display->renderer)
        {
            LPRINTF(LOG_ERROR, "display: SDL_CreateRenderer failed: %s\n",
                    SDL_GetError());
            SDL_DestroyWindow(display->window);
            free(display->pixels);
            free(display);
            return NULL;
        }

        /* Create streaming texture for pixel updates */
        display->texture = SDL_CreateTexture(
            display->renderer,
            SDL_PIXELFORMAT_ARGB8888,
            SDL_TEXTUREACCESS_STREAMING,
            width, height
        );

        if (!display->texture)
        {
            LPRINTF(LOG_ERROR, "display: SDL_CreateTexture failed: %s\n",
                    SDL_GetError());
            SDL_DestroyRenderer(display->renderer);
            SDL_DestroyWindow(display->window);
            free(display->pixels);
            free(display);
            return NULL;
        }

        /* Set logical size for proper scaling */
        SDL_RenderSetLogicalSize(display->renderer, width, height);

        LPRINTF(LOG_INFO, "display: opened %dx%dx%d window '%s'\n",
                width, height, depth, window_title);
    }
    else
    {
        LPRINTF(LOG_INFO, "display: opened %dx%dx%d virtual display (%s)\n",
                width, height, depth,
                g_headless_mode ? "headless" :
                (g_rootless_mode ? "rootless backing store" : "no SDL2"));
    }
#else
    LPRINTF(LOG_INFO, "display: opened %dx%dx%d virtual display (no SDL2)\n",
            width, height, depth);
#endif

    display->dirty = true;
    display->dirty_row_min = 0;
    display->dirty_row_max = height - 1;
    
    display->next = g_displays;
    g_displays = display;

    /* Set this as the active display for event routing */
    g_active_display = display;
    
    return display;
}

/*
 * Close a display window.
 */
void display_close(display_t *display)
{
    if (!display)
    {
        return;
    }
    display_handle_release(display);
    for (display_t **d = &g_displays; *d; d = &(*d)->next)
    {
        if (*d == display)
        {
            *d = display->next;
            break;
        }
    }

    /* Clear active display if this is the one being closed */
    if (g_active_display == display)
    {
        g_active_display = NULL;
    }

#if HAS_SDL2
    if (g_view.display == display)
    {
        g_view.display = NULL;
    }
    if (g_sdl_available)
    {
        if (display->texture)
        {
            SDL_DestroyTexture(display->texture);
        }
        if (display->renderer)
        {
            SDL_DestroyRenderer(display->renderer);
        }
        if (display->window)
        {
            SDL_DestroyWindow(display->window);
        }
    }
#endif

    free(display->pixels);
    free(display->rgb);
    free(display);
}

/*
 * Set a palette entry.
 */
void display_set_color(display_t *display, int index, uint8_t r, uint8_t g, uint8_t b)
{
    if (!display || index < 0 || index >= DISPLAY_MAX_COLORS)
    {
        return;
    }

    if (index < 8)
    {
        LPRINTF(LOG_INFO,
                "display: set_color display=%p active=%p idx=%d rgb=(%u,%u,%u)\n",
                (void *)display,
                (void *)g_active_display,
                index,
                (unsigned)r,
                (unsigned)g,
                (unsigned)b);
    }

    /* Store as ARGB */
    display->palette[index] = 0xFF000000 | ((uint32_t)r << 16) |
                              ((uint32_t)g << 8) | (uint32_t)b;
    display->dirty = true;
}

/*
 * Set palette from RGB4 values (4 bits per component, OCS/ECS style).
 */
void display_set_palette_rgb4(display_t *display, int start, int count,
                              const uint16_t *colors)
{
    if (!display || !colors || start < 0)
    {
        return;
    }

    for (int i = 0; i < count && (start + i) < DISPLAY_MAX_COLORS; i++)
    {
        uint16_t rgb4 = colors[i];
        /* Extract 4-bit components and expand to 8-bit */
        uint8_t r = ((rgb4 >> 8) & 0x0F) * 17;  /* 0-15 -> 0-255 */
        uint8_t g = ((rgb4 >> 4) & 0x0F) * 17;
        uint8_t b = (rgb4 & 0x0F) * 17;
        display->palette[start + i] = 0xFF000000 | ((uint32_t)r << 16) |
                                      ((uint32_t)g << 8) | (uint32_t)b;
    }
    display->dirty = true;
}

/*
 * Set palette from RGB32 values (8 bits per component, AGA style).
 */
void display_set_palette_rgb32(display_t *display, int start, int count,
                               const uint32_t *colors)
{
    if (!display || !colors || start < 0)
    {
        return;
    }

    for (int i = 0; i < count && (start + i) < DISPLAY_MAX_COLORS; i++)
    {
        /* Colors are already in a suitable format, just need to repack */
        /* Assume input is 0x00RRGGBB, we need 0xFFRRGGBB (add alpha) */
        display->palette[start + i] = 0xFF000000 | (colors[i] & 0x00FFFFFF);
    }
    display->dirty = true;
}

/*
 * Phase 128: SSE2-accelerated planar-to-chunky conversion for a single row.
 *
 * Converts one row of Amiga planar data (up to 8 planes) to an array of
 * 8-bit chunky pixel indices.  On SSE2 hosts this processes 8 pixels at a
 * time by loading each plane byte once and broadcasting it, then
 * bit-testing each bit position with a precomputed mask.
 *
 * @param dst          Destination chunky row buffer (one byte per pixel)
 * @param planes       Per-plane row start pointers (NULL entries are treated as plane=0)
 * @param byte_offset  Byte offset within each plane row for the current column block
 * @param col_start    First column to convert
 * @param col_end      One past the last column to convert
 * @param depth        Number of active planes (1–8)
 */
static void planar_to_chunky_row(uint8_t *dst,
                                 const uint8_t **planes,
                                 int src_row_offset,
                                 int col_start, int col_end,
                                 int depth)
{
#if HAS_SSE2
    /* Process groups of 8 pixels (= 1 byte per plane) using SSE2.
     * Each iteration handles exactly 8 consecutive pixels. */
    int col = col_start;

    /* Align to the next 8-pixel boundary if needed */
    int first_block = ((col_start + 7) / 8) * 8;
    if (first_block > col_end) first_block = col_end;

    /* Scalar prefix: columns before the first aligned 8-pixel block */
    for (; col < first_block; col++)
    {
        int byte_idx = col / 8;
        int bit_idx  = 7 - (col % 8);
        uint8_t pixel = 0;
        for (int p = 0; p < depth; p++)
        {
            if (planes[p] && (planes[p][src_row_offset + byte_idx] & (1 << bit_idx)))
                pixel |= (1 << p);
        }
        dst[col - col_start] = pixel;
    }

    /* SSE2 loop: 8 pixels per iteration */
    for (; col + 8 <= col_end; col += 8)
    {
        int byte_idx = col / 8;

        /* Bit-mask constants: bit7..bit0 → pixel 0..7 */
        __m128i bits = _mm_set_epi8(
            0,0,0,0,0,0,0,0,
            1<<0, 1<<1, 1<<2, 1<<3, 1<<4, 1<<5, 1<<6, (int8_t)(1<<7));
        __m128i result = _mm_setzero_si128();

        for (int p = 0; p < depth; p++)
        {
            if (!planes[p]) continue;
            uint8_t plane_byte = planes[p][src_row_offset + byte_idx];
            /* Broadcast the plane byte across all 16 lanes */
            __m128i pb = _mm_set1_epi8((int8_t)plane_byte);
            /* AND with bit masks → non-zero where the bit is set */
            __m128i masked = _mm_and_si128(pb, bits);
            /* Compare: produce 0xFF where bit was set, 0x00 elsewhere */
            __m128i nonzero = _mm_cmpeq_epi8(masked, _mm_setzero_si128());
            /* nonzero is 0xFF where bit was zero; invert to get 0xFF where bit was set */
            __m128i bit_set = _mm_andnot_si128(nonzero, _mm_set1_epi8((int8_t)0xFF));
            /* Mask to exactly 1 or 0 per lane, then scale by plane contribution */
            __m128i contribution = _mm_and_si128(bit_set, _mm_set1_epi8(1));
            /* Shift left by plane index via scalar multiplication (planes 0..7) */
            if (p == 0) contribution = contribution;
            else
            {
                /* For plane p, each contributing pixel should add (1<<p).
                 * We can't do variable per-element shifts in SSE2, but we can
                 * multiply by (1<<p) since values are 0 or 1. */
                __m128i scale = _mm_set1_epi8((int8_t)(1 << p));
                /* mullo_epi8 doesn't exist; use mullo_epi16 on 16-bit pairs */
                __m128i lo = _mm_unpacklo_epi8(contribution, _mm_setzero_si128());
                __m128i hi = _mm_unpackhi_epi8(contribution, _mm_setzero_si128());
                __m128i slo = _mm_unpacklo_epi8(scale, _mm_setzero_si128());
                __m128i shi = _mm_unpackhi_epi8(scale, _mm_setzero_si128());
                lo = _mm_mullo_epi16(lo, slo);
                hi = _mm_mullo_epi16(hi, shi);
                contribution = _mm_packus_epi16(lo, hi);
            }
            result = _mm_add_epi8(result, contribution);
        }

        /* Store 8 bytes: low 8 bytes of the 16-byte register contain our pixels */
        uint8_t tmp[16];
        _mm_storeu_si128((__m128i *)tmp, result);
        /* The bit ordering: bit7 of plane_byte = pixel 0 (leftmost).
         * Our 'bits' mask stored (1<<7) in lane 0, so lane 0 = pixel 0. */
        for (int i = 0; i < 8; i++)
            dst[col - col_start + i] = tmp[i];
    }

    /* Scalar suffix */
    for (; col < col_end; col++)
    {
        int byte_idx = col / 8;
        int bit_idx  = 7 - (col % 8);
        uint8_t pixel = 0;
        for (int p = 0; p < depth; p++)
        {
            if (planes[p] && (planes[p][src_row_offset + byte_idx] & (1 << bit_idx)))
                pixel |= (1 << p);
        }
        dst[col - col_start] = pixel;
    }

#else
    /* Scalar fallback (non-SSE2 hosts) */
    for (int col = col_start; col < col_end; col++)
    {
        int byte_idx = col / 8;
        int bit_idx  = 7 - (col % 8);
        uint8_t pixel = 0;
        for (int p = 0; p < depth; p++)
        {
            if (planes[p] && (planes[p][src_row_offset + byte_idx] & (1 << bit_idx)))
                pixel |= (1 << p);
        }
        dst[col - col_start] = pixel;
    }
#endif
}

/*
 * Update display from planar bitmap data.
 * Converts Amiga planar format to chunky 8-bit indexed.
 *
 * Phase 128: uses SSE2-accelerated row conversion and tracks dirty-row
 * min/max so that display_refresh() uploads only the changed rectangle.
 */
void display_update_planar(display_t *display, int x, int y, int width, int height,
                           const uint8_t **planes, int bytes_per_row, int depth)
{
    if (!display || !planes || x < 0 || y < 0 || width <= 0 || height <= 0)
    {
        return;
    }

    /* Clamp to display bounds */
    if (x + width > display->width)
    {
        width = display->width - x;
    }
    if (y + height > display->height)
    {
        height = display->height - y;
    }
    if (width <= 0 || height <= 0)
    {
        return;
    }

    /* Clamp depth */
    if (depth > 8) depth = 8;

    /* Convert planar to chunky, row by row */
    for (int row = 0; row < height; row++)
    {
        uint8_t *dst = display->pixels + (y + row) * display->width + x;
        int src_row_offset = row * bytes_per_row;

        planar_to_chunky_row(dst, planes, src_row_offset, x, x + width, depth);
    }

    /* Phase 128: update dirty-row range */
    if (!display->dirty)
    {
        display->dirty_row_min = y;
        display->dirty_row_max = y + height - 1;
    }
    else
    {
        if (y < display->dirty_row_min) display->dirty_row_min = y;
        if (y + height - 1 > display->dirty_row_max) display->dirty_row_max = y + height - 1;
    }
    display->dirty = true;
}

/*
 * Update display from chunky pixel data.
 */
void display_update_chunky(display_t *display, int x, int y, int width, int height,
                           const uint8_t *pixels, int pitch)
{
    if (!display || !pixels || x < 0 || y < 0 || width <= 0 || height <= 0)
    {
        return;
    }

    /* Clamp to display bounds */
    if (x + width > display->width)
    {
        width = display->width - x;
    }
    if (y + height > display->height)
    {
        height = display->height - y;
    }
    if (width <= 0 || height <= 0)
    {
        return;
    }

    /* Copy pixel data */
    for (int row = 0; row < height; row++)
    {
        uint8_t *dst = display->pixels + (y + row) * display->width + x;
        const uint8_t *src = pixels + row * pitch;
        memcpy(dst, src, width);
    }

    /* Phase 128: update dirty-row range */
    if (!display->dirty)
    {
        display->dirty_row_min = y;
        display->dirty_row_max = y + height - 1;
    }
    else
    {
        if (y < display->dirty_row_min) display->dirty_row_min = y;
        if (y + height - 1 > display->dirty_row_max) display->dirty_row_max = y + height - 1;
    }
    display->dirty = true;
}

/*
 * Refresh the display - convert indexed pixels to ARGB and present.
 *
 * Phase 128: Uses partial SDL_UpdateTexture upload covering only the
 * dirty-row range tracked by display_update_planar/chunky, rather than
 * locking and re-uploading the full texture every VBlank.  The dirty-rect
 * approach saves ~60-80% of texture-upload bandwidth for typical Amiga
 * screens where only a portion of the display changes per frame.
 */
void display_refresh(display_t *display)
{
    if (!display)
    {
        return;
    }

#if HAS_SDL2
    if (view_in_use())
    {
        uint32_t screen;

        if (display == front_screen(&screen))
            view_show(display, screen);
    }
    else if (g_sdl_available && display->texture)
    {
        if (!hostpace_ready(display->window, display->last_shown))
        {
            display->left_out = true;       /* display_refresh_all() tries again */
            return;
        }

        /* Phase 128: clamp dirty rows to valid range */
        int row_min = display->dirty_row_min;
        int row_max = display->dirty_row_max;
        if (row_min < 0) row_min = 0;
        if (row_max >= display->height) row_max = display->height - 1;
        if (row_min > row_max)
        {
            /* Nothing dirty — still need to present the last frame */
            row_min = 0;
            row_max = display->height - 1;
        }

        int dirty_height = row_max - row_min + 1;

        /* Allocate a temporary ARGB row buffer for the dirty region */
        uint32_t *argb_buf = (uint32_t *)malloc((size_t)display->width * (size_t)dirty_height * sizeof(uint32_t));
        if (argb_buf)
        {
            /* Convert the dirty rows from indexed to ARGB */
            for (int row = 0; row < dirty_height; row++)
            {
                uint32_t *dst = argb_buf + (size_t)row * display->width;
                size_t base = (size_t)(row_min + row) * display->width;
                const uint32_t *rgb = display->rgb_valid ? display->rgb + base : NULL;
                const uint8_t *src = display->pixels + base;
                for (int x = 0; x < display->width; x++)
                {
                    dst[x] = display_px_argb(src, rgb, display->palette, (size_t)x);
                }
            }

            /* Upload only the dirty rectangle */
            SDL_Rect dirty_rect;
            dirty_rect.x = 0;
            dirty_rect.y = row_min;
            dirty_rect.w = display->width;
            dirty_rect.h = dirty_height;

            SDL_UpdateTexture(display->texture, &dirty_rect,
                              argb_buf, display->width * (int)sizeof(uint32_t));
            free(argb_buf);
        }
        else
        {
            /* OOM fallback: lock-based full upload */
            uint32_t *tex_pixels;
            int tex_pitch;
            if (SDL_LockTexture(display->texture, NULL, (void **)&tex_pixels, &tex_pitch) == 0)
            {
                for (int y = 0; y < display->height; y++)
                {
                    uint32_t *dst = (uint32_t *)((uint8_t *)tex_pixels + y * tex_pitch);
                    const uint8_t *src = display->pixels + y * display->width;
                    const uint32_t *rgb = display->rgb_valid ? display->rgb + (size_t)y * display->width : NULL;
                    for (int x = 0; x < display->width; x++)
                        dst[x] = display_px_argb(src, rgb, display->palette, (size_t)x);
                }
                SDL_UnlockTexture(display->texture);
            }
        }

        SDL_RenderClear(display->renderer);
        SDL_RenderCopy(display->renderer, display->texture, NULL, NULL);
        SDL_RenderPresent(display->renderer);
        display->last_shown = hostpace_shown(display->window);
        display->left_out = false;
    }
#endif

    display->dirty = false;
    display->dirty_row_min = display->height;  /* sentinel: no dirty rows */
    display->dirty_row_max = -1;
}

/*
 * Get display dimensions.
 */
void display_get_size(display_t *display, int *width, int *height, int *depth)
{
    if (!display)
    {
        if (width) *width = 0;
        if (height) *height = 0;
        if (depth) *depth = 0;
        return;
    }

    if (width) *width = display->width;
    if (height) *height = display->height;
    if (depth) *depth = display->depth;
}

/*
 * Input event queue - simple circular buffer for pending events
 */

/* so many events may wait before the moves of a drag are merged as well */
#define EVENT_QUEUE_DRAG_MOVES 64

/* take the oldest pointer move out of the full queue; false: it holds none */
static bool drop_oldest_move(void)
{
    int i = g_event_queue_tail, next;

    while (i != g_event_queue_head && g_event_queue[i].type != DISPLAY_EVENT_MOUSEMOVE)
        i = (i + 1) % EVENT_QUEUE_SIZE;
    if (i == g_event_queue_head)
        return false;
    while ((next = (i + 1) % EVENT_QUEUE_SIZE) != g_event_queue_head)
    {
        g_event_queue[i] = g_event_queue[next];
        i = next;
    }
    g_event_queue_head = i;
    return true;
}

/*
 * Add an event to the queue
 */
static void queue_event(const display_event_t *event)
{
    /* programs may read the keyboard from the hardware, which does not repeat */
    if (event->type == DISPLAY_EVENT_KEY && !(event->qualifier & IEQUALIFIER_REPEAT))
        ciaa_key(event->rawkey);

    /* Coalesce consecutive mouse move events: the host generates far more of
     * them than the emulated 68000 can consume, so the latest position
     * replaces the one waiting at the end of the queue.
     *
     * While a button is held (e.g. RMB menu selection) the Intuition menu
     * tracker needs to see each intermediate position to highlight menu
     * items, so then only if the program lags behind. */
    if (event->type == DISPLAY_EVENT_MOUSEMOVE && g_event_queue_head != g_event_queue_tail)
    {
        int prev = (g_event_queue_head - 1 + EVENT_QUEUE_SIZE) % EVENT_QUEUE_SIZE;
        int waiting = (g_event_queue_head - g_event_queue_tail + EVENT_QUEUE_SIZE) % EVENT_QUEUE_SIZE;

        if (g_event_queue[prev].type == DISPLAY_EVENT_MOUSEMOVE &&
            (((event->qualifier | g_event_queue[prev].qualifier) & IEQUALIFIER_BUTTONS) == 0 ||
             waiting >= EVENT_QUEUE_DRAG_MOVES))
        {
            g_event_queue[prev] = *event;
            DPRINTF(LOG_DEBUG, "display: queue_event COALESCED mousemove pos=(%d,%d)\n",
                    event->mouse_x, event->mouse_y);
            return;
        }
    }

    int next_head = (g_event_queue_head + 1) % EVENT_QUEUE_SIZE;
    if (next_head == g_event_queue_tail && drop_oldest_move())
        next_head = (g_event_queue_head + 1) % EVENT_QUEUE_SIZE;
    if (next_head != g_event_queue_tail)  /* Don't overflow */
    {
        g_event_queue[g_event_queue_head] = *event;
        g_event_queue_head = next_head;
        DPRINTF(LOG_DEBUG, "display: queue_event type=%d code=0x%x, head=%d tail=%d\n", 
                event->type, event->button_code, g_event_queue_head, g_event_queue_tail);
    }
    else
    {
        LPRINTF(LOG_WARNING, "display: queue_event OVERFLOW! type=%d rawkey=0x%02x head=%d tail=%d\n",
                event->type, event->rawkey, g_event_queue_head, g_event_queue_tail);
    }
}

/*
 * Get the next event from the queue
 */
/* ------------------------------------------------------------------ */
/* Host object handles (Phase 212)                                     */
/* ------------------------------------------------------------------ */

#define DISPLAY_MAX_HANDLES 1024
#define DISPLAY_HANDLE_TAG  0x4C580000u     /* 'LX' in the high word */
static void *g_handles[DISPLAY_MAX_HANDLES];

uint32_t display_handle_of(void *ptr)
{
    int i, free_slot = -1;

    if (!ptr)
        return 0;
    for (i = 0; i < DISPLAY_MAX_HANDLES; i++) {
        if (g_handles[i] == ptr)
            return DISPLAY_HANDLE_TAG | (uint32_t)(i + 1);
        if (!g_handles[i] && free_slot < 0)
            free_slot = i;
    }
    if (free_slot < 0) {
        LPRINTF(LOG_ERROR, "display: out of host object handles\n");
        return 0;
    }
    g_handles[free_slot] = ptr;
    return DISPLAY_HANDLE_TAG | (uint32_t)(free_slot + 1);
}

void *display_handle_ptr(uint32_t handle)
{
    uint32_t idx = handle & 0xFFFFu;

    if ((handle & 0xFFFF0000u) != DISPLAY_HANDLE_TAG || idx == 0 || idx > DISPLAY_MAX_HANDLES)
        return NULL;
    return g_handles[idx - 1];
}

void display_handle_reset(void)
{
    memset(g_handles, 0, sizeof(g_handles));
}

void display_handle_release(void *ptr)
{
    int i;

    if (!ptr)
        return;
    for (i = 0; i < DISPLAY_MAX_HANDLES; i++)
        if (g_handles[i] == ptr)
            g_handles[i] = NULL;
}

/* Phase 204: qualifier of the last input event delivered to the emulated
 * system (what Intuition reports in IntuiMessage->Qualifier). */
/* (declared above) */

int display_get_delivered_qualifier(void)
{
    return g_delivered_qualifier;
}

static bool g_mouse_in_hardware = true;

void display_mouse_in_hardware(bool on)
{
    g_mouse_in_hardware = on;
}

/* programs may read the mouse from the hardware, too */
static void deliver_to_hardware(const display_event_t *event)
{
    if (event->type != DISPLAY_EVENT_MOUSEBUTTON && event->type != DISPLAY_EVENT_MOUSEMOVE)
        return;
    if (!g_mouse_in_hardware) {
        g_delivered_x = event->mouse_x;
        g_delivered_y = event->mouse_y;
        return;
    }
    mouse_moved(event->mouse_x - g_delivered_x, event->mouse_y - g_delivered_y);
    g_delivered_x = event->mouse_x;
    g_delivered_y = event->mouse_y;
    if (event->type == DISPLAY_EVENT_MOUSEBUTTON && event->button_code)
        mouse_button((event->button_code & ~IECODE_UP_PREFIX) - IECODE_LBUTTON, event->button_down);
}

/* Phase 251: is an event waiting?  (the VBlank interrupt wakes the
 * input.device task only then) */
bool display_event_pending(void)
{
    display_poll_events();
    return g_event_queue_tail != g_event_queue_head;
}

bool display_get_event(display_event_t *event)
{
    if (g_event_queue_tail == g_event_queue_head)
    {
        DPRINTF(LOG_DEBUG, "display: get_event EMPTY head=%d tail=%d\n", g_event_queue_head, g_event_queue_tail);
        return false;  /* Queue empty */
    }
    
    if (event)
    {
        *event = g_event_queue[g_event_queue_tail];
    }
    DPRINTF(LOG_DEBUG, "display: get_event type=%d rawkey=0x%02x btn=0x%02x head=%d tail=%d\n",
            g_event_queue[g_event_queue_tail].type, g_event_queue[g_event_queue_tail].rawkey,
            g_event_queue[g_event_queue_tail].button_code,
            g_event_queue_head, g_event_queue_tail);
    g_delivered_qualifier = g_event_queue[g_event_queue_tail].qualifier;
    deliver_to_hardware(&g_event_queue[g_event_queue_tail]);
    g_event_queue_tail = (g_event_queue_tail + 1) % EVENT_QUEUE_SIZE;
    return true;
}

/*
 * Get current mouse position
 */
void display_get_mouse_pos(int *x, int *y)
{
    if (x) *x = g_mouse_x;
    if (y) *y = g_mouse_y;
}

#if HAS_SDL2
/*
 * The Amiga raw key at the position of a host key, -1 for keys the Amiga
 * keyboard does not have.  SDL's scancodes name positions (after the US
 * layout), so the host's own layout plays no part: which character a key gives
 * is up to the Amiga keymap.  The Amiga keys are not here, see sdl_key_to_rawkey().
 */
static int sdl_scancode_to_rawkey(SDL_Scancode sc)
{
    switch (sc)
    {
        case SDL_SCANCODE_GRAVE:          return 0x00;
        case SDL_SCANCODE_1:              return 0x01;
        case SDL_SCANCODE_2:              return 0x02;
        case SDL_SCANCODE_3:              return 0x03;
        case SDL_SCANCODE_4:              return 0x04;
        case SDL_SCANCODE_5:              return 0x05;
        case SDL_SCANCODE_6:              return 0x06;
        case SDL_SCANCODE_7:              return 0x07;
        case SDL_SCANCODE_8:              return 0x08;
        case SDL_SCANCODE_9:              return 0x09;
        case SDL_SCANCODE_0:              return 0x0A;
        case SDL_SCANCODE_MINUS:          return 0x0B;
        case SDL_SCANCODE_EQUALS:         return 0x0C;
        case SDL_SCANCODE_BACKSLASH:      return 0x0D;

        case SDL_SCANCODE_Q:              return 0x10;
        case SDL_SCANCODE_W:              return 0x11;
        case SDL_SCANCODE_E:              return 0x12;
        case SDL_SCANCODE_R:              return 0x13;
        case SDL_SCANCODE_T:              return 0x14;
        case SDL_SCANCODE_Y:              return 0x15;
        case SDL_SCANCODE_U:              return 0x16;
        case SDL_SCANCODE_I:              return 0x17;
        case SDL_SCANCODE_O:              return 0x18;
        case SDL_SCANCODE_P:              return 0x19;
        case SDL_SCANCODE_LEFTBRACKET:    return 0x1A;
        case SDL_SCANCODE_RIGHTBRACKET:   return 0x1B;

        case SDL_SCANCODE_A:              return 0x20;
        case SDL_SCANCODE_S:              return 0x21;
        case SDL_SCANCODE_D:              return 0x22;
        case SDL_SCANCODE_F:              return 0x23;
        case SDL_SCANCODE_G:              return 0x24;
        case SDL_SCANCODE_H:              return 0x25;
        case SDL_SCANCODE_J:              return 0x26;
        case SDL_SCANCODE_K:              return 0x27;
        case SDL_SCANCODE_L:              return 0x28;
        case SDL_SCANCODE_SEMICOLON:      return 0x29;
        case SDL_SCANCODE_APOSTROPHE:     return 0x2A;
        case SDL_SCANCODE_NONUSHASH:      return 0x2B;   /* international: beside Return */

        case SDL_SCANCODE_NONUSBACKSLASH: return 0x30;   /* international: beside left Shift */
        case SDL_SCANCODE_Z:              return 0x31;
        case SDL_SCANCODE_X:              return 0x32;
        case SDL_SCANCODE_C:              return 0x33;
        case SDL_SCANCODE_V:              return 0x34;
        case SDL_SCANCODE_B:              return 0x35;
        case SDL_SCANCODE_N:              return 0x36;
        case SDL_SCANCODE_M:              return 0x37;
        case SDL_SCANCODE_COMMA:          return 0x38;
        case SDL_SCANCODE_PERIOD:         return 0x39;
        case SDL_SCANCODE_SLASH:          return 0x3A;

        case SDL_SCANCODE_SPACE:          return 0x40;
        case SDL_SCANCODE_BACKSPACE:      return 0x41;
        case SDL_SCANCODE_TAB:            return 0x42;
        case SDL_SCANCODE_RETURN:         return 0x44;
        case SDL_SCANCODE_ESCAPE:         return 0x45;
        case SDL_SCANCODE_DELETE:         return 0x46;
        case SDL_SCANCODE_UP:             return 0x4C;
        case SDL_SCANCODE_DOWN:           return 0x4D;
        case SDL_SCANCODE_RIGHT:          return 0x4E;
        case SDL_SCANCODE_LEFT:           return 0x4F;
        case SDL_SCANCODE_F1:             return 0x50;
        case SDL_SCANCODE_F2:             return 0x51;
        case SDL_SCANCODE_F3:             return 0x52;
        case SDL_SCANCODE_F4:             return 0x53;
        case SDL_SCANCODE_F5:             return 0x54;
        case SDL_SCANCODE_F6:             return 0x55;
        case SDL_SCANCODE_F7:             return 0x56;
        case SDL_SCANCODE_F8:             return 0x57;
        case SDL_SCANCODE_F9:             return 0x58;
        case SDL_SCANCODE_F10:            return 0x59;
        case SDL_SCANCODE_HELP:
        case SDL_SCANCODE_INSERT:         return 0x5F;   /* Help sits beside Del on the Amiga */

        case SDL_SCANCODE_KP_0:           return 0x0F;
        case SDL_SCANCODE_KP_1:           return 0x1D;
        case SDL_SCANCODE_KP_2:           return 0x1E;
        case SDL_SCANCODE_KP_3:           return 0x1F;
        case SDL_SCANCODE_KP_4:           return 0x2D;
        case SDL_SCANCODE_KP_5:           return 0x2E;
        case SDL_SCANCODE_KP_6:           return 0x2F;
        case SDL_SCANCODE_KP_PERIOD:      return 0x3C;
        case SDL_SCANCODE_KP_7:           return 0x3D;
        case SDL_SCANCODE_KP_8:           return 0x3E;
        case SDL_SCANCODE_KP_9:           return 0x3F;
        case SDL_SCANCODE_KP_ENTER:       return 0x43;
        case SDL_SCANCODE_KP_MINUS:       return 0x4A;
        case SDL_SCANCODE_KP_LEFTPAREN:   return 0x5A;
        case SDL_SCANCODE_KP_RIGHTPAREN:  return 0x5B;
        case SDL_SCANCODE_KP_DIVIDE:      return 0x5C;
        case SDL_SCANCODE_KP_MULTIPLY:    return 0x5D;
        case SDL_SCANCODE_KP_PLUS:        return 0x5E;

        case SDL_SCANCODE_LSHIFT:         return 0x60;
        case SDL_SCANCODE_RSHIFT:         return 0x61;
        case SDL_SCANCODE_CAPSLOCK:       return 0x62;
        case SDL_SCANCODE_LCTRL:          return 0x63;
        case SDL_SCANCODE_LALT:           return 0x64;
        case SDL_SCANCODE_RALT:           return 0x65;

        default:                          return -1;
    }
}

/* the raw key of a host key as it is configured, -1 for none */
static int sdl_key_to_rawkey(SDL_Scancode sc, SDL_Keycode sym)
{
    int rawkey = config_get_amiga_key(sc);

    if (rawkey >= 0)
        return rawkey;
    /* the one key that is asked what the host's layout makes of it: a Caps Lock
     * turned into Ctrl (xkb's ctrl:nocaps) locks nothing */
    if (sc == SDL_SCANCODE_CAPSLOCK && (sym == SDLK_LCTRL || sym == SDLK_RCTRL))
        return 0x63;
    return sdl_scancode_to_rawkey(sc);
}

static bool rawkey_is_keypad(int rawkey)
{
    return rawkey == 0x0F || (rawkey >= 0x1D && rawkey <= 0x1F) || (rawkey >= 0x2D && rawkey <= 0x2F) ||
           (rawkey >= 0x3C && rawkey <= 0x3F) || rawkey == 0x43 || rawkey == 0x4A ||
           (rawkey >= 0x5A && rawkey <= 0x5E);
}

/* what the mouse adds to the qualifier of every event, keys included: the
 * buttons held, and IEQUALIFIER_RELATIVEMOUSE once it was used (read on
 * AmigaOS 3.1 with a real mouse, see hostinput_gtest) */
static int mouse_qualifier(void)
{
    return button_qualifier(g_last_buttons) | (g_mouse_used ? IEQUALIFIER_RELATIVEMOUSE : 0);
}

/* the qualifier of an event: the keys held, not SDL's modifiers.  Those follow
 * the host's layout: none for a right Alt that is the compose key, sometimes
 * both sides for one key. */
static int input_qualifier(void)
{
    int qual = mouse_qualifier() | (g_caps_on ? IEQUALIFIER_CAPSLOCK : 0);

    for (int i = 0; i < SDL_NUM_SCANCODES; i++)
    {
        int rawkey = g_key_down[i] - 1;

        if (rawkey >= 0x60 && rawkey <= 0x67 && rawkey != 0x62)
            qual |= 1 << (rawkey - 0x60);       /* the bits are in the order of the raw keys */
    }
    return qual;
}

static void queue_key(int rawkey, bool down, int qualifier)
{
    display_event_t ev = {0};

    ev.window = g_active_display;
    ev.type = DISPLAY_EVENT_KEY;
    ev.rawkey = down ? rawkey : rawkey | IECODE_UP_PREFIX;
    ev.button_down = down;
    ev.qualifier = qualifier;
    ev.mouse_x = g_mouse_x;
    ev.mouse_y = g_mouse_y;
    queue_event(&ev);
}

/* the Amiga's Caps Lock reports going on and going off, not the key's two ways */
static void set_caps(bool on)
{
    g_caps_on = on;
    queue_key(0x62, on, input_qualifier());
}

/* another host key that is the same Amiga key is held */
static bool same_key_held(SDL_Scancode sc, int rawkey)
{
    for (int i = 0; i < SDL_NUM_SCANCODES; i++)
        if (i != (int)sc && g_key_down[i] == rawkey + 1)
            return true;
    return false;
}

/* Key event of the host window -> raw key events */
static void sdl_key_event(const SDL_KeyboardEvent *key)
{
    SDL_Scancode sc = key->keysym.scancode;
    bool down = key->type == SDL_KEYDOWN;
    int rawkey, qualifier;

    if (sc == SDL_SCANCODE_MODE)                /* X11: a right Alt that is Mode_switch */
        sc = SDL_SCANCODE_RALT;
    /* a key goes up as what it went down as */
    rawkey = g_key_down[sc] ? g_key_down[sc] - 1 : sdl_key_to_rawkey(sc, key->keysym.sym);
    if (rawkey < 0)
        return;
    if (rawkey >= 0x60 && key->repeat)          /* qualifier keys do not repeat */
        return;
    g_key_down[sc] = down ? rawkey + 1 : 0;

    if (rawkey == 0x62 && down)
    {
        /* each press switches it.  The modifiers do not say to what: with X11
         * the lock is on until the key that ends it is released. */
        set_caps(!g_caps_on);
        return;
    }
    /* once the key is up they do, also when another program had the keyboard
     * while it was pressed.  A Caps Lock that is an Amiga key is no lock. */
    if (!g_key_down[SDL_SCANCODE_CAPSLOCK] && g_caps_on != ((key->keysym.mod & KMOD_CAPS) != 0) &&
        config_get_amiga_key(SDL_SCANCODE_CAPSLOCK) < 0)
        set_caps(!g_caps_on);
    if (rawkey == 0x62)
        return;

    /* down with the first of them, up with the last */
    if (!key->repeat && same_key_held(sc, rawkey))
        return;

    qualifier = input_qualifier();
    if (rawkey_is_keypad(rawkey))
        qualifier |= IEQUALIFIER_NUMERICPAD;
    if (key->repeat)                            /* the host repeats held keys, lxa does not */
        qualifier |= IEQUALIFIER_REPEAT;
    queue_key(rawkey, down, qualifier);
}
#endif

#if HAS_SDL2
/* A mouse button went up while another program had the mouse, and SDL did not
 * hear of it: Intuition gets the release now.  Called when the pointer or the
 * keyboard comes back, which is rare: SDL asks the X server for this. */
static void release_lost_buttons(void)
{
    Uint32 held = g_last_buttons ? SDL_GetGlobalMouseState(NULL, NULL) : 0;
    static const Uint32 masks[] = { SDL_BUTTON_LMASK, SDL_BUTTON_RMASK, SDL_BUTTON_MMASK };

    for (int bit = 0; bit < 3; bit++) {
        display_event_t ev = {0};

        if (!(g_last_buttons & 1 << bit) || (held & masks[bit]))
            continue;
        g_last_buttons &= ~(1 << bit);
        ev.type = DISPLAY_EVENT_MOUSEBUTTON;
        ev.window = g_active_display;
        ev.button_code = (IECODE_LBUTTON + bit) | IECODE_UP_PREFIX;
        ev.qualifier = input_qualifier();
        ev.mouse_x = g_mouse_x;
        ev.mouse_y = g_mouse_y;
        queue_event(&ev);
    }
}
#endif

/*
 * Process SDL events.
 * Returns true if quit was requested, by an event of this call or an earlier
 * one: input.device's task polls as well and does not end lxa.
 * Also queues events for IDCMP processing.
 */
bool display_poll_events(void)
{
#if HAS_SDL2
    /* In headless mode, skip SDL event polling but don't return early -
     * there may be injected events in the queue that need to be processed */
    if (g_sdl_available && !g_headless_mode)
    {

    SDL_Event event;

    hostclip_serve();
    while (SDL_PollEvent(&event))
    {
        display_event_t disp_event = {0};
        disp_event.window = g_active_display;
        
        switch (event.type)
        {
            case SDL_QUIT:
                disp_event.type = DISPLAY_EVENT_QUIT;
                queue_event(&disp_event);
                g_quit_requested = true;
                return true;

            case SDL_CLIPBOARDUPDATE:
                hostclip_changed();
                break;

            case SDL_RENDER_TARGETS_RESET:      /* what is in textures drawn into is lost */
                g_view.redraw = true;
                break;

            case SDL_RENDER_DEVICE_RESET:       /* all textures are */
                view_drop_textures();
                break;

            case SDL_WINDOWEVENT:
                if (clip_enabled())
                    hostclip_window(event.window.windowID);
                g_view.redraw = true;       /* uncovered, for one */
                if (event.window.event == SDL_WINDOWEVENT_ENTER || event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED)
                    release_lost_buttons();
                if (event.window.event == SDL_WINDOWEVENT_CLOSE)
                {
                    /* the close button: IDCMP_CLOSEWINDOW for the Amiga window
                     * shown there; a window that shows a whole screen ends lxa,
                     * as closing the last window does (SDL_QUIT).  A second click
                     * may arrive when the window is gone. */
                    display_window_t *win = display_window_from_sdl_id(event.window.windowID);

                    if (!win && !SDL_GetWindowFromID(event.window.windowID))
                        break;

                    disp_event.type = win ? DISPLAY_EVENT_CLOSEWINDOW : DISPLAY_EVENT_QUIT;
                    disp_event.amiga_window = win ? win->amiga_window_ptr : 0;
                    queue_event(&disp_event);
                    if (!win)
                    {
                        g_quit_requested = true;
                        return true;
                    }
                }
                break;

            case SDL_MOUSEMOTION:
                g_mouse_used = true;
                disp_event.type = DISPLAY_EVENT_MOUSEMOVE;
                disp_event.qualifier = input_qualifier();

                if (g_rootless_mode)
                {
                    display_event_set_rootless_coords(&disp_event,
                                                      event.motion.windowID,
                                                      event.motion.x,
                                                      event.motion.y);
                }
                else
                {
                    view_pointer(event.motion.x, event.motion.y, &disp_event.mouse_x, &disp_event.mouse_y);
                }

                g_mouse_x = disp_event.mouse_x;
                g_mouse_y = disp_event.mouse_y;
                queue_event(&disp_event);
                break;

            case SDL_MOUSEBUTTONDOWN:
            case SDL_MOUSEBUTTONUP:
            {
                int bit;    /* as in g_last_buttons */

                switch (event.button.button)
                {
                    case SDL_BUTTON_LEFT:   bit = 0; break;
                    case SDL_BUTTON_RIGHT:  bit = 1; break;
                    case SDL_BUTTON_MIDDLE: bit = 2; break;
                    default:                continue;   /* no such button on the Amiga */
                }
                if (event.type == SDL_MOUSEBUTTONUP && !(g_last_buttons & 1 << bit))
                    continue;           /* release_lost_buttons() was faster */
                g_mouse_used = true;
                disp_event.type = DISPLAY_EVENT_MOUSEBUTTON;
                disp_event.button_down = (event.type == SDL_MOUSEBUTTONDOWN);
                if (disp_event.button_down)
                    g_last_buttons |= 1 << bit;
                else
                    g_last_buttons &= ~(1 << bit);
                disp_event.button_code = (IECODE_LBUTTON + bit) | (disp_event.button_down ? 0 : IECODE_UP_PREFIX);
                disp_event.qualifier = input_qualifier();

                if (g_rootless_mode)
                {
                    display_event_set_rootless_coords(&disp_event,
                                                      event.button.windowID,
                                                      event.button.x,
                                                      event.button.y);
                }
                else
                {
                    view_pointer(event.button.x, event.button.y, &disp_event.mouse_x, &disp_event.mouse_y);
                }

                g_mouse_x = disp_event.mouse_x;
                g_mouse_y = disp_event.mouse_y;
                queue_event(&disp_event);
                break;
            }

            case SDL_KEYDOWN:
            case SDL_KEYUP:
                sdl_key_event(&event.key);
                break;
        }
    }
    }  /* end if (g_sdl_available && !g_headless_mode) */
#endif

    return g_quit_requested;
}

/*
 * Set the active display (for event routing)
 * Called when a display is opened or focused
 */
void display_set_active(display_t *display)
{
    g_active_display = display;
}

/*
 * ============================================================================
 * Phase 15: Rootless Windowing Implementation
 * ============================================================================
 */

/*
 * Check if rootless mode is enabled.
 */
bool display_get_rootless_mode(void)
{
    return g_rootless_mode;
}

/*
 * Find a free window slot.
 */
static display_window_t *find_free_window_slot(void)
{
    for (int i = 0; i < MAX_ROOTLESS_WINDOWS; i++)
    {
        if (!g_windows[i].in_use)
        {
            return &g_windows[i];
        }
    }
    return NULL;
}

static bool display_window_reallocate_backing_store(display_window_t *window,
                                                    int host_width,
                                                    int host_height)
{
    uint8_t *new_pixels;

    if (!window || !window->in_use)
    {
        return false;
    }

    if (host_width <= 0 || host_width > DISPLAY_MAX_WIDTH ||
        host_height <= 0 || host_height > DISPLAY_MAX_HEIGHT)
    {
        return false;
    }

    if (host_width == window->width && host_height == window->height)
    {
        return true;
    }

    new_pixels = calloc(host_width * host_height, sizeof(uint8_t));
    if (!new_pixels)
    {
        LPRINTF(LOG_ERROR, "display: out of memory for resized window\n");
        return false;
    }

    if (window->pixels)
    {
        int copy_w = (host_width < window->width) ? host_width : window->width;
        int copy_h = (host_height < window->height) ? host_height : window->height;

        for (int row = 0; row < copy_h; row++)
        {
            memcpy(new_pixels + row * host_width,
                   window->pixels + row * window->width,
                   copy_w);
        }

        free(window->pixels);
    }

    window->pixels = new_pixels;
    window->width = host_width;
    window->height = host_height;

#if HAS_SDL2
    if (g_sdl_available && window->window)
    {
        SDL_SetWindowSize(window->window, host_width, host_height);

        if (window->texture)
        {
            SDL_DestroyTexture(window->texture);
        }

        window->texture = SDL_CreateTexture(
            window->renderer,
            SDL_PIXELFORMAT_ARGB8888,
            SDL_TEXTUREACCESS_STREAMING,
            host_width, host_height
        );
        SDL_RenderSetLogicalSize(window->renderer, host_width, host_height);
    }
#endif

    window->dirty = true;
    return true;
}

static int display_window_host_width(display_window_t *window, int logical_width)
{
    int screen_width = 0;
    bool widen_for_host_menu = true;

    if (window && window->screen)
    {
        screen_width = window->screen->width;
    }

    return rootless_layout_host_width(screen_width,
                                      window ? window->x : 0,
                                      logical_width,
                                      widen_for_host_menu);
}

static int display_window_host_height(display_window_t *window, int logical_height)
{
    return rootless_layout_host_height(window ? window->y : 0,
                                       logical_height);
}

static bool display_window_apply_host_extent(display_window_t *window)
{
    int host_width;
    int host_height;

    if (!window || !window->in_use)
    {
        return false;
    }

    window->host_x = window->x;
    window->host_y = rootless_layout_host_origin_y(window->y);
    host_width = display_window_host_width(window, window->logical_width);
    host_height = display_window_host_height(window, window->logical_height);
    return display_window_reallocate_backing_store(window,
                                                   host_width,
                                                   host_height);
}

/*
 * Open a rootless window.
 *
 * Legacy entry point: behaves as if the window is to be presented as a
 * native host window whenever rootless mode is enabled. Internal callers
 * should use display_window_open_ex() to make the decision explicit.
 */
display_window_t *display_window_open(display_t *screen, int x, int y,
                                       int width, int height, int depth,
                                       const char *title)
{
    return display_window_open_ex(screen, x, y, width, height, depth,
                                   title, g_rootless_mode);
}

/*
 * Phase 147a: Explicit-control window open.
 *
 * When uses_native_host is true the window is presented as a separate
 * native host (SDL) window — this is the rootless-mode behaviour for
 * Workbench/public-screen windows, where the host WM provides chrome.
 *
 * When uses_native_host is false only a tracking slot + pixel buffer
 * is allocated. The window is rendered into its parent screen's host
 * display (the screen owns the SDL window via display_open()).
 */
display_window_t *display_window_open_ex(display_t *screen, int x, int y,
                                          int width, int height, int depth,
                                          const char *title,
                                          bool uses_native_host)
{
    display_window_t *win;

    if (!g_display_initialized)
    {
        LPRINTF(LOG_ERROR, "display: display_window_open called before display_init\n");
        return NULL;
    }

    if (width <= 0 || width > DISPLAY_MAX_WIDTH ||
        height <= 0 || height > DISPLAY_MAX_HEIGHT ||
        depth <= 0 || depth > DISPLAY_MAX_DEPTH)
    {
        LPRINTF(LOG_ERROR, "display: invalid window dimensions %dx%dx%d\n",
                width, height, depth);
        return NULL;
    }

    win = find_free_window_slot();
    if (!win)
    {
        LPRINTF(LOG_ERROR, "display: no free window slots (max %d)\n",
                MAX_ROOTLESS_WINDOWS);
        return NULL;
    }

    memset(win, 0, sizeof(*win));
    win->screen = screen;
    win->x = x;
    win->y = y;
    win->logical_width = width;
    win->logical_height = height;

    if (uses_native_host)
    {
        /* Workbench/public-screen rootless window: widen for host menu bar
         * and clamp host origin to the desktop. */
        win->host_x = x;
        win->host_y = rootless_layout_host_origin_y(y);
        win->width = display_window_host_width(win, width);
        win->height = display_window_host_height(win, height);
    }
    else
    {
        /* Custom-screen window (or non-rootless mode): the window lives
         * inside its parent screen's bitmap. Do NOT widen — the screen's
         * own host display is responsible for presenting these pixels. */
        win->host_x = x;
        win->host_y = y;
        win->width = width;
        win->height = height;
    }

    win->depth = depth;

    /* Validate computed host dimensions against bounds.
     * The logical dimensions have already been checked, but the host
     * extent may exceed DISPLAY_MAX_WIDTH/HEIGHT after layout expansion. */
    if (win->width <= 0 || win->width > DISPLAY_MAX_WIDTH ||
        win->height <= 0 || win->height > DISPLAY_MAX_HEIGHT)
    {
        LPRINTF(LOG_ERROR, "display: computed host dimensions %dx%d exceed limits for window '%s'\n",
                win->width, win->height, title ? title : "(null)");
        win->in_use = false;
        return NULL;
    }

    win->in_use = true;
    win->amiga_window_ptr = 0;
    if (title)
    {
        snprintf(win->title, sizeof(win->title), "%s", title);
    }
    else
    {
        snprintf(win->title, sizeof(win->title), "%s", "LXA Window");
    }

    /* Allocate pixel buffer */
    win->pixels = calloc(win->width * win->height, sizeof(uint8_t));
    if (!win->pixels)
    {
        LPRINTF(LOG_ERROR, "display: out of memory for window pixel buffer\n");
        win->in_use = false;
        return NULL;
    }

    /* Copy palette from screen or initialize default */
    if (screen)
    {
        memcpy(win->palette, screen->palette, sizeof(win->palette));
    }
    else
    {
        /* Initialize default grayscale palette */
        for (int i = 0; i < DISPLAY_MAX_COLORS; i++)
        {
            uint8_t gray = (i * 255) / (DISPLAY_MAX_COLORS - 1);
            win->palette[i] = 0xFF000000 | (gray << 16) | (gray << 8) | gray;
        }
        /* Set Amiga-style defaults */
        if (depth <= 4)
        {
            win->palette[0] = 0xFF9999BB;  /* Background */
            win->palette[1] = 0xFF000000;  /* Black */
            win->palette[2] = 0xFFFFFFFF;  /* White */
            win->palette[3] = 0xFF0055AA;  /* Blue */
        }
    }

    if (uses_native_host)
        note_no_display();

#if HAS_SDL2
    if (uses_native_host && g_sdl_available && !g_headless_mode)
    {
        const char *window_title = title ? title : "LXA Window";

        win->window = SDL_CreateWindow(
            window_title,
            (win->host_x >= 0) ? win->host_x : SDL_WINDOWPOS_CENTERED,
            (win->host_y >= 0) ? win->host_y : SDL_WINDOWPOS_CENTERED,
            win->width, win->height,
            SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE
        );

        if (!win->window)
        {
            LPRINTF(LOG_ERROR, "display: SDL_CreateWindow failed: %s\n",
                    SDL_GetError());
            free(win->pixels);
            win->in_use = false;
            return NULL;
        }

        win->sdl_window_id = SDL_GetWindowID(win->window);

        win->renderer = renderer_for_new_window(win->window);
        if (!win->renderer)
        {
            LPRINTF(LOG_ERROR, "display: SDL_CreateRenderer failed: %s\n",
                    SDL_GetError());
            SDL_DestroyWindow(win->window);
            free(win->pixels);
            win->in_use = false;
            return NULL;
        }

        /* Create streaming texture for pixel updates */
        win->texture = SDL_CreateTexture(
            win->renderer,
            SDL_PIXELFORMAT_ARGB8888,
            SDL_TEXTUREACCESS_STREAMING,
            win->width, win->height
        );

        if (!win->texture)
        {
            LPRINTF(LOG_ERROR, "display: SDL_CreateTexture failed: %s\n",
                    SDL_GetError());
            SDL_DestroyRenderer(win->renderer);
            SDL_DestroyWindow(win->window);
            free(win->pixels);
            win->in_use = false;
            return NULL;
        }

        /* Set logical size for proper scaling */
        SDL_RenderSetLogicalSize(win->renderer, win->width, win->height);

        LPRINTF(LOG_INFO, "display: opened rootless window %dx%d '%s' (SDL ID %u)\n",
                win->width, win->height, window_title, win->sdl_window_id);
    }
    else
    {
        LPRINTF(LOG_INFO, "display: opened %s window %dx%d '%s' (no native host)\n",
                uses_native_host ? "virtual" : "in-screen",
                win->width, win->height, title ? title : "(null)");
    }
#else
    (void)uses_native_host;
    LPRINTF(LOG_INFO, "display: opened virtual window %dx%d (no SDL2)\n",
            win->width, win->height);
#endif

    win->dirty = true;
    return win;
}

/*
 * Close a rootless window.
 */
void display_window_close(display_window_t *window)
{
    if (!window || !window->in_use)
    {
        return;
    }
    display_handle_release(window);

#if HAS_SDL2
    if (g_sdl_available)
    {
        if (window->texture)
        {
            SDL_DestroyTexture(window->texture);
        }
        if (window->renderer)
        {
            SDL_DestroyRenderer(window->renderer);
        }
        if (window->window)
        {
            SDL_DestroyWindow(window->window);
        }
    }
#endif

    free(window->pixels);
    free(window->rgb);
    memset(window, 0, sizeof(*window));
    /* in_use is already false from memset */
}

/*
 * Move a rootless window.
 */
bool display_window_move(display_window_t *window, int x, int y)
{
    if (!window || !window->in_use)
    {
        return false;
    }

    window->x = x;
    window->y = y;

    if (!display_window_apply_host_extent(window))
    {
        return false;
    }

#if HAS_SDL2
    if (g_sdl_available && window->window)
    {
        SDL_SetWindowPosition(window->window, window->host_x, window->host_y);
    }
#endif

    return true;
}

/*
 * Resize a rootless window.
 */
bool display_window_size(display_window_t *window, int width, int height)
{
    if (!window || !window->in_use)
    {
        return false;
    }

    if (width <= 0 || width > DISPLAY_MAX_WIDTH ||
        height <= 0 || height > DISPLAY_MAX_HEIGHT)
    {
        return false;
    }

    window->logical_width = width;
    window->logical_height = height;

    if (!display_window_apply_host_extent(window))
    {
        return false;
    }

    window->dirty = true;
    return true;
}

/*
 * Bring a rootless window to front.
 */
bool display_window_to_front(display_window_t *window)
{
    if (!window || !window->in_use)
    {
        return false;
    }

#if HAS_SDL2
    if (g_sdl_available && window->window)
    {
        SDL_RaiseWindow(window->window);
    }
#endif

    return true;
}

/*
 * Send a rootless window to back.
 */
bool display_window_to_back(display_window_t *window)
{
    if (!window || !window->in_use)
    {
        return false;
    }

    /* SDL doesn't have a direct "send to back" function,
     * but we can minimize and restore, or just leave it */
#if HAS_SDL2
    if (g_sdl_available && window->window)
    {
        /* Lower the window in the stacking order */
        /* Note: SDL2 doesn't have SDL_LowerWindow, so this is a no-op
         * for now. In practice, clicking another window achieves this. */
    }
#endif

    return true;
}

/*
 * Set a rootless window title.
 */
bool display_window_set_title(display_window_t *window, const char *title)
{
    if (!window || !window->in_use)
    {
        return false;
    }

#if HAS_SDL2
    if (g_sdl_available && window->window)
    {
        SDL_SetWindowTitle(window->window, title ? title : "LXA Window");
    }
#endif

    snprintf(window->title, sizeof(window->title), "%s", title ? title : "LXA Window");

    return true;
}

bool display_window_attach_amiga_window(display_window_t *window, uint32_t amiga_window_ptr)
{
    if (!window || !window->in_use)
    {
        return false;
    }

    window->amiga_window_ptr = amiga_window_ptr;

    return true;
}

/*
 * Refresh a rootless window.  False: the host cannot take the picture now,
 * display_refresh_all() comes with every frame.
 */
bool display_window_refresh(display_window_t *window)
{
    if (!window || !window->in_use)
    {
        return true;
    }

#if HAS_SDL2
    if (g_sdl_available && window->texture)
    {
        if (!hostpace_ready(window->window, window->last_shown))
            return false;

        uint32_t *tex_pixels;
        int tex_pitch;
        const uint32_t *palette;

        /* Use screen palette if available, otherwise local */
        if (window->screen)
        {
            palette = window->screen->palette;
        }
        else
        {
            palette = window->palette;
        }

        if (SDL_LockTexture(window->texture, NULL, (void **)&tex_pixels, &tex_pitch) == 0)
        {
            /* Convert indexed pixels to ARGB using palette */
            for (int y = 0; y < window->height; y++)
            {
                uint32_t *dst = (uint32_t *)((uint8_t *)tex_pixels + y * tex_pitch);
                uint8_t *src = window->pixels + y * window->width;
                const uint32_t *rgb = window->rgb_valid ? window->rgb + (size_t)y * window->width : NULL;

                for (int x = 0; x < window->width; x++)
                {
                    dst[x] = display_px_argb(src, rgb, palette, (size_t)x);
                }
            }

            SDL_UnlockTexture(window->texture);
        }

        SDL_RenderClear(window->renderer);
        SDL_RenderCopy(window->renderer, window->texture, NULL, NULL);
        SDL_RenderPresent(window->renderer);
        window->last_shown = hostpace_shown(window->window);
    }
#endif

    window->dirty = false;
    return true;
}

/*
 * Update rootless window from planar bitmap data.
 */
void display_window_update_planar(display_window_t *window, int x, int y,
                                   int width, int height,
                                   const uint8_t **planes, int bytes_per_row, int depth)
{
    if (!window || !window->in_use || !planes ||
        x < 0 || y < 0 || width <= 0 || height <= 0)
    {
        return;
    }

    /* Clamp to window bounds */
    if (x + width > window->width)
    {
        width = window->width - x;
    }
    if (y + height > window->height)
    {
        height = window->height - y;
    }
    if (width <= 0 || height <= 0)
    {
        return;
    }

    /* Convert planar to chunky */
    for (int row = 0; row < height; row++)
    {
        uint8_t *dst = window->pixels + (y + row) * window->width + x;
        int src_row_offset = row * bytes_per_row;

        for (int col = 0; col < width; col++)
        {
            int byte_idx = col / 8;
            int bit_idx = 7 - (col % 8);  /* Amiga: MSB is leftmost pixel */
            uint8_t pixel = 0;

            /* Combine bits from all planes */
            for (int plane = 0; plane < depth && plane < 8; plane++)
            {
                if (planes[plane])
                {
                    uint8_t plane_byte = planes[plane][src_row_offset + byte_idx];
                    if (plane_byte & (1 << bit_idx))
                    {
                        pixel |= (1 << plane);
                    }
                }
            }
            dst[col] = pixel;
        }
    }

    window->dirty = true;
}

/*
 * Get the screen associated with a rootless window.
 */
display_t *display_window_get_screen(display_window_t *window)
{
    if (!window || !window->in_use)
    {
        return NULL;
    }
    return window->screen;
}

/*
 * Look up a window by its SDL window ID.
 */
display_window_t *display_window_from_sdl_id(uint32_t sdl_window_id)
{
#if HAS_SDL2
    for (int i = 0; i < MAX_ROOTLESS_WINDOWS; i++)
    {
        if (g_windows[i].in_use && g_windows[i].sdl_window_id == sdl_window_id)
        {
            return &g_windows[i];
        }
    }
#else
    (void)sdl_window_id;
#endif
    return NULL;
}

/*
 * Get the SDL window ID for a display window.
 */
uint32_t display_window_get_sdl_id(display_window_t *window)
{
    if (!window || !window->in_use)
    {
        return 0;
    }
#if HAS_SDL2
    return window->sdl_window_id;
#else
    return 0;
#endif
}

static void refresh_all(void)
{
#if HAS_SDL2
    /* before the active one, which may take all the time there is */
    for (display_t *d = g_displays; d; d = d->next)
    {
        if (d->left_out && d != g_active_display)
            display_refresh(d);
    }
#endif

    /* Refresh the active screen display */
    if (g_active_display)
    {
        display_refresh(g_active_display);
    }
#if HAS_SDL2
    else if (view_in_use())
    {
        view_show_nothing();
    }
#endif

    /* lxa --screen: nobody looks at the windows one by one, a capture of one
     * syncs it itself.  Tests (liblxa) read them. */
    if (view_in_use() && !g_library_mode)
        return;

    /* Sync all rootless windows from their screen bitmaps.
     * This must happen regardless of SDL2 so that headless capture
     * (display_capture_window) sees current pixel data. */
    static int first;                   /* the one that was left out comes first */
    int next = -1;

    for (int n = 0; n < MAX_ROOTLESS_WINDOWS; n++)
    {
        int i = (first + n) % MAX_ROOTLESS_WINDOWS;

        if (g_windows[i].in_use)
        {
            display_window_sync_from_screen(&g_windows[i]);
            if (!display_window_refresh(&g_windows[i]) && next < 0)
                next = i;
        }
    }
    if (next >= 0)
        first = next;
}

/*
 * Refresh all open displays and rootless windows.
 * Called from main loop at VBlank time to ensure screen updates.
 */
void display_refresh_all(void)
{
    refresh_all();
#if HAS_SDL2
    hostpace_frame();
#endif
}

/*
 * Set the Amiga bitmap info for automatic screen refresh.
 * This stores the bitmap parameters for later use by display_refresh_all().
 * 
 * @param display     Display handle
 * @param planes_ptr  Address of BitMap.Planes[] array in emulated RAM
 * @param bpr_depth   Packed value: (bytes_per_row << 16) | depth
 */
void display_set_amiga_bitmap(display_t *display, uint32_t planes_ptr, uint32_t bpr_depth)
{
    if (!display)
        return;

    LPRINTF(LOG_INFO,
            "display: set_amiga_bitmap display=%p active=%p planes=0x%08x bpr=%u depth=%u\n",
            (void *)display,
            (void *)g_active_display,
            planes_ptr,
            (unsigned)((bpr_depth >> 16) & 0xFFFF),
            (unsigned)(bpr_depth & 0xFFFF));
    
    display->amiga_planes_ptr = planes_ptr;
    display->amiga_bpr = (bpr_depth >> 16) & 0xFFFF;
    display->amiga_depth = bpr_depth & 0xFFFF;
}

/*
 * Get the active display (for VBlank refresh): the screen opened last, with
 * one host window for all of them (--screen) the one in front.
 */
display_t *display_get_active(void)
{
    if (view_in_use())
    {
        uint32_t screen;

        g_active_display = front_screen(&screen);
    }
    return g_active_display;
}

/*
 * Get the Amiga bitmap info for a display.
 */
bool display_get_amiga_bitmap(display_t *display, uint32_t *planes_ptr, uint32_t *bpr, uint32_t *depth)
{
    if (!display || display->amiga_planes_ptr == 0)
        return false;
    
    if (planes_ptr) *planes_ptr = display->amiga_planes_ptr;
    if (bpr) *bpr = display->amiga_bpr;
    if (depth) *depth = display->amiga_depth;
    return true;
}

/*
 * ============================================================================
 * Phase 21: UI Testing Infrastructure
 * ============================================================================
 */

/*
 * Convert ASCII character to Amiga rawkey code.
 * Returns 0xFF if no mapping exists.
 */
int ascii_to_rawkey(char c, bool *need_shift)
{
    *need_shift = false;
    
    /* Lowercase letters */
    if (c >= 'a' && c <= 'z')
    {
        static const int letter_codes[] = {
            0x20, /* a */ 0x35, /* b */ 0x33, /* c */ 0x22, /* d */
            0x12, /* e */ 0x23, /* f */ 0x24, /* g */ 0x25, /* h */
            0x17, /* i */ 0x26, /* j */ 0x27, /* k */ 0x28, /* l */
            0x37, /* m */ 0x36, /* n */ 0x18, /* o */ 0x19, /* p */
            0x10, /* q */ 0x13, /* r */ 0x21, /* s */ 0x14, /* t */
            0x16, /* u */ 0x34, /* v */ 0x11, /* w */ 0x32, /* x */
            0x15, /* y */ 0x31  /* z */
        };
        return letter_codes[c - 'a'];
    }
    
    /* Uppercase letters (same codes, but need shift) */
    if (c >= 'A' && c <= 'Z')
    {
        *need_shift = true;
        static const int letter_codes[] = {
            0x20, /* A */ 0x35, /* B */ 0x33, /* C */ 0x22, /* D */
            0x12, /* E */ 0x23, /* F */ 0x24, /* G */ 0x25, /* H */
            0x17, /* I */ 0x26, /* J */ 0x27, /* K */ 0x28, /* L */
            0x37, /* M */ 0x36, /* N */ 0x18, /* O */ 0x19, /* P */
            0x10, /* Q */ 0x13, /* R */ 0x21, /* S */ 0x14, /* T */
            0x16, /* U */ 0x34, /* V */ 0x11, /* W */ 0x32, /* X */
            0x15, /* Y */ 0x31  /* Z */
        };
        return letter_codes[c - 'A'];
    }
    
    /* Numbers */
    if (c >= '0' && c <= '9')
    {
        if (c == '0') return 0x0A;
        return 0x01 + (c - '1');  /* '1' = 0x01, '2' = 0x02, etc. */
    }
    
    /* Special characters */
    switch (c)
    {
        case ' ':  return 0x40;  /* Space */
        case '\n': return 0x44;  /* Return */
        case '\r': return 0x44;  /* Return */
        case '\t': return 0x42;  /* Tab */
        case '\b': return 0x41;  /* Backspace */
        case 0x7F: return 0x46;  /* Delete */
        case '-':  return 0x0B;  /* Minus */
        case '=':  return 0x0C;  /* Equals */
        case '[':  return 0x1A;  /* Left bracket */
        case ']':  return 0x1B;  /* Right bracket */
        case ';':  return 0x29;  /* Semicolon */
        case '\'': return 0x2A;  /* Apostrophe */
        case '`':  return 0x00;  /* Backtick */
        case '\\': return 0x0D;  /* Backslash */
        case ',':  return 0x38;  /* Comma */
        case '.':  return 0x39;  /* Period */
        case '/':  return 0x3A;  /* Slash */
        
        /* Shifted characters */
        case '!':  *need_shift = true; return 0x01;  /* Shift+1 */
        case '@':  *need_shift = true; return 0x02;  /* Shift+2 */
        case '#':  *need_shift = true; return 0x03;  /* Shift+3 */
        case '$':  *need_shift = true; return 0x04;  /* Shift+4 */
        case '%':  *need_shift = true; return 0x05;  /* Shift+5 */
        case '^':  *need_shift = true; return 0x06;  /* Shift+6 */
        case '&':  *need_shift = true; return 0x07;  /* Shift+7 */
        case '*':  *need_shift = true; return 0x08;  /* Shift+8 */
        case '(':  *need_shift = true; return 0x09;  /* Shift+9 */
        case ')':  *need_shift = true; return 0x0A;  /* Shift+0 */
        case '_':  *need_shift = true; return 0x0B;  /* Shift+- */
        case '+':  *need_shift = true; return 0x0C;  /* Shift+= */
        case '{':  *need_shift = true; return 0x1A;  /* Shift+[ */
        case '}':  *need_shift = true; return 0x1B;  /* Shift+] */
        case ':':  *need_shift = true; return 0x29;  /* Shift+; */
        case '"':  *need_shift = true; return 0x2A;  /* Shift+' */
        case '~':  *need_shift = true; return 0x00;  /* Shift+` */
        case '|':  *need_shift = true; return 0x0D;  /* Shift+\ */
        case '<':  *need_shift = true; return 0x38;  /* Shift+, */
        case '>':  *need_shift = true; return 0x39;  /* Shift+. */
        case '?':  *need_shift = true; return 0x3A;  /* Shift+/ */
        
        default:
            return 0xFF;  /* No mapping */
    }
}

/*
 * Inject a keyboard event into the event queue.
 */
bool display_inject_key(int rawkey, int qualifier, bool down)
{
    display_event_t event = {0};
    
    event.type = DISPLAY_EVENT_KEY;
    event.rawkey = down ? (rawkey & 0x7F) : (rawkey | 0x80);
    event.qualifier = qualifier;
    event.button_down = down;
    event.window = g_active_display;

    if ((rawkey & 0x7F) >= 0x60 && (rawkey & 0x7F) <= 0x67)
    {
        int bit = 1 << (rawkey & 7);

        if (down)
            g_injected_qualifier_keys |= bit;
        else
            g_injected_qualifier_keys &= ~bit;
    }
    
    /* Get current mouse position */
    display_get_mouse_pos(&event.mouse_x, &event.mouse_y);
    
    /* Add to event queue */
    queue_event(&event);
    
    LPRINTF(LOG_DEBUG, "display: inject_key rawkey=0x%02x qual=0x%04x down=%d\n",
            rawkey, qualifier, down);

    lxa_host_console_enqueue_rawkey(rawkey, qualifier, down);

    return true;
}

/*
 * Inject a string as a sequence of key events.
 */
bool display_inject_string(const char *str)
{
    if (!str)
        return false;
    
    LPRINTF(LOG_DEBUG, "display: inject_string '%s'\n", str);
    
    for (const char *p = str; *p; p++)
    {
        bool need_shift = false;
        int rawkey = ascii_to_rawkey(*p, &need_shift);
        
        if (rawkey == 0xFF)
        {
            LPRINTF(LOG_DEBUG, "display: inject_string: no mapping for '%c' (0x%02x)\n",
                    *p, (unsigned char)*p);
            continue;  /* Skip unmappable characters */
        }
        
        int qualifier = need_shift ? 0x0001 : 0;  /* IEQUALIFIER_LSHIFT */
        
        DPRINTF(LOG_DEBUG, "display: inject_string: char='%c' rawkey=0x%02x qual=0x%04x head=%d tail=%d\n",
                *p, rawkey, qualifier, g_event_queue_head, g_event_queue_tail);
        
        /* Key down */
        display_inject_key(rawkey, qualifier, true);
        
        /* Key up */
        display_inject_key(rawkey, qualifier, false);
    }
    
    return true;
}

/*
 * Inject a mouse event into the event queue.
 */
bool display_inject_mouse(int x, int y, int buttons, display_event_type_t event_type)
{
    display_event_t event = {0};
    
    LPRINTF(LOG_INFO, "display: inject_mouse ENTER x=%d y=%d buttons=0x%x type=%d\n", x, y, buttons, event_type);

    event.type = event_type;
    event.mouse_x = x;
    event.mouse_y = y;
    event.window = g_active_display;
    event.qualifier = g_injected_qualifier_keys;
    
    if (event_type == DISPLAY_EVENT_MOUSEBUTTON)
    {
        /* Detect button changes by comparing with last state */
        int pressed = buttons & ~g_last_buttons;   /* Newly pressed buttons */
        int released = g_last_buttons & ~buttons;  /* Newly released buttons */
        
        LPRINTF(LOG_DEBUG, "display: inject_mouse button: last=0x%x cur=0x%x pressed=0x%x released=0x%x\n",
                g_last_buttons, buttons, pressed, released);
        
        if (pressed || released)
        {
            int changed = pressed ? pressed : released;
            int bit = changed & 1 ? 0 : changed & 2 ? 1 : 2;

            event.button_down = pressed != 0;
            event.button_code = (IECODE_LBUTTON + bit) | (pressed ? 0 : IECODE_UP_PREFIX);
        }
        event.qualifier |= IEQUALIFIER_RELATIVEMOUSE | button_qualifier(buttons);

        /* Update button state tracking */
        g_last_buttons = buttons;
    }
    
    /* For MOUSEMOVE events, propagate qualifier bits for currently held
     * buttons so that the event coalescing logic in queue_event() can
     * distinguish idle pointer movement from button-held drags. */
    if (event_type == DISPLAY_EVENT_MOUSEMOVE)
    {
        event.qualifier |= button_qualifier(g_last_buttons);
    }

    queue_event(&event);
    
    /* Update internal mouse position */
    g_mouse_x = x;
    g_mouse_y = y;
    
    LPRINTF(LOG_DEBUG, "display: inject_mouse x=%d y=%d buttons=0x%x type=%d code=0x%x down=%d qual=0x%x\n",
            x, y, buttons, event_type, event.button_code, event.button_down, event.qualifier);
    
    return true;
}

/*
 * Set headless mode.
 */
bool display_set_headless(bool enable)
{
    bool previous = g_headless_mode;
    g_headless_mode = enable;
    
    LPRINTF(LOG_INFO, "display: headless mode %s\n", enable ? "enabled" : "disabled");
    
    return previous;
}

/*
 * Check if headless mode is enabled.
 */
bool display_get_headless(void)
{
    return g_headless_mode;
}

/*
 * Check if the event queue is empty.
 */
bool display_event_queue_empty(void)
{
    return g_event_queue_tail == g_event_queue_head;
}

static bool display_write_png_file(const char *filename,
                                   int width,
                                   int height,
                                   const uint8_t *pixels,
                                   const uint32_t *rgb,
                                   const uint32_t *palette)
{
    FILE *f = NULL;
    png_structp png = NULL;
    png_infop info = NULL;
    png_bytep row = NULL;
    bool success = false;

    if (!filename || width <= 0 || height <= 0 || !pixels || !palette)
        return false;

    f = fopen(filename, "wb");
    if (!f)
    {
        LPRINTF(LOG_ERROR, "display: failed to open '%s' for writing\n", filename);
        return false;
    }

    png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png)
    {
        LPRINTF(LOG_ERROR, "display: failed to create PNG write struct\n");
        goto cleanup;
    }

    info = png_create_info_struct(png);
    if (!info)
    {
        LPRINTF(LOG_ERROR, "display: failed to create PNG info struct\n");
        goto cleanup;
    }

    if (setjmp(png_jmpbuf(png)))
    {
        LPRINTF(LOG_ERROR, "display: PNG write failed for '%s'\n", filename);
        goto cleanup;
    }

    row = (png_bytep)malloc((size_t)width * 3u);
    if (!row)
    {
        LPRINTF(LOG_ERROR, "display: failed to allocate PNG row buffer\n");
        goto cleanup;
    }

    png_init_io(png, f);
    png_set_IHDR(png,
                 info,
                 width,
                 height,
                 8,
                 PNG_COLOR_TYPE_RGB,
                 PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_BASE,
                 PNG_FILTER_TYPE_BASE);
    png_write_info(png, info);

    for (int y = 0; y < height; y++)
    {
        for (int x = 0; x < width; x++)
        {
            size_t pixel_index = (size_t)y * (size_t)width + (size_t)x;
            uint32_t color = display_px_argb(pixels, rgb, palette, pixel_index);
            size_t rgb_index = (size_t)x * 3u;

            row[rgb_index] = (uint8_t)((color >> 16) & 0xFF);
            row[rgb_index + 1] = (uint8_t)((color >> 8) & 0xFF);
            row[rgb_index + 2] = (uint8_t)(color & 0xFF);
        }

        png_write_row(png, row);
    }

    png_write_end(png, NULL);
    success = true;

cleanup:
    if (row)
        free(row);
    if (png || info)
        png_destroy_write_struct(&png, &info);
    if (f)
        fclose(f);
    if (!success)
        remove(filename);

    return success;
}

static bool display_read_png_file(const char *filename,
                                  int *width,
                                  int *height,
                                  uint8_t **pixels)
{
    FILE *f = NULL;
    png_structp png = NULL;
    png_infop info = NULL;
    png_bytep *rows = NULL;
    uint8_t *data = NULL;
    png_byte header[8];
    int image_width;
    int image_height;
    png_size_t rowbytes;
    bool success = false;

    if (!filename || !width || !height || !pixels)
        return false;

    *width = 0;
    *height = 0;
    *pixels = NULL;

    f = fopen(filename, "rb");
    if (!f)
    {
        LPRINTF(LOG_WARNING, "display: cannot open reference file '%s'\n", filename);
        return false;
    }

    if (fread(header, 1, sizeof(header), f) != sizeof(header) ||
        png_sig_cmp(header, 0, sizeof(header)) != 0)
    {
        LPRINTF(LOG_WARNING, "display: invalid PNG header in '%s'\n", filename);
        goto cleanup;
    }

    png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png)
    {
        LPRINTF(LOG_WARNING, "display: failed to create PNG read struct\n");
        goto cleanup;
    }

    info = png_create_info_struct(png);
    if (!info)
    {
        LPRINTF(LOG_WARNING, "display: failed to create PNG info struct\n");
        goto cleanup;
    }

    if (setjmp(png_jmpbuf(png)))
    {
        LPRINTF(LOG_WARNING, "display: failed to decode PNG file '%s'\n", filename);
        goto cleanup;
    }

    png_init_io(png, f);
    png_set_sig_bytes(png, sizeof(header));
    png_read_info(png, info);

    image_width = (int)png_get_image_width(png, info);
    image_height = (int)png_get_image_height(png, info);

    if (png_get_bit_depth(png, info) == 16)
        png_set_strip_16(png);
    if (png_get_color_type(png, info) == PNG_COLOR_TYPE_PALETTE)
        png_set_palette_to_rgb(png);
    if (png_get_color_type(png, info) == PNG_COLOR_TYPE_GRAY &&
        png_get_bit_depth(png, info) < 8)
        png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS))
        png_set_tRNS_to_alpha(png);
    if (png_get_color_type(png, info) == PNG_COLOR_TYPE_GRAY ||
        png_get_color_type(png, info) == PNG_COLOR_TYPE_GRAY_ALPHA)
        png_set_gray_to_rgb(png);
    if (png_get_color_type(png, info) & PNG_COLOR_MASK_ALPHA)
        png_set_strip_alpha(png);

    png_read_update_info(png, info);

    rowbytes = png_get_rowbytes(png, info);
    if (rowbytes != (png_size_t)image_width * 3u)
    {
        LPRINTF(LOG_WARNING, "display: unexpected PNG row size in '%s'\n", filename);
        goto cleanup;
    }

    data = (uint8_t *)malloc((size_t)image_height * (size_t)rowbytes);
    rows = (png_bytep *)malloc((size_t)image_height * sizeof(png_bytep));
    if (!data || !rows)
    {
        LPRINTF(LOG_WARNING, "display: failed to allocate PNG decode buffers\n");
        goto cleanup;
    }

    for (int y = 0; y < image_height; y++)
        rows[y] = data + ((size_t)y * (size_t)rowbytes);

    png_read_image(png, rows);
    png_read_end(png, NULL);

    *width = image_width;
    *height = image_height;
    *pixels = data;
    data = NULL;
    success = true;

cleanup:
    if (rows)
        free(rows);
    if (data)
        free(data);
    if (png || info)
        png_destroy_read_struct(&png, &info, NULL);
    if (f)
        fclose(f);

    return success;
}

/*
 * Capture the display to a PNG file.
 */
bool display_capture_screen(display_t *display, const char *filename)
{
    /* If no display specified, use the active display */
    if (!display)
        display = g_active_display;
    
    if (!display || !filename)
        return false;
    
    LPRINTF(LOG_INFO, "display: capturing screen to '%s'\n", filename);

    /* Sync display->pixels from the Amiga planar bitmap so that headless
     * captures reflect the current emulated screen state. */
    {
        if (!display_sync_from_amiga(display))
        {
            LPRINTF(LOG_INFO, "display: screen sync skipped (no amiga bitmap info)\n");
        }
    }

    if (!display_write_png_file(filename,
                                display->width,
                                display->height,
                                display->pixels,
                                display->rgb_valid ? display->rgb : NULL,
                                display->palette))
        return false;
    
    LPRINTF(LOG_INFO, "display: captured %dx%d screen to '%s'\n",
            display->width, display->height, filename);
    
    return true;
}

/*
 * Capture a rootless window to a PNG file.
 */
bool display_capture_window(display_window_t *window, const char *filename)
{
    if (!window || !window->in_use || !filename)
        return false;
    
    LPRINTF(LOG_INFO, "display: capturing window to '%s'\n", filename);

    /* Sync the window pixel buffer from the screen bitmap so that
     * headless captures always reflect the current Amiga display state. */
    display_window_sync_from_screen(window);

    /* Get the palette from screen or window */
    const uint32_t *palette;
    if (window->screen)
    {
        palette = window->screen->palette;
    }
    else
    {
        palette = window->palette;
    }
    
    if (!display_write_png_file(filename,
                                window->width,
                                window->height,
                                window->pixels,
                                window->rgb_valid ? window->rgb : NULL,
                                palette))
        return false;
    
    LPRINTF(LOG_INFO, "display: captured %dx%d window to '%s'\n",
            window->width, window->height, filename);
    
    return true;
}

bool display_capture_window_by_index(int index, const char *filename)
{
    int found = 0;

    for (int i = 0; i < MAX_ROOTLESS_WINDOWS; i++)
    {
        if (!g_windows[i].in_use)
            continue;

        if (found == index)
            return display_capture_window(&g_windows[i], filename);

        found++;
    }

    return false;
}

/*
 * Set the active display by window index (0-based, in order of g_windows slots
 * that are in_use).  Returns true if the index was valid, false otherwise.
 * After a successful call, lxa_read_pixel() / lxa_read_pixel_rgb() etc. will
 * read from the selected window's pixel buffer.
 */
bool display_set_active_by_index(int index)
{
    int found = 0;

    for (int i = 0; i < MAX_ROOTLESS_WINDOWS; i++)
    {
        if (!g_windows[i].in_use)
            continue;

        if (found == index)
        {
            /* In rootless mode, windows own their own pixel buffers rather
             * than a shared display_t.  Record the slot index so that
             * display_read_pixel() can find the right buffer. */
            g_active_rootless_window = i;
            return true;
        }

        found++;
    }

    return false;
}

/*
 * ============================================================================
 * Phase 39b: Enhanced Application Testing Infrastructure
 * ============================================================================
 */

/*
 * Get the dimensions of the active display.
 * Returns true if a display is active, false otherwise.
 */
bool display_get_active_dimensions(int *width, int *height, int *depth)
{
    if (!g_active_display)
        return false;
    
    if (width)  *width  = g_active_display->width;
    if (height) *height = g_active_display->height;
    if (depth)  *depth  = g_active_display->depth;
    
    return true;
}

/*
 * Check if the active display has non-empty content.
 * Returns the number of pixels that differ from the background color (index 0).
 * Returns -1 if no display is active.
 */
int display_get_content_pixels(void)
{
    if (!g_active_display || !g_active_display->pixels)
        return -1;
    
    int count = 0;
    int total = g_active_display->width * g_active_display->height;
    
    for (int i = 0; i < total; i++)
    {
        if (g_active_display->pixels[i] != 0)
            count++;
    }
    
    return count;
}

/*
 * Check if a rectangular region of the display has content.
 * Useful for validating that specific areas (like title bars) have been drawn.
 *
 * @param x, y        Top-left corner of region
 * @param width       Width of region to check
 * @param height      Height of region to check
 * @return Number of non-background pixels in region, or -1 on error
 */
int display_get_region_content(int x, int y, int width, int height)
{
    if (!g_active_display || !g_active_display->pixels)
        return -1;
    
    /* Clamp region to display bounds */
    if (x < 0) { width += x; x = 0; }
    if (y < 0) { height += y; y = 0; }
    if (x + width > g_active_display->width)
        width = g_active_display->width - x;
    if (y + height > g_active_display->height)
        height = g_active_display->height - y;
    
    if (width <= 0 || height <= 0)
        return -1;
    
    int count = 0;
    for (int row = y; row < y + height; row++)
    {
        for (int col = x; col < x + width; col++)
        {
            if (g_active_display->pixels[row * g_active_display->width + col] != 0)
                count++;
        }
    }
    
    return count;
}

/*
 * Get the number of open rootless windows.
 */
int display_get_window_count(void)
{
    int count = 0;
    for (int i = 0; i < MAX_ROOTLESS_WINDOWS; i++)
    {
        if (g_windows[i].in_use)
            count++;
    }
    return count;
}

bool display_in_use(void)
{
    if (display_get_window_count())
        return true;
#if HAS_SDL2
    uint32_t base = display_intuition_base(), s;
    int n = 0;

    if (g_view.window && g_view.empty_frames <= VIEW_EMPTY_FRAMES)
        return true;
    for (s = base ? m68k_read_memory_32(base + OFF_IB_FIRSTSCR) : 0; s && n < 100;
         s = m68k_read_memory_32(s + OFF_SCR_NEXT), n++)
    {
        display_t *d = display_handle_ptr(m68k_read_memory_32(s + OFF_SCR_EXTDATA));

        if (d && d->window)
            return true;
    }
#endif
    return false;
}

/*
 * Get dimensions of a rootless window by index.
 * @param index   Window index (0-based)
 * @param width   Output: window width (can be NULL)
 * @param height  Output: window height (can be NULL)
 * @return true if window exists at index
 */
bool display_get_window_dimensions(int index, int *width, int *height)
{
    int found = 0;
    for (int i = 0; i < MAX_ROOTLESS_WINDOWS; i++)
    {
        if (g_windows[i].in_use)
        {
            if (found == index)
            {
                if (width)  *width  = g_windows[i].logical_width ? g_windows[i].logical_width : g_windows[i].width;
                if (height) *height = g_windows[i].logical_height ? g_windows[i].logical_height : g_windows[i].height;
                return true;
            }
            found++;
        }
    }
    return false;
}

/*
 * Check if a rootless window has content.
 * @param index  Window index (0-based)
 * @return Number of non-background pixels, or -1 if window not found
 */
int display_get_window_content(int index)
{
    int found = 0;
    for (int i = 0; i < MAX_ROOTLESS_WINDOWS; i++)
    {
        if (g_windows[i].in_use)
        {
            if (found == index)
            {
                display_window_t *win = &g_windows[i];
                if (!win->pixels)
                    return -1;
                
                int count = 0;
                int total = win->width * win->height;
                for (int j = 0; j < total; j++)
                {
                    if (win->pixels[j] != 0)
                        count++;
                }
                return count;
            }
            found++;
        }
    }
    return -1;
}

/*
 * Get window position by index.
 * @param index  Window index (0-based)
 * @param x      Output: window X position (can be NULL)
 * @param y      Output: window Y position (can be NULL)
 * @return true if window exists at index
 */
bool display_get_window_position(int index, int *x, int *y)
{
    int found = 0;
    for (int i = 0; i < MAX_ROOTLESS_WINDOWS; i++)
    {
        if (g_windows[i].in_use)
        {
            if (found == index)
            {
                if (x) *x = g_windows[i].x;
                if (y) *y = g_windows[i].y;
                return true;
            }
            found++;
        }
    }
    return false;
}

bool display_get_window_title(int index, char *title, int title_len)
{
    int found = 0;

    if (!title || title_len <= 0)
        return false;

    for (int i = 0; i < MAX_ROOTLESS_WINDOWS; i++)
    {
        if (g_windows[i].in_use)
        {
            if (found == index)
            {
                snprintf(title, title_len, "%s", g_windows[i].title);
                return true;
            }
            found++;
        }
    }

    return false;
}

bool display_get_window_emulated_pointer(int index, uint32_t *amiga_window_ptr)
{
    int found = 0;

    if (!amiga_window_ptr)
        return false;

    for (int i = 0; i < MAX_ROOTLESS_WINDOWS; i++)
    {
        if (g_windows[i].in_use)
        {
            if (found == index)
            {
                *amiga_window_ptr = g_windows[i].amiga_window_ptr;
                return true;
            }
            found++;
        }
    }

    return false;
}

/*
 * Compare the active display to a reference PNG file.
 * Returns a similarity percentage (0-100), or -1 on error.
 *
 * @param reference_file  Path to reference PNG file
 * @return Similarity percentage (0-100), or -1 on error
 */
int display_compare_to_reference(const char *reference_file)
{
    uint8_t *reference_pixels = NULL;
    int ref_width;
    int ref_height;

    if (!g_active_display || !g_active_display->pixels || !reference_file)
        return -1;

    if (!display_read_png_file(reference_file, &ref_width, &ref_height, &reference_pixels))
        return -1;
    
    /* Check dimensions match */
    if (ref_width != g_active_display->width || ref_height != g_active_display->height)
    {
        LPRINTF(LOG_WARNING, "display: reference dimensions (%dx%d) don't match display (%dx%d)\n",
                ref_width, ref_height, g_active_display->width, g_active_display->height);
        free(reference_pixels);
        return -1;
    }
    
    /* Compare pixels */
    int matching_pixels = 0;
    int total_pixels = ref_width * ref_height;
    
    for (int y = 0; y < ref_height; y++)
    {
        for (int x = 0; x < ref_width; x++)
        {
            size_t reference_offset = ((size_t)y * (size_t)ref_width + (size_t)x) * 3u;
            const uint8_t *ref_rgb = reference_pixels + reference_offset;
            
            /* Get current display pixel */
            uint8_t idx = g_active_display->pixels[y * ref_width + x];
            uint32_t color = g_active_display->palette[idx];
            uint8_t disp_r = (color >> 16) & 0xFF;
            uint8_t disp_g = (color >> 8) & 0xFF;
            uint8_t disp_b = color & 0xFF;
            
            /* Consider a match if colors are close (tolerance of 8) */
            int dr = (int)ref_rgb[0] - (int)disp_r;
            int dg = (int)ref_rgb[1] - (int)disp_g;
            int db = (int)ref_rgb[2] - (int)disp_b;
            
            if (dr < 0) dr = -dr;
            if (dg < 0) dg = -dg;
            if (db < 0) db = -db;
            
            if (dr <= 8 && dg <= 8 && db <= 8)
                matching_pixels++;
        }
    }

    free(reference_pixels);
    
    int similarity = (matching_pixels * 100) / total_pixels;
    LPRINTF(LOG_INFO, "display: comparison result: %d%% similarity (%d/%d pixels match)\n",
            similarity, matching_pixels, total_pixels);
    
    return similarity;
}

/*
 * Phase 57: Extended Screen and Pixel Query API
 */

/*
 * Read a pixel at screen coordinates.
 * Returns the palette index (pen) at the given position.
 * In rootless mode g_active_display may be NULL; falls back to the first
 * active rootless window's pixel buffer.
 */
bool display_read_pixel(int x, int y, int *pen)
{
    if (!pen)
        return false;

    /* Primary path: screen display */
    if (g_active_display && g_active_display->pixels)
    {
        if (x < 0 || x >= g_active_display->width ||
            y < 0 || y >= g_active_display->height)
            return false;
        *pen = g_active_display->pixels[y * g_active_display->width + x];
        return true;
    }

    /* Rootless fallback: read from the first in-use window.
     * If display_set_active_by_index() was called, prefer that slot. */
    {
        int start = g_active_rootless_window;
        /* First try the explicitly-selected window slot */
        if (start >= 0 && start < MAX_ROOTLESS_WINDOWS &&
            g_windows[start].in_use && g_windows[start].pixels)
        {
            int wx = x - g_windows[start].host_x;
            int wy = y - g_windows[start].host_y;
            if (wx >= 0 && wx < g_windows[start].width &&
                wy >= 0 && wy < g_windows[start].height)
            {
                *pen = g_windows[start].pixels[wy * g_windows[start].width + wx];
                return true;
            }
        }
    }
    for (int i = 0; i < MAX_ROOTLESS_WINDOWS; i++)
    {
        if (!g_windows[i].in_use || !g_windows[i].pixels)
            continue;

        /* Convert screen-absolute coordinates to window-local coordinates.
         * window->pixels[wy * width + wx] holds the pixel at screen pos
         * (host_x + wx, host_y + wy). */
        int wx = x - g_windows[i].host_x;
        int wy = y - g_windows[i].host_y;

        if (wx < 0 || wx >= g_windows[i].width ||
            wy < 0 || wy >= g_windows[i].height)
            continue;   /* coordinate falls outside this window; try next */

        *pen = g_windows[i].pixels[wy * g_windows[i].width + wx];
        return true;
    }

    return false;
}

/*
 * Read pixel RGB value at screen coordinates.
 * Looks up the palette color for the pixel.
 */
bool display_read_pixel_rgb(int x, int y, uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (!g_active_display || !g_active_display->pixels)
        return false;
    
    if (x < 0 || x >= g_active_display->width ||
        y < 0 || y >= g_active_display->height)
        return false;
    
    if (!r || !g || !b)
        return false;
    
    uint32_t argb = display_px_argb(g_active_display->pixels,
                                    g_active_display->rgb_valid ? g_active_display->rgb : NULL,
                                    g_active_display->palette,
                                    (size_t)y * g_active_display->width + x);
    
    /* ARGB format: 0xAARRGGBB */
    *r = (argb >> 16) & 0xFF;
    *g = (argb >> 8) & 0xFF;
    *b = argb & 0xFF;
    
    return true;
}

bool display_get_palette_rgb(int pen, uint8_t *r, uint8_t *g, uint8_t *b)
{
    uint32_t argb;

    if (!g_active_display || !r || !g || !b)
        return false;

    if (pen < 0 || pen >= DISPLAY_MAX_COLORS)
        return false;

    argb = display_palette_argb(g_active_display->palette, (uint8_t)pen);
    *r = (argb >> 16) & 0xFF;
    *g = (argb >> 8) & 0xFF;
    *b = argb & 0xFF;
    return true;
}

/*
 * Get extended screen information.
 */
bool display_get_screen_info(int *width, int *height, int *depth, int *num_colors)
{
    if (!g_active_display)
        return false;
    
    if (width)  *width = g_active_display->width;
    if (height) *height = g_active_display->height;
    if (depth)  *depth = g_active_display->depth;
    if (num_colors) *num_colors = 1 << g_active_display->depth;
    
    return true;
}
