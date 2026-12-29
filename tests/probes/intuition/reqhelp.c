/*
 * Probe: gadget help (HelpControl(), IDCMP_GADGETHELP) while the window has requesters:
 * over their gadgets, beside these, over the window's own gadgets and
 * the system's, which are beside a requester or behind it, and with two of them.
 */
#include "../helpprobe.h"

static struct Requester r1, r2;
static struct ExtGadget rext, rno;
static struct Gadget *rhit, *rcode, *rnone;

static struct Gadget *in(WORD id, WORD x)
{
    struct Gadget *g = make(id, x, TRUE);

    g->TopEdge = 5;
    return g;
}

static void ask(struct Requester *r, WORD x, WORD y, WORD width, WORD height, struct Gadget *g)
{
    InitRequester(r);
    r->LeftEdge = x;
    r->TopEdge = y;
    r->Width = width;
    r->Height = height;
    r->ReqGadget = g;
    r->BackFill = 3;
    Request(r, w);
}

/* in coordinates of the window */
static void round(void)
{
    to("outside", 600, 200);
    to("requester's custom gadget", 32, 28);
    to("its GM_HELPTEST with a code", 72, 28);
    to("its one without a hit", 112, 28);
    to("requester's plain gadget", 32, 45);
    to("its one without help", 72, 45);
    to("beside its gadgets", 160, 45);
    to("window's gadget behind it", 54, 74);
    to("window's gadget beside it", 12, 74);
    to("close gadget", 5, 4);
    to("window beside it", 240, 50);
}

int main(void)
{
    if (!help_init())
        return 20;
    ActivateWindow(w);
    HelpControl(w, HC_GADGETHELP);
    rhit = in(11, 10);
    rcode = in(12, 50);
    rnone = in(13, 90);
    plain(&rext, 31, 10, GFLG_EXTENDED | GFLG_GADGHNONE, GMORE_GADGETHELP);
    plain(&rno, 32, 50, GFLG_EXTENDED | GFLG_GADGHNONE, 0);
    rext.TopEdge = rno.TopEdge = 20;
    rhit->NextGadget = rcode;
    rcode->NextGadget = rnone;
    rnone->NextGadget = (struct Gadget *)&rext;
    rext.NextGadget = (struct Gadget *)&rno;
    to("begin", 240, 50);
    ask(&r1, 20, 20, 160, 60, rhit);
    round();
    probe_s("another one in front\n");
    ask(&r2, 20 + 80, 20 + 10, 100, 60, NULL);
    round();
    EndRequest(&r2, w);
    EndRequest(&r1, w);
    to("no requester, window's gadget", 54, 74);
    DisposeObject(rhit);
    DisposeObject(rcode);
    DisposeObject(rnone);
    help_exit();
    return 0;
}
