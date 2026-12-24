/*
 * conresize.h - resize a window whose console unit is idle (probes resize and
 * resizecut).
 */
#ifndef LXA_CONRESIZE_H
#define LXA_CONRESIZE_H

#include "conmap.h"

#ifndef RESIZE_NO_BORDERS
/* hash of the window's right and bottom border and of what lies 48 pixels to
 * the right and 32 below, where a larger window was; read from the screen */
static ULONG borders(void)
{
    struct RastPort *rp = &w->WScreen->RastPort;
    LONG x, y;
    ULONG h = 2166136261UL;

    for (y = 0; y < w->Height + 32; y += 3)
        for (x = y < w->Height - w->BorderBottom ? w->Width - w->BorderRight : 0; x < w->Width + 48; x += 3)
            h = (h ^ ReadPixel(rp, w->LeftEdge + x, w->TopEdge + y)) * 16777619UL;
    return h;
}
#endif

static void state(const char *label)
{
    con_state(label);
    probe_s("   ");
    ps_kv("XMax", cu->cu_XMax);
    ps_kv("YMax", cu->cu_YMax);
    ps_kv("XRExtant", cu->cu_XRExtant);
    ps_kv("YRExtant", cu->cu_YRExtant);
#ifndef RESIZE_NO_BORDERS
    ps_kx("borders", borders(), 8);
#endif
    probe_ch('\n');
}

/* an empty window behind the one that is sized: whatever else is on the screen
 * must not count */
#ifndef RESIZE_NO_BORDERS
static struct Window *behind(void)
{
    return OpenWindowTags(NULL, WA_Left, 0, WA_Top, 11, WA_Width, 400, WA_Height, 200,
                          WA_Borderless, TRUE, TAG_END);
}
#endif

static void run(const char *name, ULONG gzz, const char *text, WORD dx, WORD dy)
{
    P_SECTION(name);
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 118, WA_Height, 61,
                       WA_Title, (ULONG)"C", WA_DragBar, TRUE, WA_SizeGadget, TRUE,
                       WA_MinWidth, 40, WA_MinHeight, 25, WA_MaxWidth, 300, WA_MaxHeight, 150,
                       WA_Activate, TRUE, WA_GimmeZeroZero, gzz, TAG_END);
    if (!w)
        return;
    Delay(10);
    if (!con_open())
        return;
    con(text);
    state("before");
    SizeWindow(w, dx, dy);
    Delay(25);
    state("resized, idle");
    con_report();
    probe_ch('\n');
    con("E");
    state("E written");
    SizeWindow(w, -dx, -dy);
    Delay(25);
    state("size restored");
    con("E");
    state("E written");
    con_close();
    CloseWindow(w);
}

#endif
