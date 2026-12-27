/*
 * Probe: windows that do not fit their screen, opened with a NewWindow, with
 * tags and with WA_AutoAdjust.  Final Writer opens its dialogs in its own
 * font first and, when Intuition refuses the window, again in topaz.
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

static struct Screen *g_s;

static void show(const char *how, struct Window *w)
{
    probe_s(how);
    if (!w)
    {
        probe_s("none");
        return;
    }
    probe_dec(w->LeftEdge);
    probe_ch(' ');
    probe_dec(w->TopEdge);
    probe_ch(' ');
    probe_dec(w->Width);
    probe_ch(' ');
    probe_dec(w->Height);
    probe_s(" max ");
    probe_dec(w->MaxWidth);
    probe_ch(' ');
    probe_dec(w->MaxHeight);
    CloseWindow(w);
}

static void fit(WORD l, WORD t, WORD w, WORD h)
{
    struct NewWindow nw;

    probe_dec(l);
    probe_ch(' ');
    probe_dec(t);
    probe_ch(' ');
    probe_dec(w);
    probe_ch(' ');
    probe_dec(h);
    memset(&nw, 0, sizeof(nw));
    nw.LeftEdge = l;
    nw.TopEdge = t;
    nw.Width = w;
    nw.Height = h;
    nw.DetailPen = nw.BlockPen = 0xff;
    nw.Flags = WFLG_DRAGBAR | WFLG_DEPTHGADGET;
    nw.Screen = g_s;
    nw.Type = CUSTOMSCREEN;
    show(": OpenWindow ", OpenWindow(&nw));
    show(", tags ", OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, l, WA_Top, t, WA_Width, w, WA_Height, h,
                                   WA_DragBar, TRUE, TAG_END));
    show(", not adjusted ", OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, l, WA_Top, t, WA_Width, w,
                                           WA_Height, h, WA_AutoAdjust, FALSE, WA_DragBar, TRUE, TAG_END));
    show(", NewWindow and tags ", OpenWindowTags(&nw, WA_DragBar, TRUE, TAG_END));
    show(", adjusted ", OpenWindowTags(&nw, WA_AutoAdjust, TRUE, TAG_END));
    probe_ch('\n');
}

/* a size of -1 (with tags AmigaOS 3.1 crashes, and with a size of 0) */
static void negative(WORD l, WORD t, WORD w, WORD h)
{
    struct NewWindow nw;

    memset(&nw, 0, sizeof(nw));
    nw.LeftEdge = l;
    nw.TopEdge = t;
    nw.Width = w;
    nw.Height = h;
    nw.Screen = g_s;
    nw.Type = CUSTOMSCREEN;
    probe_dec(w);
    probe_ch(' ');
    probe_dec(h);
    show(": OpenWindow ", OpenWindow(&nw));
    probe_ch('\n');
}

/* tags that leave the size out */
static void unsized(LONG l, LONG t, BOOL adjust)
{
    probe_s("no size, ");
    probe_dec(l);
    probe_ch(' ');
    probe_dec(t);
    show(adjust ? ": " : ", not adjusted: ",
         OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, l, WA_Top, t, adjust ? TAG_IGNORE : WA_AutoAdjust, FALSE,
                        TAG_END));
    show(", width ", OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, l, WA_Top, t, WA_Width, 100,
                                    adjust ? TAG_IGNORE : WA_AutoAdjust, FALSE, TAG_END));
    probe_ch('\n');
}

int main(void)
{
    static const WORD box[][4] = {
        {0, 0, 320, 200}, {0, 0, 321, 200}, {0, 0, 320, 201}, {0, 0, 400, 300}, {1, 0, 320, 200},
        {0, 1, 320, 200}, {200, 100, 120, 100}, {200, 100, 121, 100}, {200, 100, 120, 101}, {-1, 0, 100, 50},
        {0, -1, 100, 50}, {-50, -50, 100, 50}, {320, 0, 100, 50}, {0, 200, 100, 50}, {319, 199, 100, 50},
        {1000, 1000, 100, 50}, {0, 0, 100, 5}, {0, 0, 10, 50}, {-1, -1, 400, 50},
    };
    WORD i;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    g_s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 2, TAG_END);
    for (i = 0; i < sizeof(box) / sizeof(box[0]); i++)
        fit(box[i][0], box[i][1], box[i][2], box[i][3]);
    negative(0, 0, -1, -1);
    negative(10, 20, -1, -1);
    negative(0, 0, -1, 50);
    unsized(0, 0, TRUE);
    unsized(0, 0, FALSE);
    unsized(10, 20, TRUE);
    unsized(10, 20, FALSE);
    CloseScreen(g_s);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
