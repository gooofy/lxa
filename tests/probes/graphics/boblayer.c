/*
 * Probe: Bobs in the RastPort of a window: their place, what the window's edge
 * and a window in front of it cut off, and the background a SAVEBACK Bob puts
 * back.  Final Writer's pop-up menus are Bobs.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/gels.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "probe.h"

struct GfxBase *GfxBase = NULL;
struct IntuitionBase *IntuitionBase = NULL;

static struct Screen *g_s;
static UWORD *g_chip;

#define ROWS 8

/* the pens of the screen, every row that differs from the one above */
static void show(const char *name)
{
    static UBYTE last[130], row[130];
    WORD x, y, n = 0;

    WaitBlit();
    probe_s(name);
    probe_ch('\n');
    last[0] = 0;
    for (y = 20; y <= 75; y++)
    {
        for (x = 0; x < 120; x++)
            row[x] = '0' + ReadPixel(&g_s->RastPort, x, y);
        row[x] = '\n';
        row[x + 1] = 0;
        if (y > 20 && !strcmp((char *)row, (char *)last))
        {
            n++;
            continue;
        }
        if (n)
        {
            probe_s("   +");
            probe_dec(n);
            probe_ch('\n');
        }
        n = 0;
        probe_s((char *)row);
        strcpy((char *)last, (char *)row);
    }
}

static void bob(WORD flags, ULONG refresh)
{
    static struct VSprite head, tail, vs;
    static struct GelsInfo gi;
    static struct Bob b;
    static WORD next_line[8];
    static WORD *last_color[8];
    static struct collTable coll;
    struct RastPort rp;
    struct Window *w, *front;
    UWORD i;

    probe_s("--- flags ");
    probe_hex(flags, 4);
    probe_s(refresh == WFLG_SIMPLE_REFRESH ? " simple\n" : " smart\n");
    w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 11, WA_Top, 21, WA_Width, 60, WA_Height, 40,
                       WA_Flags, refresh | WFLG_NOCAREREFRESH, TAG_END);
    SetAPen(w->RPort, 3);
    for (i = 0; i < 60; i += 4)
        RectFill(w->RPort, i, 0, i, 39);
    rp = *w->RPort;
    memset(&gi, 0, sizeof(gi));
    memset(&vs, 0, sizeof(vs));
    memset(&b, 0, sizeof(b));
    gi.nextLine = next_line;
    gi.lastColor = last_color;
    gi.collHandler = &coll;
    gi.sprRsrvd = 0;
    InitGels(&head, &tail, &gi);
    gi.nextLine = next_line;
    gi.lastColor = last_color;
    gi.collHandler = &coll;
    rp.GelsInfo = &gi;
    vs.Width = 2;
    vs.Height = ROWS;
    vs.Depth = 2;
    vs.Flags = flags;
    vs.PlanePick = 3;
    vs.ImageData = (WORD *)g_chip;
    vs.CollMask = (WORD *)(g_chip + 4 * ROWS);
    vs.BorderLine = (WORD *)(g_chip + 6 * ROWS);
    vs.X = 5;
    vs.Y = 6;
    vs.VSBob = &b;
    b.BobVSprite = &vs;
    b.ImageShadow = vs.CollMask;
    b.SaveBuffer = (WORD *)(g_chip + 7 * ROWS);
    InitMasks(&vs);
    AddBob(&b, &rp);
    SortGList(&rp);
    DrawGList(&rp, &g_s->ViewPort);
    show("drawn");
    vs.X = 45;
    vs.Y = 35;
    SortGList(&rp);
    DrawGList(&rp, &g_s->ViewPort);
    show("over the edge");
    vs.X = -7;
    vs.Y = -3;
    SortGList(&rp);
    DrawGList(&rp, &g_s->ViewPort);
    show("over the other edge");
    vs.X = 20;
    vs.Y = 10;
    front = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 41, WA_Top, 25, WA_Width, 50, WA_Height, 10,
                           WA_Borderless, TRUE, WA_SmartRefresh, TRUE, TAG_END);
    SortGList(&rp);
    DrawGList(&rp, &g_s->ViewPort);
    show("behind a window");
    CloseWindow(front);
    show("the window is gone");
    front = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 41, WA_Top, 25, WA_Width, 50, WA_Height, 10,
                           WA_Borderless, TRUE, WA_SmartRefresh, TRUE, TAG_END);
    RemIBob(&b, &rp, &g_s->ViewPort);
    show("removed behind a window");
    CloseWindow(front);
    show("the window is gone");
    CloseWindow(w);
}

int main(void)
{
    UWORD i;

    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    g_s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 100, SA_Depth, 2, SA_Quiet, TRUE, TAG_END);
    g_chip = AllocMem(4096, MEMF_CHIP | MEMF_CLEAR);
    for (i = 0; i < ROWS; i++)
    {
        g_chip[2 * i] = 0xff80 >> (i / 4);
        g_chip[2 * i + 1] = 0x00ff;
        g_chip[2 * ROWS + 2 * i] = 0xfc3f;
        g_chip[2 * ROWS + 2 * i + 1] = i < 4 ? 0x0f0f : 0xf0f1;
    }
    bob(SAVEBACK | OVERLAY, WFLG_SMART_REFRESH);
    bob(SAVEBACK, WFLG_SMART_REFRESH);
    bob(OVERLAY, WFLG_SMART_REFRESH);
    bob(SAVEBACK | OVERLAY, WFLG_SIMPLE_REFRESH);
    FreeMem(g_chip, 4096);
    CloseScreen(g_s);
    CloseLibrary((struct Library *)IntuitionBase);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
