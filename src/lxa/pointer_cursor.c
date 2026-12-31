#include "pointer_cursor.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The part of a pixel of the pointer, at `place` with the size `size`, that is in the
 * cursor's pixel n */
static double overlap(double place, double size, int n)
{
    double from = place > n ? place : n;
    double to = place + size < n + 1 ? place + size : n + 1;

    return to > from ? to - from : 0;
}

/* sizes that differ from a whole number only by the calculation */
static double whole(double v)
{
    return fabs(v - round(v)) < 1e-6 ? round(v) : v;
}

/* `v` as a whole number in this range; an offset may be anywhere */
static int within(double v, int from, int to)
{
    return v < from ? from : v > to ? to : (int)v;
}

static bool transparent(pointer_cursor_t *c)
{
    c->w = c->h = 1;
    c->pixels = calloc(1, sizeof(*c->pixels));
    return c->pixels != NULL;
}

bool pointer_cursor_make(const lxa_pointer_t *p, double screen_x, double screen_y, int attempt, pointer_cursor_t *c)
{
    int largest = attempt < 16 ? POINTER_CURSOR_LARGEST >> attempt : 0;
    int x0 = p->width, y0 = p->height, x1 = -1, y1 = -1;
    int from_x, from_y, to_x, to_y, hot_x, hot_y;
    double pw, ph, left, top, w, h;

    memset(c, 0, sizeof(*c));
    if (largest < POINTER_CURSOR_SMALLEST)
        return false;
    for (int y = 0; y < p->height; y++)
        for (int x = 0; x < p->width; x++)
            if (p->pixels[y * p->width + x])
            {
                x0 = x < x0 ? x : x0;
                x1 = x > x1 ? x : x1;
                y0 = y < y0 ? y : y0;
                y1 = y > y1 ? y : y1;
            }
    if (x1 < 0)
        return transparent(c);

    /* the scale: only an image that is itself too large gets a smaller one */
    screen_x = ldexp(screen_x, -attempt);
    screen_y = ldexp(screen_y, -attempt);
    w = (x1 + 1 - x0) * p->pixel_width * screen_x;
    h = (y1 + 1 - y0) * p->pixel_height * screen_y;
    if (w < h)
        w = h;
    if (whole(w) > largest)
    {
        /* (one less, because it may begin and end within a pixel) */
        screen_x *= (largest - 1) / w;
        screen_y *= (largest - 1) / w;
    }
    pw = p->pixel_width * screen_x;
    ph = p->pixel_height * screen_y;

    /* The host's position may be anywhere in the Amiga's pixel: its middle is meant.  The
     * pointer keeps its place in relation to that, on whole pixels of the cursor. */
    hot_x = (int)floor(whole(screen_x / 2));
    hot_y = (int)floor(whole(screen_y / 2));
    left = round(p->left * screen_x);
    top = round(p->top * screen_y);

    /* What is seen, as far as a cursor of the largest size with the hot spot in it can
     * show it.  Offsets have 16 bits: an image can be a hundred thousand pixels away. */
    from_x = within(floor(whole(left + x0 * pw)), hot_x + 1 - largest, hot_x + largest);
    from_y = within(floor(whole(top + y0 * ph)), hot_y + 1 - largest, hot_y + largest);
    to_x = within(ceil(whole(left + (x1 + 1) * pw)), hot_x + 1 - largest, hot_x + largest);
    to_y = within(ceil(whole(top + (y1 + 1) * ph)), hot_y + 1 - largest, hot_y + largest);
    if (from_x >= to_x || from_y >= to_y)
        return transparent(c);

    /* the smallest cursor with that and the hot spot */
    from_x = from_x < hot_x ? from_x : hot_x;
    from_y = from_y < hot_y ? from_y : hot_y;
    to_x = to_x > hot_x + 1 ? to_x : hot_x + 1;
    to_y = to_y > hot_y + 1 ? to_y : hot_y + 1;
    /* one that begins and ends within a pixel can be one larger */
    to_x = to_x < from_x + largest ? to_x : from_x + largest;
    to_y = to_y < from_y + largest ? to_y : from_y + largest;
    c->w = to_x - from_x;
    c->h = to_y - from_y;
    c->hot_x = hot_x - from_x;
    c->hot_y = hot_y - from_y;
    c->pixels = calloc((size_t)c->w * (size_t)c->h, sizeof(*c->pixels));
    if (!c->pixels)
        return false;

    for (int y = 0; y < c->h; y++)
        for (int x = 0; x < c->w; x++)
        {
            double alpha = 0, r = 0, g = 0, b = 0;
            int first_x = (int)floor((x + from_x - left) / pw), first_y = (int)floor((y + from_y - top) / ph);

            for (int sy = first_y < 0 ? 0 : first_y; sy < p->height && top + sy * ph < y + from_y + 1; sy++)
                for (int sx = first_x < 0 ? 0 : first_x; sx < p->width && left + sx * pw < x + from_x + 1; sx++)
                {
                    int pen = p->pixels[sy * p->width + sx];
                    double part;

                    if (!pen)
                        continue;
                    part = overlap(left + sx * pw, pw, x + from_x) * overlap(top + sy * ph, ph, y + from_y);
                    alpha += part;
                    r += part * (p->colors[pen] >> 16 & 255);
                    g += part * (p->colors[pen] >> 8 & 255);
                    b += part * (p->colors[pen] & 255);
                }
            if (alpha > 1.0 / 512)
                c->pixels[y * c->w + x] = (uint32_t)lround(fmin(alpha, 1) * 255) << 24 |
                                          (uint32_t)lround(r / alpha) << 16 | (uint32_t)lround(g / alpha) << 8 |
                                          (uint32_t)lround(b / alpha);
        }
    return true;
}
