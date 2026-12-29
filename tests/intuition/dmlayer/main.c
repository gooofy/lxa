/*
 * A task that has locked a layer, or LayerInfo, ends the requester that two presses
 * of the menu button are about to open.  AmigaOS 3.1 hangs then, with all its input;
 * lxa lets input.device have the lock meanwhile.
 */
#include "../../probes/intuition/dmreq.h"

static volatile int g_step;
static struct Layer *volatile g_l;

static void ends(void)
{
    if (g_l)
        LockLayerRom(g_l);
    else
        LockLayerInfo(&g_s->LayerInfo);
    g_step = 1;
    while (g_step == 1)
        Delay(1);
    EndRequest(&g_dm, g_a);
    g_step = 3;
    if (g_l)
        UnlockLayerRom(g_l);
    else
        UnlockLayerInfo(&g_s->LayerInfo);
}

static void check(const char *what, BOOL ok)
{
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
}

static BOOL one(const char *what, struct Layer *l)
{
    BOOL back;

    printf("%s\n", what);
    SetDMRequest(g_a, init(&g_dm, 0));
    g_l = l;
    g_step = 0;
    start(ends);
    while (!g_step)
        Delay(1);
    down();
    up();
    down();
    up();
    Delay(10);
    check("it waits for the lock", !(g_a->Flags & WFLG_INREQUEST));
    g_step = 2;
    back = job_ends(150);
    check("EndRequest() returns", back);
    if (!back)
        return FALSE;
    check("input.device goes on", finish_events());
    check("the requester is gone", !(g_dm.Flags & REQACTIVE) && !g_a->FirstRequest);
    ClearDMRequest(g_a);
    heard();
    check("the layers are free", layers_free());
    return TRUE;
}

int main(void)
{
    if (!setup())
        return 20;
    if (!one("another window's layer", g_b->WLayer) || !one("LayerInfo", NULL) || !one("the window's layer", g_a->WLayer))
        return 20;
    cleanup();
    printf("PASS: the end\n");
    return 0;
}
