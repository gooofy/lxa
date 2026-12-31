/*
 * Probe: how an open menu is drawn on screens of 2 to 256 colours, with the
 * default pens and with others: the pens of the chosen title and the chosen
 * item, separators (images without planes, as GadTools makes them, of one to
 * three lines, and a text of dashes), and where the Amiga key stands
 * when the letters of the screen's font have different widths, and in which
 * rows it and its letter stand: with the screen and the item's text in fonts of
 * several sizes, the text at several rows and items of several heights.
 * rdd: fonts wb31
 * rdd: original look (prints where the Amiga key and the letter beside it begin, rows of letters, and hashes)
 * rdd: the look is in (?<=^chosen item: )(?=.*[1-9]).+$
 * rdd: the look is in ^  \d+( \d+)+$ under ^dashes
 * rdd: the look is in letter=[1-9]\d*
 * rdd: the look is in (?<=Amiga key starts at=)[1-9]\d*
 * rdd: the look is in ^chosen title: (\d+) \1 \1 (?!(?:\1 ?)+$)(?=.*[1-9])(?P<look>.+)$
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <graphics/text.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/diskfont_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GfxBase;
struct Library *DiskfontBase;

static struct Screen *s;
static struct Window *w;
static struct RastPort rp;      /* the screen, without a layer */
static struct IOStdReq *inp;
static UWORD high = HIGHCOMP;
static const char *keys = "AMZ0";

#define NBARS 4
#define NKEYS 5
static struct IntuiText t_item = { 1, 0, JAM1, 1, 1, NULL, (UBYTE *)"X", NULL };
static struct IntuiText t_dashes = { 1, 0, JAM1, 1, 1, NULL, (UBYTE *)"--------", NULL };
static struct Image bar_image[3];
static struct MenuItem item[2 + NBARS + NKEYS];
static struct MenuItem sub;      /* of the last item */
static struct Menu menu = { NULL, 0, 0, 60, 10, MENUENABLED, (BYTE *)"Menu", item };

static void send(struct InputEvent *ie)
{
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)ie;
    inp->io_Length = sizeof(*ie);
    DoIO((struct IORequest *)inp);
    Delay(4);
}

static void go(WORD x, WORD y)
{
    static struct InputEvent ie;
    static struct IEPointerPixel pp;

    memset(&ie, 0, sizeof(ie));
    pp.iepp_Screen = s;
    pp.iepp_Position.X = x;
    pp.iepp_Position.Y = y;
    ie.ie_Class = IECLASS_NEWPOINTERPOS;
    ie.ie_SubClass = IESUBCLASS_PIXEL;
    ie.ie_Code = IECODE_NOBUTTON;
    ie.ie_EventAddress = (APTR)&pp;
    send(&ie);
}

static void press(BOOL down)
{
    static struct InputEvent ie;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = IECLASS_RAWMOUSE;
    ie.ie_Code = down ? IECODE_RBUTTON : IECODE_RBUTTON | IECODE_UP_PREFIX;
    ie.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE | (down ? IEQUALIFIER_RBUTTON : 0);
    send(&ie);
}

static void row(const char *label, WORD x0, WORD x1, WORD y)
{
    WORD x;

    probe_s(label);
    for (x = x0; x <= x1; x++) {
        probe_ch(' ');
        probe_dec(ReadPixel(&rp, x, y));
    }
    probe_ch('\n');
}

/* the menu: an item, separators, items with keys */
static void lay_out(UBYTE pen)
{
    WORD i, y = 0, h = s->RastPort.TxHeight + 2;

    memset(item, 0, sizeof(item));
    t_item.FrontPen = t_dashes.FrontPen = pen;
    menu.LeftEdge = 0;
    menu.Width = 100;
    menu.Height = h;
    for (i = 0; i < 2 + NBARS + NKEYS - 1; i++) {
        BOOL bar = i >= 1 && i <= NBARS;
        item[i].NextItem = i < 2 + NBARS + NKEYS - 2 ? &item[i + 1] : NULL;
        item[i].TopEdge = y;
        item[i].Width = 200;
        item[i].Height = bar && i < NBARS ? 4 + i : h;
        if (bar) {
            struct Image *im = &bar_image[i - 1];
            item[i].Flags = HIGHNONE;
            if (i == NBARS) {
                item[i].Flags |= ITEMTEXT;
                item[i].ItemFill = &t_dashes;
            } else {
                im->LeftEdge = im->TopEdge = 2;
                im->Width = 196;
                im->Height = i;
                im->PlaneOnOff = pen;
                item[i].ItemFill = im;
            }
        } else {
            item[i].Flags = ITEMTEXT | ITEMENABLED | high;
            item[i].ItemFill = &t_item;
            if (i > NBARS && i - NBARS - 1 < NKEYS - 1) {
                item[i].Flags |= COMMSEQ;
                item[i].Command = keys[i - NBARS - 1];
            }
        }
        y += item[i].Height;
    }
    sub = item[NBARS + 1];
    sub.NextItem = NULL;
    sub.LeftEdge = 150;
    sub.TopEdge = 0;
    sub.Command = 'C';
    item[NBARS + NKEYS].SubItem = &sub;
}

/* where the Amiga key and the letter of an item stand */
static void keys_of(struct MenuItem *it, WORD ox, WORD oy)
{
    WORD x, y, first = -1, last = -1, gap = -1;

    for (x = 40; x < it->Width; x++)
        for (y = 0; y < it->Height; y++)
            if (ReadPixel(&rp, ox + it->LeftEdge + x, oy + it->TopEdge + y) !=
                ReadPixel(&rp, ox + it->LeftEdge + 39, oy + it->TopEdge + y)) {
                if (first < 0)
                    first = x;
                if (last >= 0 && x > last + 1)
                    gap = x;
                last = x;
            }
    probe_s("key ");
    probe_ch(it->Command);
    ps_kv("Amiga key starts at", first);
    ps_kv("letter", gap);
    ps_kv("to", last);
    probe_ch('\n');
}

static void look(const char *name, ULONG depth, const UWORD *pens, struct TextAttr *font, BOOL newlook, BOOL widths)
{
    struct DrawInfo *dri;
    WORD i, y, ox, oy;

    P_SECTION(name);
    s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 200, SA_Depth, depth, SA_DisplayID, 0x8000,
                       SA_Title, (ULONG)"S", SA_Pens, (ULONG)pens, SA_Font, (ULONG)font, TAG_END);
    if (!s) {
        probe_s("no screen\n");
        return;
    }
    InitRastPort(&rp);
    rp.BitMap = s->RastPort.BitMap;
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 300, WA_Top, 60, WA_Width, 200, WA_Height, 100,
                       WA_Activate, TRUE, WA_NewLookMenus, newlook, WA_IDCMP, IDCMP_MENUPICK, TAG_END);
    dri = GetScreenDrawInfo(s);
    if (w && dri) {
        probe_s("pens of the bar:");
        ps_kv("detail", dri->dri_Pens[BARDETAILPEN]);
        ps_kv("block", dri->dri_Pens[BARBLOCKPEN]);
        ps_kv("trim", dri->dri_Pens[BARTRIMPEN]);
        probe_ch('\n');
        lay_out(newlook ? dri->dri_Pens[BARDETAILPEN] : w->DetailPen);
        Delay(10);
        SetMenuStrip(w, &menu);
        go(20, 3);
        press(TRUE);
        ox = 1 + s->MenuHBorder;
        oy = s->BarHeight + s->MenuVBorder - 1;
        go(ox + 60, oy + 4);
        Delay(5);
        if (!widths) {
            row("chosen title:", s->BarHBorder, s->BarHBorder + 8, 3);
            row("line below it:", 0, 8, s->BarHeight);
            row("title, outside:", 110, 113, 3);
            row("chosen item:", 0, ox + 9, oy + 4);
            row("  right end:", ox + item[0].Width - 1, ox + item[0].Width + 5, oy + 4);
            for (y = oy - 3; y < oy; y++)
                row("line above it:", 0, ox + 3, y);
            for (i = 1; i <= NBARS; i++) {
                probe_s(i == NBARS ? "dashes" : "separator");
                probe_ch('\n');
                for (y = 0; y < item[i].Height; y++)
                    row(" ", ox - 1, ox + 10, oy + item[i].TopEdge + y);
                row("  right end", ox + item[i].Width - 8, ox + item[i].Width, oy + item[i].TopEdge + 2);
            }
        }
        for (i = NBARS + 1; item[i].NextItem; i++)
            keys_of(&item[i], ox, oy);
        if (widths) {
            i = item[NBARS + NKEYS].TopEdge;
            go(ox + 60, oy + i + 4);
            Delay(5);
            keys_of(&sub, ox, oy + i);
        }
        go(300, 180);
        press(FALSE);
        ClearMenuStrip(w);
    }
    if (dri)
        FreeScreenDrawInfo(s, dri);
    if (w)
        CloseWindow(w);
    CloseScreen(s);
}

/* a font in which every letter has a width of its own; all look like a block
 * of four columns */
static UBYTE f_data[8 * 2];
static ULONG f_loc[96];
static WORD f_space[96], f_kern[96];
static struct TextFont f_font;
static struct TextAttr f_attr = { (STRPTR)"menulook.font", 8, 0, 0 };

static void make_font(void)
{
    WORD i;

    for (i = 0; i < 8; i++)
        f_data[i * 2] = i < 6 ? 0xf0 : 0;
    for (i = 0; i < 96; i++) {
        WORD c = 32 + i;
        f_loc[i] = c == ' ' ? 0 : 4;
        f_space[i] = c >= 'A' && c <= 'Z' ? 6 + (c - 'A') : c >= 'a' && c <= 'z' ? 32 + (c - 'a') :
                     c >= '0' && c <= '9' ? 60 + (c - '0') : 5;
    }
    f_font.tf_Message.mn_Node.ln_Name = (char *)f_attr.ta_Name;
    f_font.tf_Message.mn_Node.ln_Type = NT_FONT;
    f_font.tf_YSize = 8;
    f_font.tf_Flags = FPF_PROPORTIONAL | FPF_DESIGNED;
    f_font.tf_XSize = 13;
    f_font.tf_Baseline = 6;
    f_font.tf_BoldSmear = 1;
    f_font.tf_LoChar = 32;
    f_font.tf_HiChar = 126;
    f_font.tf_CharData = f_data;
    f_font.tf_Modulo = 2;
    f_font.tf_CharLoc = f_loc;
    f_font.tf_CharSpace = f_space;
    f_font.tf_CharKern = f_kern;
    AddFont(&f_font);
}

/* the rows of an item in which something is drawn in the columns x0 to x1 - 1 */
static void drawn_rows(const char *what, struct MenuItem *it, WORD x0, WORD x1, WORD ox, WORD oy)
{
    WORD x, y, first = -1, last = -1;

    for (y = 0; y < it->Height; y++)
        for (x = x0; x < x1; x++)
            if (ReadPixel(&rp, ox + x, oy + it->TopEdge + y) != ReadPixel(&rp, ox + 60, oy + it->TopEdge + y)) {
                if (first < 0)
                    first = y;
                last = y;
            }
    probe_s(what);
    probe_dec(first);
    probe_ch('-');
    probe_dec(last);
}

static BOOL blank(struct MenuItem *it, WORD x, WORD ox, WORD oy)
{
    WORD y;

    for (y = 0; y < it->Height; y++)
        if (ReadPixel(&rp, ox + x, oy + it->TopEdge + y) != ReadPixel(&rp, ox + 60, oy + it->TopEdge + y))
            return FALSE;
    return TRUE;
}

/* items with a key, 1 to 5 rows higher than the screen's font; what they show is
 * a text in a font of its own (or NULL) or an image, at the row top */
static void key_rows(struct TextAttr *font, struct TextAttr *text, BOOL image, WORD top)
{
    static const UWORD def[] = { (UWORD)~0 };
    static struct Image block = { 0, 0, 8, 2, 1, NULL, 0, 1, NULL };
    WORD i, y = 0, ox, oy, key, letter;

    probe_s((char *)font->ta_Name);
    ps_kv("rows", font->ta_YSize);
    probe_s(image ? ", an image" : text ? ", text in " : ", text without a font");
    if (text) {
        probe_s((char *)text->ta_Name);
        ps_kv("rows", text->ta_YSize);
    }
    ps_kv("at", top);
    probe_ch('\n');
    s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x29000,
                       SA_Title, (ULONG)"S", SA_Pens, (ULONG)def, SA_Font, (ULONG)font, TAG_END);
    w = s ? OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 300, WA_Top, 60, WA_Width, 200,
                           WA_Height, 100, WA_Activate, TRUE, WA_NewLookMenus, TRUE, TAG_END) : NULL;
    if (w) {
        InitRastPort(&rp);
        rp.BitMap = s->RastPort.BitMap;
        memset(item, 0, sizeof(item));
        t_item.FrontPen = 1;
        t_item.TopEdge = block.TopEdge = top;
        t_item.ITextFont = text;
        for (i = 0; i < 5; i++) {
            item[i].NextItem = i < 4 ? &item[i + 1] : NULL;
            item[i].TopEdge = y;
            item[i].Width = 200;
            item[i].Height = font->ta_YSize + 1 + i;
            item[i].Flags = (image ? 0 : ITEMTEXT) | ITEMENABLED | HIGHNONE | COMMSEQ;
            item[i].Command = 'H';
            item[i].ItemFill = image ? (APTR)&block : (APTR)&t_item;
            y += item[i].Height;
        }
        Delay(10);
        SetMenuStrip(w, &menu);
        go(20, 3);
        press(TRUE);
        ox = 1 + s->MenuHBorder;
        oy = s->BarHeight + s->MenuVBorder - 1;
        for (key = 100; key < 200 && blank(&item[4], key, ox, oy); key++)
            ;
        for (letter = key; letter < 200 && !blank(&item[4], letter, ox, oy); letter++)
            ;
        for (i = 0; i < 5; i++) {
            probe_s("  item of");
            ps_kv("rows", item[i].Height);
            drawn_rows(": Amiga key ", &item[i], key, letter, ox, oy);
            drawn_rows(" letter ", &item[i], letter, 200, ox, oy);
            probe_ch('\n');
        }
        go(300, 180);
        press(FALSE);
        ClearMenuStrip(w);
        CloseWindow(w);
    }
    if (s)
        CloseScreen(s);
}

static void rows_of_keys(void)
{
    static struct TextAttr fonts[] = {
        { (STRPTR)"topaz.font", 8, 0, 0 }, { (STRPTR)"topaz.font", 9, 0, 0 }, { (STRPTR)"topaz.font", 11, 0, 0 },
        { (STRPTR)"helvetica.font", 13, 0, 0 }, { (STRPTR)"courier.font", 15, 0, 0 }, { (STRPTR)"times.font", 18, 0, 0 }
    };
    struct TextFont *open[6];
    WORD i;

    P_SECTION("rows of the Amiga key");
    for (i = 0; i < 6; i++) {
        open[i] = OpenDiskFont(&fonts[i]);
        if (!open[i])
            probe_s("a font is missing\n");
    }
    for (i = 0; i < 6; i++)
        key_rows(&fonts[i], &fonts[i], FALSE, 1);
    key_rows(&fonts[2], NULL, FALSE, 1);
    key_rows(&fonts[3], NULL, FALSE, 3);
    key_rows(&fonts[2], &fonts[2], FALSE, 0);
    key_rows(&fonts[2], &fonts[2], FALSE, 2);
    key_rows(&fonts[0], &fonts[2], FALSE, 1);
    key_rows(&fonts[0], &fonts[5], FALSE, 1);
    key_rows(&fonts[3], &fonts[0], FALSE, 2);
    key_rows(&fonts[0], NULL, TRUE, 1);
    key_rows(&fonts[3], NULL, TRUE, 1);
    key_rows(&fonts[3], NULL, TRUE, 3);
    for (i = 0; i < 6; i++)
        if (open[i])
            CloseFont(open[i]);
}

int main(void)
{
    static const UWORD def[] = { (UWORD)~0 };
    static const UWORD other[] = { 0, 1, 1, 2, 1, 3, 1, 0, 2, 9, 6, 5, (UWORD)~0 };
    static struct TextAttr topaz = { (STRPTR)"topaz.font", 8, 0, FPF_ROMFONT };

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    DiskfontBase = OpenLibrary((STRPTR)"diskfont.library", 36);
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    look("2 colours", 1, def, &topaz, TRUE, FALSE);
    look("4 colours", 2, def, &topaz, TRUE, FALSE);
    look("8 colours", 3, def, &topaz, TRUE, FALSE);
    look("256 colours", 8, def, &topaz, TRUE, FALSE);
    look("16 colours, other pens", 4, other, &topaz, TRUE, FALSE);
    high = HIGHBOX;
    look("16 colours, a box", 4, def, &topaz, TRUE, FALSE);
    high = HIGHCOMP;
    look("16 colours, old look", 4, def, &topaz, FALSE, FALSE);
    make_font();
    look("letters of different widths", 2, def, &f_attr, TRUE, TRUE);
    keys = "AMZC";
    look("the same without the widest letter", 2, def, &f_attr, TRUE, TRUE);
    Forbid();
    RemFont(&f_font);
    Permit();
    if (DiskfontBase)
        rows_of_keys();
    CloseDevice((struct IORequest *)inp);
    return 0;
}
