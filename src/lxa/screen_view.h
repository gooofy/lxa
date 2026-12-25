#ifndef HAVE_SCREEN_VIEW_H
#define HAVE_SCREEN_VIEW_H

#include <stdbool.h>
#include <stdint.h>

/*
 * The Amiga screen in one host window (lxa --screen): sizes and coordinates.
 *
 * "picture": the screen in host pixels at scale 1, every Amiga pixel a whole
 * number of host pixels wide and high.
 */

typedef struct screen_view_rect_t
{
    int x, y, w, h;
} screen_view_rect_t;

/* How wide and high one pixel of a screen is shown at scale 1.
 * @param modes  ViewPort.Modes of the screen
 * @param rtg    the screen is on the graphics board: square pixels */
void screen_view_pixel_size(uint16_t modes, bool rtg, int *pixel_width, int *pixel_height);

/* The largest whole multiple of the picture that fits, at least 1. */
int screen_view_start_scale(int picture_width, int picture_height, int available_width, int available_height);

/* Where the picture is in a host window: as large as fits with its
 * proportions kept, centred. */
screen_view_rect_t screen_view_place(int picture_width, int picture_height, int window_width, int window_height);

/* How to draw at a size that is no whole multiple of the picture without
 * strokes of uneven width: enlarged this many times with sharp pixels, then
 * smoothly made as small as `place`.  0: it is a whole multiple. */
int screen_view_smooth_scale(int picture_width, int picture_height, const screen_view_rect_t *place);

/* The pixel of the screen shown at a host position; the nearest one for
 * positions outside the picture. */
void screen_view_to_screen(const screen_view_rect_t *place, int screen_width, int screen_height,
                           int host_x, int host_y, int *x, int *y);

#endif
