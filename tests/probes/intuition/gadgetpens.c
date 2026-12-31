/*
 * Probe: the pens of string gadgets that say nothing about them, the pen a
 * disabled gadget is ghosted with, and the width of the cursor behind a
 * proportional text.  Every pen of the screen's DrawInfo is another one, so
 * the pens tell their role.  Final Writer's screen has white as pen 1.
 *
 * rdd: fonts wb31
 * rdd: original look (prints numbers of text pixels and where they end)
 * rdd: the look is in [1-9]\d*@\d+-\d+,\d+-\d+
 */
#include <exec/types.h>
#include <devices/inputevent.h>
#include <graphics/text.h>
#include <intuition/gadgetclass.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/sghooks.h>
#include <utility/tagitem.h>
#include <clib/diskfont_protos.h>
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "probe.h"

struct GfxBase *GfxBase = NULL;
struct IntuitionBase *IntuitionBase = NULL;
struct Library *DiskfontBase = NULL;

static struct Window *g_w;
static WORD g_n;

/* the pens inside an area, with their count and extent */
static void area(const char *name, WORD x0, WORD y0, WORD w, WORD h)
{
    static const char *role[] = {"", "", "", "", "detail", "block", "text", "shine", "shadow", "fill",
                                 "filltext", "background", "highlight", "bardetail", "barblock", "bartrim"};
    WORD count[16], left[16], right[16], top[16], bottom[16], x, y, p;

    memset(count, 0, sizeof(count));
    for (x = 0; x < w; x++)
        for (y = 0; y < h; y++)
        {
            p = ReadPixel(g_w->RPort, x0 + x, y0 + y) & 15;
            if (!count[p]++)
            {
                left[p] = x;
                top[p] = bottom[p] = y;
            }
            right[p] = x;
            if (y < top[p])
                top[p] = y;
            if (y > bottom[p])
                bottom[p] = y;
        }
    probe_s(name);
    probe_ch(':');
    for (p = 0; p < 16; p++)
        if (count[p])
        {
            probe_ch(' ');
            probe_s(role[p]);
            probe_ch('(');
            probe_dec(p);
            probe_s(") ");
            probe_dec(count[p]);
            probe_ch('@');
            probe_dec(left[p]);
            probe_ch('-');
            probe_dec(right[p]);
            probe_ch(',');
            probe_dec(top[p]);
            probe_ch('-');
            probe_dec(bottom[p]);
        }
    probe_ch('\n');
}

static void show(const char *name, struct Gadget *g, BOOL activate)
{
    WORD x = 20, y = 20 + 20 * (g_n++ % 8);

    if (!g)
    {
        probe_s(name);
        probe_s(": none\n");
        return;
    }
    g->LeftEdge = x;
    g->TopEdge = y;
    SetAPen(g_w->RPort, 3);
    RectFill(g_w->RPort, x - 2, y - 2, x + g->Width + 1, y + g->Height + 1);
    AddGList(g_w, g, -1, 1, NULL);
    RefreshGList(g, g_w, NULL, 1);
    if (activate)
    {
        ActivateGadget(g, g_w, NULL);
        Delay(3);
    }
    area(name, x, y, g->Width, g->Height);
    if ((g->GadgetType & GTYP_GTYPEMASK) == GTYP_STRGADGET)
    {
        struct StringInfo *si = (struct StringInfo *)g->SpecialInfo;

        probe_s("  position ");
        probe_dec(si->BufferPos);
        probe_s(", first shown ");
        probe_dec(si->DispPos);
        probe_s(", shown ");
        probe_dec(si->DispCount);
        probe_s(", text at ");
        probe_dec(si->CLeft);
        probe_ch(' ');
        probe_dec(si->CTop);
        probe_ch('\n');
    }
    RemoveGList(g_w, g, 1);
}

static void string(const char *name, const char *text, struct TextFont *font, BOOL drawinfo, struct DrawInfo *dri,
                   BOOL disabled, BOOL activate, WORD pos)
{
    struct Gadget *g = (struct Gadget *)NewObject(NULL, "strgclass", GA_Width, 60, GA_Height, 14,
                                                  GA_Disabled, disabled, STRINGA_MaxChars, 40,
                                                  STRINGA_TextVal, text, STRINGA_BufferPos, pos,
                                                  font ? STRINGA_Font : TAG_IGNORE, font,
                                                  drawinfo ? GA_DrawInfo : TAG_IGNORE, dri, TAG_END);

    show(name, g, activate);
    if (g)
        DisposeObject(g);
}

/* a window (on a screen) with other detail and block pens */
static void pens_of(struct Screen *s, WORD detail, WORD block)
{
    static UBYTE buf[40] = "abc", undo[40];
    static struct StringInfo si;
    static struct Gadget old, box;

    g_w = OpenWindowTags(NULL, WA_CustomScreen, s, WA_Left, 0, WA_Top, 12, WA_Width, 400, WA_Height, 200,
                         detail >= 0 ? WA_DetailPen : TAG_IGNORE, detail,
                         block >= 0 ? WA_BlockPen : TAG_IGNORE, block, WA_Activate, TRUE, TAG_END);
    probe_s("screen pens ");
    probe_dec(s->DetailPen);
    probe_ch(' ');
    probe_dec(s->BlockPen);
    probe_s(", window pens ");
    probe_dec(g_w->DetailPen);
    probe_ch(' ');
    probe_dec(g_w->BlockPen);
    probe_ch('\n');
    Delay(5);
    string("strgclass", "abc", NULL, FALSE, NULL, FALSE, FALSE, 0);
    string("strgclass, disabled", "abc", NULL, FALSE, NULL, TRUE, FALSE, 0);
    string("strgclass, active", "abc", NULL, FALSE, NULL, FALSE, TRUE, 0);
    si.Buffer = buf;
    si.UndoBuffer = undo;
    si.MaxChars = 40;
    old.Width = 60;
    old.Height = 10;
    old.GadgetType = GTYP_STRGADGET;
    old.SpecialInfo = &si;
    show("string gadget", &old, FALSE);
    box.Width = 60;
    box.Height = 14;
    box.Flags = GFLG_DISABLED;
    box.GadgetType = GTYP_BOOLGADGET;
    show("button, disabled", &box, FALSE);
    CloseWindow(g_w);
}

int main(void)
{
    static UWORD pens[] = {4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, (UWORD)~0};
    static struct TextAttr attr = {"helvetica.font", 13, 0, 0};
    static UBYTE buf[2][40] = {"abc", "abc"}, undo[40];
    static struct StringInfo si[2];
    static struct StringExtend ext;
    static struct Gadget old[2], box, rel;
    static struct PropInfo pi;
    static struct Image knob;
    static struct IntuiText label = {1, 0, JAM1, 4, 3, NULL, "label", NULL};
    struct Screen *s;
    struct DrawInfo *dri;
    struct TextFont *font;
    WORD i;

    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    DiskfontBase = OpenLibrary("diskfont.library", 0);
    font = OpenDiskFont(&attr);
    probe_s(font ? "" : "no font\n");

    s = OpenScreenTags(NULL, SA_Depth, 4, SA_Pens, pens, TAG_END);
    g_w = OpenWindowTags(NULL, WA_CustomScreen, s, WA_Left, 0, WA_Top, 12, WA_Width, 400, WA_Height, 200,
                         WA_Activate, TRUE, TAG_END);
    dri = GetScreenDrawInfo(s);
    Delay(5);

    string("strgclass", "abc", NULL, FALSE, dri, FALSE, FALSE, 0);
    string("strgclass, GA_DrawInfo", "abc", NULL, TRUE, dri, FALSE, FALSE, 0);
    string("strgclass, disabled", "abc", NULL, FALSE, dri, TRUE, FALSE, 0);
    string("strgclass, disabled, GA_DrawInfo", "abc", NULL, TRUE, dri, TRUE, FALSE, 0);
    string("strgclass, active", "abc", NULL, FALSE, dri, FALSE, TRUE, 3);
    string("strgclass, active, GA_DrawInfo", "abc", NULL, TRUE, dri, FALSE, TRUE, 3);
    string("helvetica, empty", "", font, TRUE, dri, FALSE, TRUE, 0);
    string("helvetica, at the end", "ill", font, TRUE, dri, FALSE, TRUE, 3);
    string("helvetica, on a character", "ill", font, TRUE, dri, FALSE, TRUE, 1);
    string("helvetica, on a space", "i l", font, TRUE, dri, FALSE, TRUE, 1);
    string("helvetica, nearly full", "abcdefgh", font, TRUE, dri, FALSE, FALSE, 8);
    string("helvetica, nearly full, active", "abcdefgh", font, TRUE, dri, FALSE, TRUE, 8);
    string("helvetica, three narrow letters and wide", "iWiW", font, TRUE, dri, FALSE, TRUE, 2);
    string("helvetica, full", "abcdefghi", font, TRUE, dri, FALSE, FALSE, 9);
    string("helvetica, over full, disabled", "abcdefghijklm", font, TRUE, dri, TRUE, FALSE, 13);

    for (i = 0; i < 2; i++)
    {
        si[i].Buffer = buf[i];
        si[i].UndoBuffer = undo;
        si[i].MaxChars = 40;
        old[i].Width = 60;
        old[i].Height = 10;
        old[i].Flags = GFLG_GADGHCOMP | (i ? GFLG_DISABLED : 0);
        old[i].GadgetType = GTYP_STRGADGET;
        old[i].SpecialInfo = &si[i];
        show(i ? "string gadget, disabled" : "string gadget", &old[i], FALSE);
    }
    old[0].Flags = GFLG_GADGHCOMP;
    show("string gadget, active", &old[0], TRUE);

    /* with a StringExtend */
    si[0].Extension = &ext;
    old[0].Flags = GFLG_GADGHCOMP | GFLG_STRINGEXTEND;
    show("string gadget, empty extension", &old[0], FALSE);
    ext.Pens[0] = 7;
    ext.Pens[1] = 8;
    ext.ActivePens[0] = 9;
    ext.ActivePens[1] = 10;
    show("string gadget, its own pens", &old[0], FALSE);
    si[0].BufferPos = 1;
    show("string gadget, its own pens, active", &old[0], TRUE);
    si[0].BufferPos = 3;
    show("string gadget, its own pens, active, at the end", &old[0], TRUE);
    old[0].Flags |= GFLG_DISABLED;
    show("string gadget, its own pens, disabled", &old[0], FALSE);
    ext.Font = font;
    old[0].Height = 20;
    old[0].Flags &= ~GFLG_DISABLED;
    show("string gadget, its own font", &old[0], FALSE);
    show("string gadget, its own font, active", &old[0], TRUE);
    old[0].Flags &= ~GFLG_STRINGEXTEND;
    old[0].Activation = GACT_STRINGEXTEND;
    show("string gadget, GACT_STRINGEXTEND", &old[0], FALSE);

    for (i = 8; i < 18; i += 3)
    {
        struct Gadget *g = (struct Gadget *)NewObject(NULL, "strgclass", GA_Width, 60, GA_Height, i,
                                                      STRINGA_MaxChars, 40, STRINGA_TextVal, "abc",
                                                      STRINGA_Pens, 0x0807, STRINGA_ActivePens, 0x0a09, TAG_END);

        probe_s("strgclass, height ");
        probe_dec(i);
        show(", its own pens", g, FALSE);
        show("active", g, TRUE);
        DisposeObject(g);
    }

    box.Width = 60;
    box.Height = 14;
    box.Flags = GFLG_DISABLED;
    box.GadgetType = GTYP_BOOLGADGET;
    box.GadgetText = &label;
    show("button, disabled", &box, FALSE);

    pi.Flags = AUTOKNOB | FREEVERT;
    pi.VertBody = 0x8000;
    rel.Width = 20;
    rel.Height = 14;
    rel.Flags = GFLG_DISABLED;
    rel.GadgetType = GTYP_PROPGADGET;
    rel.GadgetRender = &knob;
    rel.SpecialInfo = &pi;
    show("proportional gadget, disabled", &rel, FALSE);
    pi.Flags |= PROPNEWLOOK;
    show("proportional gadget, new look, disabled", &rel, FALSE);
    rel.Flags = 0;
    show("proportional gadget, new look", &rel, FALSE);

    FreeScreenDrawInfo(s, dri);
    CloseWindow(g_w);
    pens_of(s, 2, 3);
    pens_of(s, 2, -1);
    CloseScreen(s);
    s = OpenScreenTags(NULL, SA_Depth, 4, SA_Pens, pens, SA_DetailPen, 5, SA_BlockPen, 6, TAG_END);
    pens_of(s, -1, -1);
    pens_of(s, 2, 3);
    CloseScreen(s);
    s = OpenScreenTags(NULL, SA_Depth, 4, SA_DetailPen, 5, SA_BlockPen, 6, TAG_END);
    pens_of(s, -1, -1);
    CloseScreen(s);
    if (font)
        CloseFont(font);
    CloseLibrary(DiskfontBase);
    CloseLibrary((struct Library *)IntuitionBase);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
