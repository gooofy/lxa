/*
 * Probe (Task S12f): SetGadgetAttrsA() and DoGadgetMethodA() without a window,
 * as a program calls them before its gadgets are in one: the GadgetInfo that
 * the class gets, and what the standard classes return.
 */
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/icclass.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/alib_protos.h>
#include "idump.h"

struct Library *IntuitionBase;

static struct IClass *g_cl;

static ULONG dispatch(register struct IClass *cl __asm("a0"),
                      register Object *obj __asm("a2"),
                      register Msg msg __asm("a1"))
{
    typedef ULONG (*Entry)(register struct IClass *cl __asm("a0"),
                           register Object *obj __asm("a2"),
                           register Msg msg __asm("a1"));
    struct IClass *super = cl->cl_Super;
    struct GadgetInfo *gi = (struct GadgetInfo *)-1;

    switch (msg->MethodID) {
    case OM_SET:
    case OM_UPDATE:
    case OM_NOTIFY:
        gi = ((struct opSet *)msg)->ops_GInfo;
        break;
    case GM_LAYOUT:
    case 0x7777:
        gi = ((struct gpRender *)msg)->gpr_GInfo;
        break;
    }
    if (gi != (struct GadgetInfo *)-1) {
        probe_s("  method "); probe_hex(msg->MethodID, 4);
        probe_s(gi ? " with" : " without"); probe_s(" a GadgetInfo\n");
        if (msg->MethodID == 0x7777)
            return 7;
    }
    return ((Entry)super->cl_Dispatcher.h_Entry)(super, obj, msg);
}

static void result(const char *what, ULONG r)
{
    probe_s("  "); probe_s(what); ps_kv(" returns", (LONG)r); probe_ch('\n');
}

static void attrs(const char *name, struct IClass *cl, const char *id)
{
    struct Gadget *g;
    struct opUpdate u;
    struct opSet s;
    struct TagItem tags[2];

    P_SECTION(name);
    g = (struct Gadget *)NewObject(cl, (STRPTR)id, GA_Left, 10, GA_Top, 10, GA_Width, 60, GA_Height, 20,
                                   PGA_Total, 20, PGA_Visible, 5, PGA_Freedom, FREEVERT,
                                   STRINGA_MaxChars, 20, TAG_END);
    if (!g) {
        probe_s("  no object\n");
        return;
    }
    result("nothing", SetGadgetAttrs(g, NULL, NULL, TAG_END));
    result("GA_ID", SetGadgetAttrs(g, NULL, NULL, GA_ID, 5, TAG_END));
    result("GA_Width", SetGadgetAttrs(g, NULL, NULL, GA_Width, 70, TAG_END));
    result("GA_Selected", SetGadgetAttrs(g, NULL, NULL, GA_Selected, TRUE, TAG_END));
    result("GA_Disabled", SetGadgetAttrs(g, NULL, NULL, GA_Disabled, TRUE, TAG_END));
    result("GA_Disabled again", SetGadgetAttrs(g, NULL, NULL, GA_Disabled, TRUE, TAG_END));
    result("GA_Disabled off", SetGadgetAttrs(g, NULL, NULL, GA_Disabled, FALSE, TAG_END));
    result("PGA_Top", SetGadgetAttrs(g, NULL, NULL, PGA_Top, 3, TAG_END));
    result("STRINGA_LongVal", SetGadgetAttrs(g, NULL, NULL, STRINGA_LongVal, 12, TAG_END));
    tags[0].ti_Tag = GA_ID;
    tags[0].ti_Data = 6;
    tags[1].ti_Tag = TAG_END;
    s.MethodID = OM_SET;
    s.ops_AttrList = tags;
    s.ops_GInfo = NULL;
    result("OM_SET", DoGadgetMethodA(g, NULL, NULL, (Msg)&s));
    u.MethodID = OM_UPDATE;
    u.opu_AttrList = tags;
    u.opu_GInfo = NULL;
    u.opu_Flags = 0;
    result("OM_UPDATE", DoGadgetMethodA(g, NULL, NULL, (Msg)&u));
    ps_kv("  id", g->GadgetID); ps_kv(" width", g->Width); ps_kx(" flags", g->Flags, 4); probe_ch('\n');
    DisposeObject(g);
}

int main(void)
{
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    if (!IntuitionBase)
        return 20;
    g_cl = MakeClass(NULL, (STRPTR)"gadgetclass", NULL, 0, 0);
    if (!g_cl)
        return 20;
    g_cl->cl_Dispatcher.h_Entry = (ULONG (*)())dispatch;

    attrs("own class", g_cl, NULL);
    {
        struct Gadget *g = (struct Gadget *)NewObject(g_cl, NULL, GA_Width, 20, GA_Height, 10, TAG_END);
        struct gpRender m;

        P_SECTION("own method");
        m.MethodID = 0x7777;
        m.gpr_GInfo = NULL;
        result("DoGadgetMethod", DoGadgetMethodA(g, NULL, NULL, (Msg)&m));
        DisposeObject(g);
    }
    attrs("gadgetclass", NULL, "gadgetclass");
    attrs("buttongclass", NULL, "buttongclass");
    attrs("propgclass", NULL, "propgclass");
    attrs("strgclass", NULL, "strgclass");
    attrs("groupgclass", NULL, "groupgclass");
    FreeClass(g_cl);
    CloseLibrary(IntuitionBase);
    return 0;
}
