/*
 * Probe: the first gadget of the list at a place decides about the press, whether it can be
 * pressed or not: a disabled one, one under a requester, and an object whose GM_HITTEST
 * says no, each over another gadget, over a system gadget and over the drag bar; whether
 * the object is asked; and which rows of the title bar drag.
 */
#include "barpress.h"
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>

static struct Gadget g_under = { NULL, 100, 1, 30, 20, 0, 0, GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 7, NULL };
static volatile WORD g_asked;
static volatile BOOL g_no;

static ULONG dispatch(register struct IClass *cl __asm("a0"), register Object *o __asm("a2"), register Msg msg __asm("a1"))
{
    switch (msg->MethodID) {
    case GM_HITTEST:
        g_asked++;
        return g_no ? 0 : GMR_GADGETHIT;
    case GM_GOACTIVE:
        return GMR_NOREUSE;
    case GM_RENDER:
    case GM_GOINACTIVE:
        return 0;
    }
    return CallHookPkt(&cl->cl_Super->cl_Dispatcher, o, msg);
}

int main(void)
{
    static const char *const what[] = { "enabled", "disabled", "object", "object that says no", "disabled object", "disabled object that says no" };
    static const char *const reqs[] = { "", ", a requester", ", NOISYREQ" };
    struct IClass *cl;
    struct Gadget *g;
    WORD i, r, y;

    if (!bar_begin())
        return 20;
    cl = MakeClass(NULL, (STRPTR)"gadgetclass", NULL, 0, 0);
    cl->cl_Dispatcher.h_Entry = (ULONG (*)())dispatch;
    for (r = 0; r < 3; r++)
        for (i = 0; i < 6; i++) {
            win(WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET, NULL);
            g = i < 2 ? &g_bar : (struct Gadget *)NewObject(cl, NULL, GA_ID, 9, GA_Top, 1, GA_Width, 30, GA_Height, 20, TAG_END);
            g_no = i == 3 || i == 5;
            printf("%s%s\n", what[i], reqs[r]);
            own(&g_under, 100, 0, 0);
            own(g, 100, 0, i == 1 || i >= 4 ? GFLG_DISABLED : 0);
            if (r)
                Request(requester(&g_rq, 30, 40, 60, 40, NULL, r == 2 ? NOISYREQ : 0), g_a);
            Delay(3);
            quiet();
            g_asked = 0;
            press("over another", 110, 15);
            RemoveGList(g_a, &g_under, 1);
            press("over the bar", 110, 5);
            RemoveGList(g_a, g, 1);
            own(g, 270, 0, i == 1 || i >= 4 ? GFLG_DISABLED : 0);
            quiet();
            press("over the depth gadget", 290, 5);
            RemoveGList(g_a, g, 1);
            own(g, 0, 0, i == 1 || i >= 4 ? GFLG_DISABLED : 0);
            press("over the close gadget", 8, 5);
            RemoveGList(g_a, g, 1);
            printf("  asked %d\n", g_asked);
            if (r)
                EndRequest(&g_rq, g_a);
            CloseWindow(g_a);
            if (i >= 2)
                DisposeObject(g);
        }
    FreeClass(cl);
    for (i = 0; i < 2; i++) {
        win(WFLG_DRAGBAR | WFLG_CLOSEGADGET | (i ? WFLG_BORDERLESS : 0), NULL);
        Delay(3);
        quiet();
        printf("rows%s\n", i ? ", borderless" : "");
        for (y = 0; y < 13; y++)
            if (y < 2 || y > 6)
                press("row", 200, y);
        press("close, its last row", 8, 10);
        CloseWindow(g_a);
    }
    /* the same in a requester */
    for (i = 0; i < 2; i++) {
        win(WFLG_DRAGBAR, NULL);
        g_under.LeftEdge = g_under.TopEdge = g_bar.LeftEdge = g_bar.TopEdge = 5;
        g_under.NextGadget = NULL;
        g_bar.NextGadget = &g_under;
        g_bar.Flags = GFLG_GADGHCOMP | (i ? GFLG_DISABLED : 0);
        g_bar.GadgetType = g_under.GadgetType = GTYP_BOOLGADGET | GTYP_REQGADGET;
        Request(requester(&g_rq, 30, 40, 60, 40, &g_bar, 0), g_a);
        Delay(3);
        quiet();
        printf("in a requester, %s\n", what[i]);
        press("over another", 45, 55);
        EndRequest(&g_rq, g_a);
        CloseWindow(g_a);
    }
    return bar_end();
}
