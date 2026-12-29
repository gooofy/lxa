/*
 * barpress.h - for the probes about who gets a press in the title bar: a program's gadget
 * (30x20 at 100,1, so that it reaches below the bar) before the drag bar in the list or
 * behind it, enabled or disabled, without a requester, with one, and with NOISYREQ
 */
#ifndef LXA_BARPRESS_H
#define LXA_BARPRESS_H

#include "reqgad.h"

static struct Gadget g_bar = { NULL, 100, 1, 30, 20, 0, 0, GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 6, NULL };

static void press(const char *what, WORD x, WORD y)
{
    WORD l = g_a->LeftEdge, t = g_a->TopEdge, i;

    to(x, y);
    button(IECODE_LBUTTON);
    move(l + x + 20, t + y + 10, IEQUALIFIER_LEFTBUTTON);
    button(LUP);
    finish_events();
    Delay(2);
    printf("  %s %d,%d%s", what, x, y, g_a->LeftEdge != l ? " drags" : "");
    told("");
    if (g_a->LeftEdge != l) {
        MoveWindow(g_a, l - g_a->LeftEdge, t - g_a->TopEdge);
        for (i = 0; i < 25 && g_a->LeftEdge != l; i++)
            Delay(1);
        Delay(3);
        quiet();
    }
}

static BOOL win(ULONG flags, const char *title)
{
    g_a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 40, WA_Top, 40, WA_Width, 300, WA_Height, 120,
                         WA_Flags, flags | WFLG_ACTIVATE, title ? WA_Title : TAG_IGNORE, (ULONG)title,
                         WA_IDCMP, RG_IDCMP | IDCMP_CLOSEWINDOW, TAG_END);
    return g_a != NULL;
}

static void own(struct Gadget *g, WORD x, WORD at, UWORD flags)
{
    g->NextGadget = NULL;
    g->LeftEdge = x;
    g->Flags = GFLG_GADGHCOMP | flags;
    g->Activation = GACT_IMMEDIATE | GACT_RELVERIFY;
    AddGList(g_a, g, at, 1, NULL);
}

static void matrix(const char *what, ULONG flags, const char *title)
{
    static const char *const reqs[] = { "", ", a requester", ", NOISYREQ" };
    WORD at, off, r;

    for (r = 0; r < 3; r++)
        for (at = 0; at < 2; at++)
            for (off = 0; off < 2; off++) {
                if (!win(flags, title))
                    return;
                own(&g_bar, 100, at ? -1 : 0, off ? GFLG_DISABLED : 0);
                if (r)
                    Request(requester(&g_rq, 30, 40, 60, 40, NULL, r == 2 ? NOISYREQ : 0), g_a);
                Delay(3);
                quiet();
                printf("%s, gadget %s%s%s\n", what, at ? "last" : "first", off ? ", disabled" : "", reqs[r]);
                press("in the bar", 110, 5);
                press("below", 110, 15);
                press("beside", 200, 5);
                if (r)
                    EndRequest(&g_rq, g_a);
                CloseWindow(g_a);
            }
}

static BOOL bar_begin(void)
{
    if (!setup())
        return FALSE;
    CloseWindow(g_a);
    CloseWindow(g_b);
    g_b = NULL;
    return TRUE;
}

static int bar_end(void)
{
    g_a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Width, 50, WA_Height, 20, TAG_END);
    rg_end();
    return 0;
}

#endif
