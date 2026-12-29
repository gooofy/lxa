/*
 * chord.h - for the probes gadmenu and gadmenulock: the user holds a gadget with the
 * select button (or has clicked into a string gadget) and presses the menu button
 * as well, or the other way round; meanwhile another task calls Intuition.  Printed
 * is whether that call is back: with both buttons down, after the first is up, and
 * after the second.
 */
#ifndef LXA_CHORD_H
#define LXA_CHORD_H

#include "verify.h"
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>

static struct Gadget g_bool = { NULL, 20, 30, 60, 20, GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_IMMEDIATE, GTYP_BOOLGADGET,
                                NULL, NULL, NULL, 0, NULL, 5, NULL };
static UBYTE g_buf[20] = "text", g_undo[20];
static struct StringInfo g_si = { g_buf, g_undo, 0, 20 };
static struct Gadget g_str = { NULL, 20, 30, 60, 10, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_STRGADGET,
                               NULL, NULL, NULL, 0, &g_si, 6, NULL };
static struct PropInfo g_pi = { AUTOKNOB | FREEHORIZ, 0, 0, 0x4000, 0 };
static struct Image g_im;
static struct Gadget g_prop = { NULL, 20, 30, 60, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_PROPGADGET,
                                &g_im, NULL, NULL, 0, &g_pi, 7, NULL };
static struct Gadget *g_own;
static struct Layer *g_locked;
static void (*g_call)(void);
static volatile int g_began;

static ULONG dispatch(register struct IClass *cl __asm("a0"), register Object *o __asm("a2"),
                      register Msg msg __asm("a1"))
{
    typedef ULONG (*Entry)(register struct IClass *cl __asm("a0"), register Object *o __asm("a2"),
                           register Msg msg __asm("a1"));

    switch (msg->MethodID) {
    case GM_HITTEST:
        return GMR_GADGETHIT;
    case GM_GOACTIVE:
        return GMR_MEACTIVE;
    case GM_HANDLEINPUT: {
        struct InputEvent *ie = ((struct gpInput *)msg)->gpi_IEvent;

        return ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code == (IECODE_LBUTTON | IECODE_UP_PREFIX) ? GMR_NOREUSE : GMR_MEACTIVE;
    }
    case GM_GOINACTIVE:
    case GM_RENDER:
        return 0;
    }
    return ((Entry)cl->cl_Super->cl_Dispatcher.h_Entry)(cl->cl_Super, o, msg);
}

static void caller(void)
{
    if (g_locked)
        LockLayerRom(g_locked);
    g_began = 1;
    g_call();
    if (g_locked)
        UnlockLayerRom(g_locked);
}

#define LUP (IECODE_LBUTTON | IECODE_UP_PREFIX)
#define RUP (IECODE_RBUTTON | IECODE_UP_PREFIX)

enum { K_BOOL, K_STR, K_OWN, K_ACTIVE, K_PROP, K_CLOSE };
static const char *const gads[] = { "boolean", "string", "custom", "active string", "prop", "close" };

static BOOL chord(int kind, BOOL menufirst, BOOL menuupfirst, const char *what, void (*call)(void), BOOL lock, BOOL menus)
{
    struct Gadget *g = kind == K_BOOL ? &g_bool : kind == K_OWN ? g_own : kind == K_PROP ? &g_prop : &g_str;

    printf("%s, %s first, %s up first%s%s, %s:", gads[kind], menufirst ? "menu" : "select", menuupfirst ? "menu" : "select",
           lock ? ", locked" : "", menus ? ", menus" : "", what);
    ActivateWindow(g_a);
    Delay(40);
    finish_events();
    heard();
    if (!menus)
        ClearMenuStrip(g_a);
    AddGList(g_a, g, -1, 1, NULL);
    RefreshGList(g, g_a, NULL, 1);
    if (kind == K_CLOSE)
        move(28, 65, 0);
    else
        move(20 + 40, 60 + 35, 0);
    if (menufirst)
        down();
    button(IECODE_LBUTTON);
    if (kind == K_ACTIVE)
        button(LUP);
    if (!menufirst)
        down();
    g_call = call;
    g_locked = lock ? g_a->WLayer : NULL;
    g_began = 0;
    start(caller);
    while (!g_began)
        Delay(1);
    Delay(8);
    printf(" %s", g_done ? "back" : "waits");
    if (menuupfirst)
        up();
    if (kind != K_ACTIVE)
        button(LUP);
    Delay(5);
    printf(" %s", g_done ? "back" : "waits");
    if (!menuupfirst)
        up();
    printf(" %s", job_ends(100) ? "back" : "waits");
    printf(", input %d\n", finish_events());
    if (!g_done)
        return FALSE;
    heard();
    RemoveGList(g_a, g, 1);
    ResetMenuStrip(g_a, &g_menu);
    return TRUE;
}

static struct IClass *g_class;

static BOOL chord_begin(void)
{
    if (!begin())
        return FALSE;
    CloseWindow(g_a);
    g_a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 20, WA_Top, 60, WA_Width, 200, WA_Height, 80,
                         WA_Activate, TRUE, WA_DragBar, TRUE, WA_CloseGadget, TRUE, WA_IDCMP,
                         IDCMP_MENUPICK | IDCMP_MOUSEBUTTONS | IDCMP_CLOSEWINDOW, TAG_END);
    SetMenuStrip(g_a, &g_menu);
    g_class = MakeClass(NULL, (UBYTE *)"gadgetclass", NULL, 0, 0);
    g_class->cl_Dispatcher.h_Entry = (ULONG (*)())dispatch;
    g_own = (struct Gadget *)NewObject(g_class, NULL, GA_Left, 20, GA_Top, 30, GA_Width, 60, GA_Height, 20, TAG_END);
    return TRUE;
}

static void chord_end(void)
{
    DisposeObject(g_own);
    FreeClass(g_class);
    cleanup();
    printf("end\n");
}

#endif
