/*
 * menusess.h - helpers of the probes about menu sessions: a screen with two
 * windows, the menu button and pointer through input.device without waiting
 * for it, a job for another task, and whether the screen's layers are free.
 */
#ifndef LXA_MENUSESS_H
#define LXA_MENUSESS_H

#include <exec/memory.h>
#include <exec/interrupts.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <graphics/layers.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/layers_protos.h>
#include <clib/alib_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include <inline/graphics.h>
#include <inline/layers.h>
#include <string.h>
#include "../probe.h"
#include <stdio.h>

extern struct ExecBase *SysBase;
struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *LayersBase;

#define EVENTS 16

static struct Screen *g_s;
static struct Window *g_a, *g_b;
static struct IOStdReq *g_req[EVENTS];
static struct InputEvent g_ev[EVENTS];
static int g_n;

static struct IntuiText g_text = { 0, 1, JAM2, 2, 1, NULL, (UBYTE *)"Item", NULL };
static struct MenuItem g_item = { NULL, 0, 0, 80, 10, ITEMTEXT | ITEMENABLED | HIGHCOMP, 0, &g_text };
static struct Menu g_menu = { NULL, 0, 0, 60, 10, MENUENABLED, (BYTE *)"Menu", &g_item };

/* input.device may have to wait for this program: nothing waits for it here */
static void event(UBYTE class, UWORD code, UWORD qual, WORD x, WORD y)
{
    static struct IEPointerPixel pp[EVENTS];
    struct InputEvent *ie;

    while (g_n >= EVENTS)
        Delay(1);
    ie = &g_ev[g_n];
    memset(ie, 0, sizeof(*ie));
    ie->ie_Class = class;
    ie->ie_Code = code;
    ie->ie_Qualifier = qual;
    if (class == IECLASS_NEWPOINTERPOS) {
        pp[g_n].iepp_Screen = g_s;
        pp[g_n].iepp_Position.X = x;
        pp[g_n].iepp_Position.Y = y;
        ie->ie_SubClass = IESUBCLASS_PIXEL;
        ie->ie_EventAddress = (APTR)&pp[g_n];
    } else {
        ie->ie_X = x;
        ie->ie_Y = y;
    }
    g_req[g_n]->io_Command = IND_WRITEEVENT;
    g_req[g_n]->io_Data = ie;
    g_req[g_n]->io_Length = sizeof(*ie);
    SendIO((struct IORequest *)g_req[g_n]);
    g_n++;
}

static void button(UWORD code)
{
    UWORD bit = (code & ~IECODE_UP_PREFIX) == IECODE_RBUTTON ? IEQUALIFIER_RBUTTON : IEQUALIFIER_LEFTBUTTON;

    event(IECLASS_RAWMOUSE, code, IEQUALIFIER_RELATIVEMOUSE | (code & IECODE_UP_PREFIX ? 0 : bit), 0, 0);
    Delay(3);
}

static void down(void) { button(IECODE_RBUTTON); }
static void up(void) { button(IECODE_RBUTTON | IECODE_UP_PREFIX); }

static void move(WORD x, WORD y, UWORD qual)
{
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, qual, x, y);
    Delay(3);
}

/* FALSE: input.device does not come back */
static BOOL finish_events(void)
{
    int i, t;

    for (i = 0; i < g_n; i++) {
        for (t = 0; t < 100 && !CheckIO((struct IORequest *)g_req[i]); t++)
            Delay(1);
        if (t == 100)
            return FALSE;
        WaitIO((struct IORequest *)g_req[i]);
    }
    g_n = 0;
    return TRUE;
}

static BOOL screen_free(struct Screen *s)
{
    struct Layer *l, *u;
    BOOL ok = AttemptSemaphore(&s->LayerInfo.Lock);

    if (!ok)
        return FALSE;
    for (l = s->LayerInfo.top_layer; l; l = l->back)
        if (!AttemptSemaphore(&l->Lock))
            break;
    for (u = s->LayerInfo.top_layer; u != l; u = u->back)
        ReleaseSemaphore(&u->Lock);
    ReleaseSemaphore(&s->LayerInfo.Lock);
    return l == NULL;
}

static BOOL layers_free(void) { return screen_free(g_s); }

static BOOL menus(void)
{
    return (g_a->Flags & WFLG_MENUSTATE) != 0;
}

static void messages(void)
{
    struct IntuiMessage *m;

    while (g_a->UserPort && (m = (struct IntuiMessage *)GetMsg(g_a->UserPort))) {
        printf("  %s %04x\n", m->Class == IDCMP_MENUPICK ? "MENUPICK" : m->Class == IDCMP_MOUSEBUTTONS ?
               "MOUSEBUTTONS" : m->Class == IDCMP_RAWKEY ? "RAWKEY" : "other", m->Code);
        ReplyMsg((struct Message *)m);
    }
}

/* a job in a task of its own */
static void (*g_job)(void);
static volatile int g_done;

static void job_task(void)
{
    g_job();
    g_done = 1;
}

static void start(void (*job)(void))
{
    g_job = job;
    g_done = 0;
    CreateNewProcTags(NP_Entry, (ULONG)job_task, NP_StackSize, 16384, NP_Name, (ULONG)"probe job", TAG_END);
}

static BOOL job_ends(int ticks)
{
    while (!g_done && ticks--)
        Delay(1);
    return g_done;
}

/* holds a layer (NULL: LayerInfo) until g_hold is 2 */
static struct Layer *g_held;
static volatile int g_hold;

static void holder(void)
{
    if (g_held)
        LockLayer(0, g_held);
    else
        LockLayerInfo(&g_s->LayerInfo);
    g_hold = 1;
    while (g_hold == 1)
        Delay(1);
    if (g_held)
        UnlockLayer(g_held);
    else
        UnlockLayerInfo(&g_s->LayerInfo);
    g_hold = 3;
}

static void hold(struct Layer *layer)
{
    g_held = layer;
    g_hold = 0;
    CreateNewProcTags(NP_Entry, (ULONG)holder, NP_StackSize, 8192, TAG_END);
    while (g_hold != 1)
        Delay(1);
}

static void unhold(void)
{
    g_hold = 2;
    while (g_hold != 3)
        Delay(1);
}

static struct Window *window(WORD x, WORD y, BOOL active)
{
    struct Window *w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, x, WA_Top, y, WA_Width, 200,
                                      WA_Height, 80, WA_Activate, active, WA_DragBar, TRUE, WA_IDCMP,
                                      IDCMP_MENUPICK | IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY, TAG_END);

    SetMenuStrip(w, &g_menu);
    return w;
}

static BOOL setup(void)
{
    struct MsgPort *port = CreateMsgPort();
    int i;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    LayersBase = OpenLibrary((STRPTR)"layers.library", 39);
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!port || !IntuitionBase || !GfxBase || !LayersBase)
        return FALSE;
    for (i = 0; i < EVENTS; i++)
        if (!(g_req[i] = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq))))
            return FALSE;
    if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)g_req[0], 0))
        return FALSE;
    for (i = 1; i < EVENTS; i++) {
        g_req[i]->io_Device = g_req[0]->io_Device;
        g_req[i]->io_Unit = g_req[0]->io_Unit;
    }
    g_s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x8000, TAG_END);
    if (!g_s)
        return FALSE;
    g_b = window(300, 60, FALSE);
    g_a = window(20, 60, TRUE);
    move(60, 100, 0);
    return finish_events();
}

static void cleanup(void)
{
    int i;

    CloseWindow(g_a);
    CloseWindow(g_b);
    CloseScreen(g_s);
    CloseDevice((struct IORequest *)g_req[0]);
    for (i = 0; i < EVENTS; i++)
        DeleteIORequest((struct IORequest *)g_req[i]);
    CloseLibrary(LayersBase);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
}

#endif
