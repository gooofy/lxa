/*
 * Probe: what a program is told while the user drags or sizes its window, and
 * when: after the press, the moves, and the release; whether the layers are free
 * meanwhile; a press without a move, a move back to where it began, the menu
 * button, keys; IDCMP_SIZEVERIFY answered late or never; layers held by others.
 */
#include "menusess.h"

#define ALL (IDCMP_NEWSIZE | IDCMP_CHANGEWINDOW | IDCMP_REFRESHWINDOW | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | \
             IDCMP_INTUITICKS | IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW | IDCMP_RAWKEY | IDCMP_MENUPICK | \
             IDCMP_GADGETDOWN | IDCMP_GADGETUP)

static struct IntuiMessage *g_verify;

static const char *name(ULONG class)
{
    switch (class) {
    case IDCMP_NEWSIZE:        return "NEWSIZE";
    case IDCMP_SIZEVERIFY:     return "SIZEVERIFY";
    case IDCMP_CHANGEWINDOW:   return "CHANGEWINDOW";
    case IDCMP_REFRESHWINDOW:  return "REFRESHWINDOW";
    case IDCMP_MOUSEBUTTONS:   return "MOUSEBUTTONS";
    case IDCMP_MOUSEMOVE:      return "MOUSEMOVE";
    case IDCMP_ACTIVEWINDOW:   return "ACTIVEWINDOW";
    case IDCMP_INACTIVEWINDOW: return "INACTIVEWINDOW";
    case IDCMP_RAWKEY:         return "RAWKEY";
    case IDCMP_MENUPICK:       return "MENUPICK";
    case IDCMP_GADGETDOWN:     return "GADGETDOWN";
    case IDCMP_GADGETUP:       return "GADGETUP";
    }
    return "?";
}

static void told_one(const char *who, struct Window *w)
{
    struct IntuiMessage *m;
    WORD ticks = 0;

    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        if (m->Class == IDCMP_INTUITICKS)
            ticks++;
        else
            printf("  %s: %s %04x at %d,%d\n", who, name(m->Class), m->Code, m->MouseX, m->MouseY);
        if (m->Class == IDCMP_REFRESHWINDOW) {
            BeginRefresh(w);
            EndRefresh(w, TRUE);
        }
        if (m->Class == IDCMP_SIZEVERIFY)
            g_verify = m;
        else
            ReplyMsg((struct Message *)m);
    }
    if (ticks)
        printf("  %s: ticks\n", who);
}

static void told(const char *what)
{
    WORD i = 0;

    Delay(8);
    while (i < g_n && CheckIO((struct IORequest *)g_req[i]))
        i++;
    if (i == g_n)
        finish_events();        /* makes room for more */
    printf("%s: %d,%d %dx%d, layers free %d\n", what, g_a->LeftEdge, g_a->TopEdge, g_a->Width, g_a->Height,
           layers_free());
    if (g_n)
        printf("  input waits\n");
    told_one("it", g_a);
    told_one("other", g_b);
}

static void answer(void)
{
    if (g_verify)
        ReplyMsg((struct Message *)g_verify);
    g_verify = NULL;
}

static struct Window *win(WORD x, WORD y, WORD w, WORD h, BOOL active, ULONG more)
{
    return OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, x, WA_Top, y, WA_Width, w, WA_Height, h,
                          WA_MinWidth, 60, WA_MinHeight, 30, WA_MaxWidth, 400, WA_MaxHeight, 180, WA_Activate, active,
                          WA_DragBar, TRUE, WA_SizeGadget, TRUE, WA_ReportMouse, TRUE, WA_SimpleRefresh, TRUE,
                          WA_IDCMP, ALL | more, TAG_END);
}

static void press(void) { button(IECODE_LBUTTON); }
static void release(void) { button(IECODE_LBUTTON | IECODE_UP_PREFIX); }
static void to(WORD x, WORD y) { move(x, y, IEQUALIFIER_LEFTBUTTON); }

static void round_trip(const char *what, BOOL size)
{
    WORD x = size ? g_a->LeftEdge + g_a->Width - 4 : g_a->LeftEdge + 40;
    WORD y = size ? g_a->TopEdge + g_a->Height - 3 : g_a->TopEdge + 3;

    printf("-- %s\n", what);
    move(x, y, 0);
    Delay(3);
    told("before");
    press();
    told("pressed");
    release();
    told("released where it was");
    press();
    to(x + 10, y + 5);
    told("moved");
    to(x + 20, y + 10);
    told("further");
    event(IECLASS_RAWKEY, 0x20, IEQUALIFIER_LEFTBUTTON, 0, 0);
    event(IECLASS_RAWKEY, 0x20 | IECODE_UP_PREFIX, IEQUALIFIER_LEFTBUTTON, 0, 0);
    told("a key");
    release();
    told("released");
    x += 20;
    y += 10;
    press();
    to(x - 10, y - 5);
    to(x, y);
    release();
    told("there and back");
    press();
    to(x - 10, y - 5);
    told("again");
    down();
    told("the menu button");
    to(x - 20, y - 5);
    told("moved after it");
    up();
    told("menu button up");
    release();
    told("select button up");
    printf("input goes on %d\n", finish_events());
}

static void verified(void)
{
    WORD x = g_a->LeftEdge + g_a->Width - 4, y = g_a->TopEdge + g_a->Height - 3;

    printf("-- SIZEVERIFY\n");
    ModifyIDCMP(g_a, ALL | IDCMP_SIZEVERIFY);
    move(x, y, 0);
    told("before");
    press();
    told("pressed");
    to(x + 10, y + 5);
    told("moved");
    answer();
    told("answered");
    to(x + 12, y + 6);
    told("moved");
    release();
    told("released");
    x += 12;
    y += 6;
    press();
    to(x - 10, y - 5);
    told("pressed and moved");
    release();
    told("released before the answer");
    printf("input goes on %d\n", finish_events());
    answer();
    told("answered");
    x = g_a->LeftEdge + g_a->Width - 4;
    y = g_a->TopEdge + g_a->Height - 3;
    move(x, y, 0);
    press();
    to(x - 10, y - 5);
    told("pressed and moved, never answered");
    Delay(100);
    told("two seconds later");
    release();
    told("released");
    answer();
    told("answered");
    printf("input goes on %d\n", finish_events());
    ModifyIDCMP(g_a, ALL);
}

/* a tick that came during hold() belongs to no line: whether one does is chance, on
 * 3.1 too */
static void drop_ticks(void)
{
    struct IntuiMessage *m;

    while ((m = (struct IntuiMessage *)GetMsg(g_a->UserPort))) {
        if (m->Class != IDCMP_INTUITICKS)
            printf("  it, before the press: %s\n", name(m->Class));
        ReplyMsg((struct Message *)m);
    }
}

/* another task holds a layer */
static void held(const char *what, struct Layer *l, BOOL size)
{
    WORD x = size ? g_a->LeftEdge + g_a->Width - 4 : g_a->LeftEdge + 40;
    WORD y = size ? g_a->TopEdge + g_a->Height - 3 : g_a->TopEdge + 3;

    printf("-- %s\n", what);
    move(x, y, 0);
    told("before");
    hold(l);
    drop_ticks();
    press();
    told("pressed");
    to(x - 10, y - 5);
    told("moved");
    release();
    told("released");
    unhold();
    told("free again");
    printf("input goes on %d\n", finish_events());
}

int main(void)
{
    if (!setup())
        return 20;
    CloseWindow(g_a);
    CloseWindow(g_b);
    g_b = win(100, 100, 300, 120, FALSE, 0);
    g_a = win(40, 60, 200, 80, TRUE, 0);
    round_trip("drag", FALSE);
    round_trip("size", TRUE);
    verified();
    printf("-- pressed twice\n");
    move(g_a->LeftEdge + 40, g_a->TopEdge + 3, 0);
    told("before");
    press();
    to(g_a->LeftEdge + 50, g_a->TopEdge + 8);
    press();
    told("again");
    to(g_a->LeftEdge + 60, g_a->TopEdge + 13);
    release();
    told("released");
    printf("input goes on %d\n", finish_events());
    move(g_a->LeftEdge + 40, g_a->TopEdge + 3, 0);
    press();
    to(g_a->LeftEdge + 20, g_a->TopEdge - 7);
    release();
    told("and back");
    held("drag, its layer is held", g_a->WLayer, FALSE);
    held("size, its layer is held", g_a->WLayer, TRUE);
    held("drag, the other's layer is held", g_b->WLayer, FALSE);
    held("drag, LayerInfo is held", NULL, FALSE);
    cleanup();
    return 0;
}
