/*
 * Probe: DrawEllipse() with the largest radii there are, and with negative ones,
 * in a window: does it come to an end, and which pixels does it leave?
 * (With 32767, and 20 with -32768, it does not on AmigaOS 3.1: test
 * EllipseEnds.  With -20 and 10 it runs through all 65536 rows.)
 */
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <inline/dos.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include <inline/intuition.h>
#include "../probe.h"
#include <stdio.h>

extern struct ExecBase *SysBase;
struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static struct Window *g_w;
static WORD g_a, g_b;
static volatile BOOL g_done;

static void draw(void)
{
    DrawEllipse(g_w->RPort, 100, 50, g_a, g_b);
    Forbid();
    g_done = TRUE;
}

static BOOL one(WORD a, WORD b)
{
    WORD x, y, n = 0, x0 = 999, x1 = -1, y0 = 999, y1 = -1, t;

    SetRast(g_w->RPort, 0);
    g_a = a;
    g_b = b;
    g_done = FALSE;
    CreateNewProcTags(NP_Entry, (ULONG)draw, NP_StackSize, 8192, NP_Priority, -1, TAG_END);
    for (t = 0; t < 1500 && !g_done; t++)
        Delay(1);
    printf("%d,%d: ", a, b);
    if (!g_done) {
        printf("no end\n");
        return FALSE;
    }
    for (y = 0; y < 100; y++)
        for (x = 0; x < 200; x++)
            if (ReadPixel(g_w->RPort, x, y)) {
                n++;
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
    printf("%d pixels, %d,%d to %d,%d\n", n, x0, y0, x1, y1);
    return TRUE;
}

int main(void)
{
    static const WORD radii[][2] = {
        { 0, 0 }, { 20, 0 }, { 0, 20 }, { 20, -10 }, { -20, 0 }, { 0, -20 }, { 1000, 20 }, { 300, 0 }, { 20, 1000 },
        { 32766, 0 }, { 0, 32766 }, { -32768, 0 }, { 0, -32768 }
    };
    WORD i;

    setvbuf(stdout, NULL, _IONBF, 0);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    g_w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 100, WA_Borderless, TRUE, TAG_END);
    if (!g_w)
        return 20;
    SetAPen(g_w->RPort, 1);
    for (i = 0; i < (WORD)(sizeof(radii) / sizeof(radii[0])); i++)
        if (!one(radii[i][0], radii[i][1]))
            return 5;           /* the window is still drawn in */
    CloseWindow(g_w);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
