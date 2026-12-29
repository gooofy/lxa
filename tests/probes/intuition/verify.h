/*
 * verify.h - for the probes about questions that nobody answers (IDCMP_REQVERIFY,
 * IDCMP_MENUVERIFY, IDCMP_SIZEVERIFY) and about calls while the user holds the
 * menu button.
 */
#ifndef LXA_VERIFY_H
#define LXA_VERIFY_H

#include "dmreq.h"

static struct Requester g_r;
static struct Window *g_w;
static struct Screen *g_sc;
static void c_ask_b(void) { Request(&g_r, g_b); }
static void c_end_b(void) { EndRequest(&g_r, g_b); }
static void c_ask_a(void) { Request(&g_r, g_a); }
static void c_open(void) { g_w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 400, WA_Top, 150, WA_Width, 80, WA_Height, 50, TAG_END); }
static void c_close(void) { CloseWindow(g_w); }
static void c_move(void) { MoveWindow(g_b, 1, 0); }
static void c_oscreen(void) { g_sc = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 100, SA_Depth, 1, SA_DisplayID, 0x8000, SA_Behind, TRUE, TAG_END); }
static void c_cscreen(void) { CloseScreen(g_sc); }
static void c_box(void) { ChangeWindowBox(g_b, 300, 60, 200, 80); }
static void c_infront(void) { MoveWindowInFrontOf(g_b, g_a); }
static void c_titles(void) { SetWindowTitles(g_b, (STRPTR)"x", (STRPTR)-1); }
static void c_closea(void) { CloseWindow(g_a); g_a = NULL; }

static const char *const questions[] = { "REQVERIFY", "REQVERIFY", "MENUHOT", "MENUWAITING", "SIZEVERIFY" };

/* 0: REQVERIFY, up; 1: held; 2: MENUHOT, held; 3: MENUWAITING, held; 4: SIZEVERIFY, held */
static struct IntuiMessage *ask(int q)
{
    struct IntuiMessage *m;
    struct Window *w = q == 3 ? g_b : g_a;
    ULONG class = q < 2 ? IDCMP_REQVERIFY : q < 4 ? IDCMP_MENUVERIFY : IDCMP_SIZEVERIFY;

    ActivateWindow(g_a);
    Delay(60);
    finish_events();
    heard();
    ModifyIDCMP(w, w->IDCMPFlags | class);
    if (q < 2)
        SetDMRequest(g_a, init(&g_dm, 0));
    if (q < 4) {
        down();
        if (q < 2) {
            up();
            down();
            if (!q)
                up();
        }
    } else {
        move(g_a->LeftEdge + g_a->Width - 4, g_a->TopEdge + g_a->Height - 3, 0);
        button(IECODE_LBUTTON);
    }
    Delay(3);
    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort)) && m->Class != class)
        ReplyMsg((struct Message *)m);
    printf(" asked %d", m != NULL);
    return m;
}

static struct Window *mk(void)
{
    struct Window *w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 20, WA_Top, 60, WA_Width, 200, WA_Height, 80,
                         WA_MinWidth, 60, WA_MinHeight, 30, WA_Activate, TRUE, WA_DragBar, TRUE, WA_SizeGadget, TRUE,
                         WA_IDCMP, IDCMP_MENUPICK | IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY, TAG_END);
    SetMenuStrip(w, &g_menu);
    return w;
}

static void clean(void)
{
    struct IntuiMessage *m;

    ClearDMRequest(g_a);
    ModifyIDCMP(g_a, g_a->IDCMPFlags & ~(IDCMP_REQVERIFY | IDCMP_MENUVERIFY | IDCMP_SIZEVERIFY));
    ModifyIDCMP(g_b, g_b->IDCMPFlags & ~IDCMP_MENUVERIFY);
    while ((m = (struct IntuiMessage *)GetMsg(g_b->UserPort)))
        ReplyMsg((struct Message *)m);
    move(60, 100, 0);
    finish_events();
    heard();
}

static BOOL begin(void)
{
    if (!setup())
        return FALSE;
    CloseWindow(g_a);
    g_a = mk();
    init(&g_r, 0);
    return TRUE;
}

#endif
