/*
 * Probe: which gadgets become border gadgets (GACT_BORDERSNIFF), by width (a column
 * for each of `sizes`) and height, also negative and zero.  AmigaWriter's
 * wizard.library adds its gadgets before it lays them out, some with a height
 * of -2.
 */
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct Library *IntuitionBase;

static const WORD sizes[] = { -20, -3, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 16, 20, 30, 40 };
static const WORD edges[][2] = { {0, 1}, {20, 20}, {100, 60}, {290, 60}, {100, 146}, {4, 11} };

int main(void)
{
    struct Window *w;
    WORD e, x, y;
    static struct Gadget g;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase)
        return 20;
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 300, WA_Height, 150,
                       WA_Title, (ULONG)"Sniff", WA_Flags, WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET,
                       TAG_END);
    if (!w)
        return 20;
    for (e = 0; e < 6; e++) {
        probe_s("-- at ");
        probe_dec(edges[e][0]); probe_ch('/');
        probe_dec(edges[e][1]);
        probe_s("\n");
        for (y = 0; y < 20; y++) {
            probe_s("height ");
            probe_dec(sizes[y]);
            probe_s(": ");
            for (x = 0; x < 20; x++) {
                g.LeftEdge = edges[e][0];
                g.TopEdge = edges[e][1];
                g.Width = sizes[x];
                g.Height = sizes[y];
                g.Flags = GFLG_GADGHNONE;
                g.Activation = 0;
                g.GadgetType = GTYP_BOOLGADGET;
                AddGList(w, &g, ~0, 1, NULL);
                RemoveGList(w, &g, 1);
                probe_ch(g.Activation & GACT_BORDERSNIFF ? 'B' : '.');
            }
            probe_ch('\n');
        }
    }
    /* a gadget that was a border gadget and comes into a window again */
    probe_s("-- again\n");
    for (e = 0; e < 4; e++) {
        g.LeftEdge = 100;
        g.TopEdge = e == 2 ? 1 : 60;
        g.Width = g.Height = 20;
        g.Activation = e == 1 ? GACT_BORDERSNIFF | GACT_RIGHTBORDER : GACT_BORDERSNIFF;
        g.GadgetType = GTYP_BOOLGADGET;
        AddGList(w, &g, ~0, 1, NULL);
        probe_ch(g.Activation & GACT_BORDERSNIFF ? 'B' : '.');
        RemoveGList(w, &g, 1);
        probe_ch(g.Activation & GACT_BORDERSNIFF ? 'B' : '.');
        if (e == 3) {
            CloseWindow(w);
            w = OpenWindowTags(NULL, WA_Width, 300, WA_Height, 150, WA_Gadgets, (ULONG)&g, TAG_END);
            probe_ch(g.Activation & GACT_BORDERSNIFF ? 'B' : '.');
        }
        probe_ch('\n');
    }
    CloseWindow(w);
    CloseLibrary(IntuitionBase);
    return 0;
}
