/*
 * Probe: the DrawInfo a gadget class finds in gi_DrInfo when it is told to
 * render: pens, flags and menu images, on a screen with pens of its own, on
 * one with the default pens, on an old-look screen and on the Workbench; when
 * the window opens, on RefreshGList() and in a requester.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/alib_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;

/* what the last GM_RENDER saw; written by whichever task draws */
static struct
{
    UWORD pens[12];
    UWORD version, num, depth, xres, yres;
    ULONG flags;
    UWORD check, key;   /* widths, 0: no image */
    BOOL dri, font;
} g_seen;
static volatile BOOL g_rendered = FALSE;
static struct Screen *g_s = NULL;

static ULONG dispatch(register Class *cl __asm("a0"), register Object *o __asm("a2"),
                      register Msg msg __asm("a1"))
{
    if (msg->MethodID == GM_RENDER)
    {
        struct gpRender *r = (struct gpRender *)msg;
        struct DrawInfo *d = r->gpr_GInfo ? r->gpr_GInfo->gi_DrInfo : NULL;
        WORD i;

        memset(&g_seen, 0, sizeof(g_seen));
        if (d)
        {
            g_seen.dri = TRUE;
            g_seen.version = d->dri_Version;
            g_seen.num = d->dri_NumPens;
            for (i = 0; i < 12; i++)
                g_seen.pens[i] = d->dri_Pens[i];
            g_seen.depth = d->dri_Depth;
            g_seen.xres = d->dri_Resolution.X;
            g_seen.yres = d->dri_Resolution.Y;
            g_seen.flags = d->dri_Flags;
            g_seen.font = d->dri_Font == g_s->RastPort.Font;
            g_seen.check = d->dri_CheckMark ? d->dri_CheckMark->Width : 0;
            g_seen.key = d->dri_AmigaKey ? d->dri_AmigaKey->Width : 0;
        }
        g_rendered = TRUE;
        return 0;
    }
    return DoSuperMethodA(cl, o, msg);
}

static void report(const char *when)
{
    WORD i;

    Delay(10);
    probe_s("  ");
    probe_s(when);
    if (!g_rendered)
        probe_s(": not rendered\n");
    else if (!g_seen.dri)
        probe_s(": no DrawInfo\n");
    else
    {
        probe_s(": version ");
        probe_dec(g_seen.version);
        probe_s(" pens ");
        probe_dec(g_seen.num);
        probe_ch(':');
        for (i = 0; i < 12; i++)
        {
            probe_ch(' ');
            probe_dec(g_seen.pens[i]);
        }
        probe_s(", flags ");
        probe_hex(g_seen.flags, 8);
        probe_s(", depth ");
        probe_dec(g_seen.depth);
        probe_s(", resolution ");
        probe_dec(g_seen.xres);
        probe_ch(':');
        probe_dec(g_seen.yres);
        probe_s(g_seen.font ? ", the screen's font" : ", another font");
        probe_s(", check mark ");
        probe_dec(g_seen.check);
        probe_s(", Amiga key ");
        probe_dec(g_seen.key);
        probe_ch('\n');
    }
    g_rendered = FALSE;
}

static void run(const char *name, struct Screen *s, Class *cl)
{
    struct Gadget *g, *rg;
    struct Requester rq;
    struct Window *w;

    probe_s(name);
    probe_ch('\n');
    if (!s)
        return;
    g_s = s;
    g = NewObject(cl, NULL, GA_Left, 20, GA_Top, 20, GA_Width, 40, GA_Height, 12, GA_ID, 1, TAG_END);
    rg = NewObject(cl, NULL, GA_Left, 4, GA_Top, 4, GA_Width, 40, GA_Height, 12, GA_ID, 2, TAG_END);
    w = OpenWindowTags(NULL, WA_CustomScreen, s, WA_Left, 0, WA_Top, 20, WA_Width, 200, WA_Height, 80,
                       WA_Gadgets, g, WA_Activate, TRUE, TAG_END);
    if (w)
    {
        report("window opened");
        RefreshGList(g, w, NULL, 1);
        report("RefreshGList");
        InitRequester(&rq);
        rq.LeftEdge = 80;
        rq.TopEdge = 20;
        rq.Width = 80;
        rq.Height = 30;
        rq.ReqGadget = rg;
        rg->GadgetType |= GTYP_REQGADGET;
        if (Request(&rq, w))
        {
            report("Request");
            EndRequest(&rq, w);
        }
        CloseWindow(w);
    }
    DisposeObject(g);
    DisposeObject(rg);
}

int main(void)
{
    static UWORD own[] = {4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, (UWORD)~0};
    static UWORD none[] = {(UWORD)~0};
    struct Screen *s;
    Class *cl;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    cl = MakeClass(NULL, "gadgetclass", NULL, 0, 0);
    cl->cl_Dispatcher.h_Entry = (ULONG (*)())dispatch;

    s = OpenScreenTags(NULL, SA_Depth, 4, SA_DisplayID, 0x8000, SA_Pens, own, TAG_END);
    run("pens 4 to 15", s, cl);
    if (s)
        CloseScreen(s);
    s = OpenScreenTags(NULL, SA_Depth, 2, SA_DisplayID, 0x8000, SA_Pens, none, TAG_END);
    run("SA_Pens without a pen", s, cl);
    if (s)
        CloseScreen(s);
    s = OpenScreenTags(NULL, SA_Depth, 2, SA_DisplayID, 0, TAG_END);
    run("no SA_Pens, lores", s, cl);
    if (s)
        CloseScreen(s);
    s = LockPubScreen("Workbench");
    run("Workbench", s, cl);
    UnlockPubScreen(NULL, s);

    FreeClass(cl);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
