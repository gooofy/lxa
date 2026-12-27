/*
 * Probe: the state in which buttongclass and frbuttonclass draw their image,
 * in active and inactive windows, inside and in the border (Directory Opus:
 * the arrows of an inactive lister).
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/imageclass.h>
#include <intuition/cghooks.h>
#include <utility/hooks.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/alib_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct Library *IntuitionBase;

static volatile LONG g_states[8];
static volatile int g_n;

/* an image class that notes the states it is drawn in */
static ULONG dispatch(register struct IClass *cl __asm("a0"), register Object *o __asm("a2"),
                      register Msg msg __asm("a1"))
{
    if (msg->MethodID == IM_DRAW || msg->MethodID == IM_DRAWFRAME) {
        if (g_n < 8)
            g_states[g_n++] = ((struct impDraw *)msg)->imp_State;
        return 0;
    }
    return DoSuperMethodA(cl, o, msg);
}

static void drawn(const char *label)
{
    static const char *const name[] = { "NORMAL", "SELECTED", "DISABLED", "BUSY", "INDETERMINATE",
                                        "INACTIVENORMAL", "INACTIVESELECTED", "INACTIVEDISABLED",
                                        "SELECTEDDISABLED" };
    int i;

    Delay(4);
    probe_s(label);
    probe_ch(':');
    for (i = 0; i < g_n; i++) {
        probe_ch(' ');
        if (g_states[i] >= 0 && g_states[i] < 9)
            probe_s(name[g_states[i]]);
        else
            probe_dec(g_states[i]);
    }
    probe_ch('\n');
    g_n = 0;
}

/* the class does not draw on OM_SET, it says that the gadget has to be drawn */
static void set(const char *label, ULONG result, struct Gadget *g, struct Window *w)
{
    drawn(label);
    P_LONG("result", result);
    RefreshGList(g, w, NULL, 1);
    drawn("  RefreshGList");
}

static void gadgets(struct Screen *s, struct IClass *cl, const char *class, BOOL border)
{
    struct Window *w, *other;
    struct Image *im = NewObject(cl, NULL, IA_Width, 12, IA_Height, 10, TAG_END);
    struct Gadget *g = NewObject(NULL, (CONST_STRPTR)class, GA_Image, (ULONG)im, GA_Left, 30,
                                 border ? GA_RelBottom : GA_Top, border ? -9 : 30,
                                 border ? GA_BottomBorder : TAG_IGNORE, TRUE, GA_ID, 1, TAG_END);

    probe_s(class);
    probe_s(border ? " in the border\n" : " inside\n");
    if (!im || !g)
        return;
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 10, WA_Top, 20, WA_Width, 200, WA_Height, 80,
                       WA_DragBar, TRUE, WA_SizeGadget, TRUE, WA_SizeBBottom, TRUE, WA_Activate, TRUE,
                       WA_Gadgets, (ULONG)g, WA_IDCMP, IDCMP_GADGETUP, TAG_END);
    other = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 300, WA_Top, 20, WA_Width, 200,
                           WA_Height, 80, WA_DragBar, TRUE, TAG_END);
    if (!w || !other)
        return;
    drawn("opened");
    RefreshGList(g, w, NULL, 1);
    drawn("active, RefreshGList");
    set("active, selected", SetGadgetAttrs(g, w, NULL, GA_Selected, TRUE, TAG_END), g, w);
    set("active, disabled", SetGadgetAttrs(g, w, NULL, GA_Selected, FALSE, GA_Disabled, TRUE, TAG_END), g, w);
    set("active, enabled", SetGadgetAttrs(g, w, NULL, GA_Disabled, FALSE, TAG_END), g, w);
    set("active, image", SetGadgetAttrs(g, w, NULL, GA_Image, (ULONG)im, TAG_END), g, w);
    set("active, moved", SetGadgetAttrs(g, w, NULL, GA_Left, 34, TAG_END), g, w);
    set("active, GA_Highlight", SetGadgetAttrs(g, w, NULL, GA_Highlight, GFLG_GADGHNONE, TAG_END), g, w);
    set("active, text", SetGadgetAttrs(g, w, NULL, GA_Text, (ULONG)"T", TAG_END), g, w);
    ActivateWindow(other);
    drawn("another window activated");
    RefreshGList(g, w, NULL, 1);
    drawn("inactive, RefreshGList");
    set("inactive, selected", SetGadgetAttrs(g, w, NULL, GA_Selected, TRUE, TAG_END), g, w);
    set("inactive, selected and disabled", SetGadgetAttrs(g, w, NULL, GA_Disabled, TRUE, TAG_END), g, w);
    set("inactive, disabled", SetGadgetAttrs(g, w, NULL, GA_Selected, FALSE, TAG_END), g, w);
    set("inactive, enabled", SetGadgetAttrs(g, w, NULL, GA_Disabled, FALSE, TAG_END), g, w);
    ActivateWindow(w);
    drawn("activated");
    CloseWindow(other);
    CloseWindow(w);
    DisposeObject(g);
    DisposeObject(im);
}

int main(void)
{
    struct Screen *s;
    struct IClass *cl;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    if (!IntuitionBase)
        return 0;
    s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x8000, TAG_END);
    cl = MakeClass(NULL, (CONST_STRPTR)"imageclass", NULL, 0, 0);
    if (!s || !cl)
        return 0;
    cl->cl_Dispatcher.h_Entry = (HOOKFUNC)dispatch;
    P_SECTION("states");
    gadgets(s, cl, "buttongclass", FALSE);
    gadgets(s, cl, "buttongclass", TRUE);
    gadgets(s, cl, "frbuttonclass", FALSE);
    gadgets(s, cl, "frbuttonclass", TRUE);
    FreeClass(cl);
    CloseScreen(s);
    CloseLibrary(IntuitionBase);
    return 0;
}
