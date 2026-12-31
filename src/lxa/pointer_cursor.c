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

bool pointer_cursor_make(const lxa_pointer_t *p, double screen_x, double screen_y, pointer_cursor_t *c)
{
    double pw = p->pixel_width * screen_x, ph = p->pixel_height * screen_y;
    int x0 = p->width, y0 = p->height, x1 = -1, y1 = -1;
    double hot_x, hot_y, left, top;
    int from_x, from_y, to_x, to_y;

    memset(c, 0, sizeof(*c));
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
    {
        c->w = c->h = 1;
        c->pixels = calloc(1, sizeof(*c->pixels));
        return c->pixels != NULL;
    }

    /* The host's position may be anywhere in the Amiga's pixel: its middle is meant.  The
     * pointer keeps its place in relation to that, on whole pixels of the cursor. */
    hot_x = floor(whole(screen_x / 2));
    hot_y = floor(whole(screen_y / 2));
    left = round(p->left * screen_x);
    top = round(p->top * screen_y);

    /* the smallest cursor with all that is seen and the hot spot */
    from_x = (int)floor(whole(left + x0 * pw));
    from_y = (int)floor(whole(top + y0 * ph));
    to_x = (int)ceil(whole(left + (x1 + 1) * pw));
    to_y = (int)ceil(whole(top + (y1 + 1) * ph));
    from_x = from_x < (int)hot_x ? from_x : (int)hot_x;
    from_y = from_y < (int)hot_y ? from_y : (int)hot_y;
    to_x = to_x > (int)hot_x + 1 ? to_x : (int)hot_x + 1;
    to_y = to_y > (int)hot_y + 1 ? to_y : (int)hot_y + 1;
    c->w = to_x - from_x;
    c->h = to_y - from_y;
    c->hot_x = (int)hot_x - from_x;
    c->hot_y = (int)hot_y - from_y;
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
