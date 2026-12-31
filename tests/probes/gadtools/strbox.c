/*
 * Probe (Task S12i): the string gadget within the box of a STRING_KIND and an
 * INTEGER_KIND gadget, for boxes of each height and fonts of two sizes.  Asm-Pro
 * has one 13 high.
 * rdd: original look (prints numbers of text pixels)
 * rdd: the look is in pixels=[1-9]\d* under font=9
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <libraries/gadtools.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/dos_protos.h>
#include <clib/gadtools_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase = NULL, *GadToolsBase = NULL, *GfxBase = NULL;

static WORD g_h;

static void boxes(APTR vi, ULONG kind, UWORD size)
{
    struct TextAttr ta = { (STRPTR)"topaz.font", size, 0, 0 };
    struct NewGadget ng = { 60, 30, 80, 0, NULL, &ta, 1, 0, vi, NULL };
    struct Gadget *list, *g;
    WORD h;

    probe_s(kind == STRING_KIND ? "STRING_KIND" : "INTEGER_KIND");
    ps_kv("font", size);
    probe_ch('\n');
    for (h = size; h < size + 14; h++)
    {
        list = NULL;
        ng.ng_Height = h;
        g = CreateGadgetA(kind, CreateContext(&list), &ng, NULL);
        ps_kv("height", h);
        if (g)
        {
            ps_kv("top", g->TopEdge - 30);
            ps_kv("height", g->Height);
            ps_kv("left", g->LeftEdge - 60);
            ps_kv("width", g->Width);
        }
        probe_ch('\n');
        FreeGadgets(list);
    }
}

/* where in the box the text, the ghost pattern and the cursor are */
static void rows(struct Window *w, const char *name)
{
    WORD x, y, y0 = -1, y1 = -1, x0 = 999, x1 = -1, n = 0;

    for (y = 31; y < 55; y++)
        for (x = 65; x < 135; x++)
            if (ReadPixel(w->RPort, x, y) != 0)
            {
                if (x > 133 || y > g_h + 28 || y < 32 || x < 66)
                    continue;
                if (y0 < 0)
                    y0 = y;
                y1 = y;
                x0 = x < x0 ? x : x0;
                x1 = x > x1 ? x : x1;
                n++;
            }
    probe_s("  ");
    probe_s(name);
    ps_kv(" rows", y0 - 30); ps_kv("to", y1 - 30);
    ps_kv("columns", x0 - 60); ps_kv("to", x1 - 60);
    ps_kv("pixels", n);
    probe_ch('\n');
}

static void looks(APTR vi, WORD h)
{
    struct TextAttr ta = { (STRPTR)"topaz.font", 8, 0, 0 };
    struct NewGadget ng = { 60, 30, 80, h, NULL, &ta, 1, 0, vi, NULL };
    struct TagItem tags[] = { { GTST_String, (ULONG)"EH" }, { TAG_END } };
    struct TagItem dis[] = { { GA_Disabled, TRUE }, { TAG_END } };
    struct Gadget *list = NULL, *g = CreateGadgetA(STRING_KIND, CreateContext(&list), &ng, tags);
    struct Window *w = OpenWindowTags(NULL, WA_Top, 20, WA_Width, 200, WA_Height, 80, WA_Activate, TRUE,
                                      WA_Gadgets, (ULONG)list, TAG_END);

    g_h = h;
    ps_kv("looks, height", h);
    probe_ch('\n');
    if (!w)
        return;
    Delay(20);
    rows(w, "text");
    ps_kv("  CTop", ((struct StringInfo *)g->SpecialInfo)->CTop);
    probe_ch('\n');
    GT_SetGadgetAttrsA(g, w, NULL, dis);
    rows(w, "disabled");
    dis[0].ti_Data = FALSE;
    GT_SetGadgetAttrsA(g, w, NULL, dis);
    ActivateGadget(g, w, NULL);
    Delay(5);
    rows(w, "active");
    CloseWindow(w);
    FreeGadgets(list);
}

/* a gadget of the program's own */
static void plain(WORD h, UWORD act)
{
    static UBYTE buf[20];
    static struct StringInfo si;
    static struct StringExtend se;
    static struct Gadget g;
    struct Window *w;

    memset(&si, 0, sizeof(si));
    memset(&se, 0, sizeof(se));
    memset(&g, 0, sizeof(g));
    strcpy((char *)buf, "EH");
    si.Buffer = buf;
    si.MaxChars = 20;
    if (act)
    {
        si.Extension = &se;
        se.Pens[0] = se.ActivePens[0] = 1;
    }
    g.LeftEdge = 66;
    g.TopEdge = 33;
    g.Width = 68;
    g.Height = h - 6;
    g.Activation = act;
    g.GadgetType = GTYP_STRGADGET;
    g.SpecialInfo = &si;
    w = OpenWindowTags(NULL, WA_Top, 20, WA_Width, 200, WA_Height, 80, WA_Activate, TRUE,
                       WA_Gadgets, (ULONG)&g, TAG_END);
    g_h = h;
    ps_kv(act ? "own with StringExtend, height" : "own, height", h);
    probe_ch('\n');
    if (!w)
        return;
    Delay(20);
    rows(w, "text");
    ps_kv("  CTop", si.CTop);
    probe_ch('\n');
    ActivateGadget(&g, w, NULL);
    Delay(5);
    rows(w, "active");
    CloseWindow(w);
}

int main(void)
{
    struct Screen *scr;
    APTR vi;
    WORD h;

    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    scr = LockPubScreen(NULL);
    vi = GetVisualInfoA(scr, NULL);
    boxes(vi, STRING_KIND, 8);
    boxes(vi, INTEGER_KIND, 8);
    boxes(vi, STRING_KIND, 9);
    for (h = 13; h < 22; h++)
        looks(vi, h);
    for (h = 14; h < 24; h += 3)
    {
        plain(h, 0);
        plain(h, GACT_STRINGEXTEND);
    }
    FreeVisualInfo(vi);
    UnlockPubScreen(NULL, scr);
    CloseLibrary(GadToolsBase);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
