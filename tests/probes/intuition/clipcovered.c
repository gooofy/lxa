/*
 * Probe (Task S20): Intuition draws a gadget where a smart refresh window with a
 * clip region is covered: without free memory, and during an update.  What was
 * there is not lost, and what was drawn is there when it is uncovered.
 */
#include "clipprobe.h"

static void render(struct RastPort *rp, struct Gadget *g)
{
    paint(rp, g);
}

static BOOL other_method(struct Gadget *g, Msg m, ULONG *result)
{
    return FALSE;
}

static void covered(BOOL update)
{
    struct Window *c;
    ULONG *all = NULL, *m, size;

    probe_s(update ? "-- covered, drawn in an update\n" : "-- covered, no memory\n");
    open_window(TRUE, FALSE);
    RefreshGList(&g_bool, g_w, NULL, -1);
    grab();
    c = cover();
    if (update)
    {
        struct Layer *l = g_w->RPort->Layer;
        struct Rectangle all_of_it = {0, 0, W - 1, H - 1};

        LockLayer(0, l);
        OrRectRegion(l->DamageList, &all_of_it);
        BeginUpdate(l);
        fill(JAM1, 0);
        RefreshGList(&g_bool, g_w, NULL, -1);
        SetAPen(g_w->RPort, 1);
        RectFill(g_w->RPort, 60, 50, 119, 59);
        EndUpdate(l, TRUE);
        UnlockLayer(l);
    }
    else
    {
        Forbid();
        while ((size = AvailMem(MEMF_LARGEST)) >= 8 && (m = AllocMem(size, MEMF_ANY)))
        {
            m[0] = (ULONG)all;
            m[1] = size;
            all = m;
        }
        RefreshGList(&g_bool, g_w, NULL, 1);
        while ((m = all))
        {
            all = (ULONG *)m[0];
            FreeMem(m, m[1]);
        }
        Permit();
    }
    CloseWindow(c);
    Delay(10);
    diff("uncovered");
    if (update)
    {
        LONG n[4] = {0, 0, 0, 0};
        WORD x, y;

        for (y = g_damage.MinY; y <= g_damage.MaxY; y++)
            for (x = g_damage.MinX; x <= g_damage.MaxX; x++)
                n[g_now[y][x]]++;
        probe_s("  pens there:");
        for (x = 0; x < 4; x++)
        {
            probe_ch(' ');
            probe_dec(n[x]);
        }
        probe_ch('\n');
    }
    close_window();
}

int main(void)
{
    if (!start())
        return 20;
    covered(FALSE);
    covered(TRUE);
    stop();
    return 0;
}
