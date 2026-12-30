/*
 * Probe (Task S20): a window with a clip region in its layer.  What the class of a
 * gadget sees in GM_RENDER, and what becomes of the region when the class changes
 * the layer there itself; the same in a requester, and in methods that draw
 * with ObtainGIRPort().  Not looked at: when GM_RENDER ends the refresh nothing can
 * be drawn afterwards on 3.1, and when it has another gadget drawn the region is
 * lost.
 */
#include "clipprobe.h"

enum { PLAIN, INSTALL, INSTALL_BACK, END_UPDATE, ACTIONS, METHODS };
#define METHOD_OWN 0x4000

static WORD g_action;                   /* what GM_RENDER does besides drawing */

static void render(struct RastPort *rp, struct Gadget *g)
{
    struct Layer *l = rp->Layer;

    see(" ", l);
    switch (g_action)
    {
        case INSTALL:
            add(", took "); add(region_name(InstallClipRegion(l, g_region2)));
            break;
        case INSTALL_BACK:
        {
            struct Region *old = InstallClipRegion(l, g_region2);

            paint(rp, g);
            add(", took "); add(region_name(InstallClipRegion(l, old)));
            break;
        }
        case END_UPDATE:
            EndRefresh(g_w, TRUE);
            break;
    }
    paint(rp, g);
}

/* draws with ObtainGIRPort() */
static void obtain(struct Gadget *g, struct GadgetInfo *gi)
{
    struct RastPort *rp;

    see(" ", gi->gi_Layer);
    rp = ObtainGIRPort(gi);
    if (!rp)
        return;
    see(", obtained ", rp->Layer);
    paint(rp, g);
    ReleaseGIRPort(rp);
    see(", released ", gi->gi_Layer);
}

static BOOL other_method(struct Gadget *g, Msg m, ULONG *result)
{
    if (g_action != METHODS)
        return FALSE;
    switch (m->MethodID)
    {
        case METHOD_OWN:
            obtain(g, ((struct gpRender *)m)->gpr_GInfo);
            return TRUE;
        case OM_SET:
            obtain(g, ((struct opSet *)m)->ops_GInfo);
            return TRUE;
        case GM_GOACTIVE:
            obtain(g, ((struct gpInput *)m)->gpi_GInfo);
            *result = GMR_NOREUSE;
            return TRUE;
    }
    return FALSE;
}

static void in_render(WORD action, BOOL update)
{
    static const char *names[] = {"draws", "installs a region", "installs one and takes it out", "ends the refresh"};

    head(names[action], update ? "in a refresh" : "no refresh");
    open_window(FALSE, FALSE);
    CloseWindow(cover());
    Delay(10);
    BeginRefresh(g_w);
    if (!update)
        EndRefresh(g_w, TRUE);
    grab();
    g_seen[0] = 0;
    g_pen = 2;
    g_action = action;
    RefreshGList(g_cust, g_w, NULL, 1);
    g_action = PLAIN;
    if (action != END_UPDATE)
        diff("RefreshGList");
    probe_s("  the region then: "); probe_s(region_name(g_w->RPort->Layer->ClipRegion)); probe_ch('\n');
    if (action != END_UPDATE)
    {
        grab();
        fill(COMPLEMENT, 1);
        diff("then the program");
    }
    if (update && action != END_UPDATE)
        EndRefresh(g_w, TRUE);
    close_window();
}

static void requester(void)
{
    static struct Requester req;
    struct Region *old;

    probe_s("-- a requester\n");
    open_window(TRUE, FALSE);
    RemoveGList(g_w, g_cust, 1);
    InitRequester(&req);
    req.LeftEdge = 10;
    req.TopEdge = 15;
    req.Width = 170;
    req.Height = 70;
    req.ReqGadget = g_cust;
    g_cust->NextGadget = NULL;
    g_cust->GadgetType |= GTYP_REQGADGET;
    g_seen[0] = 0;
    if (Request(&req, g_w))
    {
        old = InstallClipRegion(req.ReqLayer, g_region2);
        g_seen[0] = 0;
        grab();
        RefreshGList(g_cust, g_w, &req, 1);
        diff("RefreshGList");
        probe_s("  the region then: "); probe_s(region_name(req.ReqLayer->ClipRegion)); probe_ch('\n');
        InstallClipRegion(req.ReqLayer, old);
        EndRequest(&req, g_w);
    }
    g_cust->GadgetType &= ~GTYP_REQGADGET;
    AddGList(g_w, g_cust, -1, 1, NULL);
    close_window();
}

static void methods(void)
{
    static const char *names[] = {"DoGadgetMethodA()", "SetGadgetAttrsA()", "ActivateGadget()"};
    static struct TagItem tags[] = {{GA_ID, 1}, {TAG_DONE, 0}};
    struct gpRender msg;
    WORD i;

    probe_s("-- ObtainGIRPort()\n");
    open_window(TRUE, FALSE);
    g_cust->LeftEdge = 130;             /* the region ends in it */
    g_action = METHODS;
    for (i = 0; i < 3; i++)
    {
        g_pen = i + 1;
        grab();
        switch (i)
        {
            case 0:
                memset(&msg, 0, sizeof(msg));
                msg.MethodID = METHOD_OWN;
                DoGadgetMethodA(g_cust, g_w, NULL, (Msg)&msg);
                break;
            case 1: SetGadgetAttrsA(g_cust, g_w, NULL, tags); break;
            case 2: ActivateGadget(g_cust, g_w, NULL); Delay(5); break;
        }
        diff(names[i]);
        probe_s("  the region then: "); probe_s(region_name(g_w->RPort->Layer->ClipRegion)); probe_ch('\n');
    }
    g_action = PLAIN;
    close_window();
}

int main(void)
{
    WORD i;

    if (!start())
        return 20;
    for (i = PLAIN; i < ACTIONS; i++)
    {
        if (i != END_UPDATE)
            in_render(i, FALSE);
        in_render(i, TRUE);
    }
    requester();
    methods();
    stop();
    return 0;
}
