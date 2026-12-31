/*
 * Probe (Phase 281): a simple refresh window is told to refresh whichever way
 * the window in front of it goes away.
 * rdd: original look (prints numbers of text and gadget pixels)
 * rdd: the look is in title=[1-9]\d*
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GfxBase;

static struct Window *below, *cover;

static void messages(const char *label)
{
    struct IntuiMessage *m;
    WORD n = 0;

    Delay(5);
    while ((m = (struct IntuiMessage *)GetMsg(below->UserPort))) {
        if (m->Class == IDCMP_REFRESHWINDOW)
            n++;
        ReplyMsg((struct Message *)m);
    }
    probe_s(label);
    ps_kv("refresh", n);
    ps_kv("flag", (below->WLayer->Flags & LAYERREFRESH) != 0);
    probe_ch('\n');
    BeginRefresh(below);
    EndRefresh(below, TRUE);
}

/* a gadget of the program: with a border and a text */
static WORD xy[] = { 0, 0, 40, 0, 40, 12, 0, 12, 0, 0 };
static struct Border gb = { 0, 0, 1, 0, JAM1, 5, xy, NULL };
static struct Gadget gad = { NULL, 100, 40, 41, 13, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_BOOLGADGET, (APTR)&gb };

static void open_cover(void)
{
    cover = OpenWindowTags(NULL, WA_Left, 60, WA_Top, 50, WA_Width, 100, WA_Height, 50, WA_Borderless, TRUE,
                           WA_MinWidth, 10, WA_MinHeight, 10, WA_MaxWidth, 300, WA_MaxHeight, 200, TAG_END);
    messages("covered");
}

/* the title bar of the lower window at the place that was covered */
static void border(const char *label)
{
    WORD y;

    Delay(5);
    probe_s(label);
    probe_ch(' ');
    for (y = below->TopEdge - 2; y < below->TopEdge + 14; y++)
        probe_ch('0' + ReadPixel(&below->WScreen->RastPort, 120, y));
    probe_ch(' ');
    for (y = below->LeftEdge; y < below->LeftEdge + 7; y++)
        probe_ch('0' + ReadPixel(&below->WScreen->RastPort, y, 100));
    probe_s(" gadget ");
    for (y = 38; y < 55; y++)
        probe_ch('0' + ReadPixel(&below->WScreen->RastPort, below->LeftEdge + 110, below->TopEdge + y));
    probe_ch('\n');
    BeginRefresh(below);
    EndRefresh(below, TRUE);
}

static void borders(void)
{
    border("border");
    cover = OpenWindowTags(NULL, WA_Left, 5, WA_Top, 20, WA_Width, 150, WA_Height, 100, WA_Borderless, TRUE, TAG_END);
    SetRast(cover->RPort, 3);
    border("covered");
    MoveWindow(cover, 300, 0);
    border("moved away");
    MoveWindow(cover, -300, 0);
    border("back");
    WindowToBack(cover);
    border("to back");
    WindowToFront(cover);
    border("to front");
    CloseWindow(cover);
    border("closed");
}

/* messages since the last call; the damage stays */
static void unrepaired(struct Window *b, const char *label)
{
    struct IntuiMessage *m;
    WORD n = 0, x, y;

    Delay(5);
    while ((m = (struct IntuiMessage *)GetMsg(b->UserPort))) {
        if (m->Class == IDCMP_REFRESHWINDOW)
            n++;
        ReplyMsg((struct Message *)m);
    }
    probe_s(label);
    ps_kv("refresh", n);
    ps_kv("bar", ReadPixel(&b->WScreen->RastPort, 100, b->TopEdge + 4));
    ps_kv("gadget", ReadPixel(&b->WScreen->RastPort, 80, 81));
    for (n = 0, x = 20; x < 90; x++)            /* close gadget, title and frame */
        for (y = b->TopEdge; y < b->TopEdge + 11; y++)
            n += ReadPixel(&b->WScreen->RastPort, x, y) != 0;
    ps_kv("title", n);
    probe_ch('\n');
}

/* the program does not repair its window: what is it told, what does Intuition
 * draw?  A dot in the title bar shows when the border is drawn again. */
static void lazy(BOOL gzz)
{
    static struct Border fb = { 0, 0, 1, 0, JAM1, 5, xy, NULL };
    static struct Gadget fg = { NULL, 56, 40, 41, 13, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_BOOLGADGET, (APTR)&fb };
    struct Window *b, *c, *d;
    struct RastPort *srp;
    WORD i;

    fg.NextGadget = NULL;
    fg.LeftEdge = gzz ? 52 : 56;
    fg.TopEdge = gzz ? 40 : 51;
    b = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 30, WA_Width, 200, WA_Height, 100, WA_Title, (ULONG)"Below", WA_CloseGadget, TRUE,
                       WA_SimpleRefresh, TRUE, WA_GimmeZeroZero, gzz, WA_IDCMP, IDCMP_REFRESHWINDOW,
                       WA_Gadgets, (ULONG)&fg, TAG_END);
    c = OpenWindowTags(NULL, WA_Left, 10, WA_Top, 20, WA_Width, 120, WA_Height, 80, WA_Borderless, TRUE, TAG_END);
    if (!b || !c)
        return;
    srp = &b->WScreen->RastPort;
    probe_s(gzz ? "gimmezerozero\n" : "plain\n");
    if (gzz) {
        ps_kv("border layer's window", b->BorderRPort->Layer->Window == b);
        ps_kv("inner layer's", b->WLayer->Window == b);
        probe_ch('\n');
    }
    unrepaired(b, "covered");
    MoveWindow(c, 5, 0);
    unrepaired(b, "one move");
    for (i = 0; i < 10; i++) {
        MoveWindow(c, 5, 0);
        Delay(5);
    }
    unrepaired(b, "ten moves");
    MoveWindow(c, 300, 0);
    unrepaired(b, "away");
    SetAPen(srp, 2);
    WritePixel(srp, 100, b->TopEdge + 4);
    WritePixel(srp, 80, 81);
    for (i = 0; i < 10; i++) {
        MoveWindow(c, 0, 3);
        Delay(5);
    }
    unrepaired(b, "ten moves elsewhere");
    d = OpenWindowTags(NULL, WA_Left, 300, WA_Top, 20, WA_Width, 50, WA_Height, 40, WA_Activate, FALSE, TAG_END);
    unrepaired(b, "a window opened elsewhere");
    WindowToBack(d);
    CloseWindow(d);
    unrepaired(b, "to back and closed");
    ChangeWindowBox(c, 320, 60, 90, 60);
    unrepaired(b, "box changed elsewhere");
    ChangeWindowBox(c, 10, 20, 120, 80);
    ChangeWindowBox(c, 330, 60, 90, 60);
    unrepaired(b, "same place covered and uncovered");
    BeginRefresh(b);
    EndRefresh(b, TRUE);
    /* only the inside */
    ChangeWindowBox(c, 60, 60, 50, 40);
    MoveWindow(c, 300, 0);
    unrepaired(b, "inside uncovered");
    BeginRefresh(b);
    EndRefresh(b, TRUE);
    /* only the title bar */
    ChangeWindowBox(c, 60, 20, 50, 15);
    WritePixel(srp, 80, 81);
    MoveWindow(c, 300, 0);
    unrepaired(b, "title bar uncovered");
    CloseWindow(c);
    CloseWindow(b);
}

int main(void)
{
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 37);
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    below = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 30, WA_Width, 200, WA_Height, 100, WA_Title, (ULONG)"B",
                           WA_SimpleRefresh, TRUE, WA_MinWidth, 50, WA_MinHeight, 40, WA_MaxWidth, 400, WA_MaxHeight, 200, WA_IDCMP, IDCMP_REFRESHWINDOW,
                           WA_Gadgets, (ULONG)&gad, TAG_END);
    if (!below)
        return 20;
    messages("opened");
    open_cover();
    CloseWindow(cover);
    messages("closed");
    open_cover();
    MoveWindow(cover, 30, 0);
    messages("moved");
    MoveWindow(cover, 200, 0);
    messages("moved away");
    ChangeWindowBox(cover, 60, 50, 100, 50);
    messages("back");
    SizeWindow(cover, -40, -10);
    messages("sized");
    SizeWindow(cover, 40, 10);
    messages("sized back");
    ChangeWindowBox(cover, 80, 60, 50, 30);
    messages("box changed");
    WindowToBack(cover);
    messages("to back");
    WindowToFront(cover);
    messages("to front");
    MoveWindowInFrontOf(below, cover);
    messages("in front of the cover");
    CloseWindow(cover);
    messages("closed behind");
    MoveWindow(below, 10, 5);
    messages("moved itself");
    SizeWindow(below, 40, 20);
    messages("sized itself");
    MoveWindow(below, 0, 10);
    messages("moved itself again");
    borders();
    CloseWindow(below);
    lazy(FALSE);
    lazy(TRUE);
    return 0;
}
