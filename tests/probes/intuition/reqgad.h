/*
 * reqgad.h - for the probes about gadgets in requesters: a window that hears of
 * everything, clicks and keys through input.device, and each message on one line with
 * its code, whom IAddress names and where the pointer was.
 */
#ifndef LXA_REQGAD_H
#define LXA_REQGAD_H

#include "menusess.h"
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/imageclass.h>

#define RG_IDCMP (IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_REQSET | IDCMP_REQCLEAR | \
                  IDCMP_RAWKEY | IDCMP_MENUPICK | IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW)
#define LUP (IECODE_LBUTTON | IECODE_UP_PREFIX)

static struct Requester g_rq;
static BOOL g_codes = FALSE;     /* the codes of plain gadgets mean nothing on 3.1 */

static void told_by(const char *who, struct Window *w)
{
    struct IntuiMessage *m;

    while (w && (m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        const char *n = m->Class == IDCMP_GADGETDOWN ? "GADGETDOWN" : m->Class == IDCMP_GADGETUP ? "GADGETUP" :
                        m->Class == IDCMP_MOUSEBUTTONS ? "MOUSEBUTTONS" : m->Class == IDCMP_MOUSEMOVE ? "MOUSEMOVE" :
                        m->Class == IDCMP_REQSET ? "REQSET" : m->Class == IDCMP_REQCLEAR ? "REQCLEAR" :
                        m->Class == IDCMP_RAWKEY ? "RAWKEY" : m->Class == IDCMP_MENUPICK ? "MENUPICK" :
                        m->Class == IDCMP_ACTIVEWINDOW ? "ACTIVE" : m->Class == IDCMP_INACTIVEWINDOW ? "INACTIVE" :
                        m->Class == IDCMP_IDCMPUPDATE ? "UPDATE" : m->Class == IDCMP_CLOSEWINDOW ? "CLOSEWINDOW" :
                        m->Class == IDCMP_NEWSIZE ? "NEWSIZE" : "other";

        printf(" %s%s", who, n);
        if (m->Class & (IDCMP_GADGETDOWN | IDCMP_GADGETUP)) {
            printf("(%d", ((struct Gadget *)m->IAddress)->GadgetID);
            if (g_codes || (((struct Gadget *)m->IAddress)->GadgetType & GTYP_GTYPEMASK) == GTYP_STRGADGET)
                printf(" code %x", m->Code);
            printf(" at %d,%d)", m->MouseX, m->MouseY);
        } else if (m->Class & (IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE))
            printf("(%x %s at %d,%d)", m->Code, m->IAddress == w ? "window" : m->IAddress ? "?" : "0", m->MouseX, m->MouseY);
        else if (m->Class & (IDCMP_RAWKEY | IDCMP_MENUPICK))
            printf("(%x)", m->Code);
        else if (m->Class & (IDCMP_REQSET | IDCMP_REQCLEAR))
            printf("(%x %s)", m->Code, m->IAddress == &g_rq ? "requester" : m->IAddress == w ? "window" : m->IAddress ? "?" : "0");
        ReplyMsg((struct Message *)m);
    }
}

static void told(const char *what)
{
    printf("  %s:", what);
    if (!finish_events())
        printf(" (input waits)");
    told_by("", g_a);
    told_by("other's ", g_b);
    printf("\n");
}

/* what a box of the screen shows */
static ULONG shown(WORD x, WORD y, WORD w, WORD h)
{
    ULONG n = 5381;
    WORD i, j;

    WaitBlit();
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++)
            n = n * 33 + ReadPixel(&g_s->RastPort, i, j);
    return n;
}

static void key(UWORD code)
{
    event(IECLASS_RAWKEY, code, 0, 0, 0);
    event(IECLASS_RAWKEY, code | IECODE_UP_PREFIX, 0, 0, 0);
    Delay(3);
}

static struct Window *rg_window(WORD x, WORD y, WORD w, WORD h, ULONG flags)
{
    return OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, x, WA_Top, y, WA_Width, w, WA_Height, h,
                          WA_Activate, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_Flags, flags, WA_IDCMP, RG_IDCMP,
                          TAG_END);
}

/* in window coordinates */
static void to(WORD x, WORD y) { move(g_a->LeftEdge + x, g_a->TopEdge + y, 0); }

static void quiet(void)
{
    struct IntuiMessage *m;

    finish_events();
    while (g_a && (m = (struct IntuiMessage *)GetMsg(g_a->UserPort)))
        ReplyMsg((struct Message *)m);
    while (g_b && (m = (struct IntuiMessage *)GetMsg(g_b->UserPort)))
        ReplyMsg((struct Message *)m);
}

static struct Requester *requester(struct Requester *r, WORD x, WORD y, WORD w, WORD h, struct Gadget *g, UWORD flags)
{
    InitRequester(r);
    r->LeftEdge = x;
    r->TopEdge = y;
    r->Width = w;
    r->Height = h;
    r->ReqGadget = g;
    r->Flags = flags;
    r->BackFill = 2;
    return r;
}

/* window 300x150 at 40,40 */
static BOOL rg_begin(void)
{
    if (!setup())
        return FALSE;
    CloseWindow(g_a);
    CloseWindow(g_b);
    g_b = NULL;
    g_a = rg_window(40, 40, 300, 150, 0);
    Delay(10);
    quiet();
    return g_a != NULL;
}

static void rg_end(void)
{
    if (!g_b)
        g_b = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Width, 50, WA_Height, 20, TAG_END);
    cleanup();
    printf("end\n");
}

#endif
