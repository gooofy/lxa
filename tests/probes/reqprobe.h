/*
 * reqprobe.h - for probes of system requesters: one of each kind on a screen of
 * a given mode, with its window, its buttons and the recessed frame around the
 * text (intuition/sysreqmodes, rtg/sysreqboard).  Include it after idump.h; the
 * probe opens intuition.library, graphics.library and dos.library.
 */
#ifndef REQPROBE_H
#define REQPROBE_H

/* where the recessed frame begins and ends: the dither's two pens change
 * from pixel to pixel, the frame's lines do not */
static void frame(struct Window *w)
{
    LONG x, y, left, right, top, bottom;
    LONG mx = w->BorderLeft + 60, my;

    /* rows: a row of the dither has two pens beside each other */
    for (top = w->BorderTop; ReadPixel(w->RPort, mx, top) != ReadPixel(w->RPort, mx + 1, top); top++)
        ;
    my = top + 4;
    for (left = w->BorderLeft; ReadPixel(w->RPort, left, my) != ReadPixel(w->RPort, left, my + 1); left++)
        ;
    for (right = w->Width - w->BorderRight - 1;
         ReadPixel(w->RPort, right, my) != ReadPixel(w->RPort, right, my + 1); right--)
        ;
    x = left + 2;
    for (bottom = top + 1; ReadPixel(w->RPort, x, bottom) == ReadPixel(w->RPort, x + 1, bottom) &&
                           bottom < w->Height; bottom++)
        ;
    y = bottom - top;
    probe_s("  frame");
    ps_box(left, top, right - left + 1, y);
    probe_ch('\n');
}

static void show(const char *name, struct Window *w)
{
    struct Gadget *g;
    int n = 0;

    probe_s(name);
    if (!w || (ULONG)w == 1)
    {
        probe_s(": no window\n");
        return;
    }
    Delay(5);
    probe_s(": window");
    ps_box(w->LeftEdge, w->TopEdge, w->Width, w->Height);
    probe_s(" borders");
    ps_box(w->BorderLeft, w->BorderTop, w->BorderRight, w->BorderBottom);
    probe_ch('\n');
    for (g = w->FirstGadget; g; g = g->NextGadget)
        if (!(g->GadgetType & GTYP_SYSGADGET))
            dump_gadget("  ", n++, g);
    frame(w);
    FreeSysRequest(w);
}

static void mode(const char *name, ULONG id, WORD width, WORD height, WORD depth, struct TextAttr *ta)
{
    static const UWORD pens[] = { (UWORD)~0 };
    static struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"Probe",
                                    (UBYTE *)"Easy body\nsecond", (UBYTE *)"One|Two" };
    static struct IntuiText body = { 0, 1, JAM2, 6, 3, NULL, (UBYTE *)"Only a body", NULL };
    static struct IntuiText pos = { 0, 1, JAM2, 6, 3, NULL, (UBYTE *)"Retry", NULL };
    static struct IntuiText neg = { 0, 1, JAM2, 6, 3, NULL, (UBYTE *)"Cancel", NULL };
    struct Screen *s;
    struct Window *w;

    P_SECTION(name);
    s = OpenScreenTags(NULL, SA_DisplayID, id, SA_Width, width, SA_Height, height, SA_Depth, depth,
                       SA_Pens, (ULONG)pens, SA_Font, (ULONG)ta, TAG_DONE);
    if (!s)
    {
        probe_s("no screen\n");
        return;
    }
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 100, WA_Top, 60, WA_Width, 100,
                       WA_Height, 40, TAG_DONE);
    if (w)
    {
        show("easy", BuildEasyRequestArgs(w, &es, 0, NULL));
        show("sys", BuildSysRequest(w, &body, &pos, &neg, 0, 300, 50));
        CloseWindow(w);
    }
    CloseScreen(s);
}

#endif
