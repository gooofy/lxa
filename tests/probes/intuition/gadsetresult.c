/*
 * Probe: what OM_SET of gadgetclass and of the classes below it returns,
 * attribute by attribute.   A class that
 * asks its superclass gets this as "draw me again".
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/icclass.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include <clib/intuition_protos.h>
#include <inline/intuition.h>
#include <clib/dos_protos.h>
#include <inline/dos.h>

#include "../probe.h"

extern struct ExecBase *SysBase;
struct IntuitionBase *IntuitionBase = NULL;

static const struct { const char *name; ULONG tag; ULONG data; } attrs[] = {
    { "GA_Left", GA_Left, 11 }, { "GA_RelRight", GA_RelRight, -20 }, { "GA_Top", GA_Top, 12 },
    { "GA_RelBottom", GA_RelBottom, -20 }, { "GA_Width", GA_Width, 31 }, { "GA_RelWidth", GA_RelWidth, -30 },
    { "GA_Height", GA_Height, 13 }, { "GA_RelHeight", GA_RelHeight, -30 }, { "GA_Text", GA_Text, (ULONG)"a" },
    { "GA_Highlight", GA_Highlight, GFLG_GADGHBOX }, { "GA_Disabled", GA_Disabled, TRUE },
    { "GA_GZZGadget", GA_GZZGadget, TRUE }, { "GA_ID", GA_ID, 7 }, { "GA_UserData", GA_UserData, 8 },
    { "GA_Selected", GA_Selected, TRUE }, { "GA_EndGadget", GA_EndGadget, TRUE },
    { "GA_Immediate", GA_Immediate, TRUE }, { "GA_RelVerify", GA_RelVerify, TRUE },
    { "GA_FollowMouse", GA_FollowMouse, TRUE }, { "GA_RightBorder", GA_RightBorder, TRUE },
    { "GA_ToggleSelect", GA_ToggleSelect, TRUE }, { "GA_TabCycle", GA_TabCycle, TRUE },
    { "GA_RelSpecial", GA_RelSpecial, TRUE }, { "ICA_TARGET", ICA_TARGET, ICTARGET_IDCMP },
    { "GA_Image", GA_Image, 0 }, { "unknown", TAG_USER + 0x4711, 1 }
};

int main(void)
{
    static const char *const classes[] = { "gadgetclass", "buttongclass", "frbuttonclass", "groupgclass",
        "propgclass", "strgclass", NULL };
    LONG i, c;
    Object *image;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    if (!IntuitionBase)
        return 20;
    image = NewObjectA(NULL, (STRPTR)"frameiclass", NULL);
    for (c = 0; classes[c]; c++) {
        P_SECTION(classes[c]);
        for (i = 0; i < (LONG)(sizeof(attrs) / sizeof(attrs[0])); i++) {
            struct TagItem t[2], n[2];
            Object *g;

            n[0].ti_Tag = GA_Image;
            n[0].ti_Data = (ULONG)image;
            n[1].ti_Tag = TAG_DONE;
            g = NewObjectA(NULL, (STRPTR)classes[c], c == 1 || c == 2 ? n : NULL);
            if (!g) {
                P_NULL("object", g);
                break;
            }
            t[0].ti_Tag = attrs[i].tag;
            t[0].ti_Data = attrs[i].tag == GA_Image ? (ULONG)image : attrs[i].data;
            t[1].ti_Tag = TAG_DONE;
            P_LONG(attrs[i].name, SetGadgetAttrsA((struct Gadget *)g, NULL, NULL, t));
            P_LONG("  once more", SetGadgetAttrsA((struct Gadget *)g, NULL, NULL, t));
            DisposeObject(g);
        }
    }
    DisposeObject(image);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
