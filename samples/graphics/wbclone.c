/*
 * WBClone: a copy of the Workbench screen's picture, and what Intuition and the screen say
 * about it: its place among the screens, its mode, size and colors.
 *
 * Returns 10 if the copy differs, or if drawing into it changes the screen.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <graphics/rastport.h>
#include <graphics/view.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>

#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <clib/layers_protos.h>

#include "../check.h"

struct Library *GfxBase, *LayersBase;
struct IntuitionBase *IntuitionBase;

static void describe(struct Screen *screen)
{
    struct View *view = ViewAddress();
    struct ViewPort *port;
    struct Screen *s;
    ULONG lock = LockIBase(0);

    for (s = IntuitionBase->FirstScreen; s && s != screen; s = s->NextScreen)
        ;
    for (port = view->ViewPort; port && port != &screen->ViewPort; port = port->Next)
        ;
    UnlockIBase(lock);
    check_true("one of Intuition's screens", s != NULL);
    check_true("one of the view's ports", view == &IntuitionBase->ViewLord && port != NULL);
}

static void compare_colors(struct ViewPort *port, int count)
{
    ULONG exact[3];
    int i, same = 0;

    for (i = 0; i < count; i++)
    {
        ULONG rgb = GetRGB4(port->ColorMap, i);

        GetRGB32(port->ColorMap, i, 1, exact);
        printf("color %d: %03lx\n", i, (unsigned long)rgb);
        same += rgb == ((exact[0] >> 28) << 8 | (exact[1] >> 28) << 4 | exact[2] >> 28);
    }
    check("colors that GetRGB4() and GetRGB32() agree on", same, count);
}

/* how many points of every seventh row differ */
static LONG differences(struct RastPort *a, struct RastPort *b, WORD width, WORD height)
{
    LONG n = 0;
    WORD x, y;

    for (y = 0; y < height; y += 7)
        for (x = 0; x < width; x++)
            n += ReadPixel(a, x, y) != ReadPixel(b, x, y);
    return n;
}

static void copy(struct Screen *screen, struct BitMap *bitmap)
{
    struct RastPort from, to;
    WORD width = screen->Width, height = screen->Height;
    LONG empty, copied, changed;

    InitRastPort(&from);        /* the whole screen, whatever layers are on it */
    from.BitMap = screen->RastPort.BitMap;
    InitRastPort(&to);
    to.BitMap = bitmap;
    SetRast(&to, 0);
    empty = differences(&from, &to, width, height);

    /* Nobody draws meanwhile.  So nothing is printed here either: a console on this screen
     * would wait for its layer, and this program for the console. */
    LockLayers(&screen->LayerInfo);
    BltBitMap(from.BitMap, 0, 0, bitmap, 0, 0, width, height, 0xc0, 0xff, NULL);
    copied = differences(&from, &to, width, height);
    SetAPen(&to, 1);
    SetDrMd(&to, COMPLEMENT);
    RectFill(&to, 0, 0, width - 1, 6);
    changed = differences(&from, &to, width, height);
    UnlockLayers(&screen->LayerInfo);

    check_true("an empty bitmap is no copy", empty > width);
    check("points that differ", copied, 0);
    check("after a change of the top row", changed, width);
}

static void clone(struct Screen *screen)
{
    WORD width = screen->Width, height = screen->Height, depth = GetBitMapAttr(screen->RastPort.BitMap, BMA_DEPTH);
    struct BitMap bitmap;
    BOOL ok = TRUE;
    int i;

    printf("%dx%d, %d planes, mode %08lx\n", width, height, depth, (unsigned long)GetVPModeID(&screen->ViewPort));
    if (depth > 8)
    {
        printf("a struct BitMap has room for eight planes\n");
        g_rc = 20;
        return;
    }
    InitBitMap(&bitmap, depth, width, height);
    for (i = 0; i < depth; i++)
        ok = (bitmap.Planes[i] = AllocRaster(width, height)) != NULL && ok;
    if (ok)
        copy(screen, &bitmap);
    else
        g_rc = 20;
    WaitBlit();
    for (i = 0; i < depth; i++)
        if (bitmap.Planes[i])
            FreeRaster(bitmap.Planes[i], width, height);
    compare_colors(&screen->ViewPort, 1 << depth);
}

int main(void)
{
    struct Screen *screen = NULL;

    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    LayersBase = OpenLibrary((STRPTR)"layers.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    if (GfxBase && LayersBase && IntuitionBase)
        screen = LockPubScreen((STRPTR)"Workbench");
    if (screen)
    {
        describe(screen);
        clone(screen);
        UnlockPubScreen(NULL, screen);
    }
    else
        g_rc = 20;
    if (IntuitionBase)
        CloseLibrary((struct Library *)IntuitionBase);
    if (LayersBase)
        CloseLibrary(LayersBase);
    if (GfxBase)
        CloseLibrary(GfxBase);
    return g_rc;
}
