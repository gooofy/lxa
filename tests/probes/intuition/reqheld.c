/*
 * Probe: which of Request(), EndRequest(), OpenWindow(), CloseWindow() and OpenScreen() wait
 * while the user holds a gadget with the select button (or a string gadget is active),
 * one of the window's own or one in a requester, for this window and for
 * another one.
 */
#include "verify.h"

#define LUP (IECODE_LBUTTON | IECODE_UP_PREFIX)

static struct Requester g_rq, g_r2, g_old;
static UBYTE g_buf[20] = "text";
static struct StringInfo g_si = { g_buf, NULL, 0, 20 };
static struct PropInfo g_pi = { AUTOKNOB | FREEHORIZ, 0, 0, 0x4000, 0 };
static struct Image g_im;
static struct Gadget g_ga[3] = {
    { NULL, 40, 40, 60, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 1, NULL },
    { NULL, 40, 40, 60, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_PROPGADGET, &g_im, NULL, NULL, 0, &g_pi, 3, NULL },
    { NULL, 40, 40, 60, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_STRGADGET, NULL, NULL, NULL, 0, &g_si, 4, NULL },
};

static void c_req_a(void) { Request(&g_r2, g_a); }
static void c_endold_a(void) { EndRequest(&g_old, g_a); }
static void c_endold_b(void) { EndRequest(&g_old, g_b); }
static void c_req_b(void) { Request(&g_r2, g_b); }

static const struct { const char *what; void (*call)(void); BOOL old_a, old_b; } calls[] = {
    { "Request()", c_req_a, FALSE, FALSE },
    { "EndRequest() of an older one", c_endold_a, TRUE, FALSE },
    { "Request() of the other", c_req_b, FALSE, FALSE },
    { "EndRequest() of the other", c_endold_b, FALSE, TRUE },
    { "OpenWindow()", c_open, FALSE, FALSE },
    { "CloseWindow() of a third", c_close, FALSE, FALSE },
    { "OpenScreen()", c_oscreen, FALSE, FALSE },
    { "CloseScreen()", c_cscreen, FALSE, FALSE },
    { "ActivateWindow() of the other", NULL, FALSE, FALSE },
};
static void c_act(void) { ActivateWindow(g_b); }

int main(void)
{
    WORD i, k, in, up;

    if (!begin())
        return 20;
    for (in = 0; in < 2; in++)
        for (i = 0; i < 4; i++)
            for (k = 0; k < 9; k++) {
                struct Gadget *g = &g_ga[i < 3 ? i : 2];

                printf("%s %s, %s:", in ? "requester's" : "window's", i == 0 ? "boolean" : i == 1 ? "prop" : i == 2 ? "string" : "active string", calls[k].what);
                ActivateWindow(g_a);
                Delay(5);
                InitRequester(&g_rq);
                g_rq = *init(&g_rq, 0);
                g_rq.LeftEdge = g_rq.TopEdge = 20;
                g_rq.Width = 120;
                g_rq.Height = 50;
                g_rq.ReqGadget = g;
                g->LeftEdge = g->TopEdge = in ? 20 : 40;
                init(&g_r2, 0);
                g_r2.ReqGadget = NULL;
                init(&g_old, 0);
                g_old.ReqGadget = NULL;
                if (calls[k].old_a)
                    Request(&g_old, g_a);
                if (calls[k].old_b)
                    Request(&g_old, g_b);
                if (in)
                    Request(&g_rq, g_a);
                else {
                    if (calls[k].old_a)
                        g_old.Width = g_old.Height = 5;
                    AddGList(g_a, g, -1, 1, NULL);
                    RefreshGList(g, g_a, NULL, 1);
                }
                if (calls[k].old_a && !in) {
                    printf(" -\n");
                    EndRequest(&g_old, g_a);
                    RemoveGList(g_a, g, 1);
                    continue;
                }
                move(20 + 48, 60 + 46, 0);
                button(IECODE_LBUTTON);
                if (i == 3)
                    button(LUP);
                start(calls[k].call ? calls[k].call : c_act);
                printf(" %s", job_ends(10) ? "back" : "waits");
                printf(" selected %d", (g->Flags & GFLG_SELECTED) != 0);
                if (i < 3)
                    button(LUP);
                up = job_ends(20);
                printf(" %s selected %d input %d\n", up ? "back" : "waits", (g->Flags & GFLG_SELECTED) != 0, finish_events());
                if (g_r2.Flags & REQACTIVE)
                    EndRequest(&g_r2, g_r2.RWindow);
                if (g_old.Flags & REQACTIVE)
                    EndRequest(&g_old, g_old.RWindow);
                if (in)
                    EndRequest(&g_rq, g_a);
                else
                    RemoveGList(g_a, g, 1);
                heard();
            }
    cleanup();
    printf("end\n");
    return 0;
}
