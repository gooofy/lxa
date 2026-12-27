/*
 * gadbusy.c - a gadget's method takes its time: which calls of another task wait
 * until it returns, and what the method may do itself meanwhile.
 *
 * On 3.1 these wait, too, but for GM_RENDER in the last two cases: CloseWindow()
 * and ActivateWindow() of any other window, OpenWindow(), ModifyIDCMP(),
 * ActivateGadget() and LockIBase().  On lxa they do not, so they are not in here
 * (Phase 256).
 */
#include "menusess.h"
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <inline/utility.h>

struct Library *UtilityBase;

static struct IClass *g_class;
static struct Gadget *g_gad, *g_other;
static struct Window *g_w;

/* the method that takes its time, what it does, and where it is: 1 in it, 2 done */
static volatile ULONG g_slow;
static void (*volatile g_does)(struct GadgetInfo *gi);
static volatile int g_state;
static volatile BOOL g_go;

static void take_time(struct GadgetInfo *gi)
{
    int i;

    g_state = 1;
    if (g_does)
        g_does(gi);
    else
        for (i = 0; i < 3000 && !g_go; i++)     /* until end() says so */
            WaitTOF();
    g_state = 2;
}

static ULONG dispatch(struct IClass *cl __asm("a0"), Object *o __asm("a2"), Msg msg __asm("a1"))
{
    ULONG r = 0;

    switch (msg->MethodID) {
    case GM_HITTEST:
        return GMR_GADGETHIT;
    case GM_RENDER:
        r = 1;
        break;
    case GM_GOACTIVE:
    case GM_HANDLEINPUT:
        r = GMR_MEACTIVE;
        break;
    case GM_GOINACTIVE:
        break;
    default:
        return CallHookA((struct Hook *)cl->cl_Super, (APTR)o, msg);
    }
    if (g_slow == msg->MethodID && (struct Gadget *)o == g_gad &&
        (g_slow != GM_HANDLEINPUT || ((struct gpInput *)msg)->gpi_IEvent->ie_Class == IECLASS_RAWKEY)) {
        g_slow = 0;
        take_time(((struct gpRender *)msg)->gpr_GInfo);     /* it is the first field of all of them */
    }
    return r;
}

static void make(void)
{
    g_other = (struct Gadget *)NewObject(g_class, NULL, GA_Left, 100, GA_Top, 20, GA_Width, 60, GA_Height, 20, TAG_END);
    g_gad = (struct Gadget *)NewObject(g_class, NULL, GA_Left, 20, GA_Top, 20, GA_Width, 60, GA_Height, 20, TAG_END);
    g_gad->NextGadget = g_other;
    g_w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 20, WA_Top, 150, WA_Width, 200, WA_Height, 80,
                         WA_Activate, TRUE, WA_Gadgets, (ULONG)g_gad, WA_IDCMP, IDCMP_GADGETUP, TAG_END);
    Delay(3);
}

static void unmake(void)
{
    if (g_w)
        CloseWindow(g_w);
    g_w = NULL;
    DisposeObject((Object *)g_gad);
    DisposeObject((Object *)g_other);
}

/* tasks of their own: one makes Intuition call the method, one does the call */
static void m_inactive(void) { ActivateWindow(g_a); }
static void m_active(void) { ActivateGadget(g_gad, g_w, NULL); }
static void m_render(void) { RefreshGList(g_gad, g_w, NULL, 1); }
static void m_input(void) { }

static struct { const char *name; ULONG id; void (*cause)(void); } g_methods[] = {
    { "GM_GOINACTIVE", GM_GOINACTIVE, m_inactive },
    { "GM_GOACTIVE", GM_GOACTIVE, m_active },
    { "GM_HANDLEINPUT", GM_HANDLEINPUT, m_input },
    { "GM_RENDER", GM_RENDER, m_render },
};

static void c_close(void) { CloseWindow(g_w); g_w = NULL; }
static void c_remove(void) { RemoveGList(g_w, g_gad, 1); }
static void c_remove_other(void) { RemoveGList(g_w, g_other, 1); }
static void c_draw(void) { SetAPen(g_w->RPort, 1); RectFill(g_w->RPort, 100, 50, 110, 60); }

static struct { const char *name; void (*job)(void); } g_calls[] = {
    { "CloseWindow", c_close },
    { "RemoveGList", c_remove },
    { "RemoveGList of another gadget", c_remove_other },
    { "RectFill", c_draw },
};

static volatile int g_cause_done;
static void (*g_cause)(void);

static void cause_task(void)
{
    g_cause();
    g_cause_done = 1;
}

/* FALSE: the method was not called */
static BOOL begin(int m, void (*does)(struct GadgetInfo *))
{
    int i;

    make();
    if (g_methods[m].id == GM_GOINACTIVE || g_methods[m].id == GM_HANDLEINPUT)
        ActivateGadget(g_gad, g_w, NULL);
    Delay(3);
    g_go = FALSE;
    g_state = 0;
    g_does = does;
    g_slow = g_methods[m].id;
    g_cause = g_methods[m].cause;
    g_cause_done = 0;
    CreateNewProcTags(NP_Entry, (ULONG)cause_task, NP_StackSize, 16384, TAG_END);
    if (g_slow == GM_HANDLEINPUT)
        event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    for (i = 0; i < 50 && !g_state; i++)
        Delay(1);
    return g_state != 0;
}

static BOOL end(const char *what)
{
    int i;

    g_go = TRUE;
    for (i = 0; i < 150 && (g_state != 2 || !g_cause_done); i++)
        Delay(1);
    if (g_state != 2 || !g_cause_done || !finish_events()) {
        printf("%s: does not come back\n", what);
        return FALSE;
    }
    return TRUE;
}

static BOOL calls(int m)
{
    unsigned i;

    for (i = 0; i < sizeof(g_calls) / sizeof(g_calls[0]); i++) {
        BOOL waits;

        if (!begin(m, NULL)) {
            printf("%s: not called\n", g_methods[m].name);
            unmake();
            return TRUE;
        }
        start(g_calls[i].job);
        waits = !job_ends(15);
        if (!end(g_methods[m].name) || !job_ends(150)) {
            printf("%s, %s: hangs\n", g_methods[m].name, g_calls[i].name);
            return FALSE;
        }
        printf("%s, %s %s\n", g_methods[m].name, g_calls[i].name, waits ? "waits" : "at once");
        unmake();
    }
    return TRUE;
}

/* what the method does */
static struct TagItem g_tags[] = { { GA_UserData, 1 }, { TAG_END, 0 } };

static void d_draw(struct GadgetInfo *gi)
{
    struct RastPort *rp = ObtainGIRPort(gi);

    if (rp) {
        SetAPen(rp, 1);
        RectFill(rp, 20, 20, 40, 40);
        ReleaseGIRPort(rp);
    }
}

static void d_attrs(struct GadgetInfo *gi) { SetGadgetAttrsA(g_other, gi->gi_Window, NULL, g_tags); }
static void d_refresh(struct GadgetInfo *gi) { RefreshGList(g_other, gi->gi_Window, NULL, 1); }
static void d_draw_b(struct GadgetInfo *gi) { SetAPen(g_b->RPort, 1); RectFill(g_b->RPort, 20, 20, 40, 40); }
static void d_front(struct GadgetInfo *gi) { WindowToFront(gi->gi_Window); }

static struct { const char *name; void (*does)(struct GadgetInfo *); } g_actions[] = {
    { "ObtainGIRPort and RectFill", d_draw },
    { "SetGadgetAttrs of another gadget", d_attrs },
    { "RefreshGList of another gadget", d_refresh },
    { "RectFill in another window", d_draw_b },
    { "WindowToFront", d_front },
};

static BOOL actions(int m)
{
    unsigned i;

    for (i = 0; i < sizeof(g_actions) / sizeof(g_actions[0]); i++) {
        if (!begin(m, g_actions[i].does)) {
            printf("%s: not called\n", g_methods[m].name);
            unmake();
            return TRUE;
        }
        if (!end(g_actions[i].name)) {
            printf("%s, the method calls %s: hangs\n", g_methods[m].name, g_actions[i].name);
            return FALSE;
        }
        printf("%s, the method calls %s: returns\n", g_methods[m].name, g_actions[i].name);
        unmake();
    }
    return TRUE;
}

int main(void)
{
    unsigned m;

    if (!setup() || !(UtilityBase = OpenLibrary((STRPTR)"utility.library", 37)))
        return 20;
    g_class = MakeClass(NULL, (STRPTR)"gadgetclass", NULL, 0, 0);
    g_class->cl_Dispatcher.h_Entry = (ULONG (*)())dispatch;
    for (m = 0; m < 4; m++)
        if (!calls(m))
            return 20;
    for (m = 0; m < 4; m++)
        if (!actions(m))
            return 20;
    FreeClass(g_class);
    CloseLibrary(UtilityBase);
    cleanup();
    return 0;
}
