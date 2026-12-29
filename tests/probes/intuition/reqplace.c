/*
 * Probe: where a requester's gadgets are hit: POINTREL, PREDRAWN with an ImageBMap, larger
 * than the window or partly out of it, several in one window, in a GimmeZeroZero
 * window, opened by two presses of the menu button, in a window that is not
 * the active one; and what the window's own gadgets do meanwhile.
 */
#include "reqgad.h"

static struct Requester g_r2;
static struct Gadget g_x = { NULL, 10, 10, 40, 12, GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_IMMEDIATE, GTYP_REQGADGET | GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 1, NULL };
static struct Gadget g_y = { NULL, 10, 10, 40, 12, GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_IMMEDIATE, GTYP_REQGADGET | GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 2, NULL };
static struct Gadget g_far = { &g_x, -45, -15, 40, 12, GFLG_GADGHCOMP | GFLG_RELRIGHT | GFLG_RELBOTTOM, GACT_RELVERIFY | GACT_IMMEDIATE, GTYP_REQGADGET | GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 3, NULL };
static UBYTE g_buf[20] = "window";
static struct StringInfo g_si = { g_buf, NULL, 0, 20 };
static struct Gadget g_ws = { NULL, 200, 30, 60, 10, GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_IMMEDIATE, GTYP_STRGADGET, NULL, NULL, NULL, 0, &g_si, 11, NULL };
static struct Gadget g_wb = { &g_ws, 200, 60, 40, 12, GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_IMMEDIATE, GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 10, NULL };

/* a click; x, y on the screen */
static void click(const char *what, WORD x, WORD y)
{
    ULONG before = shown(x - 3, y - 3, 7, 7), held;

    move(x, y, 0);
    button(IECODE_LBUTTON);
    held = shown(x - 3, y - 3, 7, 7);
    button(LUP);
    printf("  highlight %d %d,", held != before, shown(x - 3, y - 3, 7, 7) != before);
    told(what);
}

static void where(const struct Requester *r)
{
    if (r->ReqLayer)
        printf("  layer %d,%d %dx%d", r->ReqLayer->bounds.MinX - r->RWindow->LeftEdge, r->ReqLayer->bounds.MinY - r->RWindow->TopEdge,
               r->ReqLayer->bounds.MaxX - r->ReqLayer->bounds.MinX + 1, r->ReqLayer->bounds.MaxY - r->ReqLayer->bounds.MinY + 1);
    else
        printf("  no layer");
    printf(" edges %d,%d size %d,%d flags %04x\n", r->LeftEdge, r->TopEdge, r->Width, r->Height, r->Flags);
}

/* clicks on both gadgets, wherever the requester's layer is */
static void both(struct Requester *r, WORD x, WORD y)
{
    where(r);
    click("first", x + 20, y + 15);
    click("last", x + r->Width - 30, y + r->Height - 10);
}

static void window_gadgets(void)
{
    click("window's boolean", 40 + 220, 40 + 65);
    click("window's string", 40 + 210, 40 + 34);
    key(0x20);
    told("key");
    printf("  \"%s\"\n", g_buf);
}

int main(void)
{
    struct BitMap *bm;
    struct RastPort rp;

    if (!rg_begin())
        return 20;
    AddGList(g_a, &g_wb, -1, -1, NULL);
    RefreshGList(&g_wb, g_a, NULL, -1);

    printf("POINTREL\n");
    requester(&g_rq, 5, 7, 120, 60, &g_far, POINTREL);
    g_rq.RelLeft = 20;
    g_rq.RelTop = -10;
    Request(&g_rq, g_a);
    both(&g_rq, g_rq.ReqLayer->bounds.MinX, g_rq.ReqLayer->bounds.MinY);
    window_gadgets();
    EndRequest(&g_rq, g_a);
    where(&g_rq);

    printf("NOISYREQ and the window's gadgets\n");
    Request(requester(&g_rq, 30, 30, 120, 60, &g_far, NOISYREQ), g_a);
    both(&g_rq, 70, 70);
    window_gadgets();
    EndRequest(&g_rq, g_a);
    quiet();

    printf("PREDRAWN\n");
    bm = AllocBitMap(120, 60, 2, BMF_CLEAR, NULL);
    InitRastPort(&rp);
    rp.BitMap = bm;
    SetRast(&rp, 1);
    SetAPen(&rp, 3);
    RectFill(&rp, 10, 10, 49, 21);
    requester(&g_rq, 30, 30, 120, 60, &g_far, PREDRAWN);
    g_rq.ImageBMap = bm;
    Request(&g_rq, g_a);
    printf("  pixels %ld %ld %ld\n", ReadPixel(&g_s->RastPort, 72, 72), ReadPixel(&g_s->RastPort, 85, 85), ReadPixel(&g_s->RastPort, 180, 120));
    both(&g_rq, 70, 70);
    EndRequest(&g_rq, g_a);
    FreeBitMap(bm);

    printf("wider and higher than the window\n");
    Request(requester(&g_rq, 30, 30, 400, 200, &g_far, 0), g_a);
    where(&g_rq);
    click("first", 70 + 20, 70 + 15);
    click("there, at the window's origin", 40 + 20, 40 + 15);
    EndRequest(&g_rq, g_a);
    printf("out to the right and below\n");
    Request(requester(&g_rq, 250, 120, 120, 60, &g_far, 0), g_a);
    where(&g_rq);
    click("first", 40 + 250 + 20, 40 + 120 + 15);
    click("first, were it moved in", 40 + 180 + 20, 40 + 90 + 15);
    EndRequest(&g_rq, g_a);
    printf("out to the left and above\n");
    Request(requester(&g_rq, -20, -12, 120, 60, &g_far, 0), g_a);
    where(&g_rq);
    click("first", 40 - 20 + 45, 40 - 12 + 20);
    click("first, were it moved in", 40 + 20, 40 + 15);
    click("last", 40 - 20 + 90, 40 - 12 + 50);
    EndRequest(&g_rq, g_a);
    quiet();

    printf("two in one window\n");
    Request(requester(&g_rq, 20, 20, 120, 60, &g_x, 0), g_a);
    Request(requester(&g_r2, 60, 50, 120, 60, &g_y, 0), g_a);
    click("older", 40 + 20 + 20, 40 + 20 + 15);
    click("newer", 40 + 60 + 20, 40 + 50 + 15);
    EndRequest(&g_r2, g_a);
    click("older alone", 40 + 20 + 20, 40 + 20 + 15);
    Request(requester(&g_r2, 60, 50, 120, 60, &g_y, NOISYREQ), g_a);
    click("older under NOISYREQ", 40 + 20 + 20, 40 + 20 + 15);
    EndRequest(&g_rq, g_a);
    click("newer, the older is gone", 40 + 60 + 20, 40 + 50 + 15);
    EndRequest(&g_r2, g_a);
    told("end");

    printf("by two presses of the menu button\n");
    SetDMRequest(g_a, requester(&g_rq, 30, 30, 120, 60, &g_x, 0));
    down();
    up();
    down();
    up();
    Delay(10);
    printf("  shown %d", g_a->FirstRequest == &g_rq);
    where(&g_rq);
    click("first", 40 + 30 + 20, 40 + 30 + 15);
    if (g_a->FirstRequest)
        EndRequest(&g_rq, g_a);
    ClearDMRequest(g_a);
    quiet();

    printf("the window is not the active one\n");
    Request(requester(&g_rq, 30, 30, 120, 60, &g_x, 0), g_a);
    g_b = rg_window(350, 40, 200, 100, 0);
    Request(requester(&g_r2, 30, 30, 120, 60, &g_y, 0), g_b);
    Delay(5);
    told("so");
    click("its", 40 + 30 + 20, 40 + 30 + 15);
    click("the other's", 350 + 30 + 20, 40 + 30 + 15);
    EndRequest(&g_r2, g_b);
    EndRequest(&g_rq, g_a);
    CloseWindow(g_b);
    g_b = NULL;

    printf("system gadgets\n");
    RemoveGList(g_a, &g_wb, 2);
    Request(requester(&g_rq, 30, 30, 120, 60, &g_x, 0), g_a);
    quiet();
    move(140, 44, 0);
    button(IECODE_LBUTTON);
    move(150, 49, 0);
    button(LUP);
    printf("  window at %d,%d", g_a->LeftEdge, g_a->TopEdge);
    where(&g_rq);
    click("first", g_a->LeftEdge + 30 + 20, g_a->TopEdge + 30 + 15);
    EndRequest(&g_rq, g_a);

    printf("GimmeZeroZero\n");
    CloseWindow(g_a);
    g_a = rg_window(40, 40, 300, 150, WFLG_GIMMEZEROZERO);
    Delay(5);
    quiet();
    Request(requester(&g_rq, 30, 30, 120, 60, &g_far, 0), g_a);
    printf("  borders %d,%d", g_a->BorderLeft, g_a->BorderTop);
    both(&g_rq, g_rq.ReqLayer->bounds.MinX, g_rq.ReqLayer->bounds.MinY);
    EndRequest(&g_rq, g_a);
    printf("GimmeZeroZero, POINTREL\n");
    Request(requester(&g_rq, 30, 30, 120, 60, &g_far, POINTREL), g_a);
    both(&g_rq, g_rq.ReqLayer->bounds.MinX, g_rq.ReqLayer->bounds.MinY);
    EndRequest(&g_rq, g_a);
    told("end");
    rg_end();
    return 0;
}
