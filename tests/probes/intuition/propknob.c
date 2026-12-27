/*
 * Probe: the size and the place of a proportional gadget's knob for many
 * bodies, pots and sizes, from the Image an AUTOKNOB gadget fills in.  Final
 * Writer's list views (body MAXBODY / 3 in 102 rows) showed a rounding.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <utility/tagitem.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;

static struct Window *g_w;

static void sizes(WORD h, UWORD flags)
{
    static const UWORD body[] = {
        0, 1, 0x100, 0x7ff, 0x800, 0x1000, 0x1555, 0x1999, 0x2000, 0x2aaa, 0x3333, 0x3fff, 0x4000, 0x4001, 0x5555,
        0x589d, 0x6000, 0x6666, 0x7fff, 0x8000, 0x8001, 0x9999, 0xaaaa, 0xc000, 0xe000, 0xf000, 0xfffe, 0xffff,
    };
    struct Gadget g;
    struct PropInfo pi;
    struct Image im;
    UWORD i;

    memset(&g, 0, sizeof(g));
    memset(&pi, 0, sizeof(pi));
    memset(&im, 0, sizeof(im));
    g.LeftEdge = 20;
    g.TopEdge = 20;
    g.Width = 12;
    g.Height = h;
    g.Flags = GFLG_GADGHCOMP | GFLG_GADGIMAGE;
    g.Activation = GACT_IMMEDIATE;
    g.GadgetType = GTYP_PROPGADGET;
    g.GadgetRender = &im;
    g.SpecialInfo = &pi;
    pi.Flags = flags;
    pi.HorizBody = pi.VertBody = MAXBODY;
    AddGList(g_w, &g, -1, 1, NULL);
    probe_s("height ");
    probe_dec(h);
    probe_s(" flags ");
    probe_hex(flags, 4);
    probe_ch(':');
    for (i = 0; i < sizeof(body) / sizeof(body[0]); i++)
    {
        NewModifyProp(&g, g_w, NULL, flags, 0, (i * 0x2aab) & 0xffff, MAXBODY, body[i], 1);
        probe_ch(' ');
        probe_hex(body[i], 4);
        probe_ch('=');
        probe_dec(im.Height);
        probe_ch('@');
        probe_dec(im.TopEdge);
    }
    probe_ch('\n');
    RemoveGList(g_w, &g, 1);
}

int main(void)
{
    static const WORD height[] = {10, 17, 30, 31, 50, 64, 77, 100, 102, 128, 150};
    UWORD i;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    g_w = OpenWindowTags(NULL, WA_Width, 200, WA_Height, 190, TAG_END);
    if (!g_w)
        return 20;
    for (i = 0; i < sizeof(height) / sizeof(height[0]); i++)
    {
        sizes(height[i], AUTOKNOB | FREEVERT | PROPNEWLOOK);
        sizes(height[i], AUTOKNOB | FREEVERT | PROPNEWLOOK | PROPBORDERLESS);
        sizes(height[i], AUTOKNOB | FREEVERT);
    }
    CloseWindow(g_w);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
