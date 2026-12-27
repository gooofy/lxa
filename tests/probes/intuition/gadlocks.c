/*
 * gadlocks.c - in which task Intuition calls the methods of an active gadget,
 * which of the screen's locks it has meanwhile, and which calls wait for a layer
 * or for Layer_Info that another task holds.
 *
 * Not in here is what lxa does otherwise (Phase 256): on 3.1 OpenWindow() calls
 * GM_RENDER with Layer_Info locked, too; ActivateWindow() of another window
 * returns at once when the layer of the one that was active, or Layer_Info, is
 * held; ActivateGadget() waits for the layer, SetWindowTitles() for Layer_Info.
 */
#include "menusess.h"
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <inline/utility.h>

struct Library *UtilityBase;

#define LINES 40

static char g_log[LINES][60];
static volatile int g_lines;
static volatile BOOL g_logging;
static struct Task *g_me;

static const char *whose(const struct SignalSemaphore *s)
{
    return s->ss_NestCount <= 0 || !s->ss_Owner ? "free" : s->ss_Owner == FindTask(NULL) ? "locked" : "another's";
}

static void note(const char *method, const struct GadgetInfo *gi)
{
    struct Task *t = FindTask(NULL);

    if (!g_logging || g_lines >= LINES)
        return;
    sprintf(g_log[g_lines], "%s: %s, layer %s, Layer_Info %s", method,
            !strcmp(t->tc_Node.ln_Name, "input.device") ? "input.device" : t == g_me ? "program" : "other task",
            whose(&gi->gi_Window->WLayer->Lock), whose(&gi->gi_Screen->LayerInfo.Lock));
    g_lines++;
}

static ULONG dispatch(struct IClass *cl __asm("a0"), Object *o __asm("a2"), Msg msg __asm("a1"))
{
    switch (msg->MethodID) {
    case GM_HITTEST:
        note("GM_HITTEST", ((struct gpHitTest *)msg)->gpht_GInfo);
        return GMR_GADGETHIT;
    case GM_RENDER:
        note("GM_RENDER", ((struct gpRender *)msg)->gpr_GInfo);
        return 1;
    case GM_GOACTIVE:
        note("GM_GOACTIVE", ((struct gpInput *)msg)->gpi_GInfo);
        return GMR_MEACTIVE;
    case GM_HANDLEINPUT:
        if (((struct gpInput *)msg)->gpi_IEvent->ie_Class == IECLASS_RAWKEY)
            note("GM_HANDLEINPUT", ((struct gpInput *)msg)->gpi_GInfo);
        return GMR_MEACTIVE;
    case GM_GOINACTIVE:
        note("GM_GOINACTIVE", ((struct gpGoInactive *)msg)->gpgi_GInfo);
        return 0;
    }
    return CallHookA((struct Hook *)cl->cl_Super, (APTR)o, msg);
}

static void show(const char *title)
{
    int i, n;

    Delay(5);
    finish_events();
    g_logging = FALSE;
    printf("%s\n", title);
    for (i = 0, n = g_lines; i < n; i++)
        if (!i || strcmp(g_log[i], g_log[i - 1]))
            printf("  %s\n", g_log[i]);
    if (!n)
        printf("  nothing\n");
    g_lines = 0;
    g_logging = TRUE;
}

static struct Gadget *g_gad, *g_other;
static struct Window *g_w;

static void key(void) { event(IECLASS_RAWKEY, 0x20, 0, 0, 0); }

static void ready(void)
{
    g_logging = FALSE;
    ActivateWindow(g_w);
    Delay(3);
    ActivateGadget(g_gad, g_w, NULL);
    Delay(3);
    g_lines = 0;
    g_logging = TRUE;
}

/* calls while another task holds something */
static struct TagItem g_tags[] = { { GA_UserData, 1 }, { TAG_END, 0 } };

static void j_activate(void) { ActivateWindow(g_w); }
static void j_activate_gadget(void) { ActivateGadget(g_gad, g_w, NULL); }
static void j_remove(void) { RemoveGList(g_w, g_other, 1); }
static void j_add(void) { AddGList(g_w, g_other, -1, 1, NULL); }
static void j_attrs(void) { SetGadgetAttrsA(g_other, g_w, NULL, g_tags); }
static void j_refresh(void) { RefreshGList(g_other, g_w, NULL, 1); }
static void j_titles(void) { SetWindowTitles(g_w, (STRPTR)"T", (STRPTR)-1); }
static void j_idcmp(void) { ModifyIDCMP(g_w, IDCMP_MENUPICK); }
static void j_limits(void) { WindowLimits(g_w, 20, 20, 300, 200); }

/* only: 1 while the layer is held, 2 while Layer_Info is */
static struct { const char *name; void (*job)(void); int only; } g_calls[] = {
    { "ActivateWindow", j_activate, 0 },
    { "ActivateGadget", j_activate_gadget, 2 },
    { "RemoveGList", j_remove, 0 },
    { "AddGList", j_add, 0 },
    { "SetGadgetAttrs", j_attrs, 0 },
    { "RefreshGList", j_refresh, 0 },
    { "SetWindowTitles", j_titles, 1 },
    { "ModifyIDCMP", j_idcmp, 0 },
    { "WindowLimits", j_limits, 0 },
};

static void while_held(const char *what, struct Layer *layer)
{
    unsigned i;
    BOOL waits;

    for (i = 0; i < sizeof(g_calls) / sizeof(g_calls[0]); i++) {
        if (g_calls[i].only == (layer ? 2 : 1))
            continue;
        ready();
        g_logging = FALSE;
        if (g_calls[i].job == j_activate) {
            ActivateWindow(g_a);
            Delay(3);
        } else if (g_calls[i].job == j_activate_gadget) {
            ActivateWindow(g_a);
            ActivateWindow(g_w);
            Delay(3);
        }
        hold(layer);
        start(g_calls[i].job);
        waits = !job_ends(10);
        unhold();
        if (!job_ends(100)) {
            printf("%s, %s: does not come back\n", what, g_calls[i].name);
            return;
        }
        printf("%s, %s %s\n", what, g_calls[i].name, waits ? "waits" : "at once");
    }
    ready();
    hold(layer);
    key();
    Delay(10);
    waits = !g_lines;
    unhold();
    printf("%s, a key for the gadget %s\n", what, waits ? "waits" : "at once");
    show("then");
}

int main(void)
{
    struct IClass *cl;

    g_me = FindTask(NULL);
    if (!setup() || !(UtilityBase = OpenLibrary((STRPTR)"utility.library", 37)))
        return 20;
    cl = MakeClass(NULL, (STRPTR)"gadgetclass", NULL, 0, 0);
    cl->cl_Dispatcher.h_Entry = (ULONG (*)())dispatch;
    g_other = (struct Gadget *)NewObject(cl, NULL, GA_Left, 100, GA_Top, 20, GA_Width, 60, GA_Height, 20, TAG_END);
    g_gad = (struct Gadget *)NewObject(cl, NULL, GA_Left, 20, GA_Top, 20, GA_Width, 60, GA_Height, 20,
                                       GA_RelVerify, TRUE, TAG_END);
    g_gad->NextGadget = g_other;
    g_w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 20, WA_Top, 150, WA_Width, 200, WA_Height, 80,
                         WA_Activate, TRUE, WA_Gadgets, (ULONG)g_gad, WA_IDCMP, IDCMP_GADGETUP, TAG_END);
    g_logging = TRUE;
    printf("ActivateGadget() %d\n", (int)ActivateGadget(g_gad, g_w, NULL));
    show("ActivateGadget()");
    key();
    show("a key");
    ActivateWindow(g_a);
    show("ActivateWindow() of another window");
    ActivateWindow(g_w);
    show("ActivateWindow()");
    move(50, 180, 0);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, 0, 0);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    show("a click");
    move(300, 200, 0);
    down();
    up();
    show("the menu button");
    ready();
    RefreshGList(g_gad, g_w, NULL, 1);
    show("RefreshGList()");
    RemoveGList(g_w, g_gad, 1);
    show("RemoveGList()");
    AddGList(g_w, g_gad, 0, 1, NULL);
    show("AddGList()");

    while_held("layer held", g_w->WLayer);
    while_held("Layer_Info held", NULL);

    ready();
    CloseWindow(g_w);
    show("CloseWindow()");
    DisposeObject((Object *)g_gad);
    DisposeObject((Object *)g_other);
    FreeClass(cl);
    CloseLibrary(UtilityBase);
    cleanup();
    return 0;
}
