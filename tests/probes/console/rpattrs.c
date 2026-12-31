/*
 * Probe (Phase 281): the window's RastPort attributes neither influence what
 * the console unit draws (text, erased areas, cursor) nor are they changed.
 *
 * rdd: original look (texts in topaz 8)
 * rdd: the look is in ^  (?!([03])\1*$)[0-3]{25}$
 */
#include "conmap.h"
#include <graphics/gfxmacros.h>

static UWORD pattern[2] = { 0xf0f0, 0x0f0f };

/* raster lines of a few cells, so that frames and patterns show */
static void lines(LONG cols)
{
    LONG x, y;

    for (y = 0; y < 17; y++) {
        probe_s("  ");
        for (x = 0; x < cols * 8 + 1; x++)
            probe_ch('0' + ReadPixel(w->RPort, w->BorderLeft + x, w->BorderTop + y));
        probe_ch('\n');
    }
}

static void attrs(void)
{
    struct RastPort *rp = w->RPort;

    probe_s(" ");
    ps_kv("FgPen", rp->FgPen);
    ps_kv("BgPen", rp->BgPen);
    ps_kv("AOlPen", rp->AOlPen);
    ps_kv("DrawMode", rp->DrawMode);
    ps_kx("Mask", rp->Mask, 2);
    ps_kv("AreaPtSz", rp->AreaPtSz);
    ps_kv("pattern", rp->AreaPtrn == pattern);
    ps_kv("outline", (rp->Flags & AREAOUTLINE) != 0);
    ps_kv("style", rp->AlgoStyle);
    ps_kv("cp_x", rp->cp_x);
    ps_kv("cp_y", rp->cp_y);
    probe_ch('\n');
}

static void set(int what)
{
    struct RastPort *rp = w->RPort;

    if (what & 1)
        SetWrMsk(rp, 1);
    if (what & 2)
        SetOPen(rp, 2);
    if (what & 4)
        SetAfPt(rp, pattern, 1);
    if (what & 8) {
        SetAPen(rp, 3);
        SetBPen(rp, 2);
        SetDrMd(rp, JAM1 | INVERSVID);
        SetSoftStyle(rp, FSF_UNDERLINED, FSF_UNDERLINED);
        Move(rp, 50, 30);
    }
}

static void run(const char *name, int what)
{
    P_SECTION(name);
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 72, WA_Height, 45,
                       WA_Title, (ULONG)"C", WA_Activate, TRUE, TAG_END);
    if (!w)
        return;
    Delay(25);
    if (!con_open())
        return;
    con("H");
    set(what);
    attrs();
    con("\r");
    probe_s("cursor moved to home\n");
    lines(3);
    con("HH\nHHH\2331;2H\233K");
    probe_s("text, erased to end of line\n");
    lines(3);
    attrs();
    con_close();
    CloseWindow(w);
}

int main(void)
{
    if (!cm_init())
        return 20;
    run("write mask 1", 1);
    run("outline pen", 2);
    run("area pattern", 4);
    run("pens, draw mode, style, position", 8);
    cm_exit();
    return 0;
}
