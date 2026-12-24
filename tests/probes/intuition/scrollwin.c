/*
 * Probe (Phase 281): ScrollWindowRaster(), ScrollRaster() and
 * ScrollRasterBF() in a partly covered window: the damage, and whether
 * Intuition sends IDCMP_REFRESHWINDOW for it; also with damage the program
 * has not repaired yet.
 */
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <graphics/gfxmacros.h>
#include <graphics/layers.h>
#include <graphics/regions.h>
#include "idump.h"

struct Library *IntuitionBase, *GfxBase;
static struct Window *w;

static int drain(void)
{
    struct IntuiMessage *m;
    int n = 0;

    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        if (m->Class == IDCMP_REFRESHWINDOW)
            n++;
        ReplyMsg((struct Message *)m);
    }
    return n;
}

static void column(const char *label, WORD x)
{
    WORD y;

    probe_s(label);
    probe_ch('=');
    for (y = 12; y < 78; y += 3)
        probe_dec(ReadPixel(w->RPort, x, y));
    probe_ch(' ');
}

static struct Window *cover(WORD y)
{
    struct Window *c = OpenWindowTags(NULL, WA_Left, 60, WA_Top, y, WA_Width, 60, WA_Height, 20, TAG_END);

    Delay(5);
    return c;
}

static void one(const char *name, int call, BOOL damaged, ULONG refresh)
{
    struct Window *c, *d;
    struct Region *r;
    struct RegionRectangle *rr;
    struct Rectangle b;
    int i;

    P_SECTION(name);
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 80, refresh, TRUE,
                       WA_Borderless, TRUE, WA_IDCMP, IDCMP_REFRESHWINDOW, TAG_END);
    if (!w)
        return;
    c = cover(65);
    d = damaged ? cover(35) : NULL;
    for (i = 0; i < 20; i++) {
        SetAPen(w->RPort, 1 + i % 3);
        RectFill(w->RPort, 0, i * 4, 199, i * 4 + 3);
    }
    if (d)
        CloseWindow(d);
    Delay(5);
    ps_kv("messages before", drain());
    SetBPen(w->RPort, 3);
    if (call == 0)
        ScrollWindowRaster(w, 0, 10, 0, 0, 199, 79);
    else if (call == 1)
        ScrollRaster(w->RPort, 0, 10, 0, 0, 199, 79);
    else
        ScrollRasterBF(w->RPort, 0, 10, 0, 0, 199, 79);
    r = w->WLayer->DamageList;
    b.MinX = b.MinY = 32767;
    b.MaxX = b.MaxY = -1;
    for (rr = r->RegionRectangle; rr; rr = rr->Next) {
        if (r->bounds.MinX + rr->bounds.MinX < b.MinX) b.MinX = r->bounds.MinX + rr->bounds.MinX;
        if (r->bounds.MinY + rr->bounds.MinY < b.MinY) b.MinY = r->bounds.MinY + rr->bounds.MinY;
        if (r->bounds.MinX + rr->bounds.MaxX > b.MaxX) b.MaxX = r->bounds.MinX + rr->bounds.MaxX;
        if (r->bounds.MinY + rr->bounds.MaxY > b.MaxY) b.MaxY = r->bounds.MinY + rr->bounds.MaxY;
    }
    Delay(5);
    ps_kv("messages after", drain());
    ps_kv("LAYERREFRESH", (w->WLayer->Flags & LAYERREFRESH) != 0);
    ps_kv("damage", r->RegionRectangle != NULL);
    if (r->RegionRectangle)
        ps_box(b.MinX, b.MinY, b.MaxX - b.MinX + 1, b.MaxY - b.MinY + 1);
    probe_ch(' ');
    column("beside", 10);
    column("under", 50);
    BeginRefresh(w);
    SetAPen(w->RPort, 0);
    RectFill(w->RPort, 0, 0, 199, 79);
    EndRefresh(w, TRUE);
    column("refreshed", 50);
    probe_ch('\n');
    CloseWindow(c);
    CloseWindow(w);
}

int main(void)
{
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    if (!IntuitionBase || !GfxBase)
        return 20;
    one("ScrollWindowRaster, simple refresh", 0, FALSE, WA_SimpleRefresh);
    one("ScrollRaster, simple refresh", 1, FALSE, WA_SimpleRefresh);
    one("ScrollRasterBF, simple refresh", 2, FALSE, WA_SimpleRefresh);
    one("ScrollWindowRaster, simple refresh, damaged", 0, TRUE, WA_SimpleRefresh);
    one("ScrollRaster, simple refresh, damaged", 1, TRUE, WA_SimpleRefresh);
    one("ScrollRasterBF, simple refresh, damaged", 2, TRUE, WA_SimpleRefresh);
    one("ScrollWindowRaster, smart refresh", 0, FALSE, WA_SmartRefresh);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
