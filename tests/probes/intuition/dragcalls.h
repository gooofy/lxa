/*
 * dragcalls.h - for the probes about what programs call while the user drags or
 * sizes a window: which calls wait until the button is up, and what becomes of
 * the drag.  Those that move, size or arrange windows return on 3.1, which
 * leaves them to input.device; on lxa they wait (LXA_UNIMPLEMENTED in
 * _frame_over_late()): "later" for both.
 */
#ifndef LXA_DRAGCALLS_H
#define LXA_DRAGCALLS_H

#include "menusess.h"

static struct Screen *g_other, *g_tmp_s;
static struct Window *g_there;          /* on the other screen */
static struct Window *g_tmp_w;
static struct Requester g_rq;
static UWORD g_ptr[] = { 0, 0, 0x8000, 0x8000, 0, 0 };

static struct Window *win(struct Screen *s, WORD x, WORD y, WORD w, WORD h, BOOL active)
{
    return OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, x, WA_Top, y, WA_Width, w, WA_Height, h,
                          WA_MinWidth, 60, WA_MinHeight, 30, WA_MaxWidth, 400, WA_MaxHeight, 180, WA_Activate, active,
                          WA_DragBar, TRUE, WA_SizeGadget, TRUE, WA_IDCMP,
                          IDCMP_MENUPICK | IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY, TAG_END);
}

static void c_nothing(void) { }
static void c_front(void) { ScreenToFront(g_other); }
static void c_back(void) { ScreenToBack(g_s); }
static void c_wbfront(void) { WBenchToFront(); }
static void c_depth(void) { ScreenDepth(g_other, SDEPTH_TOFRONT, NULL); }
static void c_movescreen(void) { MoveScreen(g_other, 0, 20); }
static void c_movethis(void) { MoveScreen(g_s, 0, 20); }
static void c_beep(void) { DisplayBeep(g_s); }
static void c_openscreen(void)
{
    g_tmp_s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 100, SA_Depth, 1, SA_DisplayID, 0x8000, SA_Behind, TRUE,
                             TAG_END);
}
static void c_closescreen(void) { CloseScreen(g_tmp_s); }
static void c_open(void) { g_tmp_w = win(g_s, 400, 20, 100, 50, FALSE); }
static void c_close(void) { CloseWindow(g_tmp_w); }
static void c_openthere(void) { g_tmp_w = win(g_other, 400, 20, 100, 50, FALSE); }
static void c_openactive(void) { g_tmp_w = win(g_s, 400, 20, 100, 50, TRUE); }
static void c_move(void) { MoveWindow(g_a, 5, 3); }
static void c_size(void) { SizeWindow(g_a, 6, 4); }
static void c_moveb(void) { MoveWindow(g_b, 1, 1); }
static void c_box(void) { ChangeWindowBox(g_a, 30, 50, 180, 70); }
static void c_tofront(void) { WindowToFront(g_b); }
static void c_aback(void) { WindowToBack(g_a); }
static void c_zip(void) { ZipWindow(g_a); }
static void c_activate(void) { ActivateWindow(g_b); }
static void c_titles(void) { SetWindowTitles(g_a, (STRPTR)"new", (STRPTR)-1); }
static void c_titlesthere(void) { SetWindowTitles(g_there, (STRPTR)"new", (STRPTR)-1); }
static void c_showtitle(void) { ShowTitle(g_s, TRUE); }
static void c_text(void) { Move(g_b->RPort, 20, 40); Text(g_b->RPort, (STRPTR)"text", 4); }
static void c_textthere(void) { Move(g_there->RPort, 20, 40); Text(g_there->RPort, (STRPTR)"text", 4); }
static void c_screentext(void) { Move(&g_s->RastPort, 20, 240); Text(&g_s->RastPort, (STRPTR)"text", 4); }
static void c_idcmp(void) { ModifyIDCMP(g_a, g_a->IDCMPFlags); }
static void c_limits(void) { WindowLimits(g_a, 230, 100, 0, 0); }
static void c_limitsback(void) { WindowLimits(g_a, 60, 30, 0, 0); }
static void c_refresh(void) { BeginRefresh(g_b); EndRefresh(g_b, TRUE); }
static void c_frame(void) { RefreshWindowFrame(g_b); }
static void c_pointer(void) { SetPointer(g_a, g_ptr, 1, 16, 0, 0); }
static void c_menus(void) { SetMenuStrip(g_a, &g_menu); }
static void c_nomenus(void) { ClearMenuStrip(g_a); }
static void c_request(void) { InitRequester(&g_rq); Request(&g_rq, g_a); }
static void c_endrequest(void) { EndRequest(&g_rq, g_a); }
static void c_ibase(void) { UnlockIBase(LockIBase(0)); }
static void c_pub(void) { UnlockPubScreen(NULL, LockPubScreen(NULL)); }
static void c_closea(void) { CloseWindow(g_a); }

static BOOL is_later(void (*call)(void))
{
    return call == c_move || call == c_size || call == c_moveb || call == c_box || call == c_tofront ||
           call == c_aback || call == c_zip;
}

static void one(const char *what, void (*call)(void), BOOL size)
{
    WORD x = g_a->LeftEdge + (size ? g_a->Width - 4 : 40);
    WORD y = g_a->TopEdge + (size ? g_a->Height - 3 : 3);
    WORD l = g_a->LeftEdge, t = g_a->TopEdge, w = g_a->Width, h = g_a->Height;
    BOOL now, front;

    ScreenToFront(g_s);
    WindowToFront(g_a);
    ActivateWindow(g_a);
    Delay(5);
    move(x, y, 0);
    button(IECODE_LBUTTON);
    move(x + 10, y + 5, IEQUALIFIER_LEFTBUTTON);
    start(call);
    now = job_ends(6);
    front = IntuitionBase->FirstScreen == g_s;
    move(x + 12, y + 6, IEQUALIFIER_LEFTBUTTON);
    printf("%s: %s, in front %d, layers free %d;", what, is_later(call) ? "later" : now ? "at once" : "waits", front,
           layers_free());
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    printf(" button up:");
    printf(" ends %d", job_ends(50));
    printf(", input goes on %d", finish_events());
    Delay(5);
    if (call == c_closea)
        g_a = NULL;
    if (g_a) {
        printf(", by %d,%d %d,%d", g_a->LeftEdge - l, g_a->TopEdge - t, g_a->Width - w, g_a->Height - h);
        printf(", in front %d, active %s", IntuitionBase->FirstScreen == g_s,
               IntuitionBase->ActiveWindow == g_a ? "it" : IntuitionBase->ActiveWindow == g_b ? "other" : "none of them");
    }
    printf("\n");
    if (g_a) {
        struct IntuiMessage *m;

        while ((m = (struct IntuiMessage *)GetMsg(g_a->UserPort))) {
            printf("  told %lx %x\n", m->Class, m->Code);
            ReplyMsg((struct Message *)m);
        }
        MoveScreen(g_s, 0, -g_s->TopEdge);
        MoveScreen(g_other, 0, -g_other->TopEdge);
        ChangeWindowBox(g_a, 40, 60, 200, 80);
        Delay(5);
    }
}

static void all(void);

int main(void)
{
    if (!setup())
        return 20;
    CloseWindow(g_a);
    CloseWindow(g_b);
    g_other = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 200, SA_Depth, 1, SA_DisplayID, 0x8000, TAG_END);
    g_there = win(g_other, 50, 20, 200, 80, FALSE);
    g_b = win(g_s, 100, 100, 300, 120, FALSE);
    g_a = win(g_s, 40, 60, 200, 80, TRUE);
    all();
    if (g_a)
        CloseWindow(g_a);
    g_a = win(g_s, 40, 60, 200, 80, TRUE);
    CloseWindow(g_there);
    CloseScreen(g_other);
    cleanup();
    return 0;
}

#endif
