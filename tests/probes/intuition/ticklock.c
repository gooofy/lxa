/*
 * Probe: input.device's timer events and IntuiTicks while a program has one of
 * Intuition's locks.  A line: the lock is taken two frames after a timer event
 * and kept for 15 frames; "while locked" are the timer events that came, and
 * the ticks that the active window got from them, until the lock was given back;
 * then the line of tickprobe.h, which tells from when the 6 frames to the next
 * event count.
 *
 * In the second part the lock is that of a layer, which stops no timer event, and
 * another task calls Intuition and has to wait for it.  What the call has locked
 * itself meanwhile may stop them.  OpenWindow() is not in here: on 3.1 it stops them,
 * too, but only from about 50 ms after the call on, and on lxa not while it waits for
 * the layer.
 */
#include <graphics/layers.h>
#include <clib/layers_protos.h>
#include <inline/layers.h>
#include "tickprobe.h"

struct Library *LayersBase;

enum { NONE, LAYERINFO, ALL_LAYERS, ACTIVE_LAYER, OTHER_LAYER, BAR_LAYER, OTHER_SCREEN, IBASE };

static struct Screen *other;

static void take(WORD what, BOOL on)
{
    static ULONG ibase;
    struct Layer_Info *li = &(what == OTHER_SCREEN ? other : w->WScreen)->LayerInfo;
    struct Layer *layer = what == ACTIVE_LAYER ? w->WLayer : what == OTHER_LAYER ? b->WLayer : w->WScreen->BarLayer;

    switch (what) {
    case LAYERINFO:
    case OTHER_SCREEN:
        if (on)
            LockLayerInfo(li);
        else
            UnlockLayerInfo(li);
        break;
    case ALL_LAYERS:
        if (on)
            LockLayers(li);
        else
            UnlockLayers(li);
        break;
    case ACTIVE_LAYER:
    case OTHER_LAYER:
    case BAR_LAYER:
        if (on)
            LockLayer(0, layer);
        else
            UnlockLayer(layer);
        break;
    case IBASE:
        if (on)
            ibase = LockIBase(0);
        else
            UnlockIBase(ibase);
    }
}

/* until the middle of the 17th frame after the event that the line began with: at the
 * edge of a frame it is chance from which one the next event counts */
static void hold_on(void)
{
    LONG start = (LONG)(ev[0].time.tv_secs % 10000) * 1000 + (LONG)ev[0].time.tv_micro / 1000;

    pass(14, 0);
    while (now() - start < 17 * 20 + 8)
        ;
}

static void line(const char *label, WORD what)
{
    WORD i, events, ticks = 0;

    begin();
    take(what, TRUE);
    hold_on();
    events = nev - 1;
    for (i = 1; i < nev; i++)
        ticks += ev[i].a;
    take(what, FALSE);
    pass(20, 0);
    probe_s(label);
    probe_s(", while locked ");
    probe_dec(events);
    probe_ch('/');
    probe_dec(ticks);
    show("", 4);
}

/* -- calls of another task that wait for the layer of window b -- */

static struct Window *c;
static struct Gadget extra;
static void (*call)(void);
static volatile BOOL called;

static struct Window *open_c(void)
{
    return OpenWindowTags(NULL, WA_Left, 20, WA_Top, 30, WA_Width, 200, WA_Height, 80, WA_DragBar, TRUE,
                          WA_DepthGadget, TRUE, WA_SizeGadget, TRUE, WA_MinWidth, 50, WA_MinHeight, 40,
                          WA_MaxWidth, 300, WA_MaxHeight, 150, WA_Activate, FALSE, TAG_END);
}

static void c_close(void) { CloseWindow(c); c = NULL; }
static void c_move(void) { MoveWindow(c, 5, 3); }
static void c_size(void) { SizeWindow(c, 10, 5); }
static void c_back(void) { WindowToBack(c); }
static void c_infront(void) { MoveWindowInFrontOf(c, b); }
static void c_front(void) { WindowToFront(c); }
static void c_box(void) { ChangeWindowBox(c, 20, 30, 190, 70); }
static void c_titles(void) { SetWindowTitles(b, (STRPTR)"Other", (STRPTR)-1); }
static void c_gadget(void) { RefreshGList(&extra, b, NULL, 1); }
static void c_text(void) { Move(b->RPort, 20, 40); Text(b->RPort, (STRPTR)"Text", 4); }

static void caller(void)
{
    call();
    Forbid();
    called = TRUE;
}

static void waits(const char *label, void (*what)(void))
{
    WORD last;

    begin();
    LockLayer(0, b->WLayer);
    called = FALSE;
    call = what;
    CreateNewProcTags(NP_Entry, (ULONG)caller, NP_Name, (ULONG)"caller", NP_StackSize, 8192, NP_Priority, 4, TAG_END);
    hold_on();
    last = nev - 1;
    probe_s(label);
    probe_s(ev[last].a ? " waits, and the timer events go on" : " keeps the timer events from Intuition");
    UnlockLayer(b->WLayer);
    while (!called)
        pass(1, 0);
    pass(20, 0);
    probe_s(nev > last + 2 && ev[nev - 1].a && ev[nev - 2].a ? "" : ", also after it");
    probe_ch('\n');
}

int main(void)
{
    LayersBase = OpenLibrary((STRPTR)"layers.library", 37);
    if (!LayersBase || !tick_init())
        return 20;
    other = OpenScreenTags(NULL, SA_Depth, 1, SA_Behind, TRUE, TAG_END);
    if (!other)
        return 20;

    go(180, 60);
    line("nothing", NONE);
    line("the screen's LayerInfo", LAYERINFO);
    line("all of its layers", ALL_LAYERS);
    line("the active window's layer", ACTIVE_LAYER);
    line("another window's layer", OTHER_LAYER);
    line("the title bar's layer", BAR_LAYER);
    line("another screen's LayerInfo", OTHER_SCREEN);
    line("IntuitionBase", IBASE);

    c = open_c();
    if (!c)
        return 20;
    extra.LeftEdge = 20;
    extra.TopEdge = 50;
    extra.Width = 30;
    extra.Height = 10;
    extra.GadgetType = GTYP_BOOLGADGET;
    AddGList(b, &extra, -1, 1, NULL);
    waits("Text()", c_text);
    waits("RefreshGList()", c_gadget);
    waits("SetWindowTitles()", c_titles);
    waits("MoveWindow()", c_move);
    waits("SizeWindow()", c_size);
    waits("WindowToBack()", c_back);
    waits("MoveWindowInFrontOf()", c_infront);
    waits("WindowToFront()", c_front);
    waits("ChangeWindowBox()", c_box);
    waits("CloseWindow()", c_close);
    RemoveGList(b, &extra, 1);

    CloseScreen(other);
    tick_exit();
    CloseLibrary(LayersBase);
    return 0;
}
