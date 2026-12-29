/*
 * Probe: the frame of a dragged window on a screen of a graphics board: which
 * pixels differ from the screen before (rdd: profile rtg), 8 and 16 bits.
 */
#include "../intuition/menusess.h"
#include <graphics/gfxmacros.h>
#include <intuition/screens.h>

#define W 220
#define H 90

static UWORD g_before[W * H], g_now[W * H];
static BOOL g_words;            /* two bytes a pixel */

/* the mouse pointer is in the picture with 16 bits; no frame is there */
static BOOL pointer(WORD x, WORD y)
{
    return (x >= 60 && x < 76 && y >= 23 && y < 39) || (x >= 110 && x < 126 && y >= 43 && y < 59);
}

static void grab(UWORD *to)
{
    struct BitMap *bm = g_s->RastPort.BitMap;
    WORD x, y;

    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++)
            *to++ = pointer(x, y) ? 0 : g_words ? *(UWORD *)(bm->Planes[0] + (LONG)y * bm->BytesPerRow + x * 2)
                                    : (UWORD)ReadPixel(&g_s->RastPort, x, y);
}

static void changes(const char *what)
{
    WORD x, y, x0 = 0, runs;
    LONG n = 0;
    UWORD d, last = 0;

    grab(g_now);
    printf("%s\n", what);
    for (y = 0; y < H; y++) {
        for (x = 0, runs = 0; x < W; x++) {
            d = g_before[y * W + x] ^ g_now[y * W + x];
            if (d)
                n++;
            if (d != last && (y % 10) == 0) {
                if (last)
                    printf(" %d-%d:%02x", x0, x - 1, last);
                else if (!runs++)
                    printf("  row %d:", y);
                x0 = x;
            }
            last = d;
        }
        if (runs)
            printf("\n");
        last = 0;
    }
    printf("  %ld pixels\n", n);
}

static void one(WORD depth, ULONG id)
{
    WORD x;

    printf("%d bits\n", depth);
    g_words = depth == 16;
    g_s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 480, SA_Depth, depth, SA_DisplayID, id, TAG_END);
    if (!g_s) {
        printf("no screen\n");
        return;
    }
    for (x = 0; x < W; x += 4) {
        SetAPen(&g_s->RastPort, x);
        RectFill(&g_s->RastPort, x, 20, x + 3, H - 1);
    }
    g_a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 20, WA_Top, 20, WA_Width, 100, WA_Height, 40,
                         WA_Activate, TRUE, WA_DragBar, TRUE, WA_IDCMP, IDCMP_MOUSEBUTTONS, TAG_END);
    move(60, 23, 0);
    finish_events();
    Delay(5);
    grab(g_before);
    button(IECODE_LBUTTON);
    move(110, 43, IEQUALIFIER_LEFTBUTTON);
    changes("moved by 50,20");
    down();
    changes("the menu button");
    up();
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    printf("input goes on %d\n", finish_events());
    CloseWindow(g_a);
    CloseScreen(g_s);
}

int main(void)
{
    if (!setup())
        return 20;
    CloseWindow(g_a);
    CloseWindow(g_b);
    CloseScreen(g_s);
    one(8, 0x50031000);
    one(16, 0x50031100);
    CloseDevice((struct IORequest *)g_req[0]);
    return 0;
}
