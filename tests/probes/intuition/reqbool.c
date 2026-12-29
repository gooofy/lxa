/*
 * Probe: boolean gadgets in a requester.  For each kind of activation: the press on
 * it, the pointer beside it, on it again and the release, there or beside it; what
 * the window hears, whether the gadget is selected and drawn so, and whether the
 * requester is still there.
 */
#include "reqgad.h"

static struct Gadget g_bg;
static UWORD __chip g_bits[2] = { 0xf0f0, 0x0f0f };
static struct Image g_img = { 0, 0, 16, 2, 1, g_bits, 1, 0, NULL };
static UWORD __chip g_bits2[2] = { 0xffff, 0x8001 };
static struct Image g_img2 = { 0, 0, 16, 2, 1, g_bits2, 1, 0, NULL };
static ULONG g_first;

static void state(void)
{
    printf("    selected %d drawn %s requester %d ReqCount %d\n", (g_bg.Flags & GFLG_SELECTED) != 0,
           shown(40 + 30 + 14, 40 + 30 + 6, 72, 28) == g_first ? "as before" : "different",
           g_a->FirstRequest == &g_rq, g_a->ReqCount);
}

static void one(const char *what, UWORD flags, UWORD act, UWORD type, UWORD rflags, BOOL beside, BOOL report)
{
    printf("%s%s%s\n", what, beside ? ", released beside it" : "", report ? ", WFLG_REPORTMOUSE" : "");
    memset(&g_bg, 0, sizeof(g_bg));
    g_bg.LeftEdge = 20;
    g_bg.TopEdge = 10;
    g_bg.Width = 60;
    g_bg.Height = 20;
    g_bg.Flags = flags;
    g_bg.Activation = act;
    g_bg.GadgetType = type;
    g_bg.GadgetID = 7;
    if ((flags & GFLG_GADGHIGHBITS) == GFLG_GADGHIMAGE) {
        g_bg.Flags |= GFLG_GADGIMAGE;
        g_bg.GadgetRender = &g_img;
        g_bg.SelectRender = &g_img2;
    }
    if (report)
        ReportMouse(TRUE, g_a);
    to(150, 100);
    Request(requester(&g_rq, 30, 30, 120, 60, &g_bg, rflags), g_a);
    quiet();
    g_first = shown(40 + 30 + 14, 40 + 30 + 6, 72, 28);
    to(30 + 30, 30 + 15);
    told("over it");
    button(IECODE_LBUTTON);
    told("press");
    state();
    to(30 + 100, 30 + 15);
    told("beside");
    state();
    if (!beside) {
        to(30 + 35, 30 + 18);
        told("back");
        state();
    }
    button(LUP);
    told("release");
    state();
    if (g_a->FirstRequest)
        EndRequest(&g_rq, g_a);
    told("end");
    if (report)
        ReportMouse(FALSE, g_a);
    if (!finish_events())
        printf("  input hangs\n");
}

int main(void)
{
    static const struct { const char *what; UWORD act; } kinds[] = {
        { "nothing", 0 },
        { "RELVERIFY", GACT_RELVERIFY },
        { "IMMEDIATE", GACT_IMMEDIATE },
        { "RELVERIFY IMMEDIATE", GACT_RELVERIFY | GACT_IMMEDIATE },
        { "TOGGLESELECT", GACT_TOGGLESELECT },
        { "TOGGLESELECT RELVERIFY IMMEDIATE", GACT_TOGGLESELECT | GACT_RELVERIFY | GACT_IMMEDIATE },
        { "RELVERIFY IMMEDIATE FOLLOWMOUSE", GACT_RELVERIFY | GACT_IMMEDIATE | GACT_FOLLOWMOUSE },
        { "RELVERIFY FOLLOWMOUSE", GACT_RELVERIFY | GACT_FOLLOWMOUSE },
        { "ENDGADGET", GACT_ENDGADGET },
        { "ENDGADGET RELVERIFY", GACT_ENDGADGET | GACT_RELVERIFY },
        { "ENDGADGET IMMEDIATE", GACT_ENDGADGET | GACT_IMMEDIATE },
        { "ENDGADGET RELVERIFY IMMEDIATE", GACT_ENDGADGET | GACT_RELVERIFY | GACT_IMMEDIATE },
        { "ENDGADGET TOGGLESELECT RELVERIFY", GACT_ENDGADGET | GACT_TOGGLESELECT | GACT_RELVERIFY },
    };
    WORD i;

    if (!rg_begin())
        return 20;
    for (i = 0; i < (WORD)(sizeof(kinds) / sizeof(kinds[0])); i++) {
        one(kinds[i].what, GFLG_GADGHCOMP, kinds[i].act, GTYP_REQGADGET | GTYP_BOOLGADGET, 0, FALSE, FALSE);
        one(kinds[i].what, GFLG_GADGHCOMP, kinds[i].act, GTYP_REQGADGET | GTYP_BOOLGADGET, 0, TRUE, FALSE);
    }
    one("without GTYP_REQGADGET", GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_IMMEDIATE, GTYP_BOOLGADGET, 0, FALSE, FALSE);
    one("GADGHBOX", GFLG_GADGHBOX, GACT_RELVERIFY, GTYP_REQGADGET | GTYP_BOOLGADGET, 0, FALSE, FALSE);
    one("GADGHIMAGE", GFLG_GADGHIMAGE, GACT_RELVERIFY, GTYP_REQGADGET | GTYP_BOOLGADGET, 0, FALSE, FALSE);
    one("GADGHNONE", GFLG_GADGHNONE, GACT_RELVERIFY, GTYP_REQGADGET | GTYP_BOOLGADGET, 0, FALSE, FALSE);
    one("disabled", GFLG_DISABLED, GACT_RELVERIFY | GACT_IMMEDIATE | GACT_ENDGADGET, GTYP_REQGADGET | GTYP_BOOLGADGET, 0, FALSE, FALSE);
    one("NOISYREQ, RELVERIFY IMMEDIATE", GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_IMMEDIATE, GTYP_REQGADGET | GTYP_BOOLGADGET, NOISYREQ, FALSE, FALSE);
    one("NOISYREQ, RELVERIFY", GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_REQGADGET | GTYP_BOOLGADGET, NOISYREQ, TRUE, FALSE);
    one("NOISYREQ, nothing", GFLG_GADGHCOMP, 0, GTYP_REQGADGET | GTYP_BOOLGADGET, NOISYREQ, FALSE, FALSE);
    one("NOISYREQ, disabled", GFLG_DISABLED, GACT_RELVERIFY, GTYP_REQGADGET | GTYP_BOOLGADGET, NOISYREQ, FALSE, FALSE);
    one("RELVERIFY IMMEDIATE", GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_IMMEDIATE, GTYP_REQGADGET | GTYP_BOOLGADGET, 0, FALSE, TRUE);
    one("disabled", GFLG_DISABLED, GACT_RELVERIFY, GTYP_REQGADGET | GTYP_BOOLGADGET, 0, FALSE, TRUE);
    one("NOISYREQ, RELVERIFY IMMEDIATE", GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_IMMEDIATE, GTYP_REQGADGET | GTYP_BOOLGADGET, NOISYREQ, FALSE, TRUE);
    rg_end();
    return 0;
}
