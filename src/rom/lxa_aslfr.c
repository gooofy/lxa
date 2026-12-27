/*
 * lxa_aslfr.c - asl.library's file requester (Phase 258)
 *
 * Observed on AmigaOS 3.1 (asl.library 40; goldens AslFile/gallery-aslfile*
 * and AslFile/interactive-aslfile*, probe asl/fralloc):
 *
 *   - From the top: the list, the Pattern (ASLFR_DoPatterns), Drawer and File
 *     fields, the buttons OK, Volumes, Parent and Cancel.  Everything is
 *     measured with the requester's font; a window too narrow for it uses
 *     topaz 8.  The list needs a monospaced font, else it has the system's.
 *   - The list: files, then drawers in the highlight pen, each sorted without
 *     regard to case; name, size with separators, date and time of the
 *     locale.  In save mode its colours are the other way round and a double
 *     click does not end the requester.
 *   - Pressing the mouse button on a file selects it and puts it into the
 *     File field, a drawer is entered at once, as is a volume.  Shift adds to
 *     the selection (ASLFR_DoMultiSelect).
 *   - The File field drives the list with its edit hook: typing scrolls to
 *     the name, cursor up and down select the neighbours (Shift: a page,
 *     Alt: the end).
 *   - A drawer that cannot be read shows the list of volumes and assigns.  In
 *     save mode the requester offers to create it if it does not exist.
 *   - Return in the File field ends the requester unless the text has a path
 *     (a "/" or ":"), which is entered; the OK button takes the texts as they
 *     are.
 *   - The window's box is stored on OK and on Cancel, the texts on OK only.
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>

#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dosasl.h>
#include <clib/dos_protos.h>
#include <inline/dos.h>

#include <graphics/gfx.h>
#include <graphics/gfxbase.h>
#include <graphics/rastport.h>
#include <clib/graphics_protos.h>
#include <inline/graphics.h>

#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/sghooks.h>
#include <clib/intuition_protos.h>
#include <inline/intuition.h>

#include <libraries/gadtools.h>
#include <clib/gadtools_protos.h>
#include <inline/gadtools.h>

#include <utility/tagitem.h>
#include <utility/hooks.h>
#include <clib/utility_protos.h>
#include <inline/utility.h>
#include <libraries/asl.h>
#include <libraries/locale.h>
#include <clib/locale_protos.h>
#include <inline/locale.h>
#include <devices/inputevent.h>

#include "util.h"
#include "lxa_aslfr.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
extern struct GfxBase *GfxBase;
extern struct IntuitionBase *IntuitionBase;
extern struct Library *GadToolsBase;
extern struct UtilityBase *UtilityBase;
extern struct LocaleBase *LocaleBase;

/* the gadget IDs of 3.1 */
#define FRG_OK          1
#define FRG_CANCEL      2
#define FRG_PARENT      5
#define FRG_VOLUMES     6
#define FRG_PATTERN     8
#define FRG_DRAWER      9
#define FRG_FILE        10
#define FRG_SCROLLER    11
#define FRG_LIST        12

#define FR_TEXT_MAX     256     /* the text of a field, with its NUL */
#define FR_LINE_MAX     128     /* a line of the list */
#define FR_SCROLL_W     18
#define FR_ARROW_H      9
#define FR_READ_STEP    16      /* entries read before input is looked at */

#define KEY_UP          0x4c
#define KEY_DOWN        0x4d
/* the File field's GADGETUP code when it gave a key back to Intuition */
#define FR_CODE_REUSED  0xff
#define KEY_TAB_CODE    9       /* its code, or another field's, for Tab */
#define QUAL_SHIFT      (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)
#define QUAL_ALT        (IEQUALIFIER_LALT | IEQUALIFIER_RALT)

enum { FRE_FILE, FRE_DRAWER, FRE_VOLUME, FRE_ASSIGN };

struct FREntry
{
    UBYTE            kind;          /* FRE_* */
    UBYTE            selected;
    LONG             size;
    struct DateStamp date;
    STRPTR           info;          /* what a volume's line says after the name */
    UBYTE            name[1];       /* an assign's ends with a colon */
};

/* what the edit hook of the File field tells the requester's task */
enum { FRC_TYPED, FRC_KEY };

struct FRCommand
{
    UBYTE what;                     /* FRC_* */
    UBYTE code;
    UWORD qualifier;
};

#define FR_COMMANDS     16

/* a message that came while the gadgets were replaced */
struct FRMessage
{
    struct FRMessage   *next;
    struct IntuiMessage im;
    BOOL                of_gadget;      /* im.IAddress was the gadget `id` */
    UWORD               id;
};

struct FRFont
{
    struct TextAttr  ta;
    struct TextFont *font;
};

struct FRLayout
{
    struct FRFont *font;
    WORD row_h;                     /* a button or a field */
    WORD button_y, button_x[4], button_w[4];
    WORD field_x, field_w, field_y[3];      /* Pattern, Drawer, File */
    WORD list_x, list_y, list_w, list_h, line_h, lines;
    WORD led_x, led_y, led_w, led_h;
};

struct FRSession
{
    struct LXAFileRequester *fr;
    struct Screen   *scr;
    BOOL             pub_locked;
    struct DrawInfo *dri;
    APTR             vi;
    struct Window   *win;
    struct FRFont    font, topaz;
    struct TextFont *list_font;
    struct FRLayout  l;
    struct Locale   *locale;
    struct Menu     *menu;
    struct Gadget   *glist, *g_pattern, *g_drawer, *g_file, *g_scroller;
    struct Requester sleep_req;
    BOOL             sleeping, shared_port, done, result;
    LONG             err;           /* for IoErr() */

    /* the list */
    APTR             pool;
    struct FREntry **entries;
    LONG             count, room, top;
    BOOL             volumes;       /* it shows volumes and assigns */
    WORD             name_w, size_w;        /* its columns, in characters */
    LONG             click;         /* the entry of the last click, or -1 */
    ULONG            click_secs, click_mics;
    BOOL             paging;        /* the scroller was hit beside its knob */

    /* the drawer being read */
    BPTR             lock;
    struct AnchorPath *anchor;
    struct AChain    chain;
    STRPTR           match;         /* the Pattern field, parsed; or NULL */

    /* filled by the edit hook in input.device's task */
    struct Hook      edit_hook;
    struct Task     *task;
    LONG             sigbit;
    volatile UWORD   cmd_in, cmd_out;
    struct FRCommand cmd[FR_COMMANDS];

    UBYTE            i_file[FR_TEXT_MAX], i_drawer[FR_TEXT_MAX], i_pattern[FR_TEXT_MAX];
    UBYTE            text[FR_TEXT_MAX], text2[FR_TEXT_MAX];
    UBYTE            line[FR_LINE_MAX];
    WORD             line_pos;
};

static struct NewMenu g_fr_newmenu[] =
{
    { NM_TITLE, (STRPTR)"Control",   NULL,        0, 0, NULL },
    { NM_ITEM,  (STRPTR)"Last Name", (STRPTR)"L", 0, 0, NULL },
    { NM_ITEM,  (STRPTR)"Next Name", (STRPTR)"N", 0, 0, NULL },
    { NM_ITEM,  NM_BARLABEL,         NULL,        0, 0, NULL },
    { NM_ITEM,  (STRPTR)"Restore",   (STRPTR)"R", 0, 0, NULL },
    { NM_ITEM,  (STRPTR)"Parent",    (STRPTR)"P", 0, 0, NULL },
    { NM_ITEM,  (STRPTR)"Volumes",   (STRPTR)"V", 0, 0, NULL },
    { NM_ITEM,  (STRPTR)"Delete",    (STRPTR)"D", 0, 0, NULL },
    { NM_ITEM,  NM_BARLABEL,         NULL,        0, 0, NULL },
    { NM_ITEM,  (STRPTR)"OK",        (STRPTR)"O", 0, 0, NULL },
    { NM_ITEM,  (STRPTR)"Cancel",    (STRPTR)"C", 0, 0, NULL },
    { NM_END,   NULL,                NULL,        0, 0, NULL }
};

#define FR_MENU_LAST     0
#define FR_MENU_NEXT     1
#define FR_MENU_RESTORE  3
#define FR_MENU_PARENT   4
#define FR_MENU_VOLUMES  5
#define FR_MENU_DELETE   6
#define FR_MENU_OK       8
#define FR_MENU_CANCEL   9

/* ---- the requester structure -------------------------------------------- */

BOOL fr_init(struct LXAFileRequester *fr)
{
    fr->fr_LeftEdge = 30;
    fr->fr_TopEdge = 20;
    fr->fr_Width = 318;
    fr->fr_Height = 178;
    fr->fr_File = asl_strdup(NULL);
    fr->fr_Drawer = asl_strdup(NULL);
    fr->fr_Pattern = asl_strdup((CONST_STRPTR)"#?");
    if (fr->fr_File && fr->fr_Drawer && fr->fr_Pattern)
        return TRUE;
    fr_cleanup(fr);
    return FALSE;
}

static void fr_free_args(struct LXAFileRequester *fr)
{
    LONG i;

    for (i = 0; i < fr->fr_NumArgs; i++)
    {
        UnLock(fr->fr_ArgList[i].wa_Lock);
        asl_strfree(fr->fr_ArgList[i].wa_Name);
    }
    FreeVec(fr->fr_ArgList);
    fr->fr_ArgList = NULL;
    fr->fr_NumArgs = 0;
}

void fr_cleanup(struct LXAFileRequester *fr)
{
    fr_free_args(fr);
    asl_strfree(fr->fr_File);
    asl_strfree(fr->fr_Drawer);
    asl_strfree(fr->fr_Pattern);
}

/* FALSE: no memory, the old text stays */
static BOOL fr_set_text(STRPTR *field, CONST_STRPTR text)
{
    STRPTR copy = asl_strdup(text);

    if (!copy)
        return FALSE;
    asl_strfree(*field);
    *field = copy;
    return TRUE;
}

static void fr_flag(ULONG *flags, ULONG bit, ULONG on)
{
    if (on)
        *flags |= bit;
    else
        *flags &= ~bit;
}

void fr_parse_tags(struct LXAFileRequester *fr, struct TagItem *tags)
{
    struct TagItem *tstate = tags, *tag;

    while ((tag = NextTagItem(&tstate)) != NULL)
    {
        ULONG d = tag->ti_Data;

        switch (tag->ti_Tag)
        {
            case ASLFR_Window:          fr->fr_Window = (struct Window *)d; break;
            case ASLFR_Screen:          fr->fr_Screen = (struct Screen *)d; break;
            case ASLFR_PubScreenName:   fr->fr_PubScreenName = (STRPTR)d; break;
            case ASLFR_PrivateIDCMP:    fr_flag(&fr->fr_Flags1, FRF_PRIVATEIDCMP, d); break;
            case ASLFR_IntuiMsgFunc:    fr->fr_IntuiMsgFunc = (struct Hook *)d; break;
            case ASLFR_SleepWindow:     fr->fr_SleepWindow = d ? TRUE : FALSE; break;
            case ASLFR_UserData:        fr->fr_UserData = (APTR)d; break;
            case ASLFR_TextAttr:        fr->fr_TextAttr = (struct TextAttr *)d; break;
            case ASLFR_Locale:          fr->fr_Locale = (struct Locale *)d; break;
            case ASLFR_TitleText:       fr->fr_Title = (STRPTR)d; break;
            case ASLFR_PositiveText:    fr->fr_OkText = (STRPTR)d; break;
            case ASLFR_NegativeText:    fr->fr_CancelText = (STRPTR)d; break;
            case ASLFR_InitialLeftEdge: fr->fr_LeftEdge = (WORD)d; break;
            case ASLFR_InitialTopEdge:  fr->fr_TopEdge = (WORD)d; break;
            case ASLFR_InitialWidth:    fr->fr_Width = (WORD)d; break;
            case ASLFR_InitialHeight:   fr->fr_Height = (WORD)d; break;
            case ASLFR_InitialFile:     fr_set_text(&fr->fr_File, (CONST_STRPTR)d); break;
            case ASLFR_InitialDrawer:   fr_set_text(&fr->fr_Drawer, (CONST_STRPTR)d); break;
            case ASLFR_InitialPattern:  fr_set_text(&fr->fr_Pattern, (CONST_STRPTR)d); break;
            case ASLFR_Flags1:          fr->fr_Flags1 = d; break;
            case ASLFR_Flags2:          fr->fr_Flags2 = d; break;
            case ASLFR_DoSaveMode:      fr_flag(&fr->fr_Flags1, FRF_DOSAVEMODE, d); break;
            case ASLFR_DoMultiSelect:   fr_flag(&fr->fr_Flags1, FRF_DOMULTISELECT, d); break;
            case ASLFR_DoPatterns:      fr_flag(&fr->fr_Flags1, FRF_DOPATTERNS, d); break;
            case ASLFR_DrawersOnly:     fr_flag(&fr->fr_Flags2, FRF_DRAWERSONLY, d); break;
            case ASLFR_FilterDrawers:   fr_flag(&fr->fr_Flags2, FRF_FILTERDRAWERS, d); break;
            case ASLFR_RejectIcons:     fr_flag(&fr->fr_Flags2, FRF_REJECTICONS, d); break;
            case ASLFR_FilterFunc:      fr->fr_FilterFunc = (struct Hook *)d; break;
            case ASLFR_HookFunc:        fr->fr_HookFunc = (asl_hookfunc_t)d; break;
            case ASLFR_RejectPattern:   fr->fr_RejectPattern = (STRPTR)d; break;
            case ASLFR_AcceptPattern:   fr->fr_AcceptPattern = (STRPTR)d; break;
            default:                    break;
        }
    }
}

static BOOL fr_save_mode(struct FRSession *s)
{
    return (s->fr->fr_Flags1 & FRF_DOSAVEMODE) != 0;
}

static BOOL fr_multi(struct FRSession *s)
{
    return (s->fr->fr_Flags1 & FRF_DOMULTISELECT) != 0;
}

static BOOL fr_drawers_only(struct FRSession *s)
{
    return (s->fr->fr_Flags2 & FRF_DRAWERSONLY) != 0;
}

/* ---- text ---------------------------------------------------------------- */

static void fr_copy(UBYTE *dst, CONST_STRPTR src)
{
    WORD i;

    for (i = 0; src[i] && i < FR_TEXT_MAX - 1; i++)
        dst[i] = src[i];
    dst[i] = 0;
}

/* s->line, a piece at a time */
static void fr_line_begin(struct FRSession *s)
{
    s->line_pos = 0;
    s->line[0] = 0;
}

static void fr_putc(struct FRSession *s, UBYTE c)
{
    if (c && s->line_pos < FR_LINE_MAX - 1)
    {
        s->line[s->line_pos++] = c;
        s->line[s->line_pos] = 0;
    }
}

static void fr_puts(struct FRSession *s, CONST_STRPTR text)
{
    while (*text)
        fr_putc(s, *text++);
}

/* right-aligned to width w */
static void fr_puts_right(struct FRSession *s, CONST_STRPTR text, WORD w)
{
    for (w -= strlen((const char *)text); w > 0; w--)
        fr_putc(s, ' ');
    fr_puts(s, text);
}

static void fr_number(UBYTE *buf, ULONG v, UBYTE unit)
{
    UBYTE tmp[12];
    WORD n = 0;

    do
    {
        tmp[n++] = (UBYTE)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n > 0)
        *buf++ = tmp[--n];
    *buf++ = unit;
    *buf = 0;
}

/* locale.library puts its characters into s->line (h_Data) */
static void fr_locale_putc(register struct Hook *hook __asm("a0"), register ULONG c __asm("a1"),
                           register struct Locale *locale __asm("a2"))
{
    fr_putc((struct FRSession *)hook->h_Data, (UBYTE)c);
}

static void fr_put_size(struct FRSession *s, LONG size)
{
    struct Hook hook;

    hook.h_Entry = (ULONG (*)())fr_locale_putc;
    hook.h_Data = s;
    FormatString(s->locale, (STRPTR)"%lD", &size, &hook);
}

static void fr_put_date(struct FRSession *s, struct DateStamp *ds)
{
    struct Hook hook;

    hook.h_Entry = (ULONG (*)())fr_locale_putc;
    hook.h_Data = s;
    FormatDate(s->locale, s->locale->loc_ShortDateTimeFormat, ds, &hook);
}

/* Names compare in upper case: "_" comes after the letters. */
static LONG fr_compare(CONST_STRPTR a, CONST_STRPTR b)
{
    for (;; a++, b++)
    {
        LONG d = (LONG)(UBYTE)ToUpper(*a) - (LONG)(UBYTE)ToUpper(*b);

        if (d || !*a)
            return d;
    }
}

static BOOL fr_ends_with(CONST_STRPTR name, CONST_STRPTR end)
{
    LONG n = strlen((const char *)name) - strlen((const char *)end);

    return n >= 0 && fr_compare(name + n, end) == 0;
}

static CONST_STRPTR fr_field(struct Gadget *g)
{
    return g ? (CONST_STRPTR)((struct StringInfo *)g->SpecialInfo)->Buffer : (CONST_STRPTR)"";
}

static void fr_set_field(struct FRSession *s, struct Gadget *g, CONST_STRPTR text)
{
    if (g)
        GT_SetGadgetAttrs(g, s->win, NULL, GTST_String, (ULONG)text, TAG_END);
}

/* The field that has the keyboard: File, or Drawer when there is none. */
static void fr_activate(struct FRSession *s)
{
    ActivateGadget(s->g_file ? s->g_file : s->g_drawer, s->win, NULL);
}

/* ---- the layout ---------------------------------------------------------- */

static WORD fr_tlen(struct FRFont *f, CONST_STRPTR text)
{
    struct RastPort rp;

    InitRastPort(&rp);
    SetFont(&rp, f->font);
    return TextLength(&rp, (STRPTR)text, strlen((const char *)text));
}

static CONST_STRPTR fr_button_text(struct FRSession *s, WORD i)
{
    switch (i)
    {
        case 0:  return s->fr->fr_OkText ? (CONST_STRPTR)s->fr->fr_OkText : (CONST_STRPTR)"OK";
        case 1:  return (CONST_STRPTR)"Volumes";
        case 2:  return (CONST_STRPTR)"Parent";
        default: return s->fr->fr_CancelText ? (CONST_STRPTR)s->fr->fr_CancelText : (CONST_STRPTR)"Cancel";
    }
}

static WORD fr_button_min(struct FRSession *s, struct FRFont *f, WORD i)
{
    return fr_tlen(f, fr_button_text(s, i)) + fr_tlen(f, (CONST_STRPTR)"m") + 4;
}

static WORD fr_buttons_min(struct FRSession *s, struct FRFont *f)
{
    WORD i, w = 0;

    for (i = 0; i < 4; i++)
        w += fr_button_min(s, f, i);
    return w;
}

static WORD fr_field_count(struct FRSession *s)
{
    return 1 + (s->fr->fr_Flags1 & FRF_DOPATTERNS ? 1 : 0) + (fr_drawers_only(s) ? 0 : 1);
}

static void fr_min_size(struct FRSession *s, WORD bt, WORD bb, WORD *w, WORD *h)
{
    struct FRFont *f = &s->font;
    WORD list = s->fr->fr_Flags1 & FRF_DOPATTERNS ? 29 : 31, row_h;

    if (fr_buttons_min(s, f) > fr_buttons_min(s, &s->topaz))
    {
        f = &s->topaz;
        list = 29;
    }
    row_h = f->font->tf_YSize + 6;
    *w = fr_buttons_min(s, f) + 36;
    *h = bt + 2 + list + fr_field_count(s) * (row_h + 2) + 4 + row_h + 2 + bb;
}

static void fr_layout_buttons(struct FRSession *s, struct FRLayout *l, WORD x, WORD avail)
{
    WORD min[4], max = 0, i, gap;

    for (i = 0; i < 4; i++)
    {
        min[i] = fr_button_min(s, l->font, i);
        if (min[i] > max)
            max = min[i];
    }
    if (4 * max + 12 <= avail)
    {
        gap = (avail - 4 * max) / 3;
        for (i = 0; i < 4; i++)
            l->button_w[i] = max;
    }
    else
    {
        /* the space is shared out from the left; what a button must have
         * beyond its share is missing for the others */
        BOOL fixed[4] = { FALSE, FALSE, FALSE, FALSE }, again;
        WORD space, left;

        gap = 4;
        do
        {
            space = avail - 3 * gap;
            left = 4;
            for (i = 0; i < 4; i++)
                if (fixed[i])
                {
                    space -= min[i];
                    left--;
                }
            again = FALSE;
            for (i = 0; i < 4 && left; i++)
                if (!fixed[i] && min[i] > space / left)
                    fixed[i] = again = TRUE;
        } while (again);
        for (i = 0; i < 4; i++)
        {
            if (fixed[i])
                l->button_w[i] = min[i];
            else
            {
                l->button_w[i] = space / left;
                space -= l->button_w[i];
                left--;
            }
        }
    }
    for (i = 0; i < 4; i++)
    {
        l->button_x[i] = x;
        x += l->button_w[i] + gap;
    }
}

static void fr_layout(struct FRSession *s)
{
    struct FRLayout *l = &s->l;
    struct Window *w = s->win;
    WORD avail = w->Width - 16, fh, em, y, i;

    l->font = w->Width >= fr_buttons_min(s, &s->font) + 27 ? &s->font : &s->topaz;
    fh = l->font->font->tf_YSize;
    em = fr_tlen(l->font, (CONST_STRPTR)"m");
    l->row_h = fh + 6;
    l->button_y = w->Height - w->BorderBottom - 2 - l->row_h;
    fr_layout_buttons(s, l, 8, avail);

    l->field_x = 8 + fr_tlen(l->font, (CONST_STRPTR)"Drawer") + 3 * em + 8;
    l->field_w = w->Width - 8 - l->field_x;
    y = l->button_y - 2;
    for (i = 2; i >= 0; i--)
    {
        if ((i == 0 && !(s->fr->fr_Flags1 & FRF_DOPATTERNS)) || (i == 2 && fr_drawers_only(s)))
            continue;
        y -= l->row_h + 2;
        l->field_y[i] = y;
    }
    l->led_x = 8;
    l->led_y = l->field_y[1] + 4;
    l->led_w = 2 * em - 1;
    l->led_h = fh - 4;

    s->list_font = l->font->font;
    if (s->list_font->tf_Flags & FPF_PROPORTIONAL)
        s->list_font = GfxBase->DefaultFont;
    l->list_x = 8;
    l->list_y = w->BorderTop + 2;
    l->list_w = avail - FR_SCROLL_W;
    l->list_h = y - 2 - l->list_y;
    l->line_h = s->list_font->tf_YSize + 1;
    l->lines = (l->list_h - 2) / l->line_h;
    if (l->lines < 0)
        l->lines = 0;
}

/* ---- drawing ------------------------------------------------------------- */

static void fr_draw_led(struct FRSession *s)
{
    struct FRLayout *l = &s->l;
    struct RastPort *rp = s->win->RPort;

    DrawBevelBox(rp, l->led_x, l->led_y, l->led_w, l->led_h,
                 GT_VisualInfo, (ULONG)s->vi, GTBB_Recessed, TRUE, TAG_END);
    if (l->led_h > 2)
    {
        SetDrMd(rp, JAM1);
        SetAPen(rp, s->dri->dri_Pens[s->lock ? FILLPEN : BACKGROUNDPEN]);
        RectFill(rp, l->led_x + 2, l->led_y + 1, l->led_x + l->led_w - 3, l->led_y + l->led_h - 2);
    }
}

/* What stands right of the entry's name goes to s->line; its column. */
static WORD fr_entry_details(struct FRSession *s, struct FREntry *e)
{
    WORD col = s->name_w + 2;

    fr_line_begin(s);
    if (e->kind == FRE_VOLUME || e->kind == FRE_ASSIGN)
    {
        CONST_STRPTR info = e->info ? (CONST_STRPTR)e->info : (CONST_STRPTR)"";

        for (; *info == ' '; info++)
            col++;
        fr_puts(s, info);
        return col;
    }
    if (e->kind == FRE_FILE)
        fr_put_size(s, e->size);
    else
        fr_puts(s, (CONST_STRPTR)"Drawer");
    if (s->line_pos < s->size_w)
        col += s->size_w - s->line_pos;
    fr_puts(s, (CONST_STRPTR)"  ");
    fr_put_date(s, &e->date);
    return col;
}

/* text from a column of the list on, as much of it as fits */
static void fr_draw_text(struct FRSession *s, WORD col, WORD y, CONST_STRPTR text)
{
    struct RastPort *rp = s->win->RPort;
    WORD len = strlen((const char *)text), max = (s->l.list_w - 8) / s->list_font->tf_XSize - col;

    if (len > max)
        len = max;
    if (len <= 0)
        return;
    Move(rp, s->l.list_x + 4 + col * s->list_font->tf_XSize, y);
    Text(rp, (STRPTR)text, len);
}

/* line n of the list, empty below the last entry */
static void fr_draw_line(struct FRSession *s, WORD n)
{
    struct FRLayout *l = &s->l;
    struct RastPort *rp = s->win->RPort;
    UWORD *pens = s->dri->dri_Pens;
    BOOL save = fr_save_mode(s);
    LONG i = s->top + n;
    struct FREntry *e = i < s->count ? s->entries[i] : NULL;
    WORD y = l->list_y + 1 + n * l->line_h, col;
    UWORD bg = pens[save ? TEXTPEN : BACKGROUNDPEN], fg;

    if (e && e->selected)
        bg = pens[save ? BACKGROUNDPEN : FILLPEN];
    SetDrMd(rp, JAM1);
    SetAPen(rp, bg);
    RectFill(rp, l->list_x + 2, y, l->list_x + l->list_w - 3, y + l->line_h - 1);
    if (!e)
        return;

    if (e->selected)
        fg = pens[save ? TEXTPEN : FILLTEXTPEN];
    else if (e->kind == FRE_DRAWER || e->kind == FRE_ASSIGN)
        fg = pens[HIGHLIGHTTEXTPEN];
    else
        fg = pens[save ? BACKGROUNDPEN : TEXTPEN];
    y += 1 + s->list_font->tf_Baseline;
    SetFont(rp, s->list_font);
    SetAPen(rp, fg);
    fr_draw_text(s, 0, y, e->name);
    col = fr_entry_details(s, e);
    fr_draw_text(s, col, y, s->line);
    SetFont(rp, s->l.font->font);
}

static void fr_draw_lines(struct FRSession *s)
{
    WORD i;

    for (i = 0; i < s->l.lines; i++)
        fr_draw_line(s, i);
}

static void fr_draw_background(struct FRSession *s)
{
    struct Window *w = s->win;

    SetDrMd(w->RPort, JAM1);
    SetAPen(w->RPort, s->dri->dri_Pens[BACKGROUNDPEN]);
    if (w->Width > w->BorderLeft + w->BorderRight && w->Height > w->BorderTop + w->BorderBottom)
        RectFill(w->RPort, w->BorderLeft, w->BorderTop, w->Width - w->BorderRight - 1,
                 w->Height - w->BorderBottom - 1);
}

static void fr_draw_list(struct FRSession *s)
{
    struct FRLayout *l = &s->l;
    struct RastPort *rp = s->win->RPort;
    WORD y = l->list_y + 1 + l->lines * l->line_h, bottom = l->list_y + l->list_h - 2;

    DrawBevelBox(rp, l->list_x, l->list_y, l->list_w, l->list_h,
                 GT_VisualInfo, (ULONG)s->vi, TAG_END);
    fr_draw_lines(s);
    if (y <= bottom)
    {
        SetDrMd(rp, JAM1);
        SetAPen(rp, s->dri->dri_Pens[fr_save_mode(s) ? TEXTPEN : BACKGROUNDPEN]);
        RectFill(rp, l->list_x + 2, y, l->list_x + l->list_w - 3, bottom);
    }
}

/* FALSE when the list stands there already */
static BOOL fr_set_top(struct FRSession *s, LONG top)
{
    if (top > s->count - s->l.lines)
        top = s->count - s->l.lines;
    if (top < 0)
        top = 0;
    if (top == s->top)
        return FALSE;
    s->top = top;
    return TRUE;
}

static void fr_update_scroller(struct FRSession *s)
{
    GT_SetGadgetAttrs(s->g_scroller, s->win, NULL, GTSC_Top, s->top, GTSC_Total, s->count,
                      GTSC_Visible, s->l.lines, TAG_END);
}

static void fr_scroll_to(struct FRSession *s, LONG top)
{
    if (fr_set_top(s, top))
    {
        fr_draw_lines(s);
        fr_update_scroller(s);
    }
}

/* ---- the gadgets --------------------------------------------------------- */

static void fr_handle(struct FRSession *s, struct IntuiMessage *im);
static void fr_foreign_message(struct FRSession *s, struct IntuiMessage *im);

static void fr_edit_key(struct FRSession *s, UBYTE what, UBYTE code, UWORD qualifier)
{
    UWORD next = (s->cmd_in + 1) % FR_COMMANDS;

    if (next == s->cmd_out)
        return;                     /* full: the task has 15 to do */
    s->cmd[s->cmd_in].what = what;
    s->cmd[s->cmd_in].code = code;
    s->cmd[s->cmd_in].qualifier = qualifier;
    s->cmd_in = next;
    Signal(s->task, 1UL << s->sigbit);
}

/* The edit hook of the File field; it runs in input.device's task. */
static ULONG fr_edit_hook(register struct Hook *hook __asm("a0"), register struct SGWork *sgw __asm("a2"),
                          register ULONG *msg __asm("a1"))
{
    struct FRSession *s = (struct FRSession *)hook->h_Data;
    struct InputEvent *ie = sgw->IEvent;

    if (msg[0] != SGH_KEY)
        return 0;
    if (ie && ie->ie_Class == IECLASS_RAWKEY && (ie->ie_Code == KEY_UP || ie->ie_Code == KEY_DOWN))
        fr_edit_key(s, FRC_KEY, (UBYTE)ie->ie_Code, ie->ie_Qualifier);
    else if (ie && ie->ie_Class == IECLASS_RAWKEY && (ie->ie_Qualifier & IEQUALIFIER_RCOMMAND) &&
             sgw->EditOp != EO_CLEAR && sgw->EditOp != EO_RESET && sgw->EditOp != EO_ENTER)
    {
        /* a shortcut of the menu, not a character */
        sgw->Actions = SGA_END | SGA_REUSE;
        sgw->Code = FR_CODE_REUSED;
    }
    else if (sgw->EditOp != EO_NOOP && sgw->EditOp != EO_MOVECURSOR && sgw->EditOp != EO_ENTER)
        fr_edit_key(s, FRC_TYPED, 0, 0);
    return ~0UL;
}

/* Makes the gadgets for the window's present size; FALSE without memory. */
static BOOL fr_create_gadgets(struct FRSession *s)
{
    static const UBYTE id[4] = { FRG_OK, FRG_VOLUMES, FRG_PARENT, FRG_CANCEL };
    struct FRLayout *l = &s->l;
    struct NewGadget ng;
    struct Gadget *gad;
    WORD i;

    fr_layout(s);
    fr_set_top(s, s->top);
    s->glist = s->g_pattern = s->g_drawer = s->g_file = s->g_scroller = NULL;
    gad = CreateContext(&s->glist);

    memset(&ng, 0, sizeof(ng));
    ng.ng_TextAttr = &l->font->ta;
    ng.ng_VisualInfo = s->vi;
    ng.ng_TopEdge = l->button_y;
    ng.ng_Height = l->row_h;
    ng.ng_Flags = PLACETEXT_IN;
    for (i = 0; i < 4; i++)
    {
        ng.ng_LeftEdge = l->button_x[i];
        ng.ng_Width = l->button_w[i];
        ng.ng_GadgetText = (UBYTE *)fr_button_text(s, i);
        ng.ng_GadgetID = id[i];
        gad = CreateGadget(BUTTON_KIND, gad, &ng, TAG_END);
    }

    ng.ng_LeftEdge = l->field_x;
    ng.ng_Width = l->field_w;
    ng.ng_Flags = PLACETEXT_LEFT;
    if (s->fr->fr_Flags1 & FRF_DOPATTERNS)
    {
        ng.ng_TopEdge = l->field_y[0];
        ng.ng_GadgetText = (UBYTE *)"Pattern";
        ng.ng_GadgetID = FRG_PATTERN;
        s->g_pattern = gad = CreateGadget(STRING_KIND, gad, &ng, GTST_String, (ULONG)s->i_pattern,
                                          GTST_MaxChars, FR_TEXT_MAX - 1, TAG_END);
    }
    ng.ng_TopEdge = l->field_y[1];
    ng.ng_GadgetText = (UBYTE *)"Drawer";
    ng.ng_GadgetID = FRG_DRAWER;
    s->g_drawer = gad = CreateGadget(STRING_KIND, gad, &ng, GTST_String, (ULONG)s->i_drawer,
                                     GTST_MaxChars, FR_TEXT_MAX - 1, TAG_END);
    if (!fr_drawers_only(s))
    {
        ng.ng_TopEdge = l->field_y[2];
        ng.ng_GadgetText = (UBYTE *)"File";
        ng.ng_GadgetID = FRG_FILE;
        s->g_file = gad = CreateGadget(STRING_KIND, gad, &ng, GTST_String, (ULONG)s->i_file,
                                       GTST_MaxChars, FR_TEXT_MAX - 1,
                                       s->sigbit >= 0 ? GTST_EditHook : TAG_IGNORE, (ULONG)&s->edit_hook,
                                       TAG_END);
    }

    ng.ng_LeftEdge = l->list_x + l->list_w;
    ng.ng_TopEdge = l->list_y;
    ng.ng_Width = FR_SCROLL_W;
    ng.ng_Height = l->list_h;
    ng.ng_GadgetText = NULL;
    ng.ng_GadgetID = FRG_SCROLLER;
    ng.ng_Flags = 0;
    s->g_scroller = gad = CreateGadget(SCROLLER_KIND, gad, &ng, GTSC_Top, s->top, GTSC_Total, s->count,
                                       GTSC_Visible, l->lines, GTSC_Arrows, FR_ARROW_H,
                                       PGA_Freedom, LORIENT_VERT, GA_RelVerify, TRUE, GA_Immediate, TRUE,
                                       TAG_END);

    ng.ng_LeftEdge = l->list_x;
    ng.ng_Width = l->list_w;
    ng.ng_GadgetID = FRG_LIST;
    gad = CreateGadget(GENERIC_KIND, gad, &ng, TAG_END);
    if (!gad)
    {
        FreeGadgets(s->glist);
        s->glist = NULL;
        return FALSE;
    }
    gad->GadgetType |= GTYP_BOOLGADGET;
    gad->Flags = GFLG_GADGHNONE;
    gad->Activation = GACT_IMMEDIATE;
    return TRUE;
}

static void fr_show_gadgets(struct FRSession *s)
{
    fr_draw_background(s);
    AddGList(s->win, s->glist, (UWORD)~0, -1, NULL);
    RefreshGList(s->glist, s->win, NULL, -1);
    GT_RefreshWindow(s->win, NULL);
    fr_draw_list(s);
    fr_draw_led(s);
}

static struct Gadget *fr_gadget(struct FRSession *s, UWORD id)
{
    struct Gadget *g;

    if (id == FRG_SCROLLER)
        return s->g_scroller;       /* its arrows have the same ID */
    for (g = s->glist; g && g->GadgetID != id; g = g->NextGadget)
        ;
    return g;
}

/* Takes the messages out of the port that may name one of the gadgets, which
 * are about to be freed.  A message there is no memory for is lost. */
static struct FRMessage *fr_take_messages(struct FRSession *s)
{
    struct FRMessage *first = NULL, **link = &first, *m;
    struct IntuiMessage *im;

    while ((im = GT_GetIMsg(s->win->UserPort)) != NULL)
    {
        if (im->IDCMPWindow != s->win)
            fr_foreign_message(s, im);
        else if (im->Class != IDCMP_NEWSIZE &&      /* fr_relayout() looks itself */
                 (m = AllocVec(sizeof(*m), MEMF_PUBLIC | MEMF_CLEAR)) != NULL)
        {
            m->im = *im;
            if ((im->Class & (IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_MOUSEMOVE)) &&
                im->IAddress && im->IAddress != (APTR)s->win)
            {
                m->of_gadget = TRUE;
                m->id = ((struct Gadget *)im->IAddress)->GadgetID;
            }
            *link = m;
            link = &m->next;
        }
        GT_ReplyIMsg(im);
    }
    return first;
}

/* The window has a new size, so all gadgets are made anew.  Clicks that
 * Intuition gave to the old ones count for the new ones: AmigaOS 3.1 mixes up
 * the buttons then, or crashes. */
static void fr_relayout(struct FRSession *s)
{
    struct Window *w = s->win;
    struct Gadget *old = s->glist, *file = s->g_file, *drawer = s->g_drawer, *pattern = s->g_pattern;
    struct FRMessage *m, *next;
    WORD width = w->Width, height = w->Height;

    if (!fr_create_gadgets(s))
    {
        s->glist = old;             /* goes with the window; as Cancel */
        s->err = ERROR_NO_FREE_STORE;
        s->done = TRUE;
        return;
    }

    /* waits until the user lets go of a gadget: no message names an old one
     * after those that are in the port now */
    RemoveGList(w, old, -1);
    m = fr_take_messages(s);
    fr_show_gadgets(s);
    fr_set_field(s, s->g_file, fr_field(file));
    fr_set_field(s, s->g_drawer, fr_field(drawer));
    fr_set_field(s, s->g_pattern, fr_field(pattern));
    FreeGadgets(old);
    RefreshWindowFrame(w);

    for (; m; m = next)
    {
        next = m->next;
        if (m->of_gadget)
            m->im.IAddress = (APTR)fr_gadget(s, m->id);
        if (!s->done && (m->im.IAddress || !m->of_gadget))
            fr_handle(s, &m->im);
        FreeVec(m);
    }
    if (!s->done && (w->Width != width || w->Height != height))
        fr_relayout(s);             /* it changed again meanwhile */
}

/* ---- the entries --------------------------------------------------------- */

static void fr_clear(struct FRSession *s)
{
    if (s->pool)
        DeletePool(s->pool);
    s->pool = CreatePool(MEMF_PUBLIC | MEMF_CLEAR, 4096, 1024);
    s->count = 0;
    s->top = 0;
    s->click = -1;
}

static struct FREntry *fr_add(struct FRSession *s, UBYTE kind, CONST_STRPTR name)
{
    struct FREntry *e;

    if (s->count == s->room)
    {
        LONG room = s->room ? 2 * s->room : 64;
        struct FREntry **v = AllocVec(room * sizeof(*v), MEMF_PUBLIC);

        if (!v)
            return NULL;
        if (s->count)
            CopyMem(s->entries, v, s->count * sizeof(*v));
        FreeVec(s->entries);
        s->entries = v;
        s->room = room;
    }
    e = s->pool ? AllocPooled(s->pool, sizeof(*e) + strlen((const char *)name)) : NULL;
    if (!e)
        return NULL;
    e->kind = kind;
    strcpy((char *)e->name, (const char *)name);
    s->entries[s->count++] = e;
    return e;
}

/* files before drawers, volumes before assigns, each by name */
static BOOL fr_before(struct FREntry *a, struct FREntry *b)
{
    if (a->kind != b->kind)
        return a->kind < b->kind;
    return fr_compare(a->name, b->name) < 0;
}

/* heap sort: any number of entries, no memory, no recursion */
static void fr_sort(struct FRSession *s)
{
    struct FREntry **v = s->entries, *e;
    LONG n = s->count, i = n / 2, parent, child;

    while (n > 1)
    {
        if (i > 0)
            e = v[--i];
        else
        {
            e = v[--n];
            v[n] = v[0];
        }
        parent = i;
        while ((child = 2 * parent + 1) < n)
        {
            if (child + 1 < n && fr_before(v[child], v[child + 1]))
                child++;
            if (!fr_before(e, v[child]))
                break;
            v[parent] = v[child];
            parent = child;
        }
        v[parent] = e;
    }
}

static void fr_measure_columns(struct FRSession *s)
{
    LONG i;
    WORD w;

    s->name_w = s->volumes ? 0 : 10;
    s->size_w = 6;                              /* "Drawer" */
    for (i = 0; i < s->count; i++)
    {
        struct FREntry *e = s->entries[i];

        w = strlen((const char *)e->name) - (e->kind == FRE_ASSIGN ? 1 : 0);
        if (w > s->name_w)
            s->name_w = w;
        if (e->kind == FRE_FILE)
        {
            /* whole groups of digits: "1,234" takes the space of "100,000" */
            LONG size = e->size;

            for (w = 3; size >= 1000; size /= 1000)
                w += 4;
            if (w > s->size_w)
                s->size_w = w;
        }
    }
}

static void fr_show_entries(struct FRSession *s)
{
    fr_sort(s);
    fr_measure_columns(s);
    fr_draw_lines(s);
    fr_update_scroller(s);
}

/* The list is not complete: say so. */
static void fr_report(struct FRSession *s, LONG err)
{
    static struct EasyStruct es =
    {
        sizeof(struct EasyStruct), 0, (UBYTE *)"Select File",
        (UBYTE *)"The list is not complete:\n%s", (UBYTE *)"Continue"
    };
    UBYTE *text = s->text;

    text[0] = 0;
    Fault(err, NULL, text, FR_TEXT_MAX);
    DisplayBeep(s->scr);            /* there may be no memory for a requester */
    EasyRequestArgs(s->win, &es, NULL, &text);
}

/* ---- volumes and assigns ------------------------------------------------- */

/* "DH0" for the volume of this lock: the device of the same handler, and of
 * several (lxa's file systems share one) the one the volume is in */
static void fr_volume_device(BPTR lock, STRPTR names, STRPTR device, LONG size)
{
    BPTR volume = ((struct FileLock *)BADDR(lock))->fl_Volume;
    STRPTR n;

    device[0] = 0;
    for (n = names; *n; n += strlen((char *)n) + 1)
    {
        BPTR l = Lock(n, SHARED_LOCK);

        if (l)
        {
            BPTR v = ((struct FileLock *)BADDR(l))->fl_Volume;

            UnLock(l);
            if (v == volume)
            {
                LONG len = strlen((char *)n) - 1;           /* the colon */

                if (len > size - 1)
                    len = size - 1;
                CopyMem(n, device, len);
                device[len] = 0;
                return;
            }
        }
    }
}

static void fr_volume_info(struct FRSession *s, struct FREntry *e, STRPTR devices)
{
    struct InfoData *info = AllocVec(sizeof(*info), MEMF_PUBLIC | MEMF_CLEAR);
    UBYTE device[36], num[16];
    ULONG kb[2], full;
    BPTR lock;
    WORD i;

    strcpy((char *)s->text, (char *)e->name);
    strcat((char *)s->text, ":");
    lock = Lock(s->text, SHARED_LOCK);
    fr_line_begin(s);
    device[0] = 0;
    if (lock)
        fr_volume_device(lock, devices, device, sizeof(device));
    if (device[0])
    {
        strcpy((char *)s->text2, "(");
        strcat((char *)s->text2, (char *)device);
        strcat((char *)s->text2, ")");
        fr_puts_right(s, s->text2, 6);
    }
    else
        fr_puts(s, (CONST_STRPTR)"Volume");
    if (lock && info && Info(lock, info) && info->id_NumBlocks > 0)
    {
        ULONG used = info->id_NumBlocksUsed, total = info->id_NumBlocks, b = info->id_BytesPerBlock;

        kb[0] = total - used;
        kb[1] = used;
        for (i = 0; i < 2; i++)
            kb[i] = b >= 1024 ? kb[i] * (b / 1024) : b ? kb[i] / (1024 / b) : 0;
        while (used > 0xffffffffUL / 100)
        {
            used >>= 1;
            total >>= 1;
        }
        full = used * 100 / total;
        fr_puts(s, (CONST_STRPTR)"  ");
        fr_number(num, full, '%');
        fr_puts_right(s, num, 4);
        fr_puts(s, (CONST_STRPTR)" full, ");
        for (i = 0; i < 2; i++)
        {
            /* four digits; 3.1 has no volumes beyond 4 GB */
            if (kb[i] / 1024 >= 10000)
                fr_number(num, kb[i] / 1024 / 1024, 'G');
            else if (kb[i] >= 10000)
                fr_number(num, kb[i] / 1024, 'M');
            else
                fr_number(num, kb[i], 'K');
            fr_puts_right(s, num, 5);
            fr_puts(s, i ? (CONST_STRPTR)" in use" : (CONST_STRPTR)" free, ");
        }
    }
    UnLock(lock);
    FreeVec(info);
    e->info = AllocPooled(s->pool, s->line_pos + 1);
    if (e->info)
        strcpy((char *)e->info, (char *)s->line);
}

static void fr_show_volumes(struct FRSession *s)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR old_winptr = me->pr_WindowPtr;
    struct DosList *dl;
    STRPTR devices;
    LONG used = 0, i;
    BOOL complete = TRUE;

    fr_clear(s);
    s->volumes = TRUE;
    devices = AllocVec(1024, MEMF_PUBLIC | MEMF_CLEAR);
    dl = LockDosList(LDF_READ | LDF_VOLUMES | LDF_ASSIGNS | LDF_DEVICES);
    while ((dl = NextDosEntry(dl, LDF_VOLUMES | LDF_ASSIGNS | LDF_DEVICES)) != NULL)
    {
        UBYTE *b = (UBYTE *)BADDR(dl->dol_Name);
        WORD n = b[0];

        if (n > FR_TEXT_MAX - 2)            /* the colon and the NUL */
            n = FR_TEXT_MAX - 2;
        CopyMem(b + 1, s->text, n);
        s->text[n] = 0;
        if (dl->dol_Type == DLT_VOLUME)
            complete &= fr_add(s, FRE_VOLUME, s->text) != NULL;
        else
        {
            s->text[n++] = ':';
            s->text[n] = 0;
            if (dl->dol_Type != DLT_DEVICE)
                complete &= fr_add(s, FRE_ASSIGN, s->text) != NULL;
            else if (dl->dol_Task && devices && used + n + 2 < 1024)
            {
                strcpy((char *)devices + used, (char *)s->text);
                used += n + 1;
            }
        }
    }
    UnLockDosList(LDF_READ | LDF_VOLUMES | LDF_ASSIGNS | LDF_DEVICES);

    me->pr_WindowPtr = (APTR)-1;            /* an empty drive asks for no disk */
    for (i = 0; i < s->count; i++)
    {
        if (s->entries[i]->kind == FRE_VOLUME)
            fr_volume_info(s, s->entries[i], devices ? devices : (STRPTR)"");
        else
            s->entries[i]->info = (STRPTR)"Assign";
    }
    me->pr_WindowPtr = old_winptr;
    FreeVec(devices);
    fr_show_entries(s);
    if (!complete)
        fr_report(s, ERROR_NO_FREE_STORE);
}

/* ---- reading a drawer ---------------------------------------------------- */

static void fr_stop_reading(struct FRSession *s)
{
    if (s->lock)
    {
        UnLock(s->lock);
        s->lock = 0;
        fr_draw_led(s);
    }
    FreeVec(s->match);
    s->match = NULL;
}

/* TRUE when the drawer was made */
static BOOL fr_offer_drawer(struct FRSession *s, CONST_STRPTR drawer)
{
    struct EasyStruct es =
    {
        sizeof(struct EasyStruct), 0, (UBYTE *)"Create Drawer",
        (UBYTE *)"Drawer '%s' does\nnot exist. Create it?", (UBYTE *)"Create|Cancel"
    };
    BPTR lock;

    if (!EasyRequestArgs(s->win, &es, NULL, &drawer))
        return FALSE;
    lock = CreateDir((STRPTR)drawer);
    UnLock(lock);
    return lock != 0;
}

/* Begins to read what the Drawer field names. */
static void fr_read(struct FRSession *s)
{
    CONST_STRPTR drawer = s->text, pattern;
    LONG len;

    /* the user can type on while a requester asks about it */
    fr_copy(s->text, fr_field(s->g_drawer));
    fr_stop_reading(s);
    fr_clear(s);
    s->volumes = FALSE;
    fr_show_entries(s);

    s->lock = Lock((STRPTR)drawer, SHARED_LOCK);
    if (!s->lock && fr_save_mode(s) && IoErr() == ERROR_OBJECT_NOT_FOUND && fr_offer_drawer(s, drawer))
        s->lock = Lock((STRPTR)drawer, SHARED_LOCK);
    if (!s->lock || !Examine(s->lock, &s->anchor->ap_Info) || s->anchor->ap_Info.fib_DirEntryType <= 0)
    {
        fr_stop_reading(s);
        fr_show_volumes(s);
        return;
    }
    s->chain.an_Lock = s->lock;

    /* an empty or a wrong pattern shows everything */
    pattern = s->g_pattern ? fr_field(s->g_pattern) : (CONST_STRPTR)s->i_pattern;
    len = 2 * strlen((const char *)pattern) + 3;
    if (*pattern && (s->match = AllocVec(len, MEMF_PUBLIC)) != NULL &&
        ParsePatternNoCase((STRPTR)pattern, s->match, len) < 0)
    {
        FreeVec(s->match);
        s->match = NULL;
    }
    fr_draw_led(s);
}

static BOOL fr_wanted(struct FRSession *s)
{
    struct LXAFileRequester *fr = s->fr;
    struct FileInfoBlock *fib = &s->anchor->ap_Info;
    STRPTR name = (STRPTR)fib->fib_FileName;
    BOOL drawer = fib->fib_DirEntryType > 0;

    if (!drawer && fr_drawers_only(s))
        return FALSE;
    if (!drawer || (fr->fr_Flags2 & FRF_FILTERDRAWERS))
    {
        if ((fr->fr_Flags2 & FRF_REJECTICONS) &&
            (fr_ends_with(name, (CONST_STRPTR)".info") || fr_ends_with(name, (CONST_STRPTR)".backdrop")))
            return FALSE;
        if (s->match && !MatchPatternNoCase(s->match, name))
            return FALSE;
        if (fr->fr_RejectPattern && MatchPatternNoCase(fr->fr_RejectPattern, name))
            return FALSE;
        if (fr->fr_AcceptPattern && !MatchPatternNoCase(fr->fr_AcceptPattern, name))
            return FALSE;
    }
    if (fr->fr_FilterFunc && !CallHookPkt(fr->fr_FilterFunc, fr, s->anchor))
        return FALSE;
    if (fr->fr_HookFunc && (fr->fr_Flags1 & FRF_FILTERFUNC) &&
        fr->fr_HookFunc(FRF_FILTERFUNC, s->anchor, fr))
        return FALSE;
    return TRUE;
}

/* the next entries; the last one shows the list */
static void fr_read_some(struct FRSession *s)
{
    struct FileInfoBlock *fib = &s->anchor->ap_Info;
    WORD i;

    for (i = 0; i < FR_READ_STEP; i++)
    {
        struct FREntry *e;

        if (!ExNext(s->lock, fib))
        {
            LONG err = IoErr();

            fr_stop_reading(s);
            fr_show_entries(s);
            if (err != ERROR_NO_MORE_ENTRIES)
                fr_report(s, err);
            return;
        }
        if (!fr_wanted(s))
            continue;
        e = fr_add(s, fib->fib_DirEntryType > 0 ? FRE_DRAWER : FRE_FILE, (CONST_STRPTR)fib->fib_FileName);
        if (!e)
        {
            fr_stop_reading(s);
            fr_show_entries(s);
            fr_report(s, ERROR_NO_FREE_STORE);
            return;
        }
        e->size = fib->fib_Size;
        e->date = fib->fib_Date;
    }
}

/* ---- what the user does -------------------------------------------------- */

static void fr_goto(struct FRSession *s, CONST_STRPTR drawer)
{
    fr_set_field(s, s->g_drawer, drawer);
    fr_read(s);
}

/* The parent of what the Drawer field names; a root's is the volume list. */
static void fr_parent(struct FRSession *s)
{
    UBYTE *t = s->text;
    BPTR lock, parent;
    WORD n;

    fr_copy(t, fr_field(s->g_drawer));
    lock = Lock(t, SHARED_LOCK);
    parent = lock ? ParentDir(lock) : 0;
    UnLock(lock);
    UnLock(parent);
    if (!parent)
    {
        fr_stop_reading(s);
        fr_show_volumes(s);
        return;
    }
    n = strlen((char *)t);
    if (n == 0 || t[n - 1] == ':' || t[n - 1] == '/')
    {
        if (n < FR_TEXT_MAX - 1)
            strcat((char *)t, "/");
    }
    else
        *PathPart(t) = 0;
    fr_goto(s, t);
}

static void fr_toggle_volumes(struct FRSession *s)
{
    if (s->volumes)
        fr_read(s);
    else
    {
        fr_stop_reading(s);
        fr_show_volumes(s);
    }
}

static void fr_enter(struct FRSession *s, struct FREntry *e)
{
    UBYTE *t = s->text;

    if (e->kind == FRE_DRAWER)
    {
        fr_copy(t, fr_field(s->g_drawer));
        if (!AddPart(t, e->name, FR_TEXT_MAX))
            return;
    }
    else
    {
        fr_copy(t, e->name);
        if (e->kind == FRE_VOLUME)
            strcat((char *)t, ":");
    }
    fr_goto(s, t);
}

/* Selects entry i, alone or (add) with the ones selected before. */
static void fr_select(struct FRSession *s, LONG i, BOOL add)
{
    struct FREntry *e = s->entries[i];
    LONG k;

    for (k = 0; k < s->count; k++)
    {
        UBYTE sel = k == i || (add && s->entries[k]->selected);

        if (sel != s->entries[k]->selected)
        {
            s->entries[k]->selected = sel;
            if (k >= s->top && k < s->top + s->l.lines)
                fr_draw_line(s, k - s->top);
        }
    }
    fr_copy(s->text, e->name);
    if (e->kind == FRE_DRAWER)
        strcat((char *)s->text, "/");
    else if (e->kind == FRE_VOLUME)
        strcat((char *)s->text, ":");
    fr_set_field(s, s->g_file, s->text);
}

/* Where the text of the File field is in the list: the entry of that name
 * (*exact), else the first file after it, else the end. */
static LONG fr_position(struct FRSession *s, BOOL *exact)
{
    CONST_STRPTR text = fr_field(s->g_file);
    LONG i;

    *exact = FALSE;
    if (!*text)
        return 0;
    for (i = 0; i < s->count; i++)
        if (fr_compare(s->entries[i]->name, text) == 0)
        {
            *exact = TRUE;
            return i;
        }
    for (i = 0; i < s->count; i++)
    {
        UBYTE kind = s->entries[i]->kind;

        if ((kind == FRE_FILE || kind == FRE_VOLUME) && fr_compare(s->entries[i]->name, text) >= 0)
            return i;
    }
    return s->count;
}

/* cursor up and down, and the menu's Last Name and Next Name */
static void fr_step(struct FRSession *s, BOOL down, UWORD qualifier)
{
    LONG i, page = s->l.lines > 1 ? s->l.lines - 1 : 1;
    BOOL exact = TRUE;

    if (s->lock || !s->count || !s->g_file)
        return;
    for (i = 0; i < s->count && !s->entries[i]->selected; i++)
        ;
    if (i == s->count)
        i = fr_position(s, &exact);
    if (qualifier & QUAL_ALT)
        i = down ? s->count - 1 : 0;
    else if (qualifier & QUAL_SHIFT)
        i += down ? page : -page;
    else if (!down)
        i--;
    else if (exact)
        i++;
    if (i >= s->count)
        i = s->count - 1;
    if (i < 0)
        i = 0;
    if (i < s->top)
        fr_scroll_to(s, i);
    else if (i >= s->top + s->l.lines)
        fr_scroll_to(s, i - s->l.lines + 1);
    fr_select(s, i, FALSE);
}

static void fr_run_commands(struct FRSession *s)
{
    while (s->cmd_out != s->cmd_in && !s->done)
    {
        struct FRCommand c = s->cmd[s->cmd_out];
        BOOL exact;

        s->cmd_out = (s->cmd_out + 1) % FR_COMMANDS;
        if (c.what == FRC_KEY)
            fr_step(s, c.code == KEY_DOWN, c.qualifier);
        else if (!s->lock)
            fr_scroll_to(s, fr_position(s, &exact));
    }
}

static void fr_delete(struct FRSession *s)
{
    struct EasyStruct es =
    {
        sizeof(struct EasyStruct), 0, (UBYTE *)"Delete File",
        (UBYTE *)"Warning: you cannot get back\nwhat you delete! Ok to delete\n%s?", (UBYTE *)"Delete|Cancel"
    };
    UBYTE *t = s->text;
    STRPTR name = t;
    WORD n;
    LONG i;

    fr_copy(t, s->volumes ? (CONST_STRPTR)"" : fr_field(s->g_drawer));
    if (!AddPart(t, (STRPTR)fr_field(s->g_file), FR_TEXT_MAX))
        return;
    n = strlen((char *)t);
    if (n > 1 && t[n - 1] == '/')
        t[n - 1] = 0;
    if (!EasyRequestArgs(s->win, &es, NULL, &name) || !DeleteFile(t))
        return;

    name = FilePart(t);
    for (i = 0; i < s->count; i++)
        if (fr_compare(s->entries[i]->name, name) == 0)
        {
            s->count--;
            CopyMem(&s->entries[i + 1], &s->entries[i], (s->count - i) * sizeof(*s->entries));
            s->click = -1;
            fr_set_top(s, s->top);
            fr_show_entries(s);
            break;
        }
    fr_set_field(s, s->g_file, (CONST_STRPTR)"");
}

static void fr_restore(struct FRSession *s)
{
    fr_set_field(s, s->g_pattern, s->i_pattern);
    fr_set_field(s, s->g_file, s->i_file);
    fr_goto(s, s->i_drawer);
}

static BOOL fr_add_arg(struct LXAFileRequester *fr, CONST_STRPTR name)
{
    struct WBArg *a = &fr->fr_ArgList[fr->fr_NumArgs];

    a->wa_Name = asl_strdup(name);
    if (!a->wa_Name)
        return FALSE;
    a->wa_Lock = Lock(fr->fr_Drawer, SHARED_LOCK);
    fr->fr_NumArgs++;
    return TRUE;
}

/* the selected entries, and the File field if it is none of them; FALSE
 * without memory */
static BOOL fr_make_args(struct FRSession *s)
{
    struct LXAFileRequester *fr = s->fr;
    BOOL listed = !fr->fr_File[0];
    LONG i, n = 1;

    for (i = 0; i < s->count; i++)
        n += s->entries[i]->selected;
    fr->fr_ArgList = AllocVec(n * sizeof(struct WBArg), MEMF_PUBLIC | MEMF_CLEAR);
    if (!fr->fr_ArgList)
        return FALSE;
    for (i = 0; i < s->count; i++)
        if (s->entries[i]->selected)
        {
            if (!fr_add_arg(fr, s->entries[i]->name))
                return FALSE;
            if (fr_compare(s->entries[i]->name, fr->fr_File) == 0)
                listed = TRUE;
        }
    return listed || fr_add_arg(fr, fr->fr_File);
}

static void fr_finish(struct FRSession *s, BOOL ok)
{
    struct LXAFileRequester *fr = s->fr;

    s->done = TRUE;
    if (!ok)
        return;
    /* without memory for all of it the program must not go on with an old name */
    s->result = (!s->g_file || fr_set_text(&fr->fr_File, fr_field(s->g_file))) &&
                fr_set_text(&fr->fr_Drawer, fr_field(s->g_drawer)) &&
                (!s->g_pattern || fr_set_text(&fr->fr_Pattern, fr_field(s->g_pattern))) &&
                (!fr_multi(s) || fr_make_args(s));
    if (!s->result)
    {
        fr_free_args(fr);
        s->err = ERROR_NO_FREE_STORE;
    }
}

/* Return in the File field: a path is entered, a name ends the requester. */
static void fr_file_entered(struct FRSession *s)
{
    UBYTE *file = s->text2, *name;
    WORD n;

    fr_copy(file, fr_field(s->g_file));
    n = strlen((char *)file);
    name = FilePart(file);
    if (n == 0 || name == file)
    {
        fr_finish(s, TRUE);
        return;
    }
    fr_set_field(s, s->g_file, name);
    if (*name)
        *PathPart(file) = 0;
    else if (n > 1 && file[n - 1] == '/' && file[n - 2] != ':' && file[n - 2] != '/')
        file[n - 1] = 0;
    fr_copy(s->text, fr_field(s->g_drawer));
    if (AddPart(s->text, file, FR_TEXT_MAX))
        fr_goto(s, s->text);
    fr_activate(s);
}

static void fr_list_click(struct FRSession *s, WORD y, UWORD qualifier, ULONG secs, ULONG mics)
{
    LONG n = (y - s->l.list_y - 1) / s->l.line_h, i = s->top + n;
    struct FREntry *e;
    BOOL twice;

    if (s->lock || y <= s->l.list_y || n >= s->l.lines || i >= s->count)
        return;
    e = s->entries[i];
    if (e->kind != FRE_FILE)
    {
        fr_enter(s, e);
        return;
    }
    twice = i == s->click && DoubleClick(s->click_secs, s->click_mics, secs, mics);
    s->click = i;
    s->click_secs = secs;
    s->click_mics = mics;
    fr_select(s, i, fr_multi(s) && (qualifier & QUAL_SHIFT));
    if (twice && !fr_save_mode(s))
        fr_finish(s, TRUE);
}

static void fr_gadget_up(struct FRSession *s, struct Gadget *g, UWORD code)
{
    switch (g->GadgetID)
    {
        case FRG_OK:
            fr_finish(s, TRUE);
            break;
        case FRG_CANCEL:
            fr_finish(s, FALSE);
            break;
        case FRG_VOLUMES:
            fr_toggle_volumes(s);
            fr_activate(s);
            break;
        case FRG_PARENT:
            fr_parent(s);
            fr_activate(s);
            break;
        case FRG_PATTERN:
            fr_read(s);
            if (code != KEY_TAB_CODE)   /* Tab has gone to the next field already */
                ActivateGadget(s->g_drawer, s->win, NULL);
            break;
        case FRG_DRAWER:
            fr_read(s);
            if (code != KEY_TAB_CODE)
                fr_activate(s);
            break;
        case FRG_FILE:
            if (code == FR_CODE_REUSED)
                fr_activate(s);
            else if (code != KEY_TAB_CODE)
                fr_file_entered(s);
            break;
        case FRG_SCROLLER:
            fr_scroll_to(s, code);
            if (s->paging)          /* not after dragging, nor after an arrow */
                fr_activate(s);
            break;
    }
}

static void fr_menu_pick(struct FRSession *s, UWORD num)
{
    while (num != MENUNULL && !s->done)
    {
        struct MenuItem *item = ItemAddress(s->win->MenuStrip, num);

        switch (ITEMNUM(num))
        {
            case FR_MENU_LAST:    fr_step(s, FALSE, 0); break;
            case FR_MENU_NEXT:    fr_step(s, TRUE, 0); break;
            case FR_MENU_RESTORE: fr_restore(s); break;
            case FR_MENU_PARENT:  fr_parent(s); break;
            case FR_MENU_VOLUMES: fr_toggle_volumes(s); break;
            case FR_MENU_DELETE:  fr_delete(s); break;
            case FR_MENU_OK:      fr_finish(s, TRUE); break;
            case FR_MENU_CANCEL:  fr_finish(s, FALSE); break;
        }
        if (!item)
            break;
        num = item->NextSelect;
    }
}

static void fr_handle(struct FRSession *s, struct IntuiMessage *im)
{
    struct Gadget *g = (struct Gadget *)im->IAddress;

    switch (im->Class)
    {
        case IDCMP_CLOSEWINDOW:
            fr_finish(s, FALSE);
            break;

        case IDCMP_REFRESHWINDOW:
            GT_BeginRefresh(s->win);
            fr_draw_background(s);
            RefreshGList(s->glist, s->win, NULL, -1);
            fr_draw_list(s);
            fr_draw_led(s);
            GT_EndRefresh(s->win, TRUE);
            break;

        case IDCMP_NEWSIZE:
            fr_relayout(s);
            break;

        case IDCMP_GADGETDOWN:
            if (g->GadgetID == FRG_LIST)
                fr_list_click(s, im->MouseY, im->Qualifier, im->Seconds, im->Micros);
            else if (g->GadgetID == FRG_SCROLLER)
            {
                /* beside the knob the list has moved already, on it not yet */
                s->paging = im->MouseY < s->l.list_y + s->l.list_h - 2 * FR_ARROW_H && im->Code != s->top;
                fr_scroll_to(s, im->Code);
            }
            break;

        case IDCMP_MOUSEMOVE:
            if (g == s->g_scroller)
                fr_scroll_to(s, im->Code);
            break;

        case IDCMP_GADGETUP:
            fr_gadget_up(s, g, im->Code);
            break;

        case IDCMP_MOUSEBUTTONS:
            /* after a press in the list or beside all gadgets */
            if (im->Code == SELECTUP)
                fr_activate(s);
            break;

        case IDCMP_RAWKEY:
            /* no field has the keyboard */
            if (im->Code == KEY_UP || im->Code == KEY_DOWN)
            {
                fr_step(s, im->Code == KEY_DOWN, im->Qualifier);
                fr_activate(s);
            }
            break;

        case IDCMP_DISKINSERTED:
        case IDCMP_DISKREMOVED:
            if (s->volumes)
                fr_show_volumes(s);
            break;

        case IDCMP_MENUPICK:
            fr_menu_pick(s, im->Code);
            /* the menus have ended the field, also when nothing was chosen */
            if (!s->done)
                fr_activate(s);
            break;
    }
}

/* ---- the window ---------------------------------------------------------- */

/* A message of the program's window. */
static void fr_foreign_message(struct FRSession *s, struct IntuiMessage *im)
{
    struct LXAFileRequester *fr = s->fr;

    if (fr->fr_IntuiMsgFunc)
        CallHookPkt(fr->fr_IntuiMsgFunc, fr, im);
    else if (fr->fr_HookFunc && (fr->fr_Flags1 & FRF_INTUIFUNC))
        fr->fr_HookFunc(FRF_INTUIFUNC, im, fr);
}

static BOOL fr_open_font(struct FRFont *f, struct TextAttr *ta)
{
    f->ta = *ta;
    f->font = OpenFont(&f->ta);
    return f->font != NULL;
}

static BOOL fr_open_window(struct FRSession *s)
{
    struct LXAFileRequester *fr = s->fr;
    struct Screen *scr = s->scr;
    WORD left, top, w, h, minw, minh, zoom[4];
    ULONG idcmp = IDCMP_NEWSIZE | IDCMP_REFRESHWINDOW | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE |
                  IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_MENUPICK | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY |
                  IDCMP_DISKINSERTED | IDCMP_DISKREMOVED | IDCMP_ACTIVEWINDOW | IDCMP_INTUITICKS;

    /* the requester's box, at least the minimum size, moved onto the screen;
     * the size gadget sits in the bottom border */
    fr_min_size(s, scr->WBorTop + scr->Font->ta_YSize + 1, 10, &minw, &minh);
    w = fr->fr_Width > minw ? fr->fr_Width : minw;
    h = fr->fr_Height > minh ? fr->fr_Height : minh;
    if (w > scr->Width)
        w = scr->Width;
    if (h > scr->Height)
        h = scr->Height;
    left = fr->fr_LeftEdge + w > scr->Width ? scr->Width - w : fr->fr_LeftEdge;
    top = fr->fr_TopEdge + h > scr->Height ? scr->Height - h : fr->fr_TopEdge;
    zoom[0] = left = left > 0 ? left : 0;
    zoom[1] = top = top > 0 ? top : 0;
    zoom[2] = minw;
    zoom[3] = minh;

    s->shared_port = fr->fr_Window && !(fr->fr_Flags1 & FRF_PRIVATEIDCMP) && fr->fr_Window->UserPort;
    s->win = OpenWindowTags(NULL, WA_Left, left, WA_Top, top, WA_Width, w, WA_Height, h,
                            WA_MinWidth, minw, WA_MinHeight, minh, WA_MaxWidth, 1024, WA_MaxHeight, 1024,
                            WA_Title, (ULONG)(fr->fr_Title ? fr->fr_Title : (STRPTR)"Select File"),
                            WA_CustomScreen, (ULONG)scr, WA_Zoom, (ULONG)zoom,
                            WA_SizeGadget, TRUE, WA_SizeBBottom, TRUE, WA_DragBar, TRUE,
                            WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_SimpleRefresh, TRUE,
                            WA_Activate, TRUE, WA_NewLookMenus, TRUE,
                            WA_IDCMP, s->shared_port ? 0 : idcmp, TAG_END);
    if (!s->win)
        return FALSE;
    if (s->shared_port)
    {
        s->win->UserPort = fr->fr_Window->UserPort;
        ModifyIDCMP(s->win, idcmp);
    }

    s->menu = CreateMenus(g_fr_newmenu, TAG_END);
    if (s->menu &&
        LayoutMenus(s->menu, s->vi, GTMN_NewLookMenus, TRUE, TAG_END))
        SetMenuStrip(s->win, s->menu);
    if (fr->fr_SleepWindow && fr->fr_Window)
    {
        InitRequester(&s->sleep_req);
        if (Request(&s->sleep_req, fr->fr_Window))
        {
            s->sleeping = TRUE;
            SetWindowPointer(fr->fr_Window, WA_BusyPointer, TRUE, TAG_END);
        }
    }
    return TRUE;
}

static void fr_close_window(struct FRSession *s)
{
    struct LXAFileRequester *fr = s->fr;

    if (s->sleeping)
    {
        EndRequest(&s->sleep_req, fr->fr_Window);
        SetWindowPointer(fr->fr_Window, TAG_END);
    }
    if (s->menu)
    {
        ClearMenuStrip(s->win);
        FreeMenus(s->menu);
    }
    if (s->shared_port)
    {
        struct Node *n, *succ;

        /* the program's port keeps none of the requester's messages */
        Forbid();
        for (n = s->win->UserPort->mp_MsgList.lh_Head; (succ = n->ln_Succ) != NULL; n = succ)
            if (((struct IntuiMessage *)n)->IDCMPWindow == s->win)
            {
                Remove(n);
                ReplyMsg((struct Message *)n);
            }
        s->win->UserPort = NULL;
        ModifyIDCMP(s->win, 0);
        Permit();
    }
    CloseWindow(s->win);
    FreeGadgets(s->glist);
}

static void fr_loop(struct FRSession *s)
{
    struct LXAFileRequester *fr = s->fr;
    struct MsgPort *port = s->win->UserPort, *parent = NULL;
    struct IntuiMessage *im;
    ULONG mask = 1UL << port->mp_SigBit;

    if (s->sigbit >= 0)
        mask |= 1UL << s->sigbit;
    /* the program's messages also arrive when the requester has a port of
     * its own, if there is a function for them */
    if (fr->fr_Window && !s->shared_port && fr->fr_Window->UserPort &&
        (fr->fr_IntuiMsgFunc || (fr->fr_HookFunc && (fr->fr_Flags1 & FRF_INTUIFUNC))))
    {
        parent = fr->fr_Window->UserPort;
        mask |= 1UL << parent->mp_SigBit;
    }

    while (!s->done)
    {
        if (s->lock)
            fr_read_some(s);
        else
            Wait(mask);
        fr_run_commands(s);
        while (!s->done && (im = GT_GetIMsg(port)) != NULL)
        {
            if (im->IDCMPWindow == s->win)
            {
                struct IntuiMessage copy = *im;

                GT_ReplyIMsg(im);
                fr_handle(s, &copy);
            }
            else
            {
                fr_foreign_message(s, im);
                GT_ReplyIMsg(im);
            }
        }
        while (parent && !s->done && (im = (struct IntuiMessage *)GetMsg(parent)) != NULL)
        {
            fr_foreign_message(s, im);
            ReplyMsg((struct Message *)im);
        }
    }
}

BOOL fr_request(struct LXAFileRequester *fr)
{
    struct TextAttr topaz = { (STRPTR)"topaz.font", 8, FS_NORMAL, FPF_ROMFONT };
    struct FRSession *s;
    struct Screen *scr = NULL;
    BOOL result = FALSE;
    LONG err = ERROR_NO_FREE_STORE;

    fr_free_args(fr);
    s = (struct FRSession *)AllocVec(sizeof(*s), MEMF_PUBLIC | MEMF_CLEAR);
    if (!s)
    {
        SetIoErr(err);
        return FALSE;
    }
    s->fr = fr;
    s->task = FindTask(NULL);
    s->sigbit = AllocSignal(-1);
    s->edit_hook.h_Entry = (ULONG (*)())fr_edit_hook;
    s->edit_hook.h_Data = s;
    fr_copy(s->i_file, fr->fr_File);
    fr_copy(s->i_drawer, fr->fr_Drawer);
    fr_copy(s->i_pattern, fr->fr_Pattern);

    /* the screen: ASLFR_Screen, else the public screen, else the parent
     * window's, else the default public screen */
    if (fr->fr_Screen)
        scr = fr->fr_Screen;
    else if (fr->fr_PubScreenName && (scr = LockPubScreen(fr->fr_PubScreenName)) != NULL)
        s->pub_locked = TRUE;
    else if (fr->fr_Window)
        scr = fr->fr_Window->WScreen;
    if (!scr && (scr = LockPubScreen(NULL)) != NULL)
        s->pub_locked = TRUE;
    s->scr = scr;

    s->anchor = AllocVec(sizeof(*s->anchor), MEMF_PUBLIC | MEMF_CLEAR);
    s->locale = OpenLocale(NULL);
    if (scr && s->anchor && s->locale &&
        fr_open_font(&s->topaz, &topaz) && fr_open_font(&s->font, fr->fr_TextAttr ? fr->fr_TextAttr : scr->Font) &&
        (s->vi = GetVisualInfoA(scr, NULL)) != NULL && (s->dri = GetScreenDrawInfo(scr)) != NULL &&
        fr_open_window(s))
    {
        struct Locale *own = s->locale;

        if (fr->fr_Locale)
            s->locale = fr->fr_Locale;
        s->anchor->ap_Base = s->anchor->ap_Current = &s->chain;
        s->click = -1;
        if (fr_create_gadgets(s))
        {
            fr_show_gadgets(s);
            fr_activate(s);
            fr_read(s);
            fr_loop(s);
            err = s->err;
            result = s->result;
            fr->fr_LeftEdge = s->win->LeftEdge;
            fr->fr_TopEdge = s->win->TopEdge;
            fr->fr_Width = s->win->Width;
            fr->fr_Height = s->win->Height;
        }
        if (s->lock)
            UnLock(s->lock);
        FreeVec(s->match);
        fr_close_window(s);
        s->locale = own;
    }

    if (s->pool)
        DeletePool(s->pool);
    FreeVec(s->entries);
    if (s->dri)
        FreeScreenDrawInfo(scr, s->dri);
    if (s->vi)
        FreeVisualInfo(s->vi);
    if (s->font.font)
        CloseFont(s->font.font);
    if (s->topaz.font)
        CloseFont(s->topaz.font);
    CloseLocale(s->locale);
    FreeVec(s->anchor);
    if (s->pub_locked)
        UnlockPubScreen(NULL, scr);
    if (s->sigbit >= 0)
        FreeSignal(s->sigbit);
    FreeVec(s);
    SetIoErr(err);
    return result;
}
