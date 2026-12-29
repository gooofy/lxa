/*
 * Probe: where a requester's layer is among those of the screen: in front of its window, not of the
 * others; after WindowToBack(), SizeWindow() and EndRequest().
 */
#include "reqgad.h"
static struct Requester g_r2;
static void order(const char *what)
{
    struct Layer *l;
    printf("%s:", what);
    for (l = g_s->LayerInfo.top_layer; l; l = l->back)
        printf(" %s", l == g_a->WLayer ? "A" : g_b && l == g_b->WLayer ? "B" : l == g_rq.ReqLayer ? "RQ" : l == g_r2.ReqLayer ? "R2" : l == g_s->BarLayer ? "bar" : "?");
    printf("\n");
    if (g_rq.ReqLayer) printf("  layer's window %s\n", g_rq.ReqLayer->Window == g_a ? "A" : g_rq.ReqLayer->Window ? "?" : "NULL");
}
int main(void)
{
    if (!rg_begin()) return 20;
    WindowLimits(g_a, 20, 15, 640, 256);
    g_b = rg_window(100, 60, 200, 100, 0);
    Delay(5);
    order("open");
    Request(requester(&g_rq, 30, 30, 120, 60, NULL, 0), g_a);
    order("Request()");
    Request(requester(&g_r2, 40, 40, 120, 60, NULL, 0), g_a);
    order("second");
    WindowToBack(g_a);
    order("back");
    WindowToFront(g_b);
    order("B front");
    SizeWindow(g_a, -260, -120);
    Delay(5);
    order("small");
    SizeWindow(g_a, 260, 120);
    Delay(5);
    order("large");
    EndRequest(&g_r2, g_a);
    order("end");
    EndRequest(&g_rq, g_a);
    order("end");
    rg_end();
    return 0;
}
