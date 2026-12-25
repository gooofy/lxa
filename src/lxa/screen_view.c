#include "screen_view.h"

/* graphics/view.h */
#define VIEW_LACE       0x0004
#define VIEW_SUPERHIRES 0x0020
#define VIEW_HIRES      0x8000

void screen_view_pixel_size(uint16_t modes, bool rtg, int *pixel_width, int *pixel_height)
{
    *pixel_width = 1;
    *pixel_height = 1;
    if (rtg)
        return;

    /* a line of the display is as high as two hires pixels are wide,
     * interlaced as one */
    *pixel_height = modes & VIEW_LACE ? 1 : 2;
    if (modes & VIEW_SUPERHIRES)
        *pixel_height *= 2;     /* half a hires pixel is the unit */
    else if (!(modes & VIEW_HIRES))
        *pixel_width = 2;
}

int screen_view_start_scale(int picture_width, int picture_height, int available_width, int available_height)
{
    int across = available_width / picture_width;
    int down = available_height / picture_height;
    int scale = across < down ? across : down;

    return scale < 1 ? 1 : scale;
}

screen_view_rect_t screen_view_place(int picture_width, int picture_height, int window_width, int window_height)
{
    screen_view_rect_t r = {0, 0, window_width, window_height};

    if ((int64_t)window_width * picture_height <= (int64_t)window_height * picture_width)
        r.h = (int)(((int64_t)window_width * picture_height + picture_width / 2) / picture_width);
    else
        r.w = (int)(((int64_t)window_height * picture_width + picture_height / 2) / picture_height);
    if (r.w < 1)
        r.w = 1;
    if (r.h < 1)
        r.h = 1;
    r.x = (window_width - r.w) / 2;
    r.y = (window_height - r.h) / 2;
    return r;
}

int screen_view_smooth_scale(int picture_width, int picture_height, const screen_view_rect_t *place)
{
    int across = (place->w + picture_width - 1) / picture_width;
    int down = (place->h + picture_height - 1) / picture_height;
    int scale = across > down ? across : down;

    if (place->w == scale * picture_width && place->h == scale * picture_height)
        return 0;
    return scale;
}

/* the source pixel drawn at `pos` of `shown` host pixels: the renderer
 * samples at the centre of the host pixel */
static int source_pixel(int pos, int shown, int size)
{
    if (pos < 0)
        pos = 0;
    if (pos >= shown)
        pos = shown - 1;
    return (int)((2 * (int64_t)pos + 1) * size / (2 * (int64_t)shown));
}

void screen_view_to_screen(const screen_view_rect_t *place, int screen_width, int screen_height,
                           int host_x, int host_y, int *x, int *y)
{
    *x = source_pixel(host_x - place->x, place->w, screen_width);
    *y = source_pixel(host_y - place->y, place->h, screen_height);
}
