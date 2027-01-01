/*
 * SimpleImage: the picture of a key twice, in other colors, in a window that has only a thin
 * frame.  It closes after two seconds.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <intuition/intuition.h>

#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>

#include <stdio.h>

struct Library *IntuitionBase;

#define KEY_WIDTH  20
#define KEY_HEIGHT 7

/* one bitplane; each row has two words, of which the second is used for four pixels */
static UWORD __chip g_key[KEY_HEIGHT * 2] = {
    0x3c00, 0x0000,     /* ..####..............  */
    0x6600, 0x0000,     /* .##..##.............  */
    0xc3ff, 0xf000,     /* ##....##############  */
    0xc3ff, 0xf000,     /* ##....##############  */
    0x6600, 0xd000,     /* .##..##.........##.#  */
    0x3c00, 0xd000,     /* ..####..........##.#  */
    0x0000, 0xc000,     /* ................##..  */
};

static void draw_key(struct Window *win, WORD x, WORD y, UBYTE planes_from_picture, UBYTE planes_all_set)
{
    struct Image key = {
        .Width = KEY_WIDTH, .Height = KEY_HEIGHT, .Depth = 1, .ImageData = g_key,
        .PlanePick = planes_from_picture, .PlaneOnOff = planes_all_set
    };

    DrawImage(win->RPort, &key, x, y);
    printf("key at %d,%d\n", x, y);
}

int main(void)
{
    struct Window *win;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase)
        return 20;
    win = OpenWindowTags(NULL, WA_Left, 40, WA_Top, 30, WA_Width, 172, WA_Height, 84, WA_NoCareRefresh, TRUE, TAG_END);
    if (win)
    {
        printf("frame %d, %d, %d, %d\n", win->BorderLeft, win->BorderTop, win->BorderRight, win->BorderBottom);
        draw_key(win, 22, 14, 1, 0);        /* color 1, nothing around it changes */
        draw_key(win, 118, 57, 1, 2);       /* color 3 on color 2 */
        Delay(100);
        CloseWindow(win);
        printf("closed\n");
    }
    CloseLibrary(IntuitionBase);
    return win ? 0 : 20;
}
