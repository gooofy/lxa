/*
 * Probe (Phase 281): BeginRefresh() and EndRefresh() when no damage is
 * visible.  A second task sees with AttemptSemaphore() whether LayerInfo and
 * the layer are locked meanwhile, and free afterwards.  Every case ends in
 * bounded time, whatever stays locked: the windows are left alone then.
 */
#include <dos/dostags.h>
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <clib/layers_protos.h>
#include <graphics/clip.h>
#include <graphics/layers.h>
#include <graphics/regions.h>
#include <inline/dos.h>
#include <inline/layers.h>
#include "idump.h"

extern struct DosLibrary *DOSBase;
struct Library *IntuitionBase, *GfxBase, *LayersBase;

static struct Window *w;
static volatile BOOL done;
static volatile LONG li_free, layer_free, border_free;

static void looker(void)
{
    struct SignalSemaphore *li = &w->WScreen->LayerInfo.Lock, *l = &w->WLayer->Lock;

    if ((li_free = AttemptSemaphore(li) != 0))
        ReleaseSemaphore(li);
    if ((layer_free = AttemptSemaphore(l) != 0))
        ReleaseSemaphore(l);
    if (w->Flags & WFLG_GIMMEZEROZERO) {
        l = &w->BorderRPort->Layer->Lock;
        if ((border_free = AttemptSemaphore(l) != 0))
            ReleaseSemaphore(l);
    }
    Forbid();
    done = TRUE;
}

static BOOL look(const char *label)
{
    int i;

    done = FALSE;
    li_free = layer_free = border_free = -1;
    if (CreateNewProcTags(NP_Entry, (ULONG)looker, NP_StackSize, 8192, TAG_END))
        for (i = 0; i < 50 && !done; i++)
            Delay(1);
    probe_s(label);
    ps_kv("LayerInfo free", li_free);
    ps_kv("layer free", layer_free);
    if (w->Flags & WFLG_GIMMEZEROZERO)
        ps_kv("border layer free", border_free);
    ps_kv("LAYERUPDATING", (w->WLayer->Flags & LAYERUPDATING) != 0);
    ps_kv("LAYERREFRESH", (w->WLayer->Flags & LAYERREFRESH) != 0);
    ps_kv("WINDOWREFRESH", (w->Flags & WFLG_WINDOWREFRESH) != 0);
    ps_kv("damage", w->WLayer->DamageList && w->WLayer->DamageList->RegionRectangle);
    probe_ch('\n');
    return li_free == 1 && layer_free == 1 && border_free;
}

static struct Window *cover(WORD x, WORD width)
{
    struct Window *c = OpenWindowTags(NULL, WA_Left, x, WA_Top, 15, WA_Width, width, WA_Height, 90,
                                      TAG_END);
    Delay(5);
    return c;
}

static LONG pen(WORD x)
{
    return ReadPixel(w->RPort, x, 30);
}

enum { NONE, VISIBLE, CUT, HIDDEN };

static BOOL one(const char *name, int what, BOOL gzz, BOOL complete)
{
    struct Window *c = NULL;
    BOOL ok;

    P_SECTION(name);
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 60,
                       WA_SimpleRefresh, TRUE, WA_GimmeZeroZero, gzz, WA_NoCareRefresh, FALSE,
                       WA_MinWidth, 60, WA_MinHeight, 40, WA_MaxWidth, 300, WA_MaxHeight, 200, TAG_END);
    if (!w)
        return FALSE;
    Delay(5);
    SetAPen(w->RPort, 1);
    RectFill(w->RPort, 10, 20, 180, 45);
    if (what != NONE) {
        CloseWindow(cover(180, 60));
        Delay(5);
    }
    if (what == CUT) {
        SizeWindow(w, -80, 0);
        Delay(10);
    } else if (what == HIDDEN) {
        c = cover(180, 60);
    }
    look("before");
    BeginRefresh(w);
    look("refreshing");
    SetAPen(w->RPort, 2);
    RectFill(w->RPort, 10, 20, 180, 45);
    EndRefresh(w, complete);
    ok = look("after");
    if (ok && !complete) {
        BeginRefresh(w);
        look("again");
        EndRefresh(w, TRUE);
        ok = look("after");
    }
    if (!ok) {
        probe_s("locked for good\n");
        return FALSE;
    }
    ps_kv("pens", pen(20));
    if (what != CUT)
        ps_kv("", pen(170));
    probe_ch('\n');
    if (c) {
        CloseWindow(c);
        Delay(5);
        look("uncovered");
        BeginRefresh(w);
        EndRefresh(w, TRUE);
    }
    CloseWindow(w);
    return TRUE;
}

/* the ClipRects through which drawing reaches the window */
static LONG visible(struct Layer *l)
{
    struct ClipRect *cr;
    LONG n = 0;

    for (cr = l->ClipRect; cr; cr = cr->Next)
        if (!cr->obscured && cr->bounds.MinX <= l->bounds.MaxX && cr->bounds.MaxX >= l->bounds.MinX &&
            cr->bounds.MinY <= l->bounds.MaxY && cr->bounds.MaxY >= l->bounds.MinY &&
            cr->bounds.MinX <= cr->bounds.MaxX && cr->bounds.MinY <= cr->bounds.MaxY)
            n++;
    return n;
}

/* BeginUpdate() itself, in a layer without a window */
enum { L_CUT = 1, L_HIDDEN };

static BOOL update(const char *name, int what)
{
    struct Layer_Info *li = NewLayerInfo();
    struct BitMap *bm = AllocBitMap(320, 100, 1, BMF_CLEAR, NULL);
    struct Layer *l, *c;
    LONG r;
    BOOL free;

    P_SECTION(name);
    if (!li || !bm)
        return FALSE;
    l = CreateUpfrontLayer(li, bm, 0, 0, 199, 59, LAYERSIMPLE, NULL);
    DeleteLayer(0, CreateUpfrontLayer(li, bm, 160, 0, 219, 89, LAYERSIMPLE, NULL));
    if (what == L_CUT)
        SizeLayer(0, l, -80, 0);
    c = what == L_HIDDEN ? CreateUpfrontLayer(li, bm, 160, 0, 219, 89, LAYERSIMPLE, NULL) : NULL;
    r = BeginUpdate(l);
    ps_kv("result", r != 0);
    ps_kv("draws", visible(l) > 0);
    ps_kv("LAYERUPDATING", (l->Flags & LAYERUPDATING) != 0);
    ps_kv("nest", l->Lock.ss_NestCount);
    EndUpdate(l, TRUE);
    ps_kv("after: draws", visible(l) > 0);
    ps_kv("LAYERUPDATING", (l->Flags & LAYERUPDATING) != 0);
    ps_kv("damage", l->DamageList && l->DamageList->RegionRectangle);
    free = l->Lock.ss_NestCount == 0;
    probe_s(free ? " free\n" : " still locked\n");
    if (c)
        DeleteLayer(0, c);
    DeleteLayer(0, l);
    FreeBitMap(bm);
    DisposeLayerInfo(li);
    return free;
}

int main(void)
{
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 37);
    LayersBase = OpenLibrary((STRPTR)"layers.library", 37);
    if (!IntuitionBase || !GfxBase || !LayersBase)
        return 20;
    if (!one("no damage", NONE, FALSE, TRUE) ||
        !one("visible damage", VISIBLE, FALSE, TRUE) ||
        !one("visible damage, two passes", VISIBLE, FALSE, FALSE) ||
        !one("no damage, GimmeZeroZero", NONE, TRUE, TRUE) ||
        !one("visible damage, GimmeZeroZero", VISIBLE, TRUE, TRUE) ||
        !update("BeginUpdate, visible damage", 0) ||
        !update("BeginUpdate, damage cut off", L_CUT) ||
        !update("BeginUpdate, damage covered again", L_HIDDEN) ||
        !one("damage covered again", HIDDEN, FALSE, TRUE) ||
        !one("damage covered again, two passes", HIDDEN, FALSE, FALSE) ||
        !one("damage cut off", CUT, FALSE, TRUE) ||
        !one("damage cut off, two passes", CUT, FALSE, FALSE) ||
        !one("damage cut off, GimmeZeroZero", CUT, TRUE, TRUE))
        return 20;
    CloseLibrary(LayersBase);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
