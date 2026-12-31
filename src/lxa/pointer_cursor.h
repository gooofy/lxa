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

/*
 * @param screen_x, screen_y  size of one pixel of the Amiga screen in those of the cursor
 * @return false: no memory.  A pointer without anything to see becomes a transparent pixel.
 */
bool pointer_cursor_make(const lxa_pointer_t *pointer, double screen_x, double screen_y, pointer_cursor_t *cursor);

#endif
