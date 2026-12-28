/*
 * Probe (Task S12b): where the lines of a body text of BuildEasyRequestArgs()
 * are drawn when some of them are empty: the rows of the window that have a
 * pixel of the text's pen between the sides of the frame (the first is the
 * frame's upper edge), then the box of the button and the rows of its label.
 * In the sizes of the ROM's font; reqblankfonts has others.
 */
#include <exec/memory.h>
#include <intuition/screens.h>
#include <graphics/modeid.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GfxBase;

#ifndef DISK_FONTS
static struct TextAttr topaz8 = { (STRPTR)"topaz.font", 8, 0, FPF_ROMFONT };
static struct TextAttr topaz9 = { (STRPTR)"topaz.font", 9, 0, FPF_ROMFONT };
#endif

static void rows(struct Window *w, UWORD pen, WORD left, WORD right, WORD top, WORD end)
{
    WORD x, y, from = -1;

    for (y = top; y <= end; y++)
    {
        BOOL set = FALSE;

        for (x = left; y < end && x < right && !set; x++)
            set = ReadPixel(w->RPort, x, y) == pen;
        if (set && from < 0)
            from = y;
        else if (!set && from >= 0)
        {
            probe_ch(' '); probe_dec(from); probe_ch('-'); probe_dec(y - 1);
            from = -1;
        }
    }
}

static void easy(struct Window *ref, UWORD pen, const char *body)
{
    struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"T", NULL, (UBYTE *)"OK" };
    struct Window *w;
    struct Gadget *g;
    const char *c;

    es.es_TextFormat = (UBYTE *)body;
    probe_ch('"');
    for (c = body; *c; c++)
        probe_ch(*c == '\n' ? '/' : *c);
    probe_ch('"');
    w = BuildEasyRequestArgs(ref, &es, 0, NULL);
    if (!w || w == (struct Window *)1)
    {
        probe_s(" no window\n");
        return;
    }
    Delay(2);
    WaitBlit();
    for (g = w->FirstGadget; g; g = g->NextGadget)
        if (!(g->GadgetType & GTYP_SYSGADGET) && (g->Activation & GACT_RELVERIFY))
            break;
    ps_kv("h", w->Height);
    probe_s(" rows");
    rows(w, pen, 14, w->Width - 14, w->BorderTop, g->TopEdge);
    ps_kv("button", g->TopEdge);
    ps_kv("width", g->Width);
    ps_kv("height", g->Height);
    probe_s(" label");
    rows(w, pen, g->LeftEdge + 2, g->LeftEdge + g->Width - 2, g->TopEdge + 1, g->TopEdge + g->Height - 1);
    probe_ch('\n');
    FreeSysRequest(w);
}

/* rast: another font in the screen's RastPort */
static void screen(const char *name, struct TextAttr *font, struct TextFont *rast)
{
    static const char *const bodies[] = {
#ifdef DISK_FONTS
        "H", "H\nH", "H\n\nH", "\nH", "H\n",
#else
        "H", "H\nH", "H\n\nH", "H\n\n\nH", "H\n\nH\n\nH", "H\nH\n\nH\nH", "\nH", "\n\nH", "H\n", "H\n\n", " \nH", "H\n \nH",
#endif
    };
    static UWORD pens[] = { (UWORD)~0 };
    struct Screen *s = OpenScreenTags(NULL, SA_DisplayID, HIRES_KEY, SA_Depth, 2, SA_Pens, (ULONG)pens,
                                      SA_Font, (ULONG)font, SA_Title, (ULONG)"S", TAG_END);
    struct DrawInfo *di;
    struct Window *win;
    UWORD i;

    P_SECTION(name);
    if (!s)
        return;
    di = GetScreenDrawInfo(s);
    win = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 40, WA_Top, 30, WA_Width, 300, WA_Height, 120,
                         TAG_END);
    if (rast)
        SetFont(&s->RastPort, rast);
    for (i = 0; win && i < sizeof(bodies) / sizeof(bodies[0]); i++)
        easy(win, di->dri_Pens[TEXTPEN], bodies[i]);
    if (win)
        CloseWindow(win);
    FreeScreenDrawInfo(s, di);
    CloseScreen(s);
}

#ifdef DISK_FONTS
#include <clib/diskfont_protos.h>

struct Library *DiskfontBase;

static void disk_font(const char *name, UWORD size, BOOL rast)
{
    struct TextAttr ta = { (STRPTR)name, size, 0, 0 };
    struct TextFont *f = OpenDiskFont(&ta);

    probe_s(name);
    if (f)
    {
        ps_kv("height", f->tf_YSize);
        ps_kv("baseline", f->tf_Baseline);
        screen("", &ta, NULL);
        if (rast)
        {
            ta.ta_Name = (STRPTR)"topaz.font";
            ta.ta_YSize = 8;
            screen("in the RastPort of a screen with topaz 8", &ta, f);
        }
        CloseFont(f);
    }
}
#endif

int main(void)
{
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 37);
    if (!IntuitionBase || !GfxBase)
        return 20;
#ifdef DISK_FONTS
    if (!(DiskfontBase = OpenLibrary((STRPTR)"diskfont.library", 36)))
        return 20;
    disk_font("topaz.font", 11, FALSE);
    disk_font("courier.font", 13, TRUE);
    disk_font("times.font", 11, TRUE);
    disk_font("helvetica.font", 24, FALSE);
    disk_font("diamond.font", 20, FALSE);
    CloseLibrary(DiskfontBase);
#else
    screen("topaz 8", &topaz8, NULL);
    screen("topaz 9", &topaz9, NULL);
#endif
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
