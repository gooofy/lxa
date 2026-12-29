/*
 * barwindow.h - for the probes barwindow and barbackdrop: which system gadgets a window gets, plain or backdrop, bordered or borderless,
 * with a title and without: its flags, borders and gadget list, what a press on the empty
 * title bar does, and in the depth, zoom and sizing gadget's place where there is none.
 */
#ifndef LXA_BARWINDOW_H
#define LXA_BARWINDOW_H

#include "reqgad.h"

static const struct { const char *what; ULONG flags; } sets[] = {
    { "nothing", 0 },
    { "drag bar", WFLG_DRAGBAR },
    { "close", WFLG_CLOSEGADGET },
    { "depth", WFLG_DEPTHGADGET },
    { "zoom", WFLG_HASZOOM },
    { "size", WFLG_SIZEGADGET },
    { "size, drag bar", WFLG_SIZEGADGET | WFLG_DRAGBAR },
    { "all", WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_SIZEGADGET | WFLG_HASZOOM },
};
static const struct { const char *what; ULONG flags; } kinds[] = {
    { "", 0 },
    { "borderless ", WFLG_BORDERLESS },
    { "backdrop ", WFLG_BACKDROP },
    { "backdrop borderless ", WFLG_BACKDROP | WFLG_BORDERLESS },
    { "backdrop GimmeZeroZero ", WFLG_BACKDROP | WFLG_GIMMEZEROZERO },
};

static const char *type(const struct Gadget *g)
{
    switch (g->GadgetType & GTYP_SYSTYPEMASK) {
    case GTYP_SIZING: return "size";
    case GTYP_WDRAGGING: return "bar";
    case GTYP_WDEPTH: return "depth";
    case GTYP_WZOOM: return "zoom";
    case GTYP_CLOSE: return "close";
    }
    return "?";
}

static void press(const char *what, WORD x, WORD y)
{
    WORD l = g_a->LeftEdge, t = g_a->TopEdge, w = g_a->Width, h = g_a->Height;

    to(x, y);
    button(IECODE_LBUTTON);
    move(l + x + 20, t + y + 10, IEQUALIFIER_LEFTBUTTON);
    button(LUP);
    finish_events();
    Delay(2);
    printf(" %s%s%s", what, g_a->LeftEdge != l || g_a->TopEdge != t ? " moved" : "", g_a->Width != w || g_a->Height != h ? " sized" : "");
    told("");
}

static int run(WORD first, WORD last)
{
    WORD i, k, title;
    struct Gadget *g;

    if (!setup())
        return 20;
    CloseWindow(g_a);
    CloseWindow(g_b);
    g_b = NULL;
    for (k = first; k <= last; k++)
        for (title = 0; title < 2; title++)
            for (i = 0; i < 8; i++) {
                g_a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 40, WA_Top, 40, WA_Width, 300, WA_Height, 120,
                                     WA_Flags, sets[i].flags | kinds[k].flags | WFLG_ACTIVATE, title ? WA_Title : TAG_IGNORE, (ULONG)"Title",
                                     WA_MinWidth, 100, WA_MinHeight, 60, WA_MaxWidth, 400, WA_MaxHeight, 200,
                                     WA_IDCMP, RG_IDCMP | IDCMP_CLOSEWINDOW | IDCMP_NEWSIZE, TAG_END);
                if (!g_a) {
                    printf("%s%s%s: does not open\n", kinds[k].what, sets[i].what, title ? ", title" : "");
                    continue;
                }
                printf("%s%s%s: flags %lx zoom %d borders %d,%d,%d,%d", kinds[k].what, sets[i].what, title ? ", title" : "",
                       (unsigned long)(g_a->Flags & 0xffff & ~WFLG_REPORTMOUSE), (g_a->Flags & WFLG_HASZOOM) != 0, g_a->BorderLeft, g_a->BorderTop, g_a->BorderRight, g_a->BorderBottom);
                for (g = g_a->FirstGadget; g; g = g->NextGadget)
                    printf(" %s(%d,%d %dx%d)", type(g), g->LeftEdge, g->TopEdge, g->Width, g->Height);
                if (!kinds[k].flags)
                    printf(" looks %08lx", (unsigned long)shown(40, 40, 300, 11));
                printf("\n");
                quiet();
                press("title bar", 150, 5);
                if (i == 7 && (kinds[k].flags & WFLG_BACKDROP)) {
                    press("close", 8, 5);
                    press("depth", g_a->Width - 10, 5);
                    press("zoom", g_a->Width - 34, 5);
                    press("size", g_a->Width - 6, g_a->Height - 4);
                }
                CloseWindow(g_a);
            }
    g_a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Width, 50, WA_Height, 20, TAG_END);
    rg_end();
    return 0;
}

#endif
