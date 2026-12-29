/*
 * Probe: a requester ends while the user holds one of its gadgets or a string gadget is
 * active: EndRequest() and CloseWindow() by another task; a second requester opens meanwhile.
 */
#include "reqgad.h"

static UBYTE g_buf[20] = "text";
static struct StringInfo g_si = { g_buf, NULL, 0, 20 };
static struct PropInfo g_pi = { AUTOKNOB | FREEHORIZ, 0, 0, 0x4000, 0 };
static struct Image g_im;
static struct Gadget g_ga[4] = {
    { NULL, 10, 10, 60, 12, GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_IMMEDIATE, GTYP_REQGADGET | GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 1, NULL },
    { NULL, 10, 10, 60, 12, GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_TOGGLESELECT, GTYP_REQGADGET | GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 2, NULL },
    { NULL, 10, 10, 60, 12, GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_FOLLOWMOUSE, GTYP_REQGADGET | GTYP_PROPGADGET, &g_im, NULL, NULL, 0, &g_pi, 3, NULL },
    { NULL, 10, 10, 60, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_REQGADGET | GTYP_STRGADGET, NULL, NULL, NULL, 0, &g_si, 4, NULL },
};
static struct Gadget g_other = { NULL, 10, 30, 60, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_REQGADGET | GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 9, NULL };
static struct Requester g_r2;
static const char *const names[] = { "boolean", "toggle", "prop", "string" };

static void c_end(void) { EndRequest(&g_rq, g_a); }
static void c_request(void) { Request(requester(&g_r2, 100, 60, 100, 60, &g_other, 0), g_a); }
static void c_close(void) { struct Window *w = g_a; g_a = NULL; CloseWindow(w); }

static const struct { const char *what; void (*call)(void); } calls[] = {
    { "EndRequest()", c_end },
    { "Request() of a second", c_request },
    { "CloseWindow()", c_close },
};

int main(void)
{
    WORD i, k;

    if (!rg_begin())
        return 20;
    for (k = 0; k < 3; k++)
        for (i = 0; i < 4; i++) {
            struct Gadget *g = &g_ga[i];

            printf("%s, %s\n", names[i], calls[k].what);
            g->Flags &= ~GFLG_SELECTED;
            g_pi.HorizPot = 0;
            Request(requester(&g_rq, 30, 30, 120, 60, g, 0), g_a);
            quiet();
            move(40 + 30 + 18, 40 + 30 + 16, 0);
            button(IECODE_LBUTTON);
            told("press");
            start(calls[k].call);
            printf("  returns %d selected %d\n", job_ends(20), (g->Flags & GFLG_SELECTED) != 0);
            told("so");
            if (k < 2) {
                move(40 + 30 + 40, 40 + 30 + 16, 0);
                told("moved");
                printf("    pot %x\n", g_pi.HorizPot);
            }
            if (g_a && !g_a->FirstRequest) {
                /* the same gadget comes back while the button is held */
                Request(requester(&g_rq, 30, 30, 120, 60, g, 0), g_a);
                told("again");
            }
            button(LUP);
            printf("  returned %d selected %d\n", job_ends(20), (g->Flags & GFLG_SELECTED) != 0);
            told("release");
            key(0x20);
            told("key");
            if (!g_a) {
                g_a = rg_window(40, 40, 300, 150, 0);
                Delay(10);
            }
            while (g_a->FirstRequest)
                EndRequest(g_a->FirstRequest, g_a);
            quiet();
        }
    rg_end();
    return 0;
}
