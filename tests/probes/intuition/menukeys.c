/*
 * Probe: keys for an active string gadget while menus are shown, on the same
 * screen and on another one, also when another task holds the layer of the
 * gadget's window and draws on the menus' screen before it lets go.
 */
#include "menusess.h"

static UBYTE g_buf[40], g_undo[40];
static struct StringInfo g_si = { g_buf, g_undo, 0, 40 };
static struct Gadget g_gad = { NULL, 20, 20, 100, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_STRGADGET,
                               NULL, NULL, NULL, 0, (APTR)&g_si, 1, NULL };
static struct Screen *g_t;
static struct Window *g_w;      /* the gadget's */
static volatile int g_begun;

static void key(UWORD code)
{
    event(IECLASS_RAWKEY, code, 0, 0, 0);
    event(IECLASS_RAWKEY, code | IECODE_UP_PREFIX, 0, 0, 0);
    Delay(3);
}

/* active again, with nothing in it */
static void again(void)
{
    ActivateWindow(g_w);
    Delay(3);
    RemoveGadget(g_w, &g_gad);
    strcpy((char *)g_buf, "");
    g_si.BufferPos = g_si.DispPos = 0;
    AddGadget(g_w, &g_gad, 0);
    printf("  ActivateGadget %d\n", ActivateGadget(&g_gad, g_w, NULL) != 0);
    key(0x20);
    printf("  before \"%s\"\n", g_buf);
}

static void gadget_messages(void)
{
    struct IntuiMessage *m;

    while ((m = (struct IntuiMessage *)GetMsg(g_w->UserPort))) {
        printf("  message %08lx %04x\n", m->Class, m->Code);
        ReplyMsg((struct Message *)m);
    }
}

static void keys(const char *title)
{
    P_SECTION(title);
    again();
    down();
    printf("  menus of the two windows %d %d, of the gadget's %d\n", menus(), (g_b->Flags & WFLG_MENUSTATE) != 0,
           (g_w->Flags & WFLG_MENUSTATE) != 0);
    /* (3.1 holds those of the gadget's screen, also without menus on it) */
    printf("  layers %s\n", layers_free() ? "free" : "held");
    key(0x35);
    printf("  meanwhile \"%s\"\n", g_buf);
    up();
    printf("  released \"%s\"\n", g_buf);
    gadget_messages();
    key(0x33);
    printf("  afterwards \"%s\"\n", g_buf);
    printf("  input.device %s, layers %s\n", finish_events() ? "goes on" : "hangs", layers_free() ? "free" : "held");
}

static void refresh(void)
{
    BeginRefresh(g_w);
    g_begun = 1;
    Delay(15);
    RectFill(g_b->RPort, 20, 20, 40, 40);
    EndRefresh(g_w, TRUE);
}

int main(void)
{
    if (!setup())
        return 20;
    g_w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 20, WA_Top, 150, WA_Width, 200, WA_Height, 60,
                         WA_Gadgets, (ULONG)&g_gad, WA_IDCMP, IDCMP_GADGETUP | IDCMP_RAWKEY | IDCMP_MENUPICK | IDCMP_MOUSEBUTTONS, TAG_END);
    SetMenuStrip(g_w, &g_menu);
    keys("the same screen");
    g_w->Flags |= WFLG_RMBTRAP;
    keys("WFLG_RMBTRAP");
    g_w->Flags &= ~WFLG_RMBTRAP;
    CloseWindow(g_w);

    g_t = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 100, SA_Depth, 2, SA_DisplayID, 0x8000, SA_Top, 150, TAG_END);
    if (!g_t)
        return 20;
    g_w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_t, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 60,
                         WA_Gadgets, (ULONG)&g_gad, WA_IDCMP, IDCMP_GADGETUP | IDCMP_RAWKEY | IDCMP_MENUPICK | IDCMP_MOUSEBUTTONS, TAG_END);
    move(60, 100, 0);
    keys("the active window is on another screen, no menus");
    SetMenuStrip(g_w, &g_menu);
    keys("the active window is on another screen");
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, 60, 170);
    Delay(3);
    keys("the same, and the pointer, too");

    P_SECTION("another task refreshes the window");
    again();
    move(60, 100, 0);
    start(refresh);
    while (!g_begun)
        Delay(1);
    down();
    key(0x35);
    Delay(20);
    up();
    printf("  refresh %s\n", job_ends(50) ? "done" : "not done");
    printf("  \"%s\"\n", g_buf);
    printf("  input.device %s, layers %s\n", finish_events() ? "goes on" : "hangs", layers_free() ? "free" : "held");
    if (!g_done)
        return 20;
    CloseWindow(g_w);
    CloseScreen(g_t);
    cleanup();
    return 0;
}
