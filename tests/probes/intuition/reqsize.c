/*
 * Probe: a requester in a window that is sized: its layer, whether it is drawn again, and
 * whether its gadgets are hit; what EndRequest() leaves then.
 */
#include "reqgad.h"

static struct Gadget g_x = { NULL, 10, 10, 40, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_REQGADGET | GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 1, NULL };
static struct Gadget g_far = { &g_x, -45, -15, 40, 12, GFLG_GADGHCOMP | GFLG_RELRIGHT | GFLG_RELBOTTOM, GACT_RELVERIFY, GTYP_REQGADGET | GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 3, NULL };
static struct Requester g_r2;

static void state(const char *what)
{
    struct Requester *r = &g_rq;

    Delay(5);
    printf("%s: window %dx%d", what, g_a->Width, g_a->Height);
    if (r->ReqLayer)
        printf(" layer %d,%d %dx%d", r->ReqLayer->bounds.MinX - g_a->LeftEdge, r->ReqLayer->bounds.MinY - g_a->TopEdge,
               r->ReqLayer->bounds.MaxX - r->ReqLayer->bounds.MinX + 1, r->ReqLayer->bounds.MaxY - r->ReqLayer->bounds.MinY + 1);
    else
        printf(" no layer");
    printf(" edges %d,%d flags %04x window %d ReqCount %d pixels %ld %ld %ld %ld\n", r->LeftEdge, r->TopEdge, r->Flags,
           g_a->FirstRequest == r, g_a->ReqCount, ReadPixel(&g_s->RastPort, 40 + 32, 40 + 32), ReadPixel(&g_s->RastPort, 40 + 60, 40 + 60),
           ReadPixel(&g_s->RastPort, 40 + 145, 40 + 85), ReadPixel(&g_s->RastPort, 40 + 160, 40 + 100));
    quiet();
    move(40 + 30 + 20, 40 + 30 + 15, 0);
    button(IECODE_LBUTTON);
    button(LUP);
    told("first");
    move(40 + 30 + 120 - 30, 40 + 30 + 60 - 10, 0);
    button(IECODE_LBUTTON);
    button(LUP);
    told("last");
}

static void sizes(const char *what, UWORD flags)
{
    printf("-- %s\n", what);
    SetAPen(g_a->RPort, 3);
    RectFill(g_a->RPort, 4, 11, 295, 147);
    Request(requester(&g_rq, 30, 30, 120, 60, &g_far, flags), g_a);
    state("shown");
    SizeWindow(g_a, -200, -80);
    state("smaller");
    SizeWindow(g_a, -60, -40);
    state("nothing of it left");
    SizeWindow(g_a, 60, 40);
    state("larger");
    SizeWindow(g_a, 200, 80);
    state("as before");
    SizeWindow(g_a, -200, -80);
    Delay(5);
    EndRequest(&g_rq, g_a);
    SizeWindow(g_a, 200, 80);
    Delay(5);
    BeginRefresh(g_a);
    EndRefresh(g_a, TRUE);
    printf("ended: pixels %ld %ld %ld %ld\n", ReadPixel(&g_s->RastPort, 40 + 32, 40 + 32), ReadPixel(&g_s->RastPort, 40 + 60, 40 + 60),
           ReadPixel(&g_s->RastPort, 40 + 145, 40 + 85), ReadPixel(&g_s->RastPort, 40 + 160, 40 + 100));
}

int main(void)
{
    if (!rg_begin())
        return 20;
    WindowLimits(g_a, 20, 15, 640, 256);
    sizes("LeftEdge, TopEdge", 0);
    sizes("POINTREL", POINTREL);
    Request(requester(&g_r2, 60, 50, 60, 30, &g_x, 0), g_a);
    sizes("before another one", 0);
    EndRequest(&g_r2, g_a);
    rg_end();
    return 0;
}
