#ifndef HAVE_POINTER_CURSOR_H
#define HAVE_POINTER_CURSOR_H

#include <stdbool.h>
#include <stdint.h>

#include "lxa_api.h"

/* an Amiga pointer as a cursor of the host: pixels 0xAARRGGBB, not premultiplied */
typedef struct
{
    int w, h;
    int hot_x, hot_y;           /* inside of it */
    uint32_t *pixels;           /* free() */
} pointer_cursor_t;

/* pixels in each direction: for the host, making a cursor takes 0.2 us for each */
#define POINTER_CURSOR_LARGEST  512
#define POINTER_CURSOR_SMALLEST 8

/*
 * An image that is too large is made smaller.  One that is not keeps its size, and what is
 * too far from the hot spot for the largest cursor is cut off.  A pointer without anything
 * to see becomes a transparent pixel.
 *
 * @param screen_x, screen_y  size of one pixel of the Amiga screen in those of the cursor
 * @param attempt  how often the host has refused this pointer: each time the picture and
 *                 the largest size are half as large
 * @return false: no memory, or no smaller one is left to try
 */
bool pointer_cursor_make(const lxa_pointer_t *pointer, double screen_x, double screen_y, int attempt,
                         pointer_cursor_t *cursor);

#endif
