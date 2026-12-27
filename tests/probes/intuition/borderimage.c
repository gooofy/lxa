/*
 * Probe: which gadgets a window draws again with its border and in the look of
 * an inactive window, when none of the GACT_*BORDER flags is set: one that lies
 * in the border (Intuition sets GACT_BORDERSNIFF), a drag gadget of the
 * program's own (Directory Opus 5's button banks have one).
 */
#include <exec/types.h>
#include <exec/ports.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/imageclass.h>
#include <intuition/gadgetclass.h>
#include <graphics/displayinfo.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/alib_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static struct Screen *g_s;
static struct Window *g_w;
static struct Gadget g_g;
static Class *g_class;

/* what the class saw; written by whichever task draws */
static struct { ULONG what, a, b; BYTE image, task, dri; WORD x, y; } g_log[40];
static volatile int g_logged;
static struct Image *g_img[2];
static struct Task *g_me;

static ULONG dispatch(register Class *cl __asm("a0"), register Object *o __asm("a2"),
                               register Msg msg __asm("a1"))
{
    int n = g_logged;

    if (msg->MethodID == IM_DRAW || msg->MethodID == IM_DRAWFRAME || msg->MethodID == IM_ERASE ||
        msg->MethodID == IM_ERASEFRAME || msg->MethodID == IM_HITTEST || msg->MethodID == IM_HITFRAME)
    {
        struct impDraw *d = (struct impDraw *)msg;

        if (n < 40)
        {
            g_log[n].what = msg->MethodID;
            g_log[n].a = msg->MethodID == IM_DRAW || msg->MethodID == IM_DRAWFRAME ? d->imp_State : 99;
            g_log[n].image = o == (Object *)g_img[1];
            g_log[n].task = FindTask(NULL) == g_me;
            g_log[n].dri = d->imp_DrInfo != NULL;
            g_log[n].x = d->imp_Offset.X;
            g_log[n].y = d->imp_Offset.Y;
            g_logged = n + 1;
        }
        if (msg->MethodID == IM_DRAW)
        {
            /* the state is the height of what it draws */
            SetAPen(d->imp_RPort, o == (Object *)g_img[1] ? 2 : 1);
            SetDrMd(d->imp_RPort, JAM1);
            RectFill(d->imp_RPort, d->imp_Offset.X + 2, d->imp_Offset.Y + 2, d->imp_Offset.X + 9,
                     d->imp_Offset.Y + 3 + d->imp_State);
        }
        return 1;
    }
    if (msg->MethodID == OM_GET)
    {
        struct opGet *g = (struct opGet *)msg;

        if (n < 40)
        {
            g_log[n].what = OM_GET;
            g_log[n].a = g->opg_AttrID;
            g_log[n].image = o == (Object *)g_img[1];
            g_logged = n + 1;
        }
        }
    return DoSuperMethodA(cl, o, msg);
}

/* the gadget's flags, what the class was told, pixels of each pen */
static void look(const char *what)
{
    LONG n[4] = {0, 0, 0, 0};
    WORD x, y, left, top;
    int i;

    Delay(1);
    WaitBlit();
    probe_s("  "); probe_s(what); probe_s(": "); probe_hex(g_g.Flags, 4); probe_ch(' '); probe_hex(g_g.Activation, 4);
    left = g_w->LeftEdge + g_g.LeftEdge + (g_g.Flags & GFLG_RELRIGHT ? g_w->Width - 1 : 0);
    top = g_w->TopEdge + g_g.TopEdge;
    for (y = top; y < top + g_g.Height; y++)
        for (x = left; x < left + g_g.Width; x++)
            n[ReadPixel(&g_s->RastPort, x, y) & 3]++;
    for (i = 0; i < 4; i++)
    {
        probe_ch(' ');
        probe_dec(n[i]);
    }
    for (i = 0; i < g_logged; i++)
    {
        if (g_log[i].what == OM_GET)
        {
            probe_s(", get "); probe_hex(g_log[i].a, 8);
        }
        else
        {
            probe_s(g_log[i].what == IM_DRAW ? ", draw " : g_log[i].what == IM_DRAWFRAME ? ", drawframe " :
                    g_log[i].what == IM_HITTEST ? ", hittest " : ", other ");
            probe_dec(g_log[i].a);
            probe_s(" at "); probe_dec(g_log[i].x); probe_ch(','); probe_dec(g_log[i].y);
            probe_s(g_log[i].dri ? " dri" : " no dri");
        }
        probe_s(g_log[i].image ? " (2nd)" : "");
    }
    g_logged = 0;
    probe_ch('\n');
}

static void look_at(const char *name, WORD left, UWORD type, UWORD activation)
{
    struct Window *other;

    probe_s(name);
    probe_ch('\n');
    memset(&g_g, 0, sizeof(g_g));
    g_g.LeftEdge = left;
    g_g.TopEdge = 30;
    g_g.Width = 40;
    g_g.Height = 16;
    g_g.Flags = GFLG_GADGHNONE | GFLG_GADGIMAGE;
    g_g.Activation = activation;
    g_g.GadgetType = type;
    g_g.GadgetRender = g_img[0];
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 0, WA_Width, 160, WA_Height, 100,
                         WA_Activate, TRUE, WA_SmartRefresh, TRUE, WA_Gadgets, &g_g, TAG_END);
    if (!g_w)
        return;
    Delay(2);
    look("opened");
    other = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 200, WA_Top, 0, WA_Width, 100, WA_Height, 50,
                           WA_Activate, TRUE, TAG_END);
    Delay(2);
    look("inactive");
    RefreshGList(&g_g, g_w, NULL, 1);
    look("RefreshGList");
    if (other)
        CloseWindow(other);
    ActivateWindow(g_w);
    Delay(2);
    look("active");
    CloseWindow(g_w);
    g_logged = 0;
}

/* what of a gadget that leaves the window makes it a border gadget */
static void at(WORD l, WORD t, WORD w, WORD h)
{
    memset(&g_g, 0, sizeof(g_g));
    g_g.LeftEdge = l;
    g_g.TopEdge = t;
    g_g.Width = w;
    g_g.Height = h;
    g_g.Flags = GFLG_GADGHNONE;
    g_g.GadgetType = GTYP_BOOLGADGET;
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 60, WA_Top, 40, WA_Width, 100, WA_Height, 60,
                         WA_Gadgets, &g_g, TAG_END);
    if (!g_w)
        return;
    probe_dec(l); probe_ch(','); probe_dec(t); probe_ch(' '); probe_dec(w); probe_ch('x'); probe_dec(h);
    probe_s(g_g.Activation & GACT_BORDERSNIFF ? ": border\n" : ": -\n");
    CloseWindow(g_w);
}

int main(void)
{
    WORD i;

    g_me = FindTask(NULL);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    if (!IntuitionBase || !GfxBase)
        return 20;
    g_class = MakeClass(NULL, "imageclass", NULL, 0, 0);
    g_s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 2, TAG_END);
    if (!g_class || !g_s)
        return 20;
    g_class->cl_Dispatcher.h_Entry = (ULONG (*)())dispatch;
    g_img[0] = (struct Image *)NewObject(g_class, NULL, IA_Width, 10, IA_Height, 12, TAG_END);
    g_logged = 0;
    look_at("inside", 20, GTYP_BOOLGADGET, 0);
    look_at("over the left border and beside it", 1, GTYP_BOOLGADGET, 0);
    look_at("in the right border", 153, GTYP_BOOLGADGET, 0);
    look_at("in the right border, GACT_RIGHTBORDER", 153, GTYP_BOOLGADGET, GACT_RIGHTBORDER);
    look_at("into the border, GACT_LEFTBORDER", 1, GTYP_BOOLGADGET, GACT_LEFTBORDER);
    look_at("inside, a drag gadget", 20, GTYP_WDRAGGING, 0);
    look_at("inside, a zoom gadget", 20, GTYP_WZOOM, 0);
    probe_s("a window of 100 x 60, borders 4 11 4 2\n");
    for (i = -1; i < 6; i++)
    {
        at(94 + i, 20, 5, 10);      /* right */
        at(97, 20, i + 1, 10);
        at(20, 55 + i, 10, 4);      /* bottom */
        at(20, 57, 10, i + 1);
        at(-3 + i, 20, 4, 10);      /* left */
        at(20, -3 + i, 10, 4);      /* top */
    }
    /* over the edge */
    for (i = 6; i < 16; i++)
    {
        at(97, 20, i, 10);
        at(95 + i, 20, 2, 10);
        at(20, 57, 10, i);
        at(20, 55 + i, 10, 2);
    }
    /* empty ones */
    at(0, 0, 0, 0);
    at(2, 20, 0, 0);
    at(20, 3, 0, 0);
    at(97, 20, 0, 0);
    at(20, 57, 0, 0);
    at(2, 20, 0, 10);
    at(2, 20, 10, 0);
    at(20, 3, 10, 0);
    at(20, 3, 0, 10);
    at(97, 20, 10, 0);
    at(20, 57, 0, 10);
    at(50, 30, 0, 0);
    at(97, 20, 30, 10);
    at(97, 20, 100, 10);
    at(-20, 20, 10, 10);
    at(120, 20, 10, 10);
    at(20, -20, 10, 10);
    at(20, 80, 10, 10);
    CloseScreen(g_s);
    DisposeObject(g_img[0]);
    FreeClass(g_class);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
