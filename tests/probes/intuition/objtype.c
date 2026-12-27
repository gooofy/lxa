/*
 * Probe: a proportional and a string gadget object that two tasks draw at the
 * same time (Intuition, when the window is sized, and the program).  A task of
 * higher priority looks at their types all the time and draws them, too: they
 * stay what they are.
 */
#include <exec/types.h>
#include <exec/tasks.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/gadgetclass.h>
#include <intuition/classes.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/alib_protos.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static struct Window *g_w;
static struct Gadget *g_prop, *g_str;
static volatile BOOL g_stop, g_stopped;
static volatile UWORD g_prop_types, g_str_types;     /* a bit for each type seen */

static void look(void)
{
    g_prop_types |= 1 << (g_prop->GadgetType & GTYP_GTYPEMASK);
    g_str_types |= 1 << (g_str->GadgetType & GTYP_GTYPEMASK);
}

static void other(void)
{
    while (!g_stop)
    {
        Delay(1);
        look();
        RefreshGList(g_prop, g_w, NULL, 2);
        look();
    }
    g_stopped = TRUE;
}

int main(void)
{
    struct Screen *s;
    int i;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    if (!IntuitionBase || !GfxBase)
        return 20;
    s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 2, TAG_END);
    if (!s)
        return 20;
    g_str = (struct Gadget *)NewObject(NULL, "strgclass", GA_Left, 20, GA_Top, 40, GA_Width, 100, GA_Height, 14,
                                       STRINGA_TextVal, "text", TAG_END);
    g_prop = (struct Gadget *)NewObject(NULL, "propgclass", GA_Left, 20, GA_Top, 60, GA_Width, 200, GA_Height, 100,
                                        PGA_Freedom, FREEVERT, PGA_Total, 10, PGA_Visible, 5, PGA_NewLook, TRUE,
                                        TAG_END);
    if (!g_str || !g_prop)
        return 20;
    g_prop->NextGadget = g_str;
    g_w = OpenWindowTags(NULL, WA_CustomScreen, s, WA_Width, 300, WA_Height, 190, WA_Gadgets, g_prop, TAG_END);
    if (!g_w)
        return 20;
    if (!CreateNewProcTags(NP_Entry, (ULONG)other, NP_Priority, 5, NP_StackSize, 8192, TAG_END))
        return 20;
    for (i = 0; i < 150; i++)
    {
        RefreshGList(g_prop, g_w, NULL, 2);
        look();
    }
    g_stop = TRUE;
    while (!g_stopped)
        Delay(1);
    Delay(2);
    P_HEX("types of the proportional gadget", g_prop_types);
    P_HEX("types of the string gadget", g_str_types);
    CloseWindow(g_w);
    DisposeObject(g_prop);
    DisposeObject(g_str);
    CloseScreen(s);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
