/*
 * Probe (Phase 294): how the font decides on the size of GadTools' menus.
 * Topaz 8 cannot tell the width of a letter from the constant 8, so there are
 * topaz 9 and fonts made here: a wide one, and proportional ones whose space,
 * letters and tf_XSize differ.
 */
#include <exec/memory.h>
#include <graphics/text.h>
#include <libraries/gadtools.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/gadtools_protos.h>
#include <clib/graphics_protos.h>
#include "probe.h"

struct Library *IntuitionBase;
struct Library *GfxBase;
struct Library *GadToolsBase;

static struct NewMenu nm[] = {
    { NM_TITLE, (STRPTR)"Project", NULL, 0, 0, NULL },
    { NM_ITEM, (STRPTR)"Open", (STRPTR)"O", 0, 0, NULL },
    { NM_ITEM, NM_BARLABEL, NULL, 0, 0, NULL },
    { NM_ITEM, (STRPTR)"Print", NULL, 0, 0, NULL },
    { NM_SUB, (STRPTR)"Draft", NULL, CHECKIT, 0, NULL },
    { NM_SUB, (STRPTR)"Best", (STRPTR)"B", 0, 0, NULL },
    { NM_TITLE, (STRPTR)"Sub", NULL, 0, 0, NULL },
    { NM_ITEM, (STRPTR)"More", NULL, 0, 0, NULL },
    { NM_SUB, (STRPTR)"x", NULL, 0, 0, NULL },
    { NM_TITLE, (STRPTR)"Plain", NULL, 0, 0, NULL },
    { NM_ITEM, (STRPTR)"Only text", NULL, 0, 0, NULL },
    { NM_TITLE, (STRPTR)"Command", NULL, 0, 0, NULL },
    { NM_ITEM, (STRPTR)"Text", (STRPTR)"Cmd", NM_COMMANDSTRING, 0, NULL },
    { NM_TITLE, (STRPTR)"A long title", NULL, 0, 0, NULL },
    { NM_ITEM, (STRPTR)"i", NULL, 0, 0, NULL },
    { NM_END, NULL, NULL, 0, 0, NULL }
};

#define CHARS 225                       /* 32 to 255, and one for the others */

static WORD space[CHARS], kern[CHARS];
static ULONG loc[CHARS];
static UWORD bits[16 * 8];
static struct TextFont made;

static void box(const char *what, WORD left, WORD top, WORD width, WORD height)
{
    probe_s(what);
    probe_dec(left); probe_ch(','); probe_dec(top); probe_ch(' ');
    probe_dec(width); probe_ch('x'); probe_dec(height);
}

static void items(const char *what, struct MenuItem *it)
{
    for (; it; it = it->NextItem)
    {
        box(what, it->LeftEdge, it->TopEdge, it->Width, it->Height);
        if (it->Flags & ITEMTEXT)
        {
            struct IntuiText *t = (struct IntuiText *)it->ItemFill;

            box(" text ", t->LeftEdge, t->TopEdge, IntuiTextLength(t), 0);
            if (t->NextText)
                box(" next ", t->NextText->LeftEdge, t->NextText->TopEdge, IntuiTextLength(t->NextText), 0);
        }
        probe_ch('\n');
        items("    sub ", it->SubItem);
    }
}

static void layout(const char *name, struct TextAttr *ta, APTR vi)
{
    int newlook;

    for (newlook = 0; newlook < 2; newlook++)
    {
        struct Menu *menus = CreateMenus(nm, TAG_END), *m;

        probe_s("-- "); probe_s(name); probe_s(newlook ? ", new look\n" : ", old look\n");
        if (!menus || !LayoutMenus(menus, vi, ta ? GTMN_TextAttr : TAG_IGNORE, (ULONG)ta, GTMN_NewLookMenus, newlook, TAG_END))
            probe_s("no menus\n");
        for (m = menus; m; m = m->NextMenu)
        {
            box("menu ", m->LeftEdge, m->TopEdge, m->Width, m->Height);
            probe_ch('\n');
            items("  item ", m->FirstItem);
        }
        FreeMenus(menus);
    }
}

/* the menus in topaz 8 on a screen whose titles are in `ta` */
static void on_screen(const char *name, struct TextAttr *ta, ULONG mode)
{
    static struct TextAttr topaz8 = { (STRPTR)"topaz.font", 8, 0, 0 };
    struct Screen *scr = OpenScreenTags(NULL, SA_Depth, 2, SA_DisplayID, mode, SA_Font, (ULONG)ta, SA_Behind, TRUE,
                                        TAG_END);
    APTR vi;

    if (!scr)
        return;
    vi = GetVisualInfo(scr, TAG_END);
    probe_s(mode == 0x8000 ? "-- on a screen" : mode ? "-- on a super-hires screen" : "-- on a lores screen"); probe_s(" with the font "); probe_s(name);
    probe_s(", borders "); probe_dec(scr->MenuHBorder); probe_ch(' '); probe_dec(scr->BarHBorder); probe_ch('\n');
    layout("topaz 8", &topaz8, vi);
    layout("no TextAttr", NULL, vi);
    FreeVisualInfo(vi);
    CloseScreen(scr);
}

/* every letter `width` wide, the space `blank` */
static void with_font(const char *name, UWORD xsize, WORD width, WORD blank, APTR vi)
{
    struct TextAttr ta = { (STRPTR)"probemenu.font", 8, 0, 0 };
    int i;

    for (i = 0; i < CHARS; i++)
    {
        space[i] = i ? width : blank;
        kern[i] = 0;
        loc[i] = 1;
    }
    made.tf_Message.mn_Node.ln_Type = NT_FONT;
    made.tf_Message.mn_Node.ln_Name = (char *)ta.ta_Name;
    made.tf_YSize = 8;
    made.tf_XSize = xsize;
    made.tf_Flags = FPF_DESIGNED | (width ? FPF_PROPORTIONAL : 0);
    made.tf_Baseline = 6;
    made.tf_BoldSmear = 1;
    made.tf_LoChar = 32;
    made.tf_HiChar = 255;
    made.tf_CharData = bits;
    made.tf_Modulo = 2;
    made.tf_CharLoc = loc;
    made.tf_CharSpace = width ? space : NULL;
    made.tf_CharKern = width ? kern : NULL;
    AddFont(&made);
    layout(name, &ta, vi);
    if (width != 9)
        on_screen(name, &ta, 0x8000);
    RemFont(&made);
}

int main(void)
{
    static struct TextAttr topaz8 = { (STRPTR)"topaz.font", 8, 0, 0 }, topaz9 = { (STRPTR)"topaz.font", 9, 0, 0 };
    struct Screen *scr;
    APTR vi;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 37);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 37);
    if (!IntuitionBase || !GfxBase || !GadToolsBase || !(scr = LockPubScreen(NULL)))
        return 20;
    vi = GetVisualInfo(scr, TAG_END);
    layout("topaz 8", &topaz8, vi);
    layout("topaz 9", &topaz9, vi);
    on_screen("topaz 9", &topaz9, 0x8000);
    on_screen("topaz 8", &topaz8, 0);
    on_screen("topaz 9", &topaz9, 0);
    on_screen("topaz 9", &topaz9, 0x8020);
    with_font("16 wide", 16, 0, 0, vi);
    with_font("letters 7, space 5, tf_XSize 12", 12, 7, 5, vi);
    with_font("letters 7, space 11, tf_XSize 6", 6, 7, 11, vi);
    with_font("letters 9, space 3, tf_XSize 20", 20, 9, 3, vi);
    FreeVisualInfo(vi);
    UnlockPubScreen(NULL, scr);
    CloseLibrary(GadToolsBase);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
