/*
 * Probe (Phase 294): Text() in a color font: underlined, bold, italic, kerned (and
 * the same letters as a plain font), other ctf_Flags, and behind another window.
 */
#include <graphics/layers.h>
#include <graphics/regions.h>
#include <intuition/intuition.h>
#include <clib/intuition_protos.h>
#include <clib/layers_protos.h>
#include "../colorfont.h"

struct Library *GfxBase, *LayersBase, *IntuitionBase;

static struct RastPort rp;
static WORD kern[3] = { -3, 2, 0 }, room[3] = { -3, 9, 0 }, space[3] = { 17, 20, 0 };

static void styles(void)
{
    static const char *names[8] = { "plain", "underlined", "bold", "bold, underlined",
                                    "italic", "italic, underlined", "italic, bold", "all styles" };
    WORD style, y, mode, i;

    for (style = 0; style < 8; style++)
    {
        SetSoftStyle(&rp, style, 7);
        P_SECTION(names[style]);
        cf_draw(&rp, 7, 6, JAM1, 0xff, 5, 6);
        P_LONG("cp_x", rp.cp_x);
        for (y = 0; y < rp.BitMap->Rows; y++)
        {
            cf_row(&rp, 50, y);
            probe_ch('\n');
        }
        for (i = 0; i < 6; i++)
        {
            static const UBYTE pens[6] = { 6, 0, 0xff, 6, 0, 16 }, colors[6] = { 1, 1, 1, 0xff, 0, 1 };

            cf.ctf_FgColor = colors[i];
            probe_s("pen "); probe_dec(pens[i]); probe_s(" for color "); probe_dec(colors[i]); probe_ch(':');
            for (mode = 0; mode < 8; mode++)
            {
                cf_draw(&rp, 7, pens[i], mode, 0xff, 5, 6);
                probe_ch(' ');
                cf_hex(cf_hash(rp.BitMap, 0), 8);
            }
            probe_ch('\n');
        }
        cf.ctf_FgColor = 1;
    }
    SetSoftStyle(&rp, 0, 7);
}

/* each mode's pixels in row y */
static void modes(const char *what, WORD y)
{
    WORD mode;

    P_SECTION(what);
    for (mode = 0; mode < 8; mode++)
    {
        probe_s(cf_modes[mode]);
        cf_draw(&rp, 7, 6, mode, 0xff, 5, 6);
        cf_row(&rp, 50, y);
        probe_ch('\n');
    }
}

/* A font of its own, which has all that before AddFont().  With a tf_CharKern that is set
 * afterwards 3.1 places the letters by it, but the background that JAM2 fills does not
 * follow; on lxa both do. */
static void kerned(BOOL plain, UBYTE flags, WORD *kerning, const char *what)
{
    static struct ColorTextFont fonts[8];
    static WORD n;
    struct ColorTextFont *f = &fonts[n++];
    struct TextFont *tf = &f->ctf_TF;
    WORD gap;

    *f = cf;
    tf->tf_Message.mn_ReplyPort = NULL;
    tf->tf_Accessors = 0;
    tf->tf_Message.mn_Node.ln_Name = (char *)"probekern.font";
    tf->tf_Style = plain ? 0 : FSF_COLORFONT;
    tf->tf_Flags = flags;
    if (kerning)
    {
        tf->tf_CharKern = kerning;
        tf->tf_CharSpace = space;
    }
    AddFont(tf);
    SetFont(&rp, tf);
    modes(what, 1);
    P_LONG("cp_x", rp.cp_x);
    SetSoftStyle(&rp, FSF_UNDERLINED, 7);
    modes("the same underlined", 6);
    SetSoftStyle(&rp, 0, 7);
    for (gap = 3; gap > -7; gap -= 9)
    {
        rp.TxSpacing = gap;
        modes(gap > 0 ? "the same, TxSpacing 3" : "the same, TxSpacing -6", 1);
    }
    rp.TxSpacing = 0;
    SetFont(&rp, &cf.ctf_TF);
    RemFont(tf);
}

/* so long that lxa draws it in several parts */
static void much(void)
{
    static char letters[121];
    struct RastPort wide;
    WORD i, mode, style;

    InitRastPort(&wide);
    if (!(wide.BitMap = AllocBitMap(2240, 12, 4, BMF_CLEAR, NULL)))
        return;
    for (i = 0; i < 120; i++)
        letters[i] = i % 3 ? 'B' : 'A';
    P_SECTION("120 letters");
    for (i = 0; i < 2; i++)
    {
        cf.ctf_TF.tf_Style = i ? 0 : FSF_COLORFONT;
        SetFont(&wide, &cf.ctf_TF);
        for (style = 0; style < 8; style++)
        {
            for (mode = 0; mode < 8; mode++)
            {
                ULONG h = 0;
                WORD p, y, k;

                SetSoftStyle(&wide, style, 7);
                SetRast(&wide, 7);
                SetAPen(&wide, 6);
                SetBPen(&wide, 4);
                SetDrMd(&wide, mode);
                Move(&wide, 20, 6);
                Text(&wide, (STRPTR)letters, 120);
                WaitBlit();
                for (p = 0; p < 4; p++)
                    for (y = 0; y < 12; y++)
                        for (k = 0; k < 70; k++)
                            h = (h ^ ((ULONG *)(wide.BitMap->Planes[p] + y * wide.BitMap->BytesPerRow))[k]) * 16777619UL;
                probe_ch(' ');
                cf_hex(h, 8);
            }
            probe_ch('\n');
        }
    }
    cf.ctf_TF.tf_Style = FSF_COLORFONT;
    FreeBitMap(wide.BitMap);
}

static void windows(void)
{
    struct Screen *s = OpenScreenTags(NULL, SA_Depth, 3, SA_Behind, TRUE, TAG_END);
    struct Region *region = NewRegion();
    struct Rectangle part = { 3, 1, 24, 6 };
    struct Window *a, *b;
    WORD y;

    if (!s || !region)
        return;
    a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 20, WA_Top, 40, WA_Width, 48, WA_Height, 14,
                       WA_Borderless, TRUE, TAG_END);
    if (!a)
        return;
    SetFont(a->RPort, &cf.ctf_TF);
    SetBPen(a->RPort, 4);
    SetSoftStyle(a->RPort, FSF_UNDERLINED, 7);
    P_SECTION("clip region");
    OrRectRegion(region, &part);
    SetRast(a->RPort, 7);
    InstallClipRegion(a->WLayer, region);
    cf_draw(a->RPort, 7, 6, JAM2, 0xff, 1, 5);
    InstallClipRegion(a->WLayer, NULL);
    for (y = 0; y < 10; y++)
    {
        cf_row(a->RPort, 44, y);
        probe_ch('\n');
    }
    P_SECTION("covered, then the window behind");
    SetRast(a->RPort, 0);
    b = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 26, WA_Top, 36, WA_Width, 10, WA_Height, 9,
                       WA_Borderless, TRUE, TAG_END);
    if (b)
    {
        SetRast(b->RPort, 7);
        cf_draw(a->RPort, 3, 6, JAM1, 0xff, -2, 6);
        WaitBlit();
        for (y = 38; y < 52; y++)
        {
            cf_row(&s->RastPort, 64, y);
            probe_ch('\n');
        }
        CloseWindow(b);
        for (y = 0; y < 12; y++)
        {
            cf_row(a->RPort, 44, y);
            probe_ch('\n');
        }
    }
    CloseWindow(a);
    CloseScreen(s);
    DisposeRegion(region);
}

int main(void)
{
    static const struct { UWORD flags; const char *name; } kinds[] = {
        { 0, "no kind" }, { CT_GREYFONT, "CT_GREYFONT" }, { CT_ANTIALIAS, "CT_ANTIALIAS" },
        { CT_COLORFONT | CT_GREYFONT, "CT_COLORFONT|CT_GREYFONT" },
        { CT_COLORFONT | CT_ANTIALIAS, "CT_COLORFONT|CT_ANTIALIAS" },
        { CT_GREYFONT | CT_ANTIALIAS, "CT_GREYFONT|CT_ANTIALIAS" },
    };
    struct TextFont *tf = &cf.ctf_TF;
    WORD i, k;

    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    LayersBase = OpenLibrary((STRPTR)"layers.library", 39);
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    if (!GfxBase || !LayersBase || !IntuitionBase)
        return 20;
    cf_make(CF_ROWS, 5);
    cf.ctf_Depth = 4;
    InitRastPort(&rp);
    if (!(rp.BitMap = AllocBitMap(64, 12, 4, BMF_CLEAR, NULL)))
        return 20;
    SetFont(&rp, tf);
    SetBPen(&rp, 4);

    styles();
    for (i = 0; i < 6; i++)
    {
        cf.ctf_Flags = kinds[i].flags;
        modes(kinds[i].name, 1);
        if (i < 2)
        {
            SetSoftStyle(&rp, FSF_UNDERLINED, 7);
            modes("the same underlined", 6);
            SetSoftStyle(&rp, 0, 7);
        }
    }
    cf.ctf_Flags = CT_COLORFONT;

    for (k = 0; k < 2; k++)
    {
        kerned(k, FPF_DESIGNED | FPF_PROPORTIONAL, kern, k ? "a plain font, kerned" : "kerned");
        kerned(k, FPF_DESIGNED, kern, k ? "a plain font, kerned, not proportional" : "kerned, not proportional");
        kerned(k, FPF_DESIGNED | FPF_PROPORTIONAL, room, k ? "a plain font, with room between" : "with room between");
        kerned(k, FPF_DESIGNED, NULL, k ? "a plain font" : "not kerned");
    }
    SetFont(&rp, tf);
    WaitBlit();
    FreeBitMap(rp.BitMap);
    much();
    cf.ctf_Depth = 3;
    windows();
    RemFont(tf);
    CloseLibrary(IntuitionBase);
    CloseLibrary(LayersBase);
    CloseLibrary(GfxBase);
    return 0;
}
