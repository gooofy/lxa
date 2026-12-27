/*
 * Probe: the margins of system requesters on screens of the graphics board
 * (see intuition/sysreqmodes).
 *
 * rdd: profile rtg
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/text.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/dos_protos.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GfxBase;
extern struct DosLibrary *DOSBase;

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

static void mode(const char *name, ULONG id, WORD width, WORD height, struct TextAttr *ta)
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
    s = OpenScreenTags(NULL, SA_DisplayID, id, SA_Width, width, SA_Height, height, SA_Depth, 8,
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

int main(void)
{
    static struct TextAttr topaz8 = { (STRPTR)"topaz.font", 8, 0, 0 };

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    if (!IntuitionBase || !GfxBase)
        return 20;
    mode("320x200", 0x50001000, 320, 200, &topaz8);
    mode("320x240", 0x50011000, 320, 240, &topaz8);
    mode("320x256", 0x50091000, 320, 256, &topaz8);
    mode("640x360", 0x50ff1000, 640, 360, &topaz8);
    mode("640x400", 0x50021000, 640, 400, &topaz8);
    mode("640x480", 0x50031000, 640, 480, &topaz8);
    mode("640x512", 0x500a1000, 640, 512, &topaz8);
    mode("672x540", 0x50fe1000, 672, 540, &topaz8);
    mode("800x450", 0x50fd1000, 800, 450, &topaz8);
    mode("800x600", 0x50041000, 800, 600, &topaz8);
    mode("960x540", 0x50fb1000, 960, 540, &topaz8);
    mode("1024x600", 0x50fa1000, 1024, 600, &topaz8);
    mode("1024x768", 0x50051000, 1024, 768, &topaz8);
    return 0;
}
