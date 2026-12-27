/*
 * Probe: the RastPort a gadget class draws with, in GM_RENDER and from
 * ObtainGIRPort(), after the program changed the attributes of its window's
 * RastPort.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/classes.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <graphics/gfxmacros.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/alib_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;

static struct Window *g_w;
static UWORD g_pattern[] = {0x1111, 0x2222};

static void show(const char *what, struct RastPort *rp)
{
    probe_s("  "); probe_s(what);
    probe_s(rp == g_w->RPort ? ": the window's" : ": another");
    probe_s(", layer "); probe_s(rp->Layer == g_w->RPort->Layer ? "same" : "other");
    probe_s(", pens "); probe_dec(rp->FgPen); probe_ch(' '); probe_dec(rp->BgPen); probe_ch(' '); probe_dec(rp->AOlPen);
    probe_s(", mode "); probe_dec(rp->DrawMode);
    probe_s(", mask "); probe_hex(rp->Mask, 2);
    probe_s(", line "); probe_hex(rp->LinePtrn, 4);
    probe_s(", area "); probe_dec(rp->AreaPtSz); probe_s(rp->AreaPtrn ? " set" : " none");
    probe_s(", font "); probe_dec(rp->Font ? rp->Font->tf_YSize : 0);
    probe_s(", style "); probe_dec(rp->AlgoStyle);
    probe_s(", spacing "); probe_dec(rp->TxSpacing);
    if (rp == g_w->RPort)       /* elsewhere it is where Intuition drew last */
    {
        probe_s(", at "); probe_dec(rp->cp_x); probe_ch(','); probe_dec(rp->cp_y);
    }
    probe_ch('\n');
}

static ULONG dispatch(register Class *cl __asm("a0"), register Object *o __asm("a2"), register Msg msg __asm("a1"))
{
    switch (msg->MethodID)
    {
        case GM_RENDER:
            show("GM_RENDER", ((struct gpRender *)msg)->gpr_RPort);
            return 1;
        case OM_SET:
        {
            struct GadgetInfo *gi = ((struct opSet *)msg)->ops_GInfo;
            struct RastPort *rp = gi ? ObtainGIRPort(gi) : NULL;

            if (rp)
            {
                show("ObtainGIRPort", rp);
                SetAPen(rp, 5);
                ReleaseGIRPort(rp);
            }
            return 0;
        }
    }
    return DoSuperMethodA(cl, o, msg);
}

int main(void)
{
    static struct TextAttr topaz9 = {(STRPTR)"topaz.font", 9, 0, FPF_ROMFONT};
    struct TextFont *font;
    struct Gadget *gad;
    Class *cl;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    if (!IntuitionBase || !GfxBase)
        return 20;
    font = OpenFont(&topaz9);
    cl = MakeClass(NULL, (UBYTE *)"gadgetclass", NULL, 0, 0);
    if (!font || !cl)
        return 20;
    cl->cl_Dispatcher.h_Entry = (ULONG (*)())dispatch;
    gad = NewObject(cl, NULL, GA_Left, 20, GA_Top, 20, GA_Width, 30, GA_Height, 20, TAG_END);
    g_w = OpenWindowTags(NULL, WA_Left, 0, WA_Top, 20, WA_Width, 200, WA_Height, 80, TAG_END);
    if (!gad || !g_w)
        return 20;
    AddGList(g_w, gad, -1, 1, NULL);
    probe_s("as opened\n");
    show("window", g_w->RPort);
    RefreshGList(gad, g_w, NULL, 1);
    SetGadgetAttrs(gad, g_w, NULL, GA_ID, 1, TAG_END);
    SetAPen(g_w->RPort, 2);
    SetBPen(g_w->RPort, 3);
    SetOPen(g_w->RPort, 1);
    SetDrMd(g_w->RPort, COMPLEMENT);
    SetDrPt(g_w->RPort, 0x3333);
    SetAfPt(g_w->RPort, g_pattern, 1);
    g_w->RPort->Mask = 1;
    g_w->RPort->TxSpacing = 2;
    SetFont(g_w->RPort, font);
    SetSoftStyle(g_w->RPort, FSF_BOLD, FSF_BOLD);
    Move(g_w->RPort, 7, 9);
    probe_s("changed\n");
    show("window", g_w->RPort);
    RefreshGList(gad, g_w, NULL, 1);
    SetGadgetAttrs(gad, g_w, NULL, GA_ID, 2, TAG_END);
    show("window", g_w->RPort);
    RemoveGList(g_w, gad, 1);
    CloseWindow(g_w);
    DisposeObject(gad);
    FreeClass(cl);
    CloseFont(font);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
