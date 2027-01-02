/*
 * lxa gadtools.library implementation
 *
 * Provides the GadTools API for creating standard AmigaOS 2.0+ gadgets.
 * This is a stub implementation that provides basic functionality.
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <exec/initializers.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>

#include <dos/dos.h>
#include <dos/dosextens.h>

#include <graphics/gfx.h>
#include <graphics/gfxmacros.h>
#include <graphics/rastport.h>
#include <clib/graphics_protos.h>
#include <inline/graphics.h>

#include <libraries/gadtools.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <intuition/screens.h>
#include <clib/intuition_protos.h>
#include <inline/intuition.h>
#include <utility/tagitem.h>
#include <clib/utility_protos.h>
#include <inline/utility.h>

#include "util.h"
#include "lxa_images.h"
#include "lxa_look.h"
#include <intuition/imageclass.h>
#include <intuition/sghooks.h>
#include <intuition/classusr.h>

#define VERSION    40
#define REVISION   4
#define EXLIBNAME  "gadtools"
#define EXLIBVER   " 40.4 (24.5.93)\r\n"

char __aligned _g_gadtools_ExLibName [] = EXLIBNAME ".library";
char __aligned _g_gadtools_ExLibID   [] = EXLIBNAME EXLIBVER;
char __aligned _g_gadtools_Copyright [] = "(C)opyright 2025 by G. Bartsch. Licensed under the MIT License.";

char __aligned _g_gadtools_VERSTRING [] = "\0$VER: " EXLIBNAME EXLIBVER;

extern struct ExecBase *SysBase;
#define LXA_RTG_M68K
#include "lxa_rtg.h"
extern struct GfxBase  *GfxBase;
extern struct UtilityBase *UtilityBase;
extern struct IntuitionBase *IntuitionBase;

/* GadToolsBase structure */
struct GadToolsBase {
    struct Library lib;
    BPTR           SegList;
};

/* VisualInfo structure - opaque handle for screen visual information */
struct VisualInfo {
    struct Screen *vi_Screen;
    struct DrawInfo *vi_DrawInfo;
};

/* GadgetType bit AmigaOS 3.1 GadTools sets on every gadget it creates
 * (including the context gadget, which has no class bits at all). */
#define LXA_GTYP_GADTOOLS 0x0100

enum gt_kind
{
    GT_KIND_UNKNOWN = 0,
    GT_KIND_BUTTON,
    GT_KIND_STRING,
    GT_KIND_INTEGER,
    GT_KIND_CHECKBOX,
    GT_KIND_SLIDER,
    GT_KIND_CYCLE,
    GT_KIND_MX,
    GT_KIND_SCROLLER,
    GT_KIND_LISTVIEW,
    GT_KIND_PALETTE,
    GT_KIND_TEXT,
    GT_KIND_NUMBER,
    GT_KIND_GENERIC
};

/*
 * A GadTools kind is a group of Intuition gadgets, exactly as AmigaOS 3.1
 * builds it (tests/probes/gadtools/gadgets_*.c): e.g. a slider is a prop
 * gadget followed by a frame gadget carrying the label, a listview is the
 * list area, a scroller (prop + two arrow buttons + frame) and the frame
 * with the label.  CreateGadget() returns the last gadget of the group.
 * All members share one GTGadgetData; `main` is the gadget whose state
 * GadTools keeps (prop, string, list area, ...).
 */
struct GTGadgetData
{
    ULONG kind;
    LONG value;
    LONG min;
    LONG max;
    APTR aux;
    struct IntuiText *level_text;   /* slider level (private) */
    STRPTR level_buffer;
    STRPTR format;
    ULONG max_level_len;
    ULONG max_pixel_len;
    UWORD level_place;
    UBYTE justification;
    LONG (*disp_func)(struct Gadget *, LONG);
    LONG underline_pos;     /* label character to underline (-1 if none) */
    ULONG magic;            /* GT_DATA_MAGIC */
    struct VisualInfo *vi;
    struct TextFont *font;  /* ng_TextAttr, opened at creation */
    WORD ng_left, ng_top;   /* the NewGadget box (window coordinates) */
    WORD box_w, box_h;
    STRPTR label;           /* BUTTON_KIND label (drawn by the button) */
    WORD label_x, label_y;  /* BUTTON_KIND label position in the box */
    BOOL label_in;
    WORD mx_step;           /* from one MX button to the next */
    WORD arrows;            /* GTSC_Arrows / listview arrow height */
    BOOL vertical;
    WORD lv_top;
    BOOL lv_showsel;
    BOOL lv_readonly;
    WORD lv_scroll_w;
    WORD lv_ih;          /* LISTVIEW line height: font + LAYOUTA_Spacing, or GTLV_ItemHeight */
    WORD level_w;           /* the slider's level is placed as if it were that wide */
    UWORD pal_offset;
    const UBYTE *pal_table;     /* GTPA_ColorTable: the pens, instead of the offset */
    WORD pal_cols, pal_rows;
    WORD pal_pw, pal_ph;        /* from one colour box to the next */
    WORD pal_index;             /* the chosen box, -1: not one of these colours */
    BOOL pal_indicator;         /* GTPA_IndicatorWidth/Height: always marked */
    BOOL pal_mark;              /* marked for now */
    BOOL border;            /* GTTX_Border / GTNM_Border */
    BOOL clipped;           /* only the characters that fit are drawn */
    UBYTE front_pen, back_pen;  /* GTTX_FrontPen, GTTX_BackPen: */
    UBYTE text_mode;        /* ... JAM2 when it is given */
    WORD text_x, text_w;    /* where the text or level was drawn, for the next one */
    /* the group */
    struct Gadget *main;
    struct Gadget *pub;         /* returned by CreateGadget() */
    struct Gadget *label_gad;   /* carries the label IntuiText */
    struct Gadget *arrow_dec, *arrow_inc;
    struct Gadget *lv_prop;
    struct Gadget *lv_string;
    struct Gadget **items;      /* MX buttons */
    WORD nitems;
    WORD refs;
    ULONG drawn_pass;
    /* what the user does, by the messages (gt_translate_imsg()) */
    struct Gadget *held;        /* the button is down on this arrow or list area */
    WORD held_ticks;            /* since then */
    BOOL tell_down, tell_up;    /* SLIDER, SCROLLER: GA_Immediate, GA_RelVerify */
    LONG told;                  /* the level that the program knows */
};

/* What of a group is drawn.  Intuition draws the gadgets themselves, wherever it draws
 * gadgets; the lines of a listview, a slider's level and the text of TEXT_KIND and
 * NUMBER_KIND are drawn by GadTools alone, from GT_RefreshWindow(), GT_BeginRefresh()
 * and when they change (AmigaOS 3.1, probe gadtools/generictext) */
#define GT_DRAW_ALL     0       /* the gadgets */
#define GT_DRAW_LINES   1       /* what GadTools draws */
#define GT_DRAW_SCROLL  2       /* that, if there is any, changed, and the knob */

#define GT_DATA_MAGIC 0x47544433UL   /* "GTD3" */

/* member roles */
#define GT_ROLE_CONTEXT    1
#define GT_ROLE_MAIN       2
#define GT_ROLE_FRAME      3    /* frame / label gadget (no class bits) */
#define GT_ROLE_ARROW_DEC  4
#define GT_ROLE_ARROW_INC  5
#define GT_ROLE_LVPROP     6
#define GT_ROLE_LVFRAME    7    /* listview scroller frame */
#define GT_ROLE_MXITEM     8
#define GT_ROLE_CONTAINER  9    /* MX container */

/* Every gadget GadTools allocates: an ExtGadget plus private fields. */
struct GTGad
{
    struct ExtGadget eg;
    ULONG magic;                /* GT_GAD_MAGIC */
    struct GTGadgetData *data;
    UWORD role;
    WORD index;                 /* MX button number */
    APTR render_img;            /* images we allocated */
    APTR select_img;
    BOOL boopsi_imgs;           /* render/select are BOOPSI objects */
    struct Gadget *ctx_last;    /* context gadget: last gadget appended */
    /* what GadTools allocated (the application may replace the fields,
     * e.g. GadgetText or SpecialInfo of a GENERIC_KIND gadget) */
    struct IntuiText *own_text;
    APTR own_special;
    UWORD own_special_type;     /* GTYP_STRGADGET / GTYP_PROPGADGET / 0 */
};

#define GT_GAD_MAGIC 0x47544741UL    /* "GTGA" */

BOOL _gadtools_IsCheckbox(register struct Gadget *gad __asm("a0"));
LONG _gadtools_PropLevel(register struct Gadget *gad __asm("a0"));
VOID _gadtools_SnapSlider(register struct Gadget *gad __asm("a0"));
static void gt_slider_update_prop(struct GTGadgetData *data, struct PropInfo *pi);
BOOL _gadtools_GetCheckboxState(register struct Gadget *gad __asm("a0"));
VOID _gadtools_SetCheckboxState(register struct Gadget *gad __asm("a0"),
                                register BOOL checked __asm("d0"));
BOOL _gadtools_IsCycle(register struct Gadget *gad __asm("a0"));
UWORD _gadtools_GetCycleState(register struct Gadget *gad __asm("a0"));
VOID _gadtools_SetCycleState(register struct Gadget *gad __asm("a0"),
                             register UWORD active __asm("d0"));
UWORD _gadtools_AdvanceCycleState(register struct Gadget *gad __asm("a0"));
STRPTR _gadtools_GetCycleLabel(register struct Gadget *gad __asm("a0"));

struct gt_format_state
{
    STRPTR cursor;
    ULONG remaining;
};

static struct GTGad *gt_gad(struct Gadget *gad)
{
    struct GTGad *g = (struct GTGad *)gad;

    if (!gad || !(gad->GadgetType & LXA_GTYP_GADTOOLS) || (gad->GadgetType & GTYP_SYSGADGET))
        return NULL;
    if ((gad->GadgetType & GTYP_GTYPEMASK) == GTYP_CUSTOMGADGET)
        return NULL;
    if (g->magic != GT_GAD_MAGIC)
        return NULL;
    return g;
}

/* The context gadget is a plain gadget of type GTYP_GADTOOLS (0x0100, no
 * gadget class bits), zero size, GFLG_GADGHNONE and SpecialInfo NULL -
 * exactly as AmigaOS 3.1 GadTools creates it. */
static BOOL gt_is_context_gadget(struct Gadget *gad)
{
    struct GTGad *g = gt_gad(gad);

    return g && g->role == GT_ROLE_CONTEXT;
}

/*
 * Library init/open/close/expunge
 */

struct GadToolsBase * __g_lxa_gadtools_InitLib ( register struct GadToolsBase *gtb    __asm("d0"),
                                                 register BPTR                seglist __asm("a0"),
                                                 register struct ExecBase    *sysb    __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_gadtools: InitLib() called\n");
    gtb->SegList = seglist;
    return gtb;
}

BPTR __g_lxa_gadtools_ExpungeLib ( register struct GadToolsBase *gtb __asm("a6") )
{
    return 0;
}

struct GadToolsBase * __g_lxa_gadtools_OpenLib ( register struct GadToolsBase *gtb __asm("a6") )
{
    DPRINTF (LOG_DEBUG, "_gadtools: OpenLib() called, gtb=0x%08lx\n", (ULONG)gtb);
    gtb->lib.lib_OpenCnt++;
    gtb->lib.lib_Flags &= ~LIBF_DELEXP;
    return gtb;
}

BPTR __g_lxa_gadtools_CloseLib ( register struct GadToolsBase *gtb __asm("a6") )
{
    DPRINTF (LOG_DEBUG, "_gadtools: CloseLib() called, gtb=0x%08lx\n", (ULONG)gtb);
    gtb->lib.lib_OpenCnt--;
    return 0;
}

ULONG __g_lxa_gadtools_ExtFuncLib ( void )
{
    PRIVATE_FUNCTION_ERROR("_gadtools", "ExtFuncLib");
    return 0;
}

/*
 * Gadget Functions
 */

#define GT_INTERWIDTH   4  /* Horizontal space between gadget and text label */
#define GT_FONT_HEIGHT  8  /* topaz 8 height */
#define GT_FONT_BASELINE 6 /* topaz 8 baseline */

/* Helper: compute length of a string (we cannot use strlen in ROM code) */
static WORD gt_strlen(CONST_STRPTR s)
{
    WORD len = 0;
    if (!s) return 0;
    while (*s++) len++;
    return len;
}

static struct GTGadgetData *gt_alloc_data(ULONG kind)
{
    struct GTGadgetData *data;

    data = (struct GTGadgetData *)AllocMem(sizeof(struct GTGadgetData), MEMF_CLEAR | MEMF_PUBLIC);
    if (data)
    {
        data->kind = kind;
        data->magic = GT_DATA_MAGIC;
        data->underline_pos = -1;
    }

    return data;
}

static struct IClass *g_gt_palette_class;

struct GTPaletteInst
{
    ULONG magic;
    struct GTGadgetData *data;
    APTR img;
};

static struct GTGadgetData *gt_get_data(struct Gadget *gad)
{
    struct GTGad *g = gt_gad(gad);

    if (g)
        return (g->data && g->data->magic == GT_DATA_MAGIC) ? g->data : NULL;
    /* the palette is a BOOPSI gadget of GadTools' private class */
    if (gad && g_gt_palette_class && (gad->GadgetType & LXA_GTYP_GADTOOLS) &&
        (gad->GadgetType & GTYP_GTYPEMASK) == GTYP_CUSTOMGADGET &&
        OCLASS(gad) == g_gt_palette_class)
    {
        struct GTPaletteInst *pi = (struct GTPaletteInst *)INST_DATA(g_gt_palette_class, gad);
        if (pi->magic == GT_DATA_MAGIC && pi->data && pi->data->magic == GT_DATA_MAGIC)
            return pi->data;
    }
    return NULL;
}

/* the gadget whose state GadTools keeps (prop, string, list area...) */
static struct Gadget *gt_main(struct Gadget *gad)
{
    struct GTGadgetData *data = gt_get_data(gad);
    return (data && data->main) ? data->main : gad;
}

static WORD gt_font_ysize(struct TextFont *font);

/* TRUE for the gadgets GadTools draws and handles itself (Intuition asks).  What
 * a program made of a GENERIC_KIND one is a gadget like any other (AmigaOS 3.1,
 * probe gadtools/generic), and so is one that is drawn from its images, with every kind
 * of highlighting (gt_draw_image(); probe gadtools/gadpress) */
BOOL _gadtools_IsGadTools(register struct Gadget *gad __asm("a0"))
{
    struct GTGad *g = gt_gad(gad);

    if (!g)     /* the palette (a BOOPSI gadget) */
        return gt_get_data(gad) != NULL;
    return g->role != GT_ROLE_CONTEXT && g->data &&
           !(1UL << g->data->kind & (1UL << GT_KIND_GENERIC | 1UL << GT_KIND_BUTTON | 1UL << GT_KIND_CHECKBOX |
                                     1UL << GT_KIND_CYCLE));
}

/*
 * How a task draws, in a record on its stack: RefreshGList() brackets a whole list with
 * one (data NULL), so that a GadTools group (several Intuition gadgets) is drawn once
 * per pass, and gt_redraw_in() says with one what of a group needs drawing.  They count
 * for that task only: while it waits for the layer another one draws the same gadgets,
 * above all input.device's task that repairs the window, and nobody else knows what is
 * missing there (probes gadtools/dragupdate, twotasks).
 */
static struct LxaGtDraw *g_gt_draws;
static ULONG g_gt_pass;

static __attribute__((noinline)) void gt_draw_begin(struct LxaGtDraw *d, const void *data, ULONG what)
{
    d->task = FindTask(NULL);
    d->data = data;
    d->what = what;
    Forbid();
    d->next = g_gt_draws;
    g_gt_draws = d;
    Permit();
}

VOID _gadtools_DrawEnd(register struct LxaGtDraw *d __asm("a0"))
{
    struct LxaGtDraw **p;

    Forbid();
    for (p = &g_gt_draws; *p && *p != d; p = &(*p)->next)
        ;
    if (*p)
        *p = d->next;
    Permit();
}

VOID _gadtools_PassBegin(register struct LxaGtDraw *d __asm("a0"))
{
    ULONG pass;

    Forbid();
    pass = ++g_gt_pass;
    Permit();
    gt_draw_begin(d, NULL, pass);
}

/* this task's pass (data NULL) or part of the group, or 0 */
static __attribute__((noinline)) ULONG gt_drawing(const void *data)
{
    struct Task *me = FindTask(NULL);
    struct LxaGtDraw *d;
    ULONG what;

    Forbid();
    for (d = g_gt_draws; d && (d->task != me || d->data != data); d = d->next)
        ;
    what = d ? d->what : 0;
    Permit();
    return what;
}

static void gt_update_mx_flags(struct GTGadgetData *data)
{
    WORD i;

    for (i = 0; i < data->nitems; i++)
    {
        if (i == data->value)
            data->items[i]->Flags |= GFLG_SELECTED;
        else
            data->items[i]->Flags &= ~GFLG_SELECTED;
    }
}

static LONG gt_list_count(struct List *list)
{
    struct Node *n;
    LONG k = 0;

    if (!list || list == (struct List *)~0)
        return 0;
    for (n = list->lh_Head; n->ln_Succ; n = n->ln_Succ)
        k++;
    return k;
}

static void gt_scroller_values(LONG top, LONG total, LONG visible, UWORD *pot, UWORD *body);

/* LISTVIEW line height (tests/probes/gadtools/lvspacing) */
static WORD gt_lv_item_height(struct GTGadgetData *data)
{
    return data->lv_ih > 0 ? data->lv_ih : gt_font_ysize(data->font);
}

static WORD gt_lv_visible(struct GTGadgetData *data)
{
    WORD ih = gt_lv_item_height(data);
    return data->main ? (WORD)(data->main->Height / ih) : 0;
}

static void gt_lv_update_prop(struct GTGadgetData *data)
{
    struct PropInfo *pi;

    if (!data->lv_prop || !(pi = (struct PropInfo *)data->lv_prop->SpecialInfo))
        return;
    gt_scroller_values(data->lv_top, gt_list_count((struct List *)data->aux), gt_lv_visible(data),
                       &pi->VertPot, &pi->VertBody);
}

static void gt_lv_clamp_top(struct GTGadgetData *data)
{
    LONG max = gt_list_count((struct List *)data->aux) - gt_lv_visible(data);

    if (data->lv_top > max)
        data->lv_top = (WORD)max;
    if (data->lv_top < 0)
        data->lv_top = 0;
}

/* GTLV_MakeVisible: minimal scrolling that brings the item into view
 * (autodoc; AmigaOS 3.1 shows asl's selected mode on the last line) */
static void gt_lv_make_visible(struct GTGadgetData *data, LONG item)
{
    LONG vis = gt_lv_visible(data);

    if (item < 0)
        return;
    if (item < data->lv_top)
        data->lv_top = (WORD)item;
    else if (vis > 0 && item >= data->lv_top + vis)
        data->lv_top = (WORD)(item - vis + 1);
}

static void gt_scroller_update_prop(struct GTGadgetData *data)
{
    struct PropInfo *pi = data->main ? (struct PropInfo *)data->main->SpecialInfo : NULL;
    UWORD pot, body;

    if (!pi)
        return;
    gt_scroller_values(data->value, data->max, data->min, &pot, &body);
    if (pi->Flags & FREEVERT)
    {
        pi->VertPot = pot;
        pi->VertBody = body;
    }
    else
    {
        pi->HorizPot = pot;
        pi->HorizBody = body;
    }
}

/*
 * PALETTE_KIND (AmigaOS 3.1, probes gadtools/palgrid, pallook)
 */
static LONG gt_palette_pen(struct GTGadgetData *data, WORD i)
{
    return data->pal_table ? data->pal_table[i] : data->pal_offset + i;
}

/* the box of the chosen pen */
static void gt_palette_find(struct GTGadgetData *data)
{
    WORD i, n = data->pal_cols * data->pal_rows;

    data->pal_index = -1;
    for (i = 0; i < n; i++)
        if (gt_palette_pen(data, i) == data->value)
        {
            data->pal_index = i;
            break;
        }
}

/* GTPA_Color: one behind the last colour is the last one, one that is not in
 * the table the first one */
static void gt_palette_choose(struct GTGadgetData *data, LONG pen)
{
    WORD last = data->pal_cols * data->pal_rows - 1;

    data->value = pen;
    if (!data->pal_table && pen > data->pal_offset + last)
        data->value = data->pal_offset + last;
    gt_palette_find(data);
    if (data->pal_table && data->pal_index < 0)
    {
        data->pal_index = 0;
        data->value = data->pal_table[0];
    }
}

/* the grid that has all n colours, no empty place, and boxes the most like a
 * square on the screen.  A box takes at least 7 x 4 pixels with its gap: when
 * no grid has room for all, there are fewer colours. */
static void gt_palette_grid(struct GTGadgetData *data, LONG n)
{
    struct DrawInfo *dri = data->vi ? data->vi->vi_DrawInfo : NULL;
    LONG square = dri && dri->dri_Resolution.X ? ((LONG)dri->dri_Resolution.Y << 8) / dri->dri_Resolution.X : 256;
    LONG best = -1;
    WORD cols, pw, ph;

    data->pal_cols = data->pal_rows = data->pal_pw = data->pal_ph = 1;
    if (n > 256)
        n = 256;
    for (; n > 0 && best < 0; n--)
        for (cols = n; cols > 0; cols--)
        {
            LONG d;

            if (n % cols)
                continue;
            pw = (data->box_w - 5) / cols;
            ph = (data->box_h - 3) / (n / cols);
            if (pw < 7 || ph < 4)
                continue;
            d = ((LONG)(pw - 3) << 8) / (ph - 1) - square;
            if (d < 0)
                d = -d;
            if (best < 0 || d < best)
            {
                best = d;
                data->pal_cols = cols;
                data->pal_rows = n / cols;
                data->pal_pw = pw;
                data->pal_ph = ph;
            }
        }
    data->box_w = data->pal_cols * data->pal_pw + 5;
    data->box_h = data->pal_rows * data->pal_ph + 3;
}

/* while the button is held the chosen colour is marked, indicator or not */
VOID _gadtools_MarkPalette(register struct Gadget *gad __asm("a0"), register LONG on __asm("d0"))
{
    struct GTGadgetData *data = gt_get_data(gad);

    if (data)
        data->pal_mark = on != 0;
}

BOOL _gadtools_IsPalette(register struct Gadget *gad __asm("a0"))
{
    struct GTGadgetData *data = gt_get_data(gad);

    return data && gad == data->main && data->kind == GT_KIND_PALETTE;
}

/*
 * Click on an MX or palette gadget (relative to the gadget).  Updates the
 * GadTools state; returns the IntuiMessage code, or -1 when the click selects
 * nothing.  Arrows and listviews: gt_translate_imsg().
 */
LONG _gadtools_HandleClick(register struct Gadget *gad __asm("a0"),
                           register LONG relx __asm("d0"),
                           register LONG rely __asm("d1"))
{
    struct GTGadgetData *data = gt_get_data(gad);
    struct GTGad *g = gt_gad(gad);

    if (!data)
        return -1;
    relx = (LONG)(WORD)relx;
    rely = (LONG)(WORD)rely;

    if (g && g->role == GT_ROLE_MXITEM)
    {
        data->value = g->index;
        gt_update_mx_flags(data);
        return g->index;
    }
    if (gad != data->main)
        return -1;

    switch (data->kind)
    {
        case GT_KIND_PALETTE:
        {
            WORD c = (WORD)((relx - 3) / data->pal_pw), r = (WORD)((rely - 3) / data->pal_ph);

            if (c < 0) c = 0;
            if (c >= data->pal_cols) c = data->pal_cols - 1;
            if (r < 0) r = 0;
            if (r >= data->pal_rows) r = data->pal_rows - 1;
            data->pal_index = r * data->pal_cols + c;
            data->value = gt_palette_pen(data, data->pal_index);
            return data->value;
        }
        default:
            return -1;
    }
}

/* the level the knob of a slider, scroller or listview stands at, 0 for other
 * gadgets.  A vertical slider's level grows upwards. */
LONG _gadtools_PropLevel(register struct Gadget *gad __asm("a0"))
{
    struct GTGadgetData *data = gt_get_data(gad);
    struct PropInfo *pi;
    ULONG pot;
    LONG range;

    if (!data || (gad->GadgetType & GTYP_GTYPEMASK) != GTYP_PROPGADGET || !(pi = (struct PropInfo *)gad->SpecialInfo))
        return 0;
    pot = (pi->Flags & FREEVERT) ? pi->VertPot : pi->HorizPot;
    if (data->kind == GT_KIND_SLIDER)
    {
        range = data->max - data->min;
        if (pi->Flags & FREEVERT)
            pot = MAXPOT - pot;
        return data->min + (range > 0 ? (LONG)((pot * (ULONG)range + MAXPOT / 2) / MAXPOT) : 0);
    }
    if (data->kind == GT_KIND_SCROLLER)                 /* Total - Visible */
        range = data->max - data->min;
    else if (data->kind == GT_KIND_LISTVIEW)
        range = gt_list_count((struct List *)data->aux) - gt_lv_visible(data);
    else
        return 0;
    return range > 0 ? (LONG)((pot * (ULONG)range + MAXPOT / 2) >> 16) : 0;
}

/* the knob of a slider that is let go stands where its level is, a scroller's
 * where it was left (AmigaOS 3.1, probe gadtools/propdrag) */
VOID _gadtools_SnapSlider(register struct Gadget *gad __asm("a0"))
{
    struct GTGadgetData *data = gt_get_data(gad);

    if (!data || data->kind != GT_KIND_SLIDER || gad != data->main || !gad->SpecialInfo)
        return;
    data->value = _gadtools_PropLevel(gad);
    gt_slider_update_prop(data, (struct PropInfo *)gad->SpecialInfo);
}

BOOL _gadtools_IsCheckbox(register struct Gadget *gad __asm("a0"))
{
    struct GTGadgetData *data = gt_get_data(gad);

    return (data && data->kind == GT_KIND_CHECKBOX) ? TRUE : FALSE;
}

BOOL _gadtools_GetCheckboxState(register struct Gadget *gad __asm("a0"))
{
    struct GTGadgetData *data = gt_get_data(gad);

    if (!data || data->kind != GT_KIND_CHECKBOX)
        return FALSE;

    return data->value ? TRUE : FALSE;
}

VOID _gadtools_SetCheckboxState(register struct Gadget *gad __asm("a0"),
                                register BOOL checked __asm("d0"))
{
    struct GTGadgetData *data = gt_get_data(gad);

    if (!data || data->kind != GT_KIND_CHECKBOX)
        return;

    data->value = checked ? TRUE : FALSE;
    if (checked)
        gad->Flags |= GFLG_SELECTED;
    else
        gad->Flags &= ~GFLG_SELECTED;
}

static UWORD gt_cycle_label_count(struct GTGadgetData *data)
{
    STRPTR *labels;
    UWORD count = 0;

    if (!data || data->kind != GT_KIND_CYCLE || !data->aux)
        return 0;

    labels = (STRPTR *)data->aux;
    while (labels[count])
        count++;

    return count;
}

static UWORD gt_cycle_max_label_len(struct GTGadgetData *data)
{
    STRPTR *labels;
    UWORD count;
    UWORD i;
    UWORD max_len = 0;

    if (!data || data->kind != GT_KIND_CYCLE || !data->aux)
        return 0;

    labels = (STRPTR *)data->aux;
    count = gt_cycle_label_count(data);
    for (i = 0; i < count; i++)
    {
        UWORD len = gt_strlen(labels[i]);

        if (len > max_len)
            max_len = len;
    }

    return max_len;
}

static VOID gt_update_cycle_label_display(struct GTGadgetData *data)
{
    STRPTR *labels;
    UWORD count;
    UWORD active;
    STRPTR label;
    UWORD i;

    if (!data || data->kind != GT_KIND_CYCLE || !data->level_buffer)
        return;

    if (!data->aux)
    {
        data->level_buffer[0] = '\0';
        return;
    }

    labels = (STRPTR *)data->aux;
    count = gt_cycle_label_count(data);
    if (count == 0)
    {
        data->level_buffer[0] = '\0';
        return;
    }

    if (data->value < 0)
        active = 0;
    else if ((ULONG)data->value >= count)
        active = count - 1;
    else
        active = (UWORD)data->value;

    label = labels[active];
    if (!label)
    {
        data->level_buffer[0] = '\0';
        return;
    }

    for (i = 0; label[i] != '\0' && i < data->max_level_len; i++)
        data->level_buffer[i] = label[i];
    data->level_buffer[i] = '\0';
}

BOOL _gadtools_IsCycle(register struct Gadget *gad __asm("a0"))
{
    struct GTGadgetData *data = gt_get_data(gad);

    return (data && data->kind == GT_KIND_CYCLE) ? TRUE : FALSE;
}

UWORD _gadtools_GetCycleState(register struct Gadget *gad __asm("a0"))
{
    struct GTGadgetData *data = gt_get_data(gad);
    UWORD count;

    if (!data || data->kind != GT_KIND_CYCLE)
        return 0;

    count = gt_cycle_label_count(data);
    if (count == 0)
        return 0;

    if (data->value < 0)
        return 0;

    if ((ULONG)data->value >= count)
        return count - 1;

    return (UWORD)data->value;
}

VOID _gadtools_SetCycleState(register struct Gadget *gad __asm("a0"),
                             register UWORD active __asm("d0"))
{
    struct GTGadgetData *data = gt_get_data(gad);
    UWORD count;

    if (!data || data->kind != GT_KIND_CYCLE)
        return;

    count = gt_cycle_label_count(data);
    if (count == 0)
    {
        data->value = 0;
        return;
    }

    if (active >= count)
        active = count - 1;

    data->value = (LONG)active;
    gt_update_cycle_label_display(data);
}

UWORD _gadtools_AdvanceCycleState(register struct Gadget *gad __asm("a0"))
{
    struct GTGadgetData *data = gt_get_data(gad);
    UWORD count;
    UWORD active;

    if (!data || data->kind != GT_KIND_CYCLE)
        return 0;

    count = gt_cycle_label_count(data);
    if (count == 0)
    {
        data->value = 0;
        return 0;
    }

    active = _gadtools_GetCycleState(gad);
    active++;
    if (active >= count)
        active = 0;

    data->value = (LONG)active;
    gt_update_cycle_label_display(data);
    return active;
}

STRPTR _gadtools_GetCycleLabel(register struct Gadget *gad __asm("a0"))
{
    struct GTGadgetData *data = gt_get_data(gad);
    STRPTR *labels;
    UWORD active;
    UWORD count;

    if (!data || data->kind != GT_KIND_CYCLE || !data->aux)
        return NULL;

    labels = (STRPTR *)data->aux;
    count = gt_cycle_label_count(data);
    if (count == 0)
        return NULL;

    active = _gadtools_GetCycleState(gad);
    return labels[active];
}

static WORD gt_format_long(STRPTR buf, ULONG maxchars, LONG value)
{
    ULONG magnitude;
    WORD i = 0;
    WORD start;
    WORD end;

    if (!buf || maxchars == 0)
        return 0;

    if (maxchars == 1)
    {
        buf[0] = '\0';
        return 0;
    }

    if (value < 0)
    {
        buf[i++] = '-';
        magnitude = (ULONG)(-(value + 1)) + 1;
    }
    else
    {
        magnitude = (ULONG)value;
    }

    if (magnitude == 0)
    {
        if (i < (WORD)maxchars - 1)
            buf[i++] = '0';
    }
    else
    {
        start = i;
        while (magnitude > 0 && i < (WORD)maxchars - 1)
        {
            buf[i++] = '0' + (UBYTE)(magnitude % 10);
            magnitude /= 10;
        }

        end = i - 1;
        while (start < end)
        {
            UBYTE tmp = buf[start];
            buf[start] = buf[end];
            buf[end] = tmp;
            start++;
            end--;
        }
    }

    buf[i] = '\0';
    return i;
}

static void gt_format_char_hook(register UBYTE ch __asm("d0"),
                                register struct gt_format_state *state __asm("a3"))
{
    if (!state || !state->cursor || state->remaining == 0)
        return;

    *(state->cursor)++ = ch;
    state->remaining--;
}

static STRPTR gt_strdup(CONST_STRPTR text)
{
    STRPTR copy;
    WORD len;
    WORD i;

    if (!text)
        return NULL;

    len = gt_strlen(text);
    copy = (STRPTR)AllocMem(len + 1, MEMF_PUBLIC);
    if (!copy)
        return NULL;

    for (i = 0; i < len; i++)
        copy[i] = text[i];
    copy[len] = '\0';

    return copy;
}

static WORD gt_format_slider_level(STRPTR buf, ULONG maxchars,
                                   CONST_STRPTR format, LONG value)
{
    struct gt_format_state state;

    if (!buf || maxchars == 0)
        return 0;

    if (!format)
        format = (CONST_STRPTR)"%ld";

    state.cursor = buf;
    state.remaining = maxchars - 1;

    RawDoFmt(format, &value, (VOID (*)())gt_format_char_hook, &state);
    *state.cursor = '\0';

    return (WORD)(state.cursor - buf);
}


static WORD gt_text_width(struct TextFont *font, CONST_STRPTR s, WORD len);
static WORD gt_font_ysize(struct TextFont *font);

/* place the slider level text against the NewGadget box (AmigaOS 3.1:
 * 8 pixels beside the box, vertically centred), relative to the prop gadget */
static void gt_position_slider_level_text(struct GTGadgetData *data,
                                          struct IntuiText *level_text,
                                          WORD unused_w,
                                          WORD unused_h)
{
    ULONG place;
    WORD text_width;
    WORD text_left;
    WORD fh, W, H;

    if (!data || !level_text)
        return;

    place = data->level_place;
    if (!place)
        place = PLACETEXT_LEFT;
    W = data->box_w;
    H = data->box_h;
    fh = gt_font_ysize(data->font);

    text_width = gt_text_width(data->font, level_text->IText, gt_strlen(level_text->IText));
    if (text_width > (WORD)data->max_pixel_len)
        text_width = (WORD)data->max_pixel_len;

    if (data->justification == GTJ_RIGHT)
        text_left = (WORD)data->max_pixel_len - text_width;
    else if (data->justification == GTJ_CENTER)
        text_left = ((WORD)data->max_pixel_len - text_width) / 2;
    else
        text_left = 0;

    if (text_left < 0)
        text_left = 0;
    if (!data->level_w)     /* GTSL_MaxPixelLen, or the first level (AmigaOS 3.1, probe gadtools/levelarea) */
        data->level_w = text_width;

    if (place & PLACETEXT_LEFT)
    {
        level_text->LeftEdge = -data->level_w - 8 + text_left;
        level_text->TopEdge  = (H - fh + 1) >> 1;
    }
    else if (place & PLACETEXT_RIGHT)
    {
        level_text->LeftEdge = W + 7 + text_left;
        level_text->TopEdge  = (H - fh + 1) >> 1;
    }
    else if (place & PLACETEXT_ABOVE)
    {
        level_text->LeftEdge = (W - data->level_w) / 2 + text_left;
        level_text->TopEdge  = -fh - 4;
    }
    else
    {
        level_text->LeftEdge = (W - data->level_w) / 2 + text_left;
        level_text->TopEdge  = H + 3;
    }
}

VOID _gadtools_UpdateSliderLevelDisplay(register struct Gadget *gad __asm("a0"),
                                        register LONG level __asm("d0"))
{
    struct GTGadgetData *data;
    LONG display_level;

    level = (LONG)(WORD)level; /* sign-extend: GCC m68k move.w workaround */

    if (!gad)
        return;

    data = gt_get_data(gad);
    if (!data || data->kind != GT_KIND_SLIDER)
        return;
    data->value = level;
    if (!data->level_text || !data->level_buffer)
        return;

    display_level = data->disp_func ? data->disp_func(gad, level) : level;
    gt_format_slider_level(data->level_buffer, data->max_level_len + 1,
                           data->format, display_level);
    gt_position_slider_level_text(data, data->level_text, gad->Width, gad->Height);
}

static struct TagItem *gt_find_tagitem(ULONG tag_value, struct TagItem *taglist)
{
    struct TagItem *tag;

    tag = taglist;
    while (tag)
    {
        switch (tag->ti_Tag)
        {
            case TAG_DONE:
                return NULL;

            case TAG_IGNORE:
                tag++;
                break;

            case TAG_SKIP:
                tag += tag->ti_Data + 1;
                break;

            case TAG_MORE:
                tag = (struct TagItem *)tag->ti_Data;
                break;

            default:
                if (tag->ti_Tag == tag_value)
                    return tag;
                tag++;
                break;
        }
    }

    return NULL;
}

/* Width of a label in the gadget font, accounting for GT_Underscore (the
 * underscore prefix character is not displayed). */
static WORD gt_text_width(struct TextFont *font, CONST_STRPTR s, WORD len)
{
    struct RastPort rp;

    if (!s || len <= 0)
        return 0;
    InitRastPort(&rp);
    if (font)
        SetFont(&rp, font);
    return TextLength(&rp, (STRPTR)s, len);
}

/* Width of a gadget label as AmigaOS 3.1 GadTools places it (gallery
 * goldens, helvetica 13): the larger of TextLength() and the ink extent
 * (TextExtent() MaxX + 1), which differ for kerned proportional fonts. */
static WORD gt_label_text_width(struct TextFont *font, CONST_STRPTR s, WORD len)
{
    struct RastPort rp;
    struct TextExtent te;
    WORD w;

    if (!s || len <= 0)
        return 0;
    InitRastPort(&rp);
    if (font)
        SetFont(&rp, font);
    w = TextLength(&rp, (STRPTR)s, len);
    TextExtent(&rp, (STRPTR)s, len, &te);
    if (te.te_Extent.MaxX + 1 > w)
        w = (WORD)(te.te_Extent.MaxX + 1);
    return w;
}

static WORD gt_font_ysize(struct TextFont *font)
{
    return font ? font->tf_YSize : GT_FONT_HEIGHT;
}

/* Helper: create a stripped copy of a label string.
 * Removes all occurrences of the underscore prefix character 'us'.
 * Returns allocated string or NULL. Also returns the character index
 * (in the stripped string) of the underlined character via *ul_pos.
 * *ul_pos is set to -1 if no underscore is found.
 */
static STRPTR gt_strip_underscore(CONST_STRPTR label, UBYTE us, WORD *ul_pos)
{
    STRPTR stripped;
    WORD src, dst, slen;

    *ul_pos = -1;
    if (!label) return NULL;

    slen = gt_strlen(label);
    stripped = (STRPTR)AllocMem(slen + 1, MEMF_PUBLIC);
    if (!stripped) return NULL;

    dst = 0;
    for (src = 0; label[src]; src++)
    {
        if (us && label[src] == us)
        {
            /* the character after the last underscore is underlined; a
             * trailing underscore underlines the terminating NUL (AmigaOS
             * 3.1, probe gadtools/underscore) */
            *ul_pos = dst;
            /* Skip the underscore prefix itself */
            continue;
        }
        stripped[dst++] = label[src];
    }
    stripped[dst] = '\0';
    return stripped;
}

/*
 * Label placement of AmigaOS 3.1 GadTools (tests/probes/gadtools): 8 pixels
 * left of the box, 7 right of it, fontheight+4 above, 3 below, centred
 * otherwise ((size - textsize + 1) >> 1).
 */
struct GTULText
{
    struct IntuiText it;
    struct TextAttr ta;
};

static ULONG gt_label_place(ULONG flags, ULONG defaultPlace)
{
    ULONG place = flags & (PLACETEXT_LEFT | PLACETEXT_RIGHT | PLACETEXT_ABOVE |
                           PLACETEXT_BELOW | PLACETEXT_IN);
    return place ? place : defaultPlace;
}

static void gt_label_pos(ULONG place, WORD w, WORD h, WORD tw, WORD fh, WORD *x, WORD *y)
{
    if (place & PLACETEXT_LEFT)
    {
        *x = -tw - 8;
        *y = (h - fh + 1) >> 1;
    }
    else if (place & PLACETEXT_RIGHT)
    {
        *x = w + 7;
        *y = (h - fh + 1) >> 1;
    }
    else if (place & PLACETEXT_ABOVE)
    {
        *x = (w - tw + 1) >> 1;
        *y = -fh - 4;
    }
    else if (place & PLACETEXT_BELOW)
    {
        *x = (w - tw + 1) >> 1;
        *y = h + 3;
    }
    else
    {
        *x = (w - tw + 1) >> 1;
        *y = (h - fh + 1) >> 1;
    }
}

/* ExtGadget bounds: the box widened by the label (AmigaOS 3.1) */
static void gt_set_bounds(struct Gadget *gad, ULONG more, WORD x, WORD y, WORD w, WORD h,
                          ULONG place, WORD tw, WORD fh, BOOL has_label)
{
    struct ExtGadget *eg = (struct ExtGadget *)gad;

    if (has_label)
    {
        if (place & PLACETEXT_LEFT)
        {
            x -= tw + 8;
            w += tw + 8;
        }
        else if (place & PLACETEXT_RIGHT)
            w += tw + 8;
        else if (place & PLACETEXT_ABOVE)
        {
            y -= fh + 4;
            h += fh + 4;
        }
        else if (place & PLACETEXT_BELOW)
            h += fh + 4;
        if ((place & (PLACETEXT_LEFT | PLACETEXT_RIGHT)) && h < fh + 1)
            h = fh + 1;
    }
    gad->Flags |= GFLG_EXTENDED;
    eg->MoreFlags = more;
    eg->BoundsLeftEdge = x;
    eg->BoundsTopEdge = y;
    eg->BoundsWidth = w;
    eg->BoundsHeight = h;
}

static const UWORD *gt_pens(struct GTGadgetData *data)
{
    if (data && data->vi && data->vi->vi_DrawInfo && data->vi->vi_DrawInfo->dri_Pens)
        return data->vi->vi_DrawInfo->dri_Pens;
    return lxa_default_pens();
}

/*
 * Create the IntuiText label of a gadget, placed against the box
 * (0,0,gadWidth,gadHeight).  The underlined character index (GT_Underscore)
 * is returned in *ul, the text width in *twp.
 */
static struct IntuiText * gt_create_label(CONST_STRPTR text, ULONG flags,
                                           ULONG defaultPlace,
                                           WORD gadWidth, WORD gadHeight,
                                           UBYTE us, struct GTGadgetData *data,
                                           struct TextAttr *ta, WORD *ul)
{
    struct TextFont *font = data->font;
    struct IntuiText *it;
    WORD textWidth, fh;
    STRPTR displayText;
    WORD ul_pos, marked;

    if (ul)
        *ul = -1;
    if (!text) return NULL;

    it = (struct IntuiText *)AllocMem(sizeof(struct IntuiText), MEMF_CLEAR | MEMF_PUBLIC);
    if (!it) return NULL;

    displayText = gt_strip_underscore(text, us, &ul_pos);
    if (!displayText)
    {
        FreeMem(it, sizeof(struct IntuiText));
        return NULL;
    }

    it->FrontPen  = (UBYTE)gt_pens(data)[(flags & NG_HIGHLABEL) ? HIGHLIGHTTEXTPEN : TEXTPEN];
    it->BackPen   = 0;
    it->DrawMode  = JAM1;
    it->ITextFont = ta;
    it->IText     = displayText;
    it->NextText  = NULL;

    textWidth = gt_label_text_width(font, displayText, gt_strlen(displayText));
    /* an empty label has no height (probe gadtools/underscore: "_") */
    fh = displayText[0] ? gt_font_ysize(font) : 0;
    gt_label_pos(gt_label_place(flags, defaultPlace), gadWidth, gadHeight, textWidth, fh,
                 &it->LeftEdge, &it->TopEdge);

    /* GT_Underscore: AmigaOS 3.1 chains a second IntuiText with the
     * underlined character in an underlined copy of the font - an empty
     * one at the label's start when the label has no underscore (probe
     * gadtools/underscore; ADPro's and SnoopDos' TEXT_KIND labels) */
    marked = (ul_pos >= 0 && displayText[ul_pos]) ? ul_pos : -1;
    if (us)
    {
        BOOL none = ul_pos < 0;

        if (none)
            ul_pos = 0;
        struct GTULText *u = (struct GTULText *)AllocMem(sizeof(struct GTULText), MEMF_CLEAR | MEMF_PUBLIC);
        STRPTR c = (STRPTR)AllocMem(2, MEMF_CLEAR | MEMF_PUBLIC);
        if (u && c)
        {
            c[0] = none ? 0 : displayText[ul_pos];
            u->it = *it;
            u->it.IText = c;
            u->it.LeftEdge = it->LeftEdge + gt_text_width(font, displayText, ul_pos);
            if (ta)
            {
                u->ta = *ta;
                u->ta.ta_Style |= FSF_UNDERLINED;
                u->it.ITextFont = &u->ta;
            }
            it->NextText = &u->it;
        }
        else
        {
            if (u)
                FreeMem(u, sizeof(struct GTULText));
            if (c)
                FreeMem(c, 2);
        }
    }

    if (ul)
        *ul = marked;
    return it;
}

static WORD gt_label_width(CONST_STRPTR text, UBYTE us, struct TextFont *font)
{
    WORD ul;
    STRPTR s;
    WORD w;

    if (!text)
        return 0;
    s = gt_strip_underscore(text, us, &ul);
    if (!s)
        return 0;
    w = gt_text_width(font, s, gt_strlen(s));
    FreeMem(s, gt_strlen(s) + 1);
    return w;
}

/* Helper: free an IntuiText label allocated by gt_create_label. */

/* a slider's pot and body for its min, max and value */
static void gt_slider_update_prop(struct GTGadgetData *data, struct PropInfo *pi)
{
    LONG range = data->max - data->min;
    UWORD pot = 0, body = MAXBODY;

    if (range > 0)
    {
        pot = (UWORD)((ULONG)(data->value - data->min) * MAXPOT / (ULONG)range);
        body = (UWORD)(MAXBODY / (ULONG)(range + 1));
        if (pi->Flags & FREEVERT)
            pot = MAXPOT - pot;
    }
    if (pi->Flags & FREEVERT)
    {
        pi->VertPot = pot;
        pi->VertBody = body;
    }
    else
    {
        pi->HorizPot = pot;
        pi->HorizBody = body;
    }
}

/* scroller/listview prop values (AmigaOS 3.1 GadTools: one line overlap) */
static void gt_scroller_values(LONG top, LONG total, LONG visible, UWORD *pot, UWORD *body)
{
    if (total > visible && total > 1 && visible > 0)
    {
        *body = (UWORD)(((ULONG)(visible - 1) * 0xFFFFUL) / (ULONG)(total - 1));
        /* a top out of range counts as the last one */
        if ((ULONG)top > (ULONG)(total - visible))
            top = total - visible;
        *pot = (UWORD)(((ULONG)top * 0xFFFFUL + (ULONG)(total - visible) / 2) / (ULONG)(total - visible));
    }
    else
    {
        *body = 0xFFFF;
        *pot = 0;
    }
}

/*
 * Gadget group construction.  Geometry, flags and the list layout follow
 * AmigaOS 3.1 GadTools as observed by tests/probes/gadtools/gadgets_*.c.
 */
struct gt_build
{
    struct GTGadgetData *data;
    struct NewGadget *ng;
    struct Gadget *first, *last;
    BOOL failed;
};

static void gt_free_member(struct Gadget *gad);

static struct Gadget *gt_member(struct gt_build *b, UWORD role, UWORD type, UWORD flags, UWORD act,
                                WORD l, WORD t, WORD w, WORD h)
{
    struct GTGad *g;
    struct Gadget *gad;

    if (b->failed)
        return NULL;
    g = (struct GTGad *)AllocMem(sizeof(struct GTGad), MEMF_CLEAR | MEMF_PUBLIC);
    if (!g)
    {
        b->failed = TRUE;
        return NULL;
    }
    gad = (struct Gadget *)&g->eg;
    g->magic = GT_GAD_MAGIC;
    g->data = b->data;
    g->role = role;
    b->data->refs++;
    gad->GadgetType = LXA_GTYP_GADTOOLS | type;
    gad->Flags = flags;
    gad->Activation = act;
    gad->LeftEdge = l;
    gad->TopEdge = t;
    gad->Width = w;
    gad->Height = h;
    gad->GadgetID = b->ng->ng_GadgetID;
    gad->UserData = b->ng->ng_UserData;
    if (b->last)
        b->last->NextGadget = gad;
    else
        b->first = gad;
    b->last = gad;
    return gad;
}

/*
 * The images of a button, checkbox, cycle gadget and MX button: a frame that draws
 * what is in it, too.  Intuition draws these gadgets like all others, so a program may
 * put images of its own in their place (AmigaOS 3.1, probe gadtools/ownimage).
 */
static struct IClass *g_gt_image_class;

static ULONG gt_image_dispatch(register struct IClass *cl __asm("a0"),
                               register Object *obj __asm("a2"),
                               register Msg msg __asm("a1"));

/* g: the gadget, or NULL for a frame alone */
static __attribute__((noinline)) APTR gt_new_image(struct GTGad *g, WORD w, WORD h, ULONG type, BOOL recessed)
{
    struct TagItem tags[5];
    APTR img;

    if (g && !g_gt_image_class)
    {
        struct IClass *cl = MakeClass(NULL, (UBYTE *)FRAMEICLASS, NULL, sizeof(struct GTGad *), 0);

        if (!cl)
            return NULL;
        cl->cl_Dispatcher.h_Entry = (ULONG (*)())gt_image_dispatch;
        g_gt_image_class = cl;
    }
    tags[0].ti_Tag = IA_Width;     tags[0].ti_Data = (ULONG)(LONG)w;
    tags[1].ti_Tag = IA_Height;    tags[1].ti_Data = (ULONG)(LONG)h;
    tags[2].ti_Tag = IA_FrameType; tags[2].ti_Data = type;
    tags[3].ti_Tag = IA_Recessed;  tags[3].ti_Data = recessed;
    tags[4].ti_Tag = TAG_DONE;     tags[4].ti_Data = 0;
    img = NewObjectA(g ? g_gt_image_class : NULL, (UBYTE *)(g ? NULL : FRAMEICLASS), tags);
    if (img && g)
        *(struct GTGad **)INST_DATA(g_gt_image_class, img) = g;
    return img;
}

/* GadgetRender (and SelectRender) as BOOPSI frame images */
static void gt_images(struct gt_build *b, struct Gadget *gad, WORD l, WORD t, WORD w, WORD h,
                      ULONG type, BOOL recessed, BOOL select)
{
    struct GTGad *g = (struct GTGad *)gad;

    if (!gad)
        return;
    g->boopsi_imgs = TRUE;
    g->render_img = gt_new_image(select ? g : NULL, w, h, type, recessed);
    gad->GadgetRender = g->render_img;
    if (select)
    {
        g->select_img = gt_new_image(g, w, h, type, recessed);
        gad->SelectRender = g->select_img;
    }
    if (!g->render_img || (select && !g->select_img))
    {
        b->failed = TRUE;
        return;
    }
    /* only a frame alone has an offset */
    ((struct Image *)g->render_img)->LeftEdge = l;
    ((struct Image *)g->render_img)->TopEdge = t;
}

/* the (empty) AUTOKNOB image Intuition fills in */
static void gt_knob_image(struct gt_build *b, struct Gadget *gad)
{
    struct GTGad *g = (struct GTGad *)gad;

    if (!gad)
        return;
    g->render_img = AllocMem(sizeof(struct Image), MEMF_CLEAR | MEMF_PUBLIC);
    gad->GadgetRender = g->render_img;
    if (!g->render_img)
        b->failed = TRUE;
}

static struct PropInfo *gt_new_prop(struct gt_build *b, struct Gadget *gad, BOOL vert)
{
    struct PropInfo *pi;

    if (!gad)
        return NULL;
    pi = (struct PropInfo *)AllocMem(sizeof(struct PropInfo), MEMF_CLEAR | MEMF_PUBLIC);
    if (!pi)
    {
        b->failed = TRUE;
        return NULL;
    }
    pi->Flags = AUTOKNOB | PROPBORDERLESS | (vert ? FREEVERT : FREEHORIZ);
    gad->SpecialInfo = (APTR)pi;
    return pi;
}

/* attach the ng_GadgetText label to `gad`, placed against the box (bx,by,bw,bh),
 * and set the ExtGadget bounds of `gad` (more flags `more`) */
static void gt_label(struct gt_build *b, struct Gadget *gad, ULONG defplace, WORD bx, WORD by,
                     WORD bw, WORD bh, UBYTE us, ULONG more)
{
    struct NewGadget *ng = b->ng;
    struct GTGadgetData *data = b->data;
    ULONG place = gt_label_place(ng->ng_Flags, defplace);
    WORD ul = -1, tw = 0;

    if (!gad)
        return;
    if (ng->ng_GadgetText)
    {
        struct IntuiText *it = gt_create_label(ng->ng_GadgetText, ng->ng_Flags, defplace, bw, bh, us,
                                               data, (struct TextAttr *)ng->ng_TextAttr, &ul);
        if (!it)
        {
            b->failed = TRUE;
            return;
        }
        {
            struct IntuiText *t;
            for (t = it; t; t = t->NextText)
            {
                t->LeftEdge += bx - gad->LeftEdge;
                t->TopEdge += by - gad->TopEdge;
            }
        }
        gad->GadgetText = it;
        data->label_gad = gad;
        data->underline_pos = ul;
        tw = gt_label_text_width(data->font, it->IText, gt_strlen(it->IText));
    }
    gt_set_bounds(gad, more, bx, by, bw, bh, place, tw, gt_font_ysize(data->font),
                  ng->ng_GadgetText != NULL);
}

static struct Gadget *gt_palette_new(struct gt_build *b, WORD l, WORD t, WORD w, WORD h);

/* the pens of TEXT_KIND and NUMBER_KIND, which has the same tags; is one given? */
static BOOL gt_text_pens(struct GTGadgetData *data, struct TagItem *taglist)
{
    struct TagItem *front = FindTagItem(GTTX_FrontPen, taglist), *back = FindTagItem(GTTX_BackPen, taglist);

    if (front)
        data->front_pen = (UBYTE)front->ti_Data;
    if (back)
    {
        data->back_pen = (UBYTE)back->ti_Data;
        data->text_mode = JAM2;
    }
    return front || back;
}

/* CreateGadgetA - Create a GadTools gadget
 * kind: gadget kind (BUTTON_KIND, STRING_KIND, etc.)
 * gad: previous gadget in list (or context gadget)
 * ng: NewGadget structure
 * taglist: additional tags
 */
struct Gadget * _gadtools_CreateGadgetA ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                                          register ULONG kind __asm("d0"),
                                          register struct Gadget *gad __asm("a0"),
                                          register struct NewGadget *ng __asm("a1"),
                                          register struct TagItem *taglist __asm("a2") )
{
    struct gt_build b;
    struct GTGadgetData *data;
    struct Gadget *mg = NULL, *pub = NULL, *x;
    UBYTE us;
    struct TextFont *font = NULL;
    WORD fh, L, T, W, H;
    UWORD dis;

    DPRINTF (LOG_DEBUG, "_gadtools: CreateGadgetA() kind=%ld, prevgad=0x%08lx, ng=0x%08lx\n",
             kind, (ULONG)gad, (ULONG)ng);

    /* a failed CreateGadget() earlier in the chain propagates (autodoc) */
    if (!ng || !gad)
        return NULL;

    /* An MX gadget without labels cannot be created (AmigaOS 3.1). */
    if (kind == MX_KIND && !GetTagData(GTMX_Labels, 0, taglist))
        return NULL;

    us = (UBYTE)GetTagData(GT_Underscore, 0, taglist);

    data = gt_alloc_data(GT_KIND_UNKNOWN);
    if (!data)
        return NULL;
    data->vi = (struct VisualInfo *)ng->ng_VisualInfo;
    if (ng->ng_TextAttr)
        font = OpenFont(ng->ng_TextAttr);
    data->font = font;
    fh = gt_font_ysize(font);
    L = ng->ng_LeftEdge;
    T = ng->ng_TopEdge;
    W = ng->ng_Width;
    H = ng->ng_Height;
    data->ng_left = L;
    data->ng_top = T;
    data->box_w = W;
    data->box_h = H;
    dis = GetTagData(GA_Disabled, FALSE, taglist) ? GFLG_DISABLED : 0;

    b.data = data;
    b.ng = ng;
    b.first = b.last = NULL;
    b.failed = FALSE;

    switch (kind) {
        case BUTTON_KIND:
        {
            WORD ul_pos, tw;
            ULONG place = gt_label_place(ng->ng_Flags, PLACETEXT_IN);

            data->kind = GT_KIND_BUTTON;
            mg = gt_member(&b, GT_ROLE_MAIN, GTYP_BOOLGADGET,
                             GFLG_EXTENDED | GFLG_GADGIMAGE | GFLG_GADGHIMAGE | dis,
                             GACT_RELVERIFY | (GetTagData(GA_Immediate, FALSE, taglist) ? GACT_IMMEDIATE : 0),
                             L, T, W, H);
            gt_images(&b, mg, 0, 0, W, H, FRAME_BUTTON, FALSE, TRUE);
            /* the label is part of the button imagery (no GadgetText) */
            data->label = gt_strip_underscore(ng->ng_GadgetText, us, &ul_pos);
            data->underline_pos = (data->label && ul_pos >= 0 && data->label[ul_pos]) ? ul_pos : -1;
            tw = data->label ? gt_label_text_width(font, data->label, gt_strlen(data->label)) : 0;
            gt_label_pos(place, W, H, tw, fh, &data->label_x, &data->label_y);
            data->label_in = (place & (PLACETEXT_LEFT | PLACETEXT_RIGHT | PLACETEXT_ABOVE | PLACETEXT_BELOW)) == 0;
            if (mg)
                gt_set_bounds(mg, GMORE_BOUNDS | GMORE_GADGETHELP, L, T, W, H, place, tw, fh,
                              data->label != NULL);
            break;
        }

        case STRING_KIND:
        case INTEGER_KIND:
        {
            struct StringInfo *si = NULL;
            struct StringExtend *se;
            ULONG maxchars;
            /* the frame's 3 rows at most, the rest is the field (AmigaOS 3.1, probe gadtools/strbox) */
            WORD dy = H - fh > 5 ? 3 : (H - fh + 1) >> 1;
            UWORD act = GACT_RELVERIFY | GACT_STRINGEXTEND |
                        (GetTagData(GA_Immediate, FALSE, taglist) ? GACT_IMMEDIATE : 0);
            ULONG just = GetTagData(STRINGA_Justification, GACT_STRINGLEFT, taglist);

            data->kind = (kind == INTEGER_KIND) ? GT_KIND_INTEGER : GT_KIND_STRING;
            if (H <= fh)
            {
                b.failed = TRUE;
                break;
            }
            if (kind == INTEGER_KIND)
                act |= GACT_LONGINT;
            act |= just & (GACT_STRINGCENTER | GACT_STRINGRIGHT);
            mg = gt_member(&b, GT_ROLE_MAIN, GTYP_STRGADGET,
                             GFLG_EXTENDED | GFLG_GADGIMAGE | dis |
                             (GetTagData(GA_TabCycle, TRUE, taglist) ? GFLG_TABCYCLE : 0),
                             act, L + 6, T + dy, W - 12, H - fh > 6 ? H - 6 : fh);
            /* the ridge frame around the string area */
            gt_images(&b, mg, -6, -dy, W, H, FRAME_RIDGE, FALSE, FALSE);
            gt_label(&b, mg, PLACETEXT_LEFT, L, T, W, H, us, GMORE_BOUNDS | GMORE_GADGETHELP);

            if (kind == INTEGER_KIND)
                maxchars = GetTagData(GTIN_MaxChars, 10, taglist) + 1;
            else
                maxchars = GetTagData(GTST_MaxChars, 64, taglist) + 1;
            if (mg && !b.failed)
                si = (struct StringInfo *)AllocMem(sizeof(struct StringInfo), MEMF_CLEAR | MEMF_PUBLIC);
            if (!si)
            {
                b.failed = TRUE;
                break;
            }
            mg->SpecialInfo = (APTR)si;
            /* one spare byte: 3.1 copies up to MaxChars characters */
            si->Buffer = (STRPTR)AllocMem(maxchars + 1, MEMF_CLEAR | MEMF_PUBLIC);
            si->UndoBuffer = (STRPTR)AllocMem(maxchars + 1, MEMF_CLEAR | MEMF_PUBLIC);
            se = (struct StringExtend *)AllocMem(sizeof(struct StringExtend), MEMF_CLEAR | MEMF_PUBLIC);
            si->Extension = se;
            si->MaxChars = (WORD)maxchars;
            if (!si->Buffer || !si->UndoBuffer || !se)
            {
                b.failed = TRUE;
                break;
            }
            /* GTST_EditHook, GTIN_EditHook: with a work buffer (probe gadtools/strhook) */
            se->EditHook = (struct Hook *)GetTagData(GTST_EditHook, 0, taglist);
            if (se->EditHook)
            {
                se->WorkBuffer = (STRPTR)AllocMem(maxchars + 1, MEMF_CLEAR | MEMF_PUBLIC);
                if (!se->WorkBuffer)
                {
                    b.failed = TRUE;
                    break;
                }
            }
            if (GetTagData(STRINGA_ReplaceMode, FALSE, taglist))
                se->InitialModes = SGM_REPLACE;
            se->Font = font;
            se->Pens[0] = 1;
            se->Pens[1] = 0;
            se->ActivePens[0] = 1;
            se->ActivePens[1] = 0;

            if (kind == INTEGER_KIND)
            {
                LONG num = (LONG)GetTagData(GTIN_Number, 0, taglist);
                data->value = num;
                si->LongInt = num;
                gt_format_long(si->Buffer, maxchars, num);
            }
            else
            {
                STRPTR initstr = (STRPTR)GetTagData(GTST_String, 0, taglist);
                WORD len = 0;
                if (initstr)
                    while (initstr[len] != '\0' && len < (WORD)maxchars)
                    {
                        si->Buffer[len] = initstr[len];
                        len++;
                    }
                si->Buffer[len] = '\0';
            }
            break;
        }

        case CHECKBOX_KIND:
        {
            BOOL scaled = (BOOL)GetTagData(GTCB_Scaled, FALSE, taglist);
            WORD cw = scaled ? W : CHECKBOX_WIDTH, ch = scaled ? H : CHECKBOX_HEIGHT, ct = T;

            data->kind = GT_KIND_CHECKBOX;
            /* with a left/right label the box is centred on taller fonts */
            if (!scaled && ng->ng_GadgetText &&
                !(ng->ng_Flags & (PLACETEXT_ABOVE | PLACETEXT_BELOW | PLACETEXT_IN)) && fh > 7)
                ct += (fh - 7) / 2;
            data->value = GetTagData(GTCB_Checked, FALSE, taglist) ? TRUE : FALSE;
            data->ng_top = ct;
            data->box_w = cw;
            data->box_h = ch;
            mg = gt_member(&b, GT_ROLE_MAIN, GTYP_BOOLGADGET,
                             GFLG_EXTENDED | GFLG_GADGIMAGE | GFLG_GADGHIMAGE | dis |
                             (data->value ? GFLG_SELECTED : 0),
                             GACT_RELVERIFY | GACT_TOGGLESELECT, L, ct, cw, ch);
            gt_images(&b, mg, 0, 0, cw, ch, FRAME_BUTTON, FALSE, TRUE);
            gt_label(&b, mg, PLACETEXT_LEFT, L, ct, cw, ch, us, GMORE_BOUNDS | GMORE_GADGETHELP);
            break;
        }

        case CYCLE_KIND:
        {
            UWORD max_label_len;

            data->kind = GT_KIND_CYCLE;
            data->aux = (APTR)GetTagData(GTCY_Labels, 0, taglist);
            data->value = (LONG)GetTagData(GTCY_Active, 0, taglist);
            mg = gt_member(&b, GT_ROLE_MAIN, GTYP_BOOLGADGET,
                             GFLG_EXTENDED | GFLG_GADGIMAGE | GFLG_GADGHIMAGE | dis,
                             GACT_RELVERIFY, L, T, W, H);
            gt_images(&b, mg, 0, 0, W, H, FRAME_BUTTON, FALSE, TRUE);
            gt_label(&b, mg, PLACETEXT_LEFT, L, T, W, H, us, GMORE_BOUNDS | GMORE_GADGETHELP);

            max_label_len = gt_cycle_max_label_len(data);
            if (max_label_len == 0)
                max_label_len = 1;
            data->max_level_len = max_label_len;
            data->level_buffer = (STRPTR)AllocMem(max_label_len + 1, MEMF_CLEAR | MEMF_PUBLIC);
            if (!data->level_buffer || !mg)
            {
                b.failed = TRUE;
                break;
            }
            data->main = mg;
            _gadtools_SetCycleState(mg, (UWORD)data->value);
            break;
        }

        case MX_KIND:
        {
            STRPTR *labels = (STRPTR *)GetTagData(GTMX_Labels, 0, taglist);
            BOOL scaled = (BOOL)GetTagData(GTMX_Scaled, FALSE, taglist);
            ULONG place = gt_label_place(ng->ng_Flags, PLACETEXT_LEFT);
            ULONG tplace = GetTagData(GTMX_TitlePlace, 0, taglist);
            WORD n = 0, i, maxw = 0, iw = 17, ih = 9, top, cl, cw, chh;
            UWORD siw = 17, sih = 9;

            lxa_sysi_dims(MXIMAGE, SYSISIZE_MEDRES, &siw, &sih);
            iw = siw;
            ih = sih;
            if (scaled)
            {
                iw = W;
                ih = H;
            }
            data->kind = GT_KIND_MX;
            data->aux = (APTR)labels;
            data->value = (LONG)GetTagData(GTMX_Active, 0, taglist);
            /* LAYOUTA_Spacing, the tag of 2.0, comes first and is the gap between two
             * images, whatever the font and the buttons' size; GTMX_Spacing is that
             * between two lines of text (probe gadtools/mxspacing) */
            if (FindTagItem(LAYOUTA_Spacing, taglist))
                data->mx_step = (WORD)(sih + GetTagData(LAYOUTA_Spacing, 0, taglist));
            else
                data->mx_step = (WORD)(fh + GetTagData(GTMX_Spacing, 1, taglist));
            while (labels[n])
            {
                WORD tw = gt_label_width(labels[n], us, font);
                if (tw > maxw)
                    maxw = tw;
                n++;
            }
            data->max = n;
            data->nitems = n;
            data->box_w = iw;
            data->box_h = ih;
            data->items = n ? (struct Gadget **)AllocMem(n * sizeof(struct Gadget *), MEMF_CLEAR | MEMF_PUBLIC)
                            : NULL;
            if (n && !data->items)
            {
                b.failed = TRUE;
                break;
            }
            top = T + ((!scaled && fh > 7) ? (fh - 7) / 2 : 0);
            data->ng_top = top;
            for (i = 0; i < n; i++)
            {
                struct GTGad *g;
                struct Gadget *it = gt_member(&b, GT_ROLE_MXITEM, GTYP_BOOLGADGET,
                                              GFLG_GADGIMAGE | GFLG_GADGHIMAGE | dis |
                                              (i == data->value ? GFLG_SELECTED : 0),
                                              GACT_IMMEDIATE, L, top + i * data->mx_step, iw, ih);
                if (!it)
                    break;
                g = (struct GTGad *)it;
                g->index = i;
                it->GadgetID = i;
                data->items[i] = it;
                gt_images(&b, it, 0, 0, iw, ih, FRAME_BUTTON, FALSE, TRUE);
                it->GadgetText = gt_create_label(labels[i], ng->ng_Flags & ~NG_HIGHLABEL, PLACETEXT_LEFT,
                                                 iw, ih, us, data, (struct TextAttr *)ng->ng_TextAttr, NULL);
                if (!it->GadgetText)
                    b.failed = TRUE;
            }
            /* the container: items and their labels */
            cl = L;
            cw = iw;
            if (place & (PLACETEXT_LEFT | PLACETEXT_RIGHT))
            {
                cw += maxw + 8;
                if (place & PLACETEXT_LEFT)
                    cl -= maxw + 8;
            }
            /* down to the last button or label (probe gadtools/gtlook) */
            chh = fh + 2;
            if (scaled && n && data->items[0] && data->items[0]->GadgetText)
                chh = data->items[0]->GadgetText->TopEdge + fh + 1;
            chh = (n > 0 ? (n - 1) * data->mx_step : 0) + (ih > chh ? ih : chh);
            pub = gt_member(&b, GT_ROLE_CONTAINER, 0, GFLG_EXTENDED | GFLG_GADGHNONE, 0, cl, T, cw, chh);
            if (pub && tplace && ng->ng_GadgetText)
            {
                struct NewGadget tng = *ng;
                tng.ng_Flags = (ng->ng_Flags & NG_HIGHLABEL) | tplace;
                b.ng = &tng;
                gt_label(&b, pub, tplace, cl, T, cw, chh, us, GMORE_BOUNDS | GMORE_GADGETHELP);
                b.ng = ng;
            }
            else if (pub)
                gt_set_bounds(pub, GMORE_BOUNDS | GMORE_GADGETHELP, cl, T, cw, chh, 0, 0, fh, FALSE);
            mg = data->items ? data->items[0] : pub;
            break;
        }

        case SLIDER_KIND:
        case SCROLLER_KIND:
        {
            struct PropInfo *pi;
            BOOL vert = (GetTagData(PGA_Freedom, LORIENT_HORIZ, taglist) == LORIENT_VERT);
            WORD a = 0, fw = W, fhh = H;

            data->vertical = vert;
            if (kind == SCROLLER_KIND)
            {
                a = (WORD)GetTagData(GTSC_Arrows, 0, taglist);
                data->arrows = a;
                if (vert)
                    fhh = H - 2 * a;
                else
                    fw = W - 2 * a;
            }
            mg = gt_member(&b, GT_ROLE_MAIN, GTYP_PROPGADGET, GFLG_GADGHNONE | GFLG_GADGIMAGE | dis,
                             GACT_RELVERIFY | GACT_IMMEDIATE | GACT_FOLLOWMOUSE, L + 4, T + 2, fw - 8, fhh - 4);
            gt_knob_image(&b, mg);
            pi = gt_new_prop(&b, mg, vert);
            if (!pi)
                break;

            data->tell_down = GetTagData(GA_Immediate, FALSE, taglist) != 0;
            data->tell_up = GetTagData(GA_RelVerify, FALSE, taglist) != 0;
            if (kind == SLIDER_KIND)
            {
                LONG sl_min = (LONG)GetTagData(GTSL_Min, 0, taglist);
                LONG sl_max = (LONG)GetTagData(GTSL_Max, 15, taglist);
                LONG sl_level = (LONG)GetTagData(GTSL_Level, 0, taglist);
                UWORD max_level_len;

                data->kind = GT_KIND_SLIDER;
                if (sl_level < sl_min) sl_level = sl_min;
                if (sl_level > sl_max) sl_level = sl_max;
                data->min = sl_min;
                data->max = sl_max;
                data->value = sl_level;
                gt_slider_update_prop(data, pi);

                data->format = gt_strdup((STRPTR)GetTagData(GTSL_LevelFormat, (ULONG)"%ld", taglist));
                max_level_len = (UWORD)GetTagData(GTSL_MaxLevelLen, 2, taglist);
                if (max_level_len == 0)
                    max_level_len = 2;
                data->max_level_len = max_level_len;
                data->level_place = (UWORD)GetTagData(GTSL_LevelPlace, PLACETEXT_LEFT, taglist);
                data->justification = (UBYTE)GetTagData(GTSL_Justification, GTJ_LEFT, taglist);
                data->max_pixel_len = GetTagData(GTSL_MaxPixelLen,
                                                 (ULONG)(max_level_len * gt_text_width(font, (CONST_STRPTR)"0", 1)),
                                                 taglist);
                data->level_w = (WORD)GetTagData(GTSL_MaxPixelLen, 0, taglist);
                data->disp_func = (LONG (*)(struct Gadget *, LONG))GetTagData(GTSL_DispFunc, 0, taglist);
                data->level_buffer = (STRPTR)AllocMem(max_level_len + 1, MEMF_CLEAR | MEMF_PUBLIC);
                if (!data->format || !data->level_buffer)
                {
                    b.failed = TRUE;
                    break;
                }
                /* AmigaOS 3.1 shows the level only when GTSL_LevelFormat is given */
                if (gt_find_tagitem(GTSL_LevelFormat, taglist))
                {
                    struct IntuiText *lt = (struct IntuiText *)AllocMem(sizeof(struct IntuiText),
                                                                        MEMF_CLEAR | MEMF_PUBLIC);
                    if (!lt)
                    {
                        b.failed = TRUE;
                        break;
                    }
                    lt->FrontPen = 1;
                    lt->DrawMode = JAM1;
                    lt->ITextFont = (struct TextAttr *)ng->ng_TextAttr;
                    lt->IText = data->level_buffer;
                    data->level_text = lt;
                }
            }
            else
            {
                LONG sc_top = (LONG)GetTagData(GTSC_Top, 0, taglist);
                LONG sc_total = (LONG)GetTagData(GTSC_Total, 0, taglist);
                LONG sc_visible = (LONG)GetTagData(GTSC_Visible, 2, taglist);

                data->kind = GT_KIND_SCROLLER;
                data->value = sc_top;     /* kept as given (probe gadtools/getattrs) */
                data->min = sc_visible;   /* Visible */
                data->max = sc_total;     /* Total */
                data->main = mg;
                gt_scroller_update_prop(data);
                if (a > 0)
                {
                    if (vert)
                    {
                        data->arrow_dec = gt_member(&b, GT_ROLE_ARROW_DEC, GTYP_BOOLGADGET,
                                                    GFLG_EXTENDED | GFLG_GADGIMAGE | GFLG_GADGHIMAGE | dis,
                                                    GACT_RELVERIFY | GACT_IMMEDIATE, L, T + H - 2 * a, W, a);
                        gt_images(&b, data->arrow_dec, 0, 0, W, a, FRAME_BUTTON, FALSE, TRUE);
                        data->arrow_inc = gt_member(&b, GT_ROLE_ARROW_INC, GTYP_BOOLGADGET,
                                                    GFLG_EXTENDED | GFLG_GADGIMAGE | GFLG_GADGHIMAGE | dis,
                                                    GACT_RELVERIFY | GACT_IMMEDIATE, L, T + H - a, W, a);
                        gt_images(&b, data->arrow_inc, 0, 0, W, a, FRAME_BUTTON, FALSE, TRUE);
                    }
                    else
                    {
                        data->arrow_dec = gt_member(&b, GT_ROLE_ARROW_DEC, GTYP_BOOLGADGET,
                                                    GFLG_EXTENDED | GFLG_GADGIMAGE | GFLG_GADGHIMAGE | dis,
                                                    GACT_RELVERIFY | GACT_IMMEDIATE, L + W - 2 * a, T, a, H);
                        gt_images(&b, data->arrow_dec, 0, 0, a, H, FRAME_BUTTON, FALSE, TRUE);
                        data->arrow_inc = gt_member(&b, GT_ROLE_ARROW_INC, GTYP_BOOLGADGET,
                                                    GFLG_EXTENDED | GFLG_GADGIMAGE | GFLG_GADGHIMAGE | dis,
                                                    GACT_RELVERIFY | GACT_IMMEDIATE, L + W - a, T, a, H);
                        gt_images(&b, data->arrow_inc, 0, 0, a, H, FRAME_BUTTON, FALSE, TRUE);
                    }
                    if (data->arrow_dec)
                        gt_set_bounds(data->arrow_dec, GMORE_BOUNDS, data->arrow_dec->LeftEdge,
                                      data->arrow_dec->TopEdge, data->arrow_dec->Width,
                                      data->arrow_dec->Height, 0, 0, fh, FALSE);
                    if (data->arrow_inc)
                        gt_set_bounds(data->arrow_inc, GMORE_BOUNDS, data->arrow_inc->LeftEdge,
                                      data->arrow_inc->TopEdge, data->arrow_inc->Width,
                                      data->arrow_inc->Height, 0, 0, fh, FALSE);
                }
            }
            data->told = data->value;
            /* the frame gadget with the label */
            pub = gt_member(&b, GT_ROLE_FRAME, 0, GFLG_EXTENDED | GFLG_GADGHNONE | GFLG_GADGIMAGE, 0,
                            L, T, W, H);
            gt_images(&b, pub, 0, 0, fw, fhh, FRAME_BUTTON, FALSE, FALSE);
            gt_label(&b, pub, PLACETEXT_LEFT, L, T, W, H, us, GMORE_BOUNDS | GMORE_GADGETHELP);
            /* the slider level beside the box widens the bounds */
            if (pub && data->level_text && (data->level_place & PLACETEXT_RIGHT))
                ((struct ExtGadget *)pub)->BoundsWidth += (WORD)data->max_pixel_len;
            break;
        }

        case LISTVIEW_KIND:
        {
            struct Gadget *sg = (struct Gadget *)GetTagData(GTLV_ShowSelected, (ULONG)~0, taglist);
            struct GTGadgetData *sdata = NULL;
            struct PropInfo *pi;
            WORD sw = (WORD)GetTagData(GTLV_ScrollWidth, 16, taglist);
            WORD avail = H, frameH, ah;
            struct Gadget *sframe;

            data->kind = GT_KIND_LISTVIEW;
            data->vertical = TRUE;
            data->aux = (APTR)GetTagData(GTLV_Labels, 0, taglist);
            data->lv_top = (WORD)GetTagData(GTLV_Top, 0, taglist);
            data->value = (LONG)GetTagData(GTLV_Selected, (ULONG)~0, taglist);
            data->lv_showsel = (sg != (struct Gadget *)~0);
            data->lv_readonly = GetTagData(GTLV_ReadOnly, FALSE, taglist) ? TRUE : FALSE;
            if (data->lv_readonly)
                data->lv_showsel = FALSE;
            if (sg == (struct Gadget *)~0)
                sg = NULL;
            if (sg && (sdata = gt_get_data(sg)) && sdata->kind == GT_KIND_STRING)
                avail = H - sdata->box_h;
            else
                sg = NULL;
            /* line height: the font plus LAYOUTA_Spacing, or GTLV_ItemHeight
             * (V39); the list is cut to whole lines and the arrows are one
             * line high (AmigaOS 3.1, tests/probes/gadtools/lvspacing) */
            data->lv_ih = (WORD)GetTagData(GTLV_ItemHeight, 0, taglist);
            if (data->lv_ih <= 0)
                data->lv_ih = fh + (WORD)GetTagData(LAYOUTA_Spacing, 0, taglist);
            if (data->lv_ih <= 0)
                data->lv_ih = fh;
            frameH = ((avail - 4) / data->lv_ih) * data->lv_ih + 4;
            ah = (frameH / 4 < data->lv_ih) ? frameH / 4 : data->lv_ih;
            data->arrows = ah;
            data->lv_scroll_w = sw;
            data->box_h = frameH;

            mg = gt_member(&b, GT_ROLE_MAIN, GTYP_BOOLGADGET, GFLG_GADGHNONE | GFLG_GADGIMAGE | dis,
                             GACT_RELVERIFY | GACT_IMMEDIATE | GACT_FOLLOWMOUSE,
                             L + 2, T + 2, W - sw - 4, frameH - 4);
            data->main = mg;
            data->lv_prop = gt_member(&b, GT_ROLE_LVPROP, GTYP_PROPGADGET, GFLG_GADGHNONE | GFLG_GADGIMAGE,
                                      GACT_RELVERIFY | GACT_IMMEDIATE | GACT_FOLLOWMOUSE,
                                      L + W - sw + 4, T + 2, sw - 8, frameH - 2 * ah - 4);
            gt_knob_image(&b, data->lv_prop);
            pi = gt_new_prop(&b, data->lv_prop, TRUE);
            if (pi && mg)
            {
                if (gt_find_tagitem(GTLV_MakeVisible, taglist))
                    gt_lv_make_visible(data, (LONG)GetTagData(GTLV_MakeVisible, 0, taglist));
                gt_lv_clamp_top(data);
                gt_lv_update_prop(data);
            }
            data->arrow_dec = gt_member(&b, GT_ROLE_ARROW_DEC, GTYP_BOOLGADGET,
                                        GFLG_EXTENDED | GFLG_GADGIMAGE | GFLG_GADGHIMAGE,
                                        GACT_RELVERIFY | GACT_IMMEDIATE, L + W - sw, T + frameH - 2 * ah, sw, ah);
            gt_images(&b, data->arrow_dec, 0, 0, sw, ah, FRAME_BUTTON, FALSE, TRUE);
            data->arrow_inc = gt_member(&b, GT_ROLE_ARROW_INC, GTYP_BOOLGADGET,
                                        GFLG_EXTENDED | GFLG_GADGIMAGE | GFLG_GADGHIMAGE,
                                        GACT_RELVERIFY | GACT_IMMEDIATE, L + W - sw, T + frameH - ah, sw, ah);
            gt_images(&b, data->arrow_inc, 0, 0, sw, ah, FRAME_BUTTON, FALSE, TRUE);
            sframe = gt_member(&b, GT_ROLE_LVFRAME, 0, GFLG_EXTENDED | GFLG_GADGHNONE | GFLG_GADGIMAGE, 0,
                               L + W - sw, T, sw, frameH);
            gt_images(&b, sframe, 0, 0, sw, frameH - 2 * ah, FRAME_BUTTON, FALSE, FALSE);
            for (x = data->arrow_dec; x && x != sframe->NextGadget; x = x->NextGadget)
                gt_set_bounds(x, GMORE_BOUNDS, x->LeftEdge, x->TopEdge, x->Width, x->Height, 0, 0, fh, FALSE);
            pub = gt_member(&b, GT_ROLE_FRAME, 0, GFLG_EXTENDED | GFLG_GADGHNONE | GFLG_GADGIMAGE, 0,
                            L, T, W, frameH);
            gt_images(&b, pub, 0, 0, W - sw, frameH, FRAME_BUTTON, data->lv_readonly, FALSE);
            gt_label(&b, pub, PLACETEXT_ABOVE, L, T, W, frameH, us, GMORE_BOUNDS | GMORE_GADGETHELP);
            if (sg && pub && !b.failed)
            {
                /* the selection is shown in the string gadget below the list */
                struct GTGad *sgg = (struct GTGad *)sg;
                struct Image *simg = (struct Image *)sg->GadgetRender;
                WORD dy = simg ? -simg->TopEdge : 0;

                sg->LeftEdge = L + 6;
                sg->TopEdge = T + frameH + 3;
                sg->Width = W - 12;
                sdata->ng_left = L;
                sdata->ng_top = sg->TopEdge - dy;
                sdata->box_w = W;
                ((struct ExtGadget *)sg)->MoreFlags &= ~GMORE_GADGETHELP;
                ((struct ExtGadget *)pub)->BoundsHeight += sdata->box_h;
                data->lv_string = sg;
                (void)sgg;
            }
            break;
        }

        case PALETTE_KIND:
        {
            ULONG defplace = GetTagData(GTPA_IndicatorWidth, 0, taglist) ? PLACETEXT_LEFT : PLACETEXT_ABOVE;

            data->kind = GT_KIND_PALETTE;
            data->pal_offset = (UWORD)GetTagData(GTPA_ColorOffset, 0, taglist);
            data->pal_table = (const UBYTE *)GetTagData(GTPA_ColorTable, 0, taglist);
            data->pal_indicator = GetTagData(GTPA_IndicatorWidth, 0, taglist) ||
                                  GetTagData(GTPA_IndicatorHeight, 0, taglist);
            gt_palette_grid(data, (LONG)GetTagData(GTPA_NumColors, 1UL << (GetTagData(GTPA_Depth, 1, taglist) & 15),
                                                   taglist));
            gt_palette_choose(data, (LONG)GetTagData(GTPA_Color, 1, taglist));
            mg = gt_palette_new(&b, L, T, data->box_w, data->box_h);
            if (mg)
            {
                mg->Flags |= dis;
                gt_label(&b, mg, defplace, L, T, data->box_w, data->box_h, us,
                         GMORE_BOUNDS | GMORE_GADGETHELP);
            }
            break;
        }

        case TEXT_KIND:
        case NUMBER_KIND:
            mg = gt_member(&b, GT_ROLE_MAIN, 0, GFLG_EXTENDED | GFLG_GADGHNONE | GFLG_GADGIMAGE, 0,
                             L, T, W, H);
            /* GTTX_Justification == GTNM_Justification (V39) */
            data->justification = (UBYTE)GetTagData(GTTX_Justification, GTJ_LEFT, taglist);
            data->front_pen = (UBYTE)gt_pens(data)[TEXTPEN];
            data->text_mode = JAM1;
            gt_text_pens(data, taglist);
            if (kind == TEXT_KIND)
            {
                data->kind = GT_KIND_TEXT;
                data->border = GetTagData(GTTX_Border, FALSE, taglist) ? TRUE : FALSE;
                data->level_buffer = gt_strdup((STRPTR)GetTagData(GTTX_Text, (ULONG)"", taglist));
                if (!data->level_buffer)
                    b.failed = TRUE;
            }
            else
            {
                data->kind = GT_KIND_NUMBER;
                data->border = GetTagData(GTNM_Border, FALSE, taglist) ? TRUE : FALSE;
                data->value = (LONG)GetTagData(GTNM_Number, 0, taglist);
                data->format = gt_strdup((STRPTR)GetTagData(GTNM_Format, (ULONG)"%ld", taglist));
                data->level_buffer = (STRPTR)AllocMem(32, MEMF_CLEAR | MEMF_PUBLIC);
                if (!data->level_buffer || !data->format)
                    b.failed = TRUE;
                else
                    gt_format_slider_level(data->level_buffer, 32, data->format, data->value);
            }
            if (data->border)
                gt_images(&b, mg, 0, 0, W, H, FRAME_BUTTON, TRUE, FALSE);
            /* a text at the left end of a gadget without a border goes on beyond the
             * gadget (AmigaOS 3.1, probe gadtools/textclip) */
            data->clipped = data->border || data->justification != GTJ_LEFT || GetTagData(GTTX_Clipped, FALSE, taglist);
            gt_label(&b, mg, PLACETEXT_LEFT, L, T, W, H, us, GMORE_BOUNDS | GMORE_GADGETHELP);
            break;

        default:    /* GENERIC_KIND: a plain gadget the application fills in */
            data->kind = GT_KIND_GENERIC;
            mg = gt_member(&b, GT_ROLE_MAIN, 0, GFLG_EXTENDED, 0, L, T, W, H);
            gt_label(&b, mg, PLACETEXT_LEFT, L, T, W, H, us, GMORE_BOUNDS | GMORE_GADGETHELP);
            /* its label begins at its corner, whatever the place, and is not in
             * its bounds (AmigaOS 3.1, probes gadtools/generic, gadgets_topaz8) */
            if (mg && mg->GadgetText)
            {
                gt_set_bounds(mg, GMORE_BOUNDS | GMORE_GADGETHELP, L, T, W, H, 0, 0, fh, FALSE);
                struct IntuiText *it = mg->GadgetText;
                WORD x = it->LeftEdge, y = it->TopEdge;

                for (; it; it = it->NextText)
                {
                    it->LeftEdge -= x;
                    it->TopEdge -= y;
                }
            }
            break;
    }

    if (!pub)
        pub = mg;
    if (b.failed || !pub)
    {
        struct Gadget *next;
        if (!b.first && kind == PALETTE_KIND && mg)
            b.first = mg;
        for (x = b.first; x; x = next)
        {
            next = x->NextGadget;
            gt_free_member(x);
        }
        if (!b.first)
        {
            if (font)
                CloseFont(font);
            FreeMem(data, sizeof(struct GTGadgetData));
        }
        return NULL;
    }
    data->main = mg;
    data->pub = pub;
    for (x = b.first; x; x = x->NextGadget)
    {
        struct GTGad *gg = gt_gad(x);
        if (gg)
        {
            gg->own_text = x->GadgetText;
            gg->own_special = x->SpecialInfo;
            gg->own_special_type = x->SpecialInfo ? (x->GadgetType & GTYP_GTYPEMASK) : 0;
        }
        if (x == b.last)
            break;
    }
    if (data->kind == GT_KIND_SLIDER)
        _gadtools_UpdateSliderLevelDisplay(mg, data->value);
    if (!b.first)
        b.first = b.last = mg;    /* the palette object */

    /* Link to previous gadget */
    if (gt_is_context_gadget(gad))
    {
        struct GTGad *ctx = (struct GTGad *)gad;
        struct Gadget *tail = ctx->ctx_last ? ctx->ctx_last : gad;

        tail->NextGadget = b.first;
        ctx->ctx_last = b.last;
    }
    else
        gad->NextGadget = b.first;

    DPRINTF (LOG_DEBUG, "_gadtools: CreateGadgetA() -> 0x%08lx\n", (ULONG)pub);
    return pub;
}

/*
 * The palette: a BOOPSI gadget of a private gadgetclass subclass, like the
 * one AmigaOS 3.1 GadTools creates (GadgetType GTYP_GADTOOLS|CUSTOMGADGET).
 */
BOOL _gadtools_RenderGadget(register struct Window *win __asm("a0"),
                            register struct Gadget *gad __asm("a1"),
                            register struct RastPort *rp __asm("a2"),
                            register LONG gl __asm("d0"),
                            register LONG gt __asm("d1"));

static ULONG gt_palette_dispatch(register struct IClass *cl __asm("a0"),
                                 register Object *obj __asm("a2"),
                                 register Msg msg __asm("a1"))
{
    struct Gadget *gad = (struct Gadget *)obj;

    switch (msg->MethodID)
    {
        case GM_RENDER:
        {
            struct gpRender *gpr = (struct gpRender *)msg;
            struct Window *win = gpr->gpr_GInfo ? gpr->gpr_GInfo->gi_Window : NULL;
            struct Requester *req = gpr->gpr_GInfo ? gpr->gpr_GInfo->gi_Requester : NULL;
            LONG l = gad->LeftEdge, t = gad->TopEdge;

            if (req)
            {
                l += req->LeftEdge + (win ? win->BorderLeft : 0);
                t += req->TopEdge + (win ? win->BorderTop : 0);
            }
            _gadtools_RenderGadget(win, gad, gpr->gpr_RPort, l, t);
            return 0;
        }
        case GM_HITTEST:
            return GMR_GADGETHIT;
        case GM_GOACTIVE:
        case GM_HANDLEINPUT:
            return GMR_NOREUSE;
        case GM_GOINACTIVE:
            return 0;
        default:
            return CallHookPkt(&cl->cl_Super->cl_Dispatcher, obj, msg);
    }
}

static struct Gadget *gt_palette_new(struct gt_build *b, WORD l, WORD t, WORD w, WORD h)
{
    struct TagItem tags[5];
    struct Gadget *gad;
    struct GTPaletteInst *inst;
    APTR img;

    if (!g_gt_palette_class)
    {
        struct IClass *cl = MakeClass(NULL, (UBYTE *)GADGETCLASS, NULL, sizeof(struct GTPaletteInst), 0);
        if (!cl)
        {
            b->failed = TRUE;
            return NULL;
        }
        cl->cl_Dispatcher.h_Entry = (ULONG (*)())gt_palette_dispatch;
        g_gt_palette_class = cl;
    }
    tags[0].ti_Tag = GA_Left;   tags[0].ti_Data = (ULONG)(LONG)l;
    tags[1].ti_Tag = GA_Top;    tags[1].ti_Data = (ULONG)(LONG)t;
    tags[2].ti_Tag = GA_Width;  tags[2].ti_Data = (ULONG)(LONG)w;
    tags[3].ti_Tag = GA_Height; tags[3].ti_Data = (ULONG)(LONG)h;
    tags[4].ti_Tag = TAG_DONE;  tags[4].ti_Data = 0;
    gad = (struct Gadget *)NewObjectA(g_gt_palette_class, NULL, tags);
    if (!gad)
    {
        b->failed = TRUE;
        return NULL;
    }
    inst = (struct GTPaletteInst *)INST_DATA(g_gt_palette_class, gad);
    inst->magic = GT_DATA_MAGIC;
    inst->data = b->data;
    b->data->refs++;
    gad->LeftEdge = l;
    gad->TopEdge = t;
    gad->Width = w;
    gad->Height = h;
    gad->GadgetType = LXA_GTYP_GADTOOLS | GTYP_CUSTOMGADGET;
    gad->Flags = GFLG_EXTENDED | GFLG_GADGHNONE | GFLG_GADGIMAGE;
    gad->Activation = GACT_RELVERIFY | GACT_IMMEDIATE;
    gad->GadgetID = b->ng->ng_GadgetID;
    gad->UserData = b->ng->ng_UserData;
    /* a custom gadget's MutualExclude is its dispatcher hook */
    gad->MutualExclude = (ULONG)&g_gt_palette_class->cl_Dispatcher;
    img = gt_new_image(NULL, w, h, FRAME_BUTTON, FALSE);
    inst->img = img;
    gad->GadgetRender = img;
    if (!img)
        b->failed = TRUE;
    return gad;
}

/*
 * GadTools imagery (Phase 223).
 *
 * Every GadTools kind is drawn the way AmigaOS 3.1 draws it (reference:
 * tests/scenarios/gallery-gt-*.yaml): frameiclass-style frames, sysiclass
 * images for checkboxes and mutual-exclude buttons, the cycle glyph, solid
 * prop knobs, and the 3.1 ghosting pattern over disabled gadgets.
 * Intuition calls _gadtools_RenderGadget() for every GadTools gadget.
 */

static WORD gt_font_height(struct RastPort *rp)
{
    return rp->Font ? rp->Font->tf_YSize : GT_FONT_HEIGHT;
}

/* JAM1 text with an optional underlined character (GT_Underscore) */
static void gt_draw_text(struct RastPort *rp, WORD x, WORD y, CONST_STRPTR s, WORD len,
                         UWORD pen, WORD ul)
{
    if (!s || len <= 0)
        return;
    SetAPen(rp, pen);
    SetDrMd(rp, JAM1);
    Move(rp, x, y + rp->TxBaseline);
    Text(rp, (STRPTR)s, len);
    if (ul >= 0 && ul < len)
    {
        /* AmigaOS 3.1 draws the character again in the underlined style */
        ULONG old = AskSoftStyle(rp) & rp->AlgoStyle;
        SetSoftStyle(rp, FSF_UNDERLINED, FSF_UNDERLINED);
        Move(rp, x + TextLength(rp, (STRPTR)s, ul), y + rp->TxBaseline);
        Text(rp, (STRPTR)s + ul, 1);
        SetSoftStyle(rp, old, FSF_UNDERLINED);
    }
}

/* the arrow in the button of a scroller or listview: a line from one end to the
 * point and one from there to the other end, drawn twice, one pixel apart
 * (AmigaOS 3.1, probe gadtools/arrowlook) */
static void gt_draw_chevron(struct RastPort *rp, WORD x, WORD y, WORD w, WORD h, UWORD which)
{
    WORD l = x + 4, r = x + w - 6, t = y + 2, b = y + h - 3, i;

    for (i = 0; i < 2; i++, l++, r++)
        if (which == LEFTIMAGE || which == RIGHTIMAGE)
        {
            WORD point = which == LEFTIMAGE ? l : r, end = which == LEFTIMAGE ? r : l;

            Move(rp, end, t);
            Draw(rp, point, y + (h - 1) / 2);
            Move(rp, point, y + h / 2);
            Draw(rp, end, b);
        }
        else
        {
            WORD point = which == UPIMAGE ? t : b, end = which == UPIMAGE ? b : t;

            Move(rp, l, end);
            Draw(rp, x + w / 2 - 1 + i, point);
            Move(rp, x + (w - 1) / 2 + i, point);
            Draw(rp, r, end);
        }
}

static void gt_draw_arrow_button(struct RastPort *rp, WORD x, WORD y, WORD w, WORD h,
                                 UWORD which, BOOL selected, const UWORD *pens)
{
    lxa_draw_frame(rp, FRAME_BUTTON, FALSE, x, y, w, h,
                   selected ? IDS_SELECTED : IDS_NORMAL, FALSE, pens);
    SetAPen(rp, pens[TEXTPEN]);
    gt_draw_chevron(rp, x, y, w, h, which);
}

/* a disabled gadget is ghosted within its own box, which is only a part of the
 * box of a scroller or listview, in the window's pen (AmigaOS 3.1, probes
 * gadtools/gtlook, winpens) */
static void gt_ghost(const struct Window *win, struct RastPort *rp, const struct Gadget *gad, WORD x, WORD y)
{
    if (gad->Flags & GFLG_DISABLED)
        lxa_ghost_rect_pen(rp, x, y, x + gad->Width - 1, y + gad->Height - 1, win->BlockPen, 1);
}

/* the prop gadget of a slider, scroller or listview at x, y: a solid knob without
 * a border, in the window's pens (probe gadtools/winpens), the size rounded up,
 * inverted while it is held (probe gadtools/propdrag).  A program can set PROPNEWLOOK in its PropInfo, the tag
 * PGA_NewLook does nothing (probe gadtools/gtlook) */
static void gt_draw_prop(const struct Window *win, struct RastPort *rp, struct Gadget *gad, WORD x, WORD y, const UWORD *pens)
{
    struct PropInfo *pi = (struct PropInfo *)gad->SpecialInfo;
    WORD w = gad->Width, h = gad->Height;
    WORD kw = w, kh = h, kx = x, ky = y;

    SetAPen(rp, win->DetailPen);
    if (pi && (pi->Flags & PROPNEWLOOK))
    {
        static const UWORD dither[2] = { 0x5555, 0xaaaa };

        SetAPen(rp, pens[SHADOWPEN]);
        SetBPen(rp, pens[BACKGROUNDPEN]);
        SetDrMd(rp, JAM2);
        SetAfPt(rp, (UWORD *)dither, 1);
        RectFill(rp, x, y, x + w - 1, y + h - 1);
        SetAfPt(rp, NULL, 0);
        SetDrMd(rp, JAM1);
    }
    else
        RectFill(rp, x, y, x + w - 1, y + h - 1);
    if (!pi)
        return;
    if (pi->Flags & FREEHORIZ)
    {
        kw = (WORD)(((ULONG)w * pi->HorizBody + 0xFFFE) / 0xFFFF);
        if (kw < 6) kw = 6;
        if (kw > w) kw = w;
        kx = x + (WORD)(((ULONG)(w - kw) * ((ULONG)pi->HorizPot + 1)) >> 16);
    }
    if (pi->Flags & FREEVERT)
    {
        kh = (WORD)(((ULONG)h * pi->VertBody + 0xFFFE) / 0xFFFF);
        if (kh < 4) kh = 4;
        if (kh > h) kh = h;
        ky = y + (WORD)(((ULONG)(h - kh) * ((ULONG)pi->VertPot + 1)) >> 16);
    }
    SetAPen(rp, pi->Flags & PROPNEWLOOK ? pens[SHADOWPEN] : win->BlockPen);
    RectFill(rp, kx, ky, kx + kw - 1, ky + kh - 1);
    if (pi->Flags & PROPNEWLOOK)
    {
        SetAPen(rp, pens[SHINEPEN]);
        RectFill(rp, kx, ky, kx + kw - 2, ky + kh - 2);
    }
    else if ((gad->Flags & GFLG_SELECTED) && (pi->Flags & KNOBHIT))
    {
        SetDrMd(rp, COMPLEMENT);
        RectFill(rp, kx, ky, kx + kw - 1, ky + kh - 1);
        SetDrMd(rp, JAM1);
    }
    gt_ghost(win, rp, gad, x, y);
}

/* the level beside a slider; L, T: its box */
static void gt_draw_level(struct RastPort *rp, struct GTGadgetData *data, WORD L, WORD T, const UWORD *pens)
{
    struct IntuiText *lt = data->level_text;
    WORD x, w, len;

    if (!lt)
        return;
    /* nothing but the old level and the new one is covered (AmigaOS 3.1, probe
     * gadtools/levelarea) */
    len = gt_strlen(lt->IText);
    x = lt->LeftEdge;
    w = TextLength(rp, lt->IText, len);
    SetAPen(rp, pens[BACKGROUNDPEN]);
    if (data->text_w > 0)
        RectFill(rp, L + data->text_x, T + lt->TopEdge,
                 L + data->text_x + data->text_w - 1, T + lt->TopEdge + gt_font_height(rp) - 1);
    if (w > 0)
        RectFill(rp, L + x, T + lt->TopEdge, L + x + w - 1, T + lt->TopEdge + gt_font_height(rp) - 1);
    data->text_x = x;
    data->text_w = w;
    gt_draw_text(rp, L + x, T + lt->TopEdge, lt->IText, len, pens[TEXTPEN], -1);
}

static void gt_draw_label_chain(struct RastPort *rp, struct Gadget *gad, WORD gl, WORD gt)
{
    struct IntuiText *it;

    /* the underlined character is a text of its own behind the label */
    for (it = gad ? gad->GadgetText : NULL; it; it = it->NextText)
        if (it->IText)
            gt_draw_text(rp, gl + it->LeftEdge, gt + it->TopEdge, it->IText, gt_strlen(it->IText),
                         it->FrontPen,
                         it->ITextFont && (it->ITextFont->ta_Style & FSF_UNDERLINED) ? 0 : -1);
}

/* an arrow of a scroller or listview at x, y of the RastPort */
static void gt_draw_arrow(const struct Window *win, struct RastPort *rp, struct GTGadgetData *data, struct Gadget *gad,
                          WORD x, WORD y, const UWORD *pens)
{
    BOOL inc = gad == data->arrow_inc;

    gt_draw_arrow_button(rp, x, y, gad->Width, gad->Height,
                         data->vertical ? (inc ? DOWNIMAGE : UPIMAGE) : (inc ? RIGHTIMAGE : LEFTIMAGE),
                         (gad->Flags & GFLG_SELECTED) != 0, pens);
    gt_ghost(win, rp, gad, x, y);
}

/* without GTLV_ShowSelected the line under the pointer is shown while the
 * button is down, and none otherwise */
static BOOL gt_lv_shows_selected(struct GTGadgetData *data)
{
    return data->lv_showsel || (data->held == data->main && !data->lv_readonly);
}

/* a gadget of these kinds as it is in its image, at x, y */
static void gt_draw_image(struct RastPort *rp, struct GTGad *g, WORD x, WORD y, WORD w, WORD h, BOOL sel,
                          const UWORD *pens)
{
    struct GTGadgetData *data = g->data;
    UWORD which, iw = 0, ih = 0;
    STRPTR s;
    WORD fh, tx, ty, len;

    switch (data->kind)
    {
        case GT_KIND_CHECKBOX:
        case GT_KIND_MX:
            which = data->kind == GT_KIND_MX ? MXIMAGE : CHECKIMAGE;
            lxa_sysi_dims(which, SYSISIZE_MEDRES, &iw, &ih);
            if (which == MXIMAGE || (w == iw && h == ih))
            {
                lxa_sysi_draw(rp, which, SYSISIZE_MEDRES, x + (w - (WORD)iw) / 2, y + (h - (WORD)ih) / 2,
                              sel ? IDS_SELECTED : IDS_NORMAL, pens);
                return;
            }
            lxa_draw_frame(rp, FRAME_BUTTON, FALSE, x, y, w, h, IDS_NORMAL, FALSE, pens);
            if (!sel)
                return;
            SetAPen(rp, pens[TEXTPEN]);
            /* GTCB_Scaled with a topaz 8 row, asl.library's AutoScroll
             * box (scenario gallery-asl-screenmode) */
            if (w == 26 && h == 13)
                lxa_shape_draw(rp, LOOK_CHECK26X13, x, y, h);
            else
            {
                RectFill(rp, x + w / 3, y + h / 2, x + w / 2, y + h - 3);
                RectFill(rp, x + w / 2, y + 2, x + 2 * w / 3, y + h / 2);
            }
            return;

        case GT_KIND_BUTTON:
        case GT_KIND_CYCLE:
            break;

        default:
            return;
    }

    /* NG_HIGHLABEL makes no difference for a button (probe gadtools/ownimage) */
    which = pens[sel ? FILLTEXTPEN : TEXTPEN];
    fh = gt_font_height(rp);
    s = data->label;
    tx = 0;
    if (data->kind == GT_KIND_CYCLE)
    {
        WORD gh = h - 5;

        if (gh < 9)
            gh = 9;
        SetAPen(rp, which);
        lxa_shape_draw(rp, LOOK_CYCLE, x + 6, y + (h - gh) / 2, gh);
        /* the lines are in columns 20 and 21, the label is centered in what is right of
         * column 19, also when it is wider (AmigaOS 3.1, probe gadtools/cyclelabel) */
        SetAPen(rp, pens[SHADOWPEN]);
        RectFill(rp, x + 20, y + 2, x + 20, y + h - 3);
        SetAPen(rp, pens[SHINEPEN]);
        RectFill(rp, x + 21, y + 2, x + 21, y + h - 3);
        s = data->level_buffer;
        tx = 20;
    }
    if (!s)
        return;
    len = gt_strlen(s);
    if (tx || data->label_in)
    {
        tx += (w - tx - TextLength(rp, s, len) + 1) >> 1;
        ty = (h - fh + 1) >> 1;
    }
    else
    {
        tx = data->label_x;
        ty = data->label_y;
    }
    gt_draw_text(rp, x + tx, y + ty, s, len, which, data->kind == GT_KIND_CYCLE ? -1 : data->underline_pos);
}

static ULONG gt_image_dispatch(register struct IClass *cl __asm("a0"),
                               register Object *obj __asm("a2"),
                               register Msg msg __asm("a1"))
{
    struct GTGad *g = msg->MethodID == IM_DRAW ? *(struct GTGad **)INST_DATA(cl, obj) : NULL;
    struct impDraw *imp = (struct impDraw *)msg;
    struct Image *im = (struct Image *)obj;
    const UWORD *pens;
    struct RastPort *rp, own;
    BOOL sel, framed;

    if (!g || g->role == GT_ROLE_ARROW_DEC || g->role == GT_ROLE_ARROW_INC)
        return CallHookPkt(&cl->cl_Super->cl_Dispatcher, obj, msg);
    sel = imp->imp_State == IDS_SELECTED || imp->imp_State == IDS_INACTIVESELECTED ||
          imp->imp_State == IDS_SELECTEDDISABLED;
    rp = imp->imp_RPort;
    pens = gt_pens(g->data);
    framed = g->data->kind == GT_KIND_BUTTON || g->data->kind == GT_KIND_CYCLE;
    if (framed)
    {
        /* the frame is the class's (AmigaOS 3.1, probe gadtools/imagestate) */
        CallHookPkt(&cl->cl_Super->cl_Dispatcher, obj, msg);
        if (imp->imp_DrInfo)
            pens = imp->imp_DrInfo->dri_Pens;
    }
    lxa_clean_rp(&own, rp);
    if (g->data->font)
        SetFont(&own, g->data->font);
    gt_draw_image(&own, g, imp->imp_Offset.X + im->LeftEdge, imp->imp_Offset.Y + im->TopEdge, im->Width, im->Height, sel, pens);
    if (framed)
        Move(rp, own.cp_x, own.cp_y);
    return 1;
}

/*
 * Draw a whole GadTools group.  `gad` is any member, (gl, gt) its position
 * in the RastPort; every other member is placed relative to it.
 */
BOOL _gadtools_RenderGadget(register struct Window *win __asm("a0"),
                            register struct Gadget *gad __asm("a1"),
                            register struct RastPort *rp __asm("a2"),
                            register LONG gl __asm("d0"),
                            register LONG gt __asm("d1"))
{
    struct GTGadgetData *data = gt_get_data(gad);
    struct Gadget *mg;
    const UWORD *pens;
    struct TextFont *oldfont;
    UBYTE oldpen, olddm;
    WORD ox, oy, mgl, mgt, L, T, W, H, fh;
    BOOL disabled;
    ULONG pass = gt_drawing(NULL);
    UBYTE part;

    if (!data || !rp || !data->main)
        return FALSE;
    /* what else of a listview changes is drawn by its program (gt_translate_imsg()) */
    if (!pass && data->kind == GT_KIND_LISTVIEW && gad == data->main)
        return TRUE;
    if (pass)
    {
        if (data->drawn_pass == pass)
            return TRUE;
        data->drawn_pass = pass;
    }

    part = gt_drawing(data);
    mg = data->main;
    pens = gt_pens(data);
    oldfont = rp->Font;
    oldpen = rp->FgPen;
    olddm = rp->DrawMode;
    if (data->font)
        SetFont(rp, data->font);
    fh = gt_font_height(rp);
    /* gadget coordinates -> RastPort coordinates */
    ox = (WORD)gl - gad->LeftEdge;
    oy = (WORD)gt - gad->TopEdge;
    mgl = ox + mg->LeftEdge;
    mgt = oy + mg->TopEdge;
    /* the NewGadget box */
    L = ox + data->ng_left;
    T = oy + data->ng_top;
    W = data->box_w;
    H = data->box_h;
    disabled = (mg->Flags & GFLG_DISABLED) != 0;

    if (!pass && (gad->GadgetType & GTYP_GTYPEMASK) == GTYP_PROPGADGET)
    {
        /* Intuition moved the knob: the rest is as it was */
        gt_draw_prop(win, rp, gad, (WORD)gl, (WORD)gt, pens);
        if (data->kind == GT_KIND_SLIDER)
            gt_draw_level(rp, data, L, T, pens);
        goto done;
    }
    if (!pass && (gad == data->arrow_dec || gad == data->arrow_inc))
    {
        /* pressed or let go */
        gt_draw_arrow(win, rp, data, gad, (WORD)gl, (WORD)gt, pens);
        goto done;
    }

    switch (data->kind)
    {
        case GT_KIND_MX:
        {
            WORD i;

            for (i = 0; i < data->nitems; i++)
            {
                struct Gadget *it = data->items[i];
                WORD x = ox + it->LeftEdge, y = oy + it->TopEdge;
                ULONG st = (i == data->value) ? IDS_SELECTED : IDS_NORMAL;
                APTR img = st == IDS_SELECTED ? it->SelectRender : it->GadgetRender;

                if (img)
                    DrawImageState(rp, img, x, y, st, data->vi ? data->vi->vi_DrawInfo : NULL);
                gt_draw_label_chain(rp, it, x, y);
                if (it->Flags & GFLG_DISABLED)
                    lxa_ghost_rect(rp, x, y, x + it->Width - 1, y + it->Height - 1, pens);
            }
            if (data->label_gad)
                gt_draw_label_chain(rp, data->label_gad, ox + data->label_gad->LeftEdge,
                                    oy + data->label_gad->TopEdge);
            break;
        }

        case GT_KIND_STRING:
        case GT_KIND_INTEGER:
        {
            struct StringInfo *si = (struct StringInfo *)mg->SpecialInfo;
            WORD gw = mg->Width, gh2 = mg->Height;

            lxa_draw_frame(rp, FRAME_RIDGE, FALSE, L, T, W, H, IDS_NORMAL, TRUE, pens);
            SetAPen(rp, pens[BACKGROUNDPEN]);
            RectFill(rp, mgl, mgt, mgl + gw - 1, mgt + gh2 - 1);
            if (si && si->Buffer)
            {
                WORD box = lxa_string_box(rp, gw);
                WORD fit = lxa_string_layout(rp, mg, box);
                WORD disp = si->DispPos, tx = mgl + si->CLeft, ty = mgt + (gh2 - fh) / 2;

                SetAPen(rp, pens[TEXTPEN]);
                SetBPen(rp, pens[BACKGROUNDPEN]);
                SetDrMd(rp, JAM2);
                Move(rp, tx, ty + rp->TxBaseline);
                if (fit > 0)
                    Text(rp, si->Buffer + disp, fit);
                if ((mg->Flags & GFLG_SELECTED) && box > 0)
                {
                    WORD cw, cx = tx + lxa_string_cursor(rp, si, &cw);

                    SetDrMd(rp, COMPLEMENT);
                    RectFill(rp, cx, ty, cx + cw - 1, ty + fh - 1);
                    SetDrMd(rp, JAM1);
                }
            }
            gt_draw_label_chain(rp, mg, mgl, mgt);
            if (disabled)
                lxa_ghost_rect(rp, mgl, mgt, mgl + gw - 1, mgt + gh2 - 1, pens);
            break;
        }

        case GT_KIND_SLIDER:
        {
            if (part != GT_DRAW_ALL)
            {
                if (part == GT_DRAW_SCROLL)
                    gt_draw_prop(win, rp, mg, mgl, mgt, pens);
                gt_draw_level(rp, data, L, T, pens);
                break;
            }
            lxa_draw_frame(rp, FRAME_BUTTON, FALSE, L, T, W, H, IDS_NORMAL, TRUE, pens);
            gt_draw_prop(win, rp, mg, mgl, mgt, pens);
            if (data->label_gad)
                gt_draw_label_chain(rp, data->label_gad, ox + data->label_gad->LeftEdge,
                                    oy + data->label_gad->TopEdge);
            break;
        }

        case GT_KIND_SCROLLER:
        {
            WORD fw = W, fhh = H;

            if (part == GT_DRAW_SCROLL)
            {
                gt_draw_prop(win, rp, mg, mgl, mgt, pens);
                break;
            }
            if (data->arrow_dec && data->arrow_inc)
            {
                struct Gadget *d = data->arrow_dec, *u = data->arrow_inc;

                gt_draw_arrow(win, rp, data, d, ox + d->LeftEdge, oy + d->TopEdge, pens);
                gt_draw_arrow(win, rp, data, u, ox + u->LeftEdge, oy + u->TopEdge, pens);
                if (data->vertical)
                    fhh = H - 2 * data->arrows;
                else
                    fw = W - 2 * data->arrows;
            }
            lxa_draw_frame(rp, FRAME_BUTTON, FALSE, L, T, fw, fhh, IDS_NORMAL, TRUE, pens);
            gt_draw_prop(win, rp, mg, mgl, mgt, pens);
            if (data->label_gad)
                gt_draw_label_chain(rp, data->label_gad, ox + data->label_gad->LeftEdge,
                                    oy + data->label_gad->TopEdge);
            break;
        }

        case GT_KIND_LISTVIEW:
        {
            struct List *list = (struct List *)data->aux;
            WORD sw = data->lv_scroll_w, lw = W - sw;
            WORD lines, i, y;
            struct Node *n;

            WORD ih = gt_lv_item_height(data);

            /* read-only lists sit in a recessed frame (AmigaOS 3.1) */
            if (part == GT_DRAW_ALL)
            {
                lxa_draw_frame(rp, FRAME_BUTTON, data->lv_readonly, L, T, lw, H, IDS_NORMAL, TRUE, pens);
                goto drawn;
            }
            lines = mg->Height / ih;
            SetAPen(rp, pens[BACKGROUNDPEN]);
            if (lines > 0)
                RectFill(rp, L + 2, mgt, L + lw - 3, mgt + lines * ih - 1);
            n = (list && list != (struct List *)~0) ? list->lh_Head : NULL;
            for (i = 0; n && n->ln_Succ && i < data->lv_top; i++)
                n = n->ln_Succ;
            for (i = 0, y = mgt; n && n->ln_Succ && i < lines; i++, y += ih, n = n->ln_Succ)
            {
                BOOL sel = gt_lv_shows_selected(data) && (data->lv_top + i == data->value);
                if (sel)
                {
                    SetAPen(rp, pens[FILLPEN]);
                    RectFill(rp, L + 2, y, L + lw - 3, y + ih - 1);
                }
                if (n->ln_Name)
                {
                    WORD len = gt_strlen((STRPTR)n->ln_Name);
                    WORD fit = lxa_text_fit(rp, (STRPTR)n->ln_Name, len, lw - 4 - 4);
                    /* the text is centred in a line taller than the font
                     * (LAYOUTA_Spacing 1: one pixel down - asl's mode list) */
                    gt_draw_text(rp, L + 4, y + (ih - fh + 1) / 2, (STRPTR)n->ln_Name, fit,
                                 sel ? pens[FILLTEXTPEN] : pens[TEXTPEN], -1);
                }
            }
drawn:
            if (disabled)
                lxa_ghost_rect(rp, mgl, mgt, mgl + mg->Width - 1, mgt + mg->Height - 1, pens);
            if (part == GT_DRAW_SCROLL && data->lv_prop)
                gt_draw_prop(win, rp, data->lv_prop, ox + data->lv_prop->LeftEdge, oy + data->lv_prop->TopEdge, pens);
            if (part != GT_DRAW_ALL)
                break;
            /* scroller with arrows */
            if (data->lv_prop && data->arrow_dec && data->arrow_inc)
            {
                struct Gadget *p = data->lv_prop, *d = data->arrow_dec, *u = data->arrow_inc;
                lxa_draw_frame(rp, FRAME_BUTTON, FALSE, L + lw, T, sw, H - 2 * data->arrows,
                               IDS_NORMAL, TRUE, pens);
                gt_draw_prop(win, rp, p, ox + p->LeftEdge, oy + p->TopEdge, pens);
                gt_draw_arrow(win, rp, data, d, ox + d->LeftEdge, oy + d->TopEdge, pens);
                gt_draw_arrow(win, rp, data, u, ox + u->LeftEdge, oy + u->TopEdge, pens);
            }
            if (data->label_gad)
                gt_draw_label_chain(rp, data->label_gad, ox + data->label_gad->LeftEdge,
                                    oy + data->label_gad->TopEdge);
            break;
        }

        case GT_KIND_PALETTE:
        {
            WORD i, n = data->pal_cols * data->pal_rows, pw = data->pal_pw, ph = data->pal_ph;

            lxa_draw_frame(rp, FRAME_BUTTON, FALSE, L, T, W, H, IDS_NORMAL, FALSE, pens);
            for (i = 0; i < n; i++)
            {
                WORD x = L + 2 + (i % data->pal_cols) * pw, y = T + 1 + (i / data->pal_cols) * ph;
                WORD in = i == data->pal_index && (data->pal_indicator || data->pal_mark);

                if (in)
                    lxa_draw_frame(rp, FRAME_BUTTON, TRUE, x, y, pw + 1, ph + 1, IDS_NORMAL, FALSE, pens);
                x += 2 + in;
                y += 1 + in;
                SetAPen(rp, gt_palette_pen(data, i));
                if (pw > 3 + 2 * in && ph > 1 + 2 * in)
                    RectFill(rp, x, y, x + pw - 4 - 2 * in, y + ph - 2 - 2 * in);
            }
            gt_draw_label_chain(rp, mg, mgl, mgt);
            if (disabled)
                lxa_ghost_rect(rp, L, T, L + W - 1, T + H - 1, pens);
            break;
        }

        case GT_KIND_TEXT:
        case GT_KIND_NUMBER:
        {
            STRPTR s = data->level_buffer;

            if (part == GT_DRAW_ALL)
            {
                if (data->border)
                    lxa_draw_frame(rp, FRAME_BUTTON, TRUE, L, T, W, H, IDS_NORMAL, TRUE, pens);
                gt_draw_label_chain(rp, mg, mgl, mgt);
                break;
            }
            /* a new GTTX_Text/GTNM_Number replaces the old one */
            if (part == GT_DRAW_SCROLL && data->text_w > 0)
            {
                WORD y = T + (H - fh + 1) / 2;

                SetAPen(rp, pens[BACKGROUNDPEN]);
                RectFill(rp, L + data->text_x, y, L + data->text_x + data->text_w - 1, y + fh - 1);
            }
            data->text_w = 0;
            if (s)
            {
                WORD len = gt_strlen(s);
                WORD inner = data->border ? W - 8 : W;
                WORD fit = data->clipped && inner >= 0 ? lxa_text_fit(rp, s, len, inner) : len;
                WORD x = L + (data->border ? 4 : 0);
                WORD tw = TextLength(rp, (STRPTR)s, fit);

                if (data->justification == GTJ_RIGHT)
                    x += inner - tw;
                else if (data->justification == GTJ_CENTER)
                    x += (inner - tw) / 2;
                SetAPen(rp, data->front_pen);
                SetBPen(rp, data->back_pen);
                SetDrMd(rp, data->text_mode);
                Move(rp, x, T + (H - fh + 1) / 2 + rp->TxBaseline);
                Text(rp, s, fit);
                data->text_x = x - L;
                data->text_w = tw;
            }
            break;
        }

        default:
            gt_draw_label_chain(rp, mg, mgl, mgt);
            break;
    }

done:
    SetFont(rp, oldfont);
    SetAPen(rp, oldpen);
    SetDrMd(rp, olddm);
    return TRUE;
}

static void gt_free_itext(struct IntuiText *it)
{
    BOOL first = TRUE;

    while (it)
    {
        struct IntuiText *next = it->NextText;
        if (it->IText)
            FreeMem(it->IText, gt_strlen(it->IText) + 1);
        /* the underlined-character text after the label (GT_Underscore) */
        FreeMem(it, first ? sizeof(struct IntuiText) : sizeof(struct GTULText));
        first = FALSE;
        it = next;
    }
}

static void gt_release_data(struct GTGadgetData *data)
{
    if (!data || --data->refs > 0)
        return;
    if (data->format)
        FreeMem(data->format, gt_strlen(data->format) + 1);
    if (data->level_buffer)
    {
        if (data->kind == GT_KIND_TEXT)
            FreeMem(data->level_buffer, gt_strlen(data->level_buffer) + 1);
        else if (data->kind == GT_KIND_NUMBER)
            FreeMem(data->level_buffer, 32);
        else
            FreeMem(data->level_buffer, data->max_level_len + 1);
    }
    if (data->level_text)
        FreeMem(data->level_text, sizeof(struct IntuiText));
    if (data->label)
        FreeMem(data->label, gt_strlen(data->label) + 1);
    if (data->items)
        FreeMem(data->items, data->nitems * sizeof(struct Gadget *));
    if (data->font)
        CloseFont(data->font);
    data->magic = 0;
    FreeMem(data, sizeof(struct GTGadgetData));
}

/* free one gadget GadTools allocated, with everything it owns */
static void gt_free_member(struct Gadget *gad)
{
    struct GTGad *g = gt_gad(gad);
    struct GTGadgetData *data;

    if (!g)
    {
        /* the palette object */
        data = gt_get_data(gad);
        if (data && g_gt_palette_class)
        {
            struct GTPaletteInst *inst = (struct GTPaletteInst *)INST_DATA(g_gt_palette_class, gad);
            gt_free_itext(gad->GadgetText);
            gad->GadgetText = NULL;
            if (inst->img)
                DisposeObject(inst->img);
            inst->magic = 0;
            gt_release_data(data);
            DisposeObject(gad);
        }
        return;
    }
    data = g->data;

    if (g->own_special_type == GTYP_STRGADGET && g->own_special)
    {
        struct StringInfo *si = (struct StringInfo *)g->own_special;
        if (si->Buffer)
            FreeMem(si->Buffer, si->MaxChars + 1);
        if (si->UndoBuffer)
            FreeMem(si->UndoBuffer, si->MaxChars + 1);
        if (si->Extension)
        {
            if (si->Extension->WorkBuffer)
                FreeMem(si->Extension->WorkBuffer, si->MaxChars + 1);
            FreeMem(si->Extension, sizeof(struct StringExtend));
        }
        FreeMem(si, sizeof(struct StringInfo));
    }
    if (g->own_special_type == GTYP_PROPGADGET && g->own_special)
        FreeMem(g->own_special, sizeof(struct PropInfo));
    if (g->boopsi_imgs)
    {
        if (g->render_img)
            DisposeObject(g->render_img);
        if (g->select_img)
            DisposeObject(g->select_img);
    }
    else if (g->render_img)
        FreeMem(g->render_img, sizeof(struct Image));
    gt_free_itext(g->own_text);
    g->magic = 0;
    if (data)
        gt_release_data(data);
    FreeMem(g, sizeof(struct GTGad));
}

/* FreeGadgets - Free a list of gadgets created by CreateGadgetA */
void _gadtools_FreeGadgets ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                             register struct Gadget *gad __asm("a0") )
{
    struct Gadget *next;

    DPRINTF (LOG_DEBUG, "_gadtools: FreeGadgets() gad=0x%08lx\n", (ULONG)gad);

    while (gad)
    {
        next = gad->NextGadget;
        if (gt_get_data(gad) || gt_is_context_gadget(gad))
            gt_free_member(gad);
        gad = next;
    }
}

static BOOL gt_draws_itself(const struct GTGadgetData *data)
{
    return data->kind == GT_KIND_TEXT || data->kind == GT_KIND_NUMBER || data->kind == GT_KIND_SLIDER ||
           data->kind == GT_KIND_LISTVIEW;
}

static void gt_redraw_in(struct GTGadgetData *data, struct Window *win, struct Requester *req, UBYTE part)
{
    struct LxaGtDraw draw;

    gt_draw_begin(&draw, data, part);
    RefreshGList(data->pub, win, req, 1);
    _gadtools_DrawEnd(&draw);
}

/* what GadTools draws of all these gadgets */
static void gt_draw_own(struct Gadget *gad, struct Window *win, struct Requester *req)
{
    struct GTGadgetData *data;

    for (; gad; gad = gad->NextGadget)
        if ((data = gt_get_data(gad)) != NULL && data->pub == gad && gt_draws_itself(data))
            gt_redraw_in(data, win, req, GT_DRAW_LINES);
}

void _gadtools_GT_SetGadgetAttrsA ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                                    register struct Gadget *gad __asm("a0"),
                                    register struct Window *win __asm("a1"),
                                    register struct Requester *req __asm("a2"),
                                    register struct TagItem *taglist __asm("a3") );

/* the selected line's text goes to the string gadget of GTLV_ShowSelected */
static void gt_lv_show_string(struct GTGadgetData *data, struct Window *win, struct Requester *req)
{
    struct List *list = (struct List *)data->aux;
    struct Node *n = list && list != (struct List *)~0 && data->value >= 0 ? list->lh_Head : NULL;
    struct TagItem tags[2];
    LONG i;

    if (!data->lv_string)
        return;
    for (i = 0; n && n->ln_Succ && i < data->value; i++)
        n = n->ln_Succ;
    tags[0].ti_Tag = GTST_String;
    tags[0].ti_Data = n && n->ln_Succ ? (ULONG)n->ln_Name : 0;
    tags[1].ti_Tag = TAG_END;
    _gadtools_GT_SetGadgetAttrsA(NULL, data->lv_string, win, req, tags);
}

/* Free a text that the gadget does not have any more.  Intuition may still be
 * drawing it, in its own task; it has the window's layer then. */
static void gt_free_drawn(struct Window *win, STRPTR old, ULONG size)
{
    struct Layer *layer = win ? win->RPort->Layer : NULL;

    if (layer)
    {
        LockLayerRom(layer);
        UnlockLayerRom(layer);
    }
    FreeMem(old, size);
}

/* GT_SetGadgetAttrsA - Set gadget attributes */
void _gadtools_GT_SetGadgetAttrsA ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                                    register struct Gadget *gad __asm("a0"),
                                    register struct Window *win __asm("a1"),
                                    register struct Requester *req __asm("a2"),
                                    register struct TagItem *taglist __asm("a3") )
{
    struct GTGadgetData *data;
    struct TagItem *tag, *tag2;
    BOOL needs_refresh = FALSE;

    DPRINTF (LOG_DEBUG, "_gadtools: GT_SetGadgetAttrsA() gad=0x%08lx\n", (ULONG)gad);

    if (!gad || !taglist)
        return;

    data = gt_get_data(gad);
    gad = gt_main(gad);

    if (data && data->kind == GT_KIND_CHECKBOX)
    {
        tag = gt_find_tagitem(GTCB_Checked, taglist);
        if (tag)
        {
            data->value = (tag->ti_Data != 0) ? TRUE : FALSE;
            needs_refresh = TRUE;
        }
    }

    if (data && data->kind == GT_KIND_CYCLE)
    {
        tag = gt_find_tagitem(GTCY_Labels, taglist);
        if (tag)
        {
            UWORD len;

            /* the active one stays, or is the last one (probe gadtools/pallook) */
            data->aux = (APTR)tag->ti_Data;
            len = gt_cycle_max_label_len(data);
            if (len > data->max_level_len)
            {
                STRPTR buf = (STRPTR)AllocMem(len + 1, MEMF_CLEAR | MEMF_PUBLIC);

                if (buf)
                {
                    STRPTR old = data->level_buffer;
                    UWORD old_len = data->max_level_len;

                    CopyMem(old, buf, old_len + 1);
                    data->level_buffer = buf;
                    data->max_level_len = len;
                    gt_free_drawn(win, old, old_len + 1);
                }
            }
            _gadtools_SetCycleState(gad, (UWORD)data->value);
            gt_update_cycle_label_display(data);
            needs_refresh = TRUE;
        }
        tag = gt_find_tagitem(GTCY_Active, taglist);
        if (tag)
        {
            _gadtools_SetCycleState(gad, (UWORD)tag->ti_Data);
            needs_refresh = TRUE;
        }
    }

    if (data && data->kind == GT_KIND_STRING)
    {
        tag = gt_find_tagitem(GTST_String, taglist);
        if (tag && gad->SpecialInfo)
        {
            struct StringInfo *si = (struct StringInfo *)gad->SpecialInfo;
            STRPTR src = (STRPTR)tag->ti_Data;
            WORD len = 0;

            if (!src)
                src = (STRPTR)"";

            while (src[len] != '\0' && len < si->MaxChars - 1)
            {
                si->Buffer[len] = src[len];
                len++;
            }
            si->Buffer[len] = '\0';
            si->NumChars = len;
            if (si->BufferPos > len)        /* the cursor stays where it is */
                si->BufferPos = len;
            needs_refresh = TRUE;
        }
    }

    if (data && data->kind == GT_KIND_INTEGER)
    {
        tag = gt_find_tagitem(GTIN_Number, taglist);
        if (tag && gad->SpecialInfo)
        {
            struct StringInfo *si = (struct StringInfo *)gad->SpecialInfo;
            LONG value = (LONG)tag->ti_Data;

            data->value = value;
            si->LongInt = value;
            si->NumChars = gt_format_long(si->Buffer, si->MaxChars, value);
            si->BufferPos = si->NumChars;
            needs_refresh = TRUE;
        }
    }

    /* Handle prop gadgets (SLIDER_KIND) */
    if (data && data->kind == GT_KIND_SLIDER && (gad->GadgetType & GTYP_GTYPEMASK) == GTYP_PROPGADGET)
    {
        struct PropInfo *pi = (struct PropInfo *)gad->SpecialInfo;
        if (pi)
        {
            struct TagItem *mint = gt_find_tagitem(GTSL_Min, taglist);
            struct TagItem *maxt = gt_find_tagitem(GTSL_Max, taglist);

            tag = gt_find_tagitem(GTSL_Level, taglist);
            if (tag || mint || maxt)
            {
                LONG level = tag ? (LONG)tag->ti_Data : data->value;

                if (mint)
                    data->min = (LONG)mint->ti_Data;
                if (maxt)
                    data->max = (LONG)maxt->ti_Data;
                if (level > data->max)
                    level = data->max;
                if (level < data->min)
                    level = data->min;
                data->value = data->told = level;
                gt_slider_update_prop(data, pi);
                _gadtools_UpdateSliderLevelDisplay(gad, level);
                needs_refresh = TRUE;
            }
        }
    }

    /* Handle SCROLLER_KIND:  accepts GTSC_Top, GTSC_Total, GTSC_Visible */
    if (data && data->kind == GT_KIND_SCROLLER && (gad->GadgetType & GTYP_GTYPEMASK) == GTYP_PROPGADGET)
    {
        struct PropInfo *pi = (struct PropInfo *)gad->SpecialInfo;
        if (pi)
        {
            LONG sc_top     = data->value;
            LONG sc_total   = data->max;
            LONG sc_visible = data->min;
            BOOL changed = FALSE;

            tag = gt_find_tagitem(GTSC_Total, taglist);
            if (tag) { sc_total = (LONG)tag->ti_Data; data->max = sc_total; changed = TRUE; }

            tag = gt_find_tagitem(GTSC_Visible, taglist);
            if (tag) { sc_visible = (LONG)tag->ti_Data; data->min = sc_visible; changed = TRUE; }

            tag = gt_find_tagitem(GTSC_Top, taglist);
            if (tag) { sc_top = (LONG)tag->ti_Data; changed = TRUE; }

            if (changed)
            {
                UWORD pot, body;

                data->value = data->told = sc_top;
                gt_scroller_values(sc_top, sc_total, sc_visible, &pot, &body);

                if (pi->Flags & FREEVERT)
                {
                    pi->VertPot  = pot;
                    pi->VertBody = body;
                }
                else
                {
                    pi->HorizPot  = pot;
                    pi->HorizBody = body;
                }

                DPRINTF(LOG_DEBUG, "_gadtools: GT_SetGadgetAttrsA() SCROLLER top=%ld total=%ld visible=%ld pot=%u body=%u\n",
                        sc_top, sc_total, sc_visible, pot, body);
                needs_refresh = TRUE;
            }
        }
    }

    tag = gt_find_tagitem(GA_Disabled, taglist);
    if (tag && !(data && data->kind == GT_KIND_GENERIC))
    {
        struct Gadget *m;
        WORD k;
        for (k = -4; k < (data ? data->nitems : 0); k++)
        {
            m = (k == -4) ? gad : (k == -3) ? (data ? data->arrow_dec : NULL)
              : (k == -2) ? (data ? data->arrow_inc : NULL) : (k == -1) ? (data ? data->lv_prop : NULL)
              : data->items[k];
            /* the scroller of a disabled listview still works (probe gadtools/gtlook) */
            if (!m || (k > -4 && k < 0 && data && data->kind == GT_KIND_LISTVIEW))
                continue;
            if (tag->ti_Data)
                m->Flags |= GFLG_DISABLED;
            else
                m->Flags &= ~GFLG_DISABLED;
        }
        needs_refresh = TRUE;
    }

    if (data && data->magic == GT_DATA_MAGIC)
    {
        switch (data->kind)
        {
            case GT_KIND_MX:
                tag = gt_find_tagitem(GTMX_Active, taglist);
                if (tag && (LONG)tag->ti_Data >= 0 && (LONG)tag->ti_Data < data->max)
                {
                    data->value = (LONG)tag->ti_Data;
                    gt_update_mx_flags(data);
                    needs_refresh = TRUE;
                }
                break;
            case GT_KIND_LISTVIEW:
                tag = gt_find_tagitem(GTLV_Labels, taglist);
                if (tag)
                {
                    data->aux = (APTR)tag->ti_Data;
                    needs_refresh = TRUE;
                }
                tag = gt_find_tagitem(GTLV_Top, taglist);
                if (tag)
                {
                    data->lv_top = (WORD)tag->ti_Data;
                    needs_refresh = TRUE;
                }
                tag = gt_find_tagitem(GTLV_Selected, taglist);
                if (tag)
                {
                    LONG last = gt_list_count((struct List *)data->aux) - 1;

                    data->value = (LONG)tag->ti_Data;
                    if (data->value > last && last >= 0)
                        data->value = last;
                    gt_lv_show_string(data, win, req);
                    needs_refresh = TRUE;
                }
                tag = gt_find_tagitem(GTLV_MakeVisible, taglist);
                if (tag)
                {
                    gt_lv_make_visible(data, (LONG)tag->ti_Data);
                    needs_refresh = TRUE;
                }
                /* nothing changes while the program has the list for itself */
                if (data->aux == (APTR)~0)
                    needs_refresh = FALSE;
                if (needs_refresh)
                {
                    gt_lv_clamp_top(data);
                    gt_lv_update_prop(data);
                }
                break;
            case GT_KIND_PALETTE:
                tag = gt_find_tagitem(GTPA_ColorOffset, taglist);
                if (tag)
                    data->pal_offset = (UWORD)tag->ti_Data;
                tag2 = gt_find_tagitem(GTPA_ColorTable, taglist);
                if (tag2)
                    data->pal_table = (const UBYTE *)tag2->ti_Data;
                if (tag || tag2)
                {
                    gt_palette_find(data);
                    needs_refresh = TRUE;
                }
                tag = gt_find_tagitem(GTPA_Color, taglist);
                if (tag)
                {
                    LONG old = data->value;

                    gt_palette_choose(data, (LONG)tag->ti_Data);
                    data->pal_mark = data->value != old;
                    needs_refresh |= data->pal_mark;
                }
                break;
            case GT_KIND_TEXT:
                needs_refresh |= gt_text_pens(data, taglist);
                tag = gt_find_tagitem(GTTX_Text, taglist);
                if (tag)
                {
                    STRPTR copy = gt_strdup(tag->ti_Data ? (STRPTR)tag->ti_Data : (STRPTR)"");
                    if (copy)
                    {
                        STRPTR old = data->level_buffer;

                        data->level_buffer = copy;
                        if (old)
                            gt_free_drawn(win, old, gt_strlen(old) + 1);
                        needs_refresh = TRUE;
                    }
                }
                break;
            case GT_KIND_NUMBER:
                needs_refresh |= gt_text_pens(data, taglist);
                tag = gt_find_tagitem(GTNM_Number, taglist);
                tag2 = gt_find_tagitem(GTNM_Format, taglist);
                if (tag2 && tag2->ti_Data)
                {
                    STRPTR copy = gt_strdup((STRPTR)tag2->ti_Data);

                    if (copy)
                    {
                        if (data->format)
                            FreeMem(data->format, gt_strlen(data->format) + 1);
                        data->format = copy;
                    }
                }
                if ((tag || tag2) && data->level_buffer)
                {
                    if (tag)
                        data->value = (LONG)tag->ti_Data;
                    gt_format_slider_level(data->level_buffer, 32,
                                           data->format ? data->format : (STRPTR)"%ld", data->value);
                    needs_refresh = TRUE;
                }
                break;
            case GT_KIND_CHECKBOX:
                if (data->value)
                    gad->Flags |= GFLG_SELECTED;
                else
                    gad->Flags &= ~GFLG_SELECTED;
                break;
            default:
                break;
        }
    }

    if (needs_refresh && win)
    {
        BOOL own = data && data->pub && gt_draws_itself(data);

        if ((own || (data && data->pub && data->kind == GT_KIND_SCROLLER)) && !gt_find_tagitem(GA_Disabled, taglist))
            gt_redraw_in(data, win, req, GT_DRAW_SCROLL);
        else
        {
            RefreshGList(data && data->pub ? data->pub : gad, win, req, 1);
            if (own)
                gt_redraw_in(data, win, req, GT_DRAW_LINES);
        }
    }
    if (data && data->kind == GT_KIND_PALETTE)
        data->pal_mark = FALSE;
}

/*
 * Menu Functions
 */

/* Forward declaration */
static void FreeMenuItems(struct MenuItem *item);
void _gadtools_FreeMenus ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                           register struct Menu *menu __asm("a0") );

static void gt_set_menu_error(struct TagItem *taglist, ULONG code)
{
    ULONG *secondary_error;

    secondary_error = (ULONG *)GetTagData(GTMN_SecondaryError, 0, taglist);
    if (secondary_error)
        *secondary_error = code;
}

static BOOL gt_validate_newmenu_array(const struct NewMenu *newmenu)
{
    BOOL have_title = FALSE;
    BOOL have_item = FALSE;
    UBYTE type;

    if (!newmenu)
        return FALSE;

    while (newmenu->nm_Type != NM_END)
    {
        if (newmenu->nm_Type & NM_IGNORE)
        {
            newmenu++;
            continue;
        }

        type = newmenu->nm_Type & ~(MENU_IMAGE | NM_IGNORE);

        switch (type)
        {
            case NM_TITLE:
                have_title = TRUE;
                have_item = FALSE;
                break;

            case NM_ITEM:
                if (!have_title)
                    return FALSE;
                have_item = TRUE;
                break;

            case NM_SUB:
                if (!have_item)
                    return FALSE;
                break;

            default:
                return FALSE;
        }

        newmenu++;
    }

    return have_title;
}

#define GT_SUBMENU_INDICATOR "\xbb"

/* Menu and MenuItem allocations: the GTMENU(ITEM)_USERDATA field, then a
 * tag telling FreeMenus() a menu from an item list (CreateMenus() of a
 * NewMenu array without titles returns the item list itself). */
#define GT_MENU_MAGIC 0x47544D55UL   /* "GTMU" */
#define GT_ITEM_MAGIC 0x47544D49UL   /* "GTMI" */
#define GT_MENU_SIZE (sizeof(struct Menu) + sizeof(APTR) + sizeof(ULONG))
#define GT_ITEM_SIZE (sizeof(struct MenuItem) + sizeof(APTR) + sizeof(ULONG))
#define GT_MENU_MAGIC_OF(m) (((ULONG *)((struct Menu *)(m) + 1))[1])
#define GT_ITEM_MAGIC_OF(i) (((ULONG *)((struct MenuItem *)(i) + 1))[1])

static struct MenuItem *gt_alloc_menuitem(void)
{
    struct MenuItem *item = AllocMem(GT_ITEM_SIZE, MEMF_CLEAR | MEMF_PUBLIC);
    if (item)
        GT_ITEM_MAGIC_OF(item) = GT_ITEM_MAGIC;
    return item;
}

static struct IntuiText *gt_alloc_menu_itext(STRPTR label)
{
    struct IntuiText *itext = AllocMem(sizeof(struct IntuiText), MEMF_CLEAR | MEMF_PUBLIC);

    if (itext)
    {
        itext->DrawMode = JAM1;
        itext->TopEdge = 1;
        itext->IText = label;
    }
    return itext;
}

/* NM_BARLABEL: an image item (AmigaOS 3.1: Flags HIGHNONE, no ITEMTEXT,
 * not ITEMENABLED) whose Image is followed by GT_BAR_MAGIC */
#define GT_BAR_MAGIC 0x47544241UL   /* "GTBA" */

static struct Image *gt_alloc_bar_image(void)
{
    struct Image *im = AllocMem(sizeof(struct Image) + sizeof(ULONG), MEMF_CLEAR | MEMF_PUBLIC);
    if (im)
    {
        /* AmigaOS 3.1: 2,2 and two lines high before the layout */
        im->LeftEdge = 2;
        im->TopEdge = 2;
        im->Height = 2;
        *(ULONG *)(im + 1) = GT_BAR_MAGIC;
    }
    return im;
}

static BOOL gt_is_separator_item(const struct MenuItem *item)
{
    if (!item || (item->Flags & ITEMTEXT) || !item->ItemFill)
        return FALSE;
    return *(ULONG *)((struct Image *)item->ItemFill + 1) == GT_BAR_MAGIC;
}

/*
 * Menu layout (LayoutMenuItemsA / LayoutMenusA).
 *
 * The geometry rules were measured on AmigaOS 3.1 (Phase 220 probes,
 * tests/gadtools/menu_api):
 *  - item height = font YSize + 1, separator height 6; items stack from 0,
 *    sub-items from -1;
 *  - label at LeftEdge 2, or checkmark width + 2 for CHECKIT items, TopEdge 1;
 *  - width = max(label left + label width) + max(right part) + 3, the
 *    right part being gap + Amiga-key width + command char width (COMMSEQ) or
 *    gap + width of the sub-menu indicator, where gap is the font's tf_XSize - 2
 *    (probe gadtools/menufont); the indicator sits at width - 2 -
 *    its own width;
 *  - sub-items start at parent width - parent width / 4 and end at least one
 *    pixel behind the parent;
 *  - old-look checkmark/Amiga-key widths are CHECKWIDTH/COMMWIDTH (hires) or
 *    LOWCHECKWIDTH/LOWCOMMWIDTH, new-look ones come from the DrawInfo images
 *    (15/23 for topaz 8);
 *  - menu titles, in the screen's font whatever the items have: width = text
 *    width + 2 * (BarHBorder - 1), first title at 2, tf_XSize pixels apart,
 *    Menu.TopEdge/Height stay 0; top-level items are at least title width
 *    + 1 wide.
 */
struct gt_menu_layout
{
    struct RastPort rp;
    struct TextFont *font;
    struct TextAttr *textattr;
    UBYTE front_pen;
    BOOL newlook;
    WORD check_width;
    WORD comm_width;
    WORD item_height;
    WORD max_bottom;        /* of an item below the menu bar, 0: anywhere */
};

static __attribute__((noinline)) WORD gt_menu_text_width(struct gt_menu_layout *ml, CONST_STRPTR text)
{
    if (!text || text == (CONST_STRPTR)NM_BARLABEL)
        return 0;
    return (WORD)TextLength(&ml->rp, (STRPTR)text, gt_strlen(text));
}

static void gt_menu_layout_init(struct gt_menu_layout *ml, struct VisualInfo *vi,
                                struct TagItem *taglist, BOOL *ok)
{
    struct Screen *screen = vi ? vi->vi_Screen : NULL;
    struct DrawInfo *dri = vi ? vi->vi_DrawInfo : NULL;
    BOOL newlook = (BOOL)GetTagData(GTMN_NewLookMenus, FALSE, taglist);
    /* an RTG screen's ViewPort.Modes holds the low word of its mode ID:
     * its resolution is SCREENHIRES (gallery-rtg-menus-old) */
    BOOL hires = screen ? ((screen->ViewPort.Modes & HIRES) != 0 ||
                           (lxa_rtg_is(&screen->BitMap) && (screen->Flags & SCREENHIRES))) : TRUE;
    struct Image *check = (struct Image *)GetTagData(GTMN_Checkmark, 0, taglist);
    struct Image *amigakey_img = (struct Image *)GetTagData(GTMN_AmigaKey, 0, taglist);
    UBYTE default_pen = 0;

    ml->max_bottom = 0;
    InitRastPort(&ml->rp);
    ml->textattr = (struct TextAttr *)GetTagData(GTMN_TextAttr, 0, taglist);
    if (!ml->textattr && screen)
        ml->textattr = screen->Font;
    ml->font = ml->textattr ? OpenFont(ml->textattr) : NULL;
    if (ml->font)
        SetFont(&ml->rp, ml->font);
    else if (GfxBase->DefaultFont)
        SetFont(&ml->rp, GfxBase->DefaultFont);
    ml->item_height = ml->rp.TxHeight + 1;

    if (dri && dri->dri_NumPens > BARDETAILPEN)
        default_pen = (UBYTE)dri->dri_Pens[newlook ? BARDETAILPEN : DETAILPEN];
    else
        default_pen = newlook ? 1 : 0;
    ml->front_pen = (UBYTE)GetTagData(GTMN_FrontPen, default_pen, taglist);
    ml->newlook = newlook;

    if (newlook)
    {
        if (!check && dri)
            check = dri->dri_CheckMark;
        if (!amigakey_img && dri)
            amigakey_img = dri->dri_AmigaKey;
        ml->check_width = check ? check->Width : 15;
        ml->comm_width = amigakey_img ? amigakey_img->Width : 23;
    }
    else
    {
        ml->check_width = check ? check->Width : (hires ? CHECKWIDTH : LOWCHECKWIDTH);
        ml->comm_width = amigakey_img ? amigakey_img->Width : (hires ? COMMWIDTH : LOWCOMMWIDTH);
    }

    if (ok)
        *ok = TRUE;
}

static void gt_menu_layout_done(struct gt_menu_layout *ml)
{
    if (ml->font)
        CloseFont(ml->font);
    ml->font = NULL;
}

static BOOL gt_layout_menu_item_chain(struct gt_menu_layout *ml, struct MenuItem *firstitem,
                                      WORD left_edge, WORD top_edge, WORD min_width,
                                      WORD max_bottom);

/* height of an item: separators 6, image items one line below the image
 * (AmigaOS 3.1), text items the font height + 1 */
static WORD gt_menu_item_height(struct gt_menu_layout *ml, struct MenuItem *item)
{
    if (gt_is_separator_item(item))
        return 6;
    if (!(item->Flags & ITEMTEXT) && item->ItemFill)
    {
        struct Image *im = (struct Image *)item->ItemFill;
        return (WORD)(im->TopEdge + im->Height);
    }
    return ml->item_height;
}

/* width of the items first .. stop (exclusive) */
static WORD gt_menu_column_width(struct gt_menu_layout *ml, struct MenuItem *first,
                                 struct MenuItem *stop, WORD min_width)
{
    struct MenuItem *item;
    WORD max_label = 0, max_right = 0, gap = ml->rp.TxWidth - 2;
    WORD width;

    for (item = first; item != stop; item = item->NextItem)
    {
        WORD left = 2, text = 0, right = 0;

        if (gt_is_separator_item(item))
            continue;
        if (item->Flags & CHECKIT)
            left = ml->check_width + 2;
        if ((item->Flags & ITEMTEXT) && item->ItemFill)
            text = gt_menu_text_width(ml, ((struct IntuiText *)item->ItemFill)->IText);
        else if (item->ItemFill)
            text = ((struct Image *)item->ItemFill)->Width;
        if ((item->Flags & ITEMTEXT) && item->ItemFill && !item->SubItem &&
            ((struct IntuiText *)item->ItemFill)->NextText)
            /* NM_COMMANDSTRING: the command text right-aligned */
            right = gap + gt_menu_text_width(ml, ((struct IntuiText *)item->ItemFill)->NextText->IText);
        if (item->Flags & COMMSEQ)
        {
            char cmd[2];
            cmd[0] = (char)item->Command;
            cmd[1] = 0;
            right = gap + ml->comm_width + gt_menu_text_width(ml, (CONST_STRPTR)cmd);
        }
        if (item->SubItem)
        {
            WORD sub = gap + gt_menu_text_width(ml, (CONST_STRPTR)GT_SUBMENU_INDICATOR);
            if (sub > right)
                right = sub;
        }
        if (left + text > max_label)
            max_label = left + text;
        if (right > max_right)
            max_right = right;
    }
    if (max_label == 0)
        max_label = 2;

    width = max_label + max_right + 3;
    if (width < min_width)
        width = min_width;
    return width;
}

static BOOL gt_layout_menu_column(struct gt_menu_layout *ml, struct MenuItem *first,
                                  struct MenuItem *stop, WORD left_edge, WORD top_edge, WORD width)
{
    struct MenuItem *item;
    WORD y = top_edge;

    for (item = first; item != stop; item = item->NextItem)
    {
        item->LeftEdge = left_edge;
        item->TopEdge = y;
        item->Width = width;
        item->Height = gt_menu_item_height(ml, item);
        if (gt_is_separator_item(item))
        {
            struct Image *im = (struct Image *)item->ItemFill;
            im->LeftEdge = 2;
            im->TopEdge = 2;
            im->Width = width - 4;
            im->Height = 2;
            im->PlaneOnOff = ml->newlook ? ml->front_pen : 0;
        }
        else if (!(item->Flags & ITEMTEXT) && item->ItemFill)
        {
            /* image items (AmigaOS 3.1): image at 2,1, item one line taller */
            struct Image *im = (struct Image *)item->ItemFill;
            im->LeftEdge = (item->Flags & CHECKIT) ? ml->check_width + 2 : 2;
        }

        if ((item->Flags & ITEMTEXT) && item->ItemFill)
        {
            struct IntuiText *it = (struct IntuiText *)item->ItemFill;

            it->FrontPen = ml->front_pen;
            it->BackPen = 0;
            it->ITextFont = ml->textattr;
            it->LeftEdge = gt_is_separator_item(item) ? 2 : ((item->Flags & CHECKIT) ? ml->check_width + 2 : 2);
            it->TopEdge = gt_is_separator_item(item) ? 0 : 1;
            if (it->NextText)
            {
                struct IntuiText *ind = it->NextText;

                ind->FrontPen = ml->front_pen;
                ind->ITextFont = ml->textattr;
                ind->TopEdge = 1;
                ind->LeftEdge = width - 2 - gt_menu_text_width(ml, ind->IText);
            }
        }

        if (item->SubItem)
        {
            struct MenuItem *it;
            WORD up = 0;

            if (!gt_layout_menu_item_chain(ml, item->SubItem, width - width / 4, -1, width / 4 + 1,
                                           ml->max_bottom ? ml->max_bottom - 1 : 0))
                return FALSE;
            /* a sub-menu that would leave the bottom of the screen moves up
             * (probe gadtools/menufit) */
            for (it = item->SubItem; it && ml->max_bottom; it = it->NextItem)
                if (y + it->TopEdge + it->Height - ml->max_bottom > up)
                    up = y + it->TopEdge + it->Height - ml->max_bottom;
            for (it = item->SubItem; it && up; it = it->NextItem)
                it->TopEdge -= up;
        }

        y += item->Height;
    }

    return TRUE;
}

/*
 * Lay out an item chain.  With max_bottom > 0 (top-level items) the chain
 * continues in a new column, 8 pixels right of the previous one, before an
 * item would end below max_bottom; every column is as wide as its own
 * widest item (AmigaOS 3.1, probe gadtools/menufit; Scout's "List" menu).
 */
static BOOL gt_layout_menu_item_chain(struct gt_menu_layout *ml, struct MenuItem *firstitem,
                                      WORD left_edge, WORD top_edge, WORD min_width,
                                      WORD max_bottom)
{
    struct MenuItem *first = firstitem;

    while (first)
    {
        struct MenuItem *stop = first->NextItem;
        WORD y = top_edge + gt_menu_item_height(ml, first);
        WORD width;

        while (stop)
        {
            WORD h = gt_menu_item_height(ml, stop);
            if (max_bottom > 0 && y + h > max_bottom)
                break;
            y += h;
            stop = stop->NextItem;
        }
        width = gt_menu_column_width(ml, first, stop, min_width);
        if (!gt_layout_menu_column(ml, first, stop, left_edge, top_edge, width))
            return FALSE;
        left_edge += width + 8;
        first = stop;
    }
    return TRUE;
}

/* CreateMenusA - Create menus from NewMenu array
 *
 * Parses the NewMenu array and creates the corresponding Menu and MenuItem
 * structures. The menu hierarchy is:
 *   Menu (title bar entry) -> MenuItem (dropdown item) -> SubItem (submenu item)
 */
struct Menu * _gadtools_CreateMenusA ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                                       register struct NewMenu *newmenu __asm("a0"),
                                       register struct TagItem *taglist __asm("a1") )
{
    struct Menu *firstMenu = NULL;
    struct Menu *currentMenu = NULL;
    struct Menu *lastMenu = NULL;
    struct MenuItem *currentItem = NULL;
    struct MenuItem *lastItem = NULL;
    struct MenuItem *lastSubItem = NULL;
    struct IntuiText *itext;
    struct NewMenu *nm;
    BOOL menu_image;
    UBYTE front_pen = (UBYTE)GetTagData(GTMN_FrontPen, 0, taglist);
    struct Menu fake;     /* holds an item list without titles */
    BOOL items_only = FALSE;

    DPRINTF (LOG_DEBUG, "_gadtools: CreateMenusA() newmenu=0x%08lx\n", (ULONG)newmenu);

    if (!newmenu)
        return NULL;

    gt_set_menu_error(taglist, 0);

    {
        struct NewMenu *f = newmenu;
        while (f->nm_Type != NM_END && (f->nm_Type & NM_IGNORE))
            f++;
        if ((f->nm_Type & ~MENU_IMAGE) == NM_ITEM)
        {
            /* items without a title: the item list for LayoutMenuItems() */
            items_only = TRUE;
            for (f = newmenu; f->nm_Type != NM_END; f++)
                if (!(f->nm_Type & NM_IGNORE) && f->nm_Type == NM_TITLE)
                    items_only = FALSE;
        }
    }
    if (items_only)
    {
        memset(&fake, 0, sizeof(fake));
        firstMenu = currentMenu = lastMenu = &fake;
    }
    else if (!gt_validate_newmenu_array(newmenu))
    {
        gt_set_menu_error(taglist, GTMENU_INVALID);
        return NULL;
    }

    /* Second pass: create the menu structures */
    for (nm = newmenu; nm->nm_Type != NM_END; nm++) {
        UBYTE type;

        if (nm->nm_Type & NM_IGNORE)
            continue;

        menu_image = ((nm->nm_Type & MENU_IMAGE) != 0);
        type = nm->nm_Type & ~(MENU_IMAGE | NM_IGNORE);

        DPRINTF (LOG_DEBUG, "_gadtools: CreateMenusA: type=%d label='%s'\n",
                 type, nm->nm_Label ? (nm->nm_Label == (STRPTR)-1 ? "(bar)" : (char*)nm->nm_Label) : "(null)");

        switch (type) {
            case NM_TITLE: {
                /* Create a new Menu structure */
                struct Menu *menu = AllocMem(GT_MENU_SIZE, MEMF_CLEAR | MEMF_PUBLIC);
                if (!menu) {
                    /* Out of memory - free what we have and return NULL */
                    gt_set_menu_error(taglist, GTMENU_NOMEM);
                    if (items_only)
                        FreeMenuItems(fake.FirstItem);
                    else if (firstMenu)
                        _gadtools_FreeMenus(GadToolsBase, firstMenu);
                    return NULL;
                }

                /* Geometry stays 0 until LayoutMenusA() (AmigaOS 3.1). */
                GT_MENU_MAGIC_OF(menu) = GT_MENU_MAGIC;
                menu->Flags = MENUENABLED;
                menu->MenuName = nm->nm_Label;
                menu->FirstItem = NULL;
                menu->NextMenu = NULL;

                /* Apply flags from NewMenu */
                if (nm->nm_Flags & NM_MENUDISABLED)
                    menu->Flags &= ~MENUENABLED;

                /* Link to menu chain */
                if (!firstMenu) {
                    firstMenu = menu;
                } else if (lastMenu) {
                    lastMenu->NextMenu = menu;
                }
                GTMENU_USERDATA(menu) = nm->nm_UserData;
                lastMenu = menu;
                currentMenu = menu;
                currentItem = NULL;
                lastItem = NULL;
                lastSubItem = NULL;
                break;
            }

            case NM_ITEM: {
                /* Create a MenuItem for the current menu */
                struct MenuItem *item;

                if (!currentMenu) {
                    DPRINTF (LOG_ERROR, "_gadtools: CreateMenusA: NM_ITEM without NM_TITLE!\n");
                    gt_set_menu_error(taglist, GTMENU_INVALID);
                    if (items_only)
                        FreeMenuItems(fake.FirstItem);
                    else if (firstMenu)
                        _gadtools_FreeMenus(GadToolsBase, firstMenu);
                    return NULL;
                }

                item = gt_alloc_menuitem();
                if (!item) {
                    gt_set_menu_error(taglist, GTMENU_NOMEM);
                    if (items_only)
                        FreeMenuItems(fake.FirstItem);
                    else if (firstMenu)
                        _gadtools_FreeMenus(GadToolsBase, firstMenu);
                    return NULL;
                }

                /* Geometry stays 0 until LayoutMenuItemsA() (AmigaOS 3.1). */
                item->Flags = ITEMTEXT | ITEMENABLED | HIGHCOMP;
                item->MutualExclude = nm->nm_MutualExclude;
                item->NextItem = NULL;
                item->SubItem = NULL;
                item->Command = 0;

                /* Handle bar label (separator) */
                if (nm->nm_Label == NM_BARLABEL) {
                    item->ItemFill = gt_alloc_bar_image();
                    item->Flags = HIGHNONE;   /* image item, not selectable */
                } else if (menu_image) {
                    item->ItemFill = (APTR)nm->nm_Label;
                    item->Flags &= ~ITEMTEXT;
                    if (item->ItemFill)
                        ((struct Image *)item->ItemFill)->TopEdge = 1;
                } else {
                    /* Create IntuiText for the label */
                    itext = gt_alloc_menu_itext((STRPTR)nm->nm_Label);
                    if (itext)
                        itext->FrontPen = front_pen;
                    item->ItemFill = itext;
                }

                /* Handle command key */
                if (nm->nm_CommKey && nm->nm_CommKey[0]) {
                    if ((nm->nm_Flags & NM_COMMANDSTRING) && (item->Flags & ITEMTEXT) && item->ItemFill) {
                        /* the whole string, drawn right-aligned (V39) */
                        struct IntuiText *ct = gt_alloc_menu_itext((STRPTR)nm->nm_CommKey);
                        if (ct)
                            ct->FrontPen = front_pen;
                        ((struct IntuiText *)item->ItemFill)->NextText = ct;
                    } else {
                        item->Flags |= COMMSEQ;
                        item->Command = nm->nm_CommKey[0];
                    }
                }

                /* Handle checkmark */
                if (nm->nm_Flags & CHECKIT) {
                    item->Flags |= CHECKIT;
                    if (nm->nm_Flags & CHECKED)
                        item->Flags |= CHECKED;
                    if (nm->nm_Flags & MENUTOGGLE)
                        item->Flags |= MENUTOGGLE;
                }

                /* Handle disabled items */
                if (nm->nm_Flags & NM_ITEMDISABLED)
                    item->Flags &= ~ITEMENABLED;

                /* Store user data */
                /* Note: On real AmigaOS, UserData is stored in an extended structure */

                /* Link to menu */
                if (!currentMenu->FirstItem) {
                    currentMenu->FirstItem = item;
                } else if (lastItem) {
                    lastItem->NextItem = item;
                }
                GTMENUITEM_USERDATA(item) = nm->nm_UserData;
                lastItem = item;
                currentItem = item;
                lastSubItem = NULL;
                break;
            }

            case NM_SUB: {
                /* Create a sub-menu item for the current item */
                struct MenuItem *subitem;

                if (!currentItem) {
                    DPRINTF (LOG_ERROR, "_gadtools: CreateMenusA: NM_SUB without NM_ITEM!\n");
                    gt_set_menu_error(taglist, GTMENU_INVALID);
                    if (items_only)
                        FreeMenuItems(fake.FirstItem);
                    else if (firstMenu)
                        _gadtools_FreeMenus(GadToolsBase, firstMenu);
                    return NULL;
                }

                subitem = gt_alloc_menuitem();
                if (!subitem) {
                    gt_set_menu_error(taglist, GTMENU_NOMEM);
                    if (items_only)
                        FreeMenuItems(fake.FirstItem);
                    else if (firstMenu)
                        _gadtools_FreeMenus(GadToolsBase, firstMenu);
                    return NULL;
                }

                subitem->Flags = ITEMTEXT | ITEMENABLED | HIGHCOMP;
                subitem->MutualExclude = nm->nm_MutualExclude;
                subitem->NextItem = NULL;
                subitem->SubItem = NULL;
                subitem->Command = 0;

                /* Handle bar label (separator) */
                if (nm->nm_Label == NM_BARLABEL) {
                    subitem->ItemFill = gt_alloc_bar_image();
                    subitem->Flags = HIGHNONE;
                } else if (menu_image) {
                    subitem->ItemFill = (APTR)nm->nm_Label;
                    subitem->Flags &= ~ITEMTEXT;
                    if (subitem->ItemFill)
                        ((struct Image *)subitem->ItemFill)->TopEdge = 1;
                } else {
                    itext = gt_alloc_menu_itext((STRPTR)nm->nm_Label);
                    if (itext)
                        itext->FrontPen = front_pen;
                    subitem->ItemFill = itext;
                }

                /* Handle command key */
                if (nm->nm_CommKey && nm->nm_CommKey[0]) {
                    if ((nm->nm_Flags & NM_COMMANDSTRING) && (subitem->Flags & ITEMTEXT) && subitem->ItemFill) {
                        /* the whole string, drawn right-aligned (V39) */
                        struct IntuiText *ct = gt_alloc_menu_itext((STRPTR)nm->nm_CommKey);
                        if (ct)
                            ct->FrontPen = front_pen;
                        ((struct IntuiText *)subitem->ItemFill)->NextText = ct;
                    } else {
                        subitem->Flags |= COMMSEQ;
                        subitem->Command = nm->nm_CommKey[0];
                    }
                }

                /* Handle checkmark and flags */
                if (nm->nm_Flags & CHECKIT) {
                    subitem->Flags |= CHECKIT;
                    if (nm->nm_Flags & CHECKED)
                        subitem->Flags |= CHECKED;
                    if (nm->nm_Flags & MENUTOGGLE)
                        subitem->Flags |= MENUTOGGLE;
                }

                if (nm->nm_Flags & NM_ITEMDISABLED)
                    subitem->Flags &= ~ITEMENABLED;

                /* Link to parent item */
                if (!currentItem->SubItem) {
                    /* The parent's label gets the sub-menu indicator as
                     * NextText (AmigaOS 3.1: "\xbb", placed by layout). */
                    if ((currentItem->Flags & ITEMTEXT) && currentItem->ItemFill &&
                        !gt_is_separator_item(currentItem))
                        ((struct IntuiText *)currentItem->ItemFill)->NextText =
                            gt_alloc_menu_itext((STRPTR)GT_SUBMENU_INDICATOR);
                    currentItem->SubItem = subitem;
                } else if (lastSubItem) {
                    lastSubItem->NextItem = subitem;
                }
                GTMENUITEM_USERDATA(subitem) = nm->nm_UserData;
                lastSubItem = subitem;
                break;
            }
        }
    }

    if (items_only)
        return (struct Menu *)fake.FirstItem;
    DPRINTF (LOG_DEBUG, "_gadtools: CreateMenusA() -> 0x%08lx\n", (ULONG)firstMenu);
    return firstMenu;
}

/* Helper: Free a chain of menu items recursively */
static void FreeMenuItems(struct MenuItem *item)
{
    while (item) {
        struct MenuItem *next = item->NextItem;

        /* Free sub-items first */
        if (item->SubItem) {
            FreeMenuItems(item->SubItem);
        }

        if (gt_is_separator_item(item))
            FreeMem(item->ItemFill, sizeof(struct Image) + sizeof(ULONG));

        /* Free the IntuiText (and sub-menu indicator) if we created one */
        if ((item->Flags & ITEMTEXT) && item->ItemFill) {
            struct IntuiText *it = (struct IntuiText *)item->ItemFill;
            if (it->NextText)
                FreeMem(it->NextText, sizeof(struct IntuiText));
            FreeMem(it, sizeof(struct IntuiText));
        }

        FreeMem(item, GT_ITEM_SIZE);
        item = next;
    }
}

/* FreeMenus - Free menus created by CreateMenusA */
void _gadtools_FreeMenus ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                           register struct Menu *menu __asm("a0") )
{
    DPRINTF (LOG_DEBUG, "_gadtools: FreeMenus() menu=0x%08lx\n", (ULONG)menu);

    if (menu && GT_MENU_MAGIC_OF(menu) != GT_MENU_MAGIC && GT_ITEM_MAGIC_OF(menu) == GT_ITEM_MAGIC)
    {
        FreeMenuItems((struct MenuItem *)menu);
        return;
    }

    while (menu) {
        struct Menu *nextMenu = menu->NextMenu;

        /* Free all items in this menu */
        if (menu->FirstItem) {
            FreeMenuItems(menu->FirstItem);
        }

        /* Free the menu itself */
        FreeMem(menu, GT_MENU_SIZE);
        menu = nextMenu;
    }
}

/* LayoutMenuItemsA - Layout menu items */
LONG _gadtools_LayoutMenuItemsA ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                                  register struct MenuItem *firstitem __asm("a0"),
                                  register APTR vi __asm("a1"),
                                  register struct TagItem *taglist __asm("a2") )
{
    struct gt_menu_layout ml;
    BOOL ok;

    DPRINTF (LOG_DEBUG, "_gadtools: LayoutMenuItemsA()\n");

    if (!firstitem)
        return FALSE;

    gt_menu_layout_init(&ml, (struct VisualInfo *)vi, taglist, &ok);
    ok = gt_layout_menu_item_chain(&ml, firstitem, 0, 0, 0, 0);
    gt_menu_layout_done(&ml);
    return ok;
}

/* LayoutMenusA - Layout entire menu structure */
LONG _gadtools_LayoutMenusA ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                              register struct Menu *firstmenu __asm("a0"),
                              register APTR vi __asm("a1"),
                              register struct TagItem *taglist __asm("a2") )
{
    struct Menu *menu;
    struct gt_menu_layout ml;
    struct TextFont *items_font, *titles_font;
    WORD left = 2;
    BOOL ok = TRUE;

    DPRINTF (LOG_DEBUG, "_gadtools: LayoutMenusA()\n");

    if (!firstmenu)
        return FALSE;

    gt_menu_layout_init(&ml, (struct VisualInfo *)vi, taglist, &ok);
    items_font = titles_font = ml.rp.Font;
    if (vi && ((struct VisualInfo *)vi)->vi_DrawInfo)
        titles_font = ((struct VisualInfo *)vi)->vi_DrawInfo->dri_Font;

    for (menu = firstmenu; menu && ok; menu = menu->NextMenu)
    {
        struct Screen *scr = vi ? ((struct VisualInfo *)vi)->vi_Screen : NULL;
        WORD max_bottom = 0;

        menu->LeftEdge = left;
        SetFont(&ml.rp, titles_font);
        menu->Width = gt_menu_text_width(&ml, menu->MenuName) + (scr ? 2 * (scr->BarHBorder - 1) : 8);
        SetFont(&ml.rp, items_font);

        /* items that would leave the bottom of the screen continue in a new
         * column (probe gadtools/menufit) */
        if (scr)
            max_bottom = scr->Height - scr->BarHeight - 1 - scr->MenuVBorder;
        ml.max_bottom = max_bottom;
        if (menu->FirstItem)
            ok = gt_layout_menu_item_chain(&ml, menu->FirstItem, 0, 0, menu->Width + 1, max_bottom);

        /* AmigaOS 3.1 keeps a menu inside the screen, right edge at most
         * Width - 2 * MenuHBorder - 1 (probe gadtools/menufit; ADPro,
         * MaxonBASIC, devpac-edit golden): the items move left as a block,
         * then each sub-menu that would still leave the screen moves left */
        if (ok && scr)
        {
            WORD limit = scr->Width - menu->LeftEdge - 2 * scr->MenuHBorder - 1;
            WORD right = 0;
            struct MenuItem *it, *sub;

            for (it = menu->FirstItem; it; it = it->NextItem)
                if (it->LeftEdge + it->Width > right)
                    right = it->LeftEdge + it->Width;
            if (right > limit)
                for (it = menu->FirstItem; it; it = it->NextItem)
                    it->LeftEdge -= right - limit;

            for (it = menu->FirstItem; it; it = it->NextItem)
            {
                WORD over = 0;

                for (sub = it->SubItem; sub; sub = sub->NextItem)
                    if (it->LeftEdge + sub->LeftEdge + sub->Width - limit > over)
                        over = it->LeftEdge + sub->LeftEdge + sub->Width - limit;
                for (sub = it->SubItem; sub && over; sub = sub->NextItem)
                    sub->LeftEdge -= over;
            }
        }

        left += menu->Width + titles_font->tf_XSize;
    }

    gt_menu_layout_done(&ml);
    return ok;
}

/*
 * Event Handling Functions
 */

/* GadTools hands the application a private copy of every IntuiMessage
 * (AmigaOS 3.1: GT_GetIMsg()/GT_FilterIMsg() never return the original
 * pointer; GT_PostFilterIMsg() maps the copy back to the original). */
#define GT_IMSG_MAGIC 0x47544D53UL

struct GTIMsgCopy {
    struct ExtIntuiMessage  copy;
    struct IntuiMessage    *original;
    ULONG                   magic;
};

static struct GTIMsgCopy *gt_imsg_copy(struct IntuiMessage *imsg)
{
    struct GTIMsgCopy *c = (struct GTIMsgCopy *)imsg;

    if (c && c->magic == GT_IMSG_MAGIC)
        return c;
    return NULL;
}

/*
 * What a GadTools gadget does while the select button is down on it is done by
 * its program, in GT_GetIMsg() or GT_FilterIMsg(), and by the messages alone
 * (AmigaOS 3.1, probes gadtools/arrow*, list*; a program that uses GetMsg() sees
 * none of it):
 *
 * - An arrow moves by one when it is pressed, and by one with every IntuiTick
 *   from the fifth on while the pointer is on it.  The program gets none of these
 *   ticks; one that moved a scroller becomes an IDCMP_MOUSEMOVE with the new Top.
 * - The line under the pointer is the selected one of a listview; above and below
 *   the list each tick, and the release, scrolls by one.  The program gets
 *   nothing before IDCMP_GADGETUP, also when the button is released elsewhere.
 * - Messages of the gadgets of a group come from the one that CreateGadget()
 *   returned.  GA_Immediate and GA_RelVerify of a slider or scroller say whether
 *   the program gets IDCMP_GADGETDOWN and GADGETUP; if not, a press that changes
 *   the level is an IDCMP_MOUSEMOVE.  Listviews and palettes send GADGETUP only.
 * - From its IDCMP_GADGETDOWN to its GADGETUP the window's moves are the knob's:
 *   the program gets those that change the level (probe gadtools/filtercode).
 *
 * Code is written into Intuition's message, too (same probe): that of the
 * program's message, whatever it is then, when that is given back, and at once the
 * level of a slider or scroller, or the top line of a listview, when the program
 * does not get a message of its knob or arrows.  No other field is.
 */
#define GT_HELD_TICKS   4       /* these pass before an arrow repeats */

/* the group whose gadget is held in the window; not in a requester (what 3.1 does
 * there is not measured, see the roadmap: GadTools gadgets in a plain Request()) */
static struct GTGadgetData *gt_held(struct Window *win)
{
    struct GTGadgetData *data = NULL;
    struct Gadget *g;

    Forbid();
    for (g = win ? win->FirstGadget : NULL; g; g = g->NextGadget)
        if ((data = gt_get_data(g)) != NULL && data->held)
            break;
    Permit();
    return g ? data : NULL;
}

static void gt_redraw(struct GTGadgetData *data, struct Window *win, UBYTE part)
{
    if (win)
        gt_redraw_in(data, win, NULL, part);
}

/* the held arrow moves by one, if there is room */
static BOOL gt_arrow_step(struct GTGadgetData *data, struct Window *win)
{
    WORD d = data->held == data->arrow_dec ? -1 : 1, lv_top = data->lv_top;
    LONG top = data->value + d;

    if (data->kind == GT_KIND_LISTVIEW)
    {
        if (data->aux == (APTR)~0)
            return FALSE;
        data->lv_top += d;
        gt_lv_clamp_top(data);
        if (data->lv_top == lv_top)
            return FALSE;
        gt_lv_update_prop(data);
    }
    else
    {
        if (top > data->max - data->min)
            top = data->max - data->min;
        if (top < 0)
            top = 0;
        if (top == data->value)
            return FALSE;
        data->value = top;
        gt_scroller_update_prop(data);
    }
    gt_redraw(data, win, GT_DRAW_SCROLL);
    return TRUE;
}

/* the held list area follows the pointer, which counts where it is now (not where
 * it was at the time of the message); scroll: also when it is above or below */
static void gt_lv_follow(struct GTGadgetData *data, struct Window *win, BOOL scroll)
{
    LONG count = gt_list_count((struct List *)data->aux), old = data->value, item;
    WORD top = data->lv_top, vis = gt_lv_visible(data), y;

    if (!count || !vis || !win)
        return;
    y = win->MouseY - data->main->TopEdge - (win->Flags & WFLG_GIMMEZEROZERO ? win->BorderTop : 0);
    if (y >= 0 && y < data->main->Height)
        item = top + y / gt_lv_item_height(data);
    else if (!scroll)
        return;
    else
    {
        data->lv_top += y < 0 ? -1 : 1;
        gt_lv_clamp_top(data);
        item = data->lv_top + (y < 0 ? 0 : vis - 1);
    }
    if (item >= count)
        item = count - 1;
    if (!data->lv_readonly)
        data->value = item;
    if (data->lv_top != top)
        gt_lv_update_prop(data);
    else if (data->value == old)
        return;
    gt_redraw(data, win, data->lv_top != top ? GT_DRAW_SCROLL : GT_DRAW_LINES);
    if (data->value != old)
        gt_lv_show_string(data, win, NULL);
}

/* the button is released: TRUE if a line was selected */
static BOOL gt_lv_release(struct GTGadgetData *data, struct Window *win, struct IntuiMessage *m)
{
    gt_lv_follow(data, win, TRUE);
    data->held = NULL;
    if (data->lv_readonly || !gt_list_count((struct List *)data->aux))
        return FALSE;
    m->Class = IDCMP_GADGETUP;
    m->Code = (UWORD)data->value;
    m->IAddress = (APTR)data->pub;
    if (!data->lv_showsel)
    {
        data->value = ~0;
        gt_redraw(data, win, GT_DRAW_LINES);
    }
    return TRUE;
}

/* a slider, or what is dragged in a scroller or listview */
static BOOL gt_is_knob(const struct GTGadgetData *data, const struct Gadget *g)
{
    return g == data->lv_prop ||
           (g == data->main && (data->kind == GT_KIND_SLIDER || data->kind == GT_KIND_SCROLLER));
}

/* a message of one of the gadgets of the group; FALSE: the program does not get it */
static BOOL gt_gadget_imsg(struct GTGadgetData *data, struct Gadget *g, struct IntuiMessage *m)
{
    BOOL arrow = g == data->arrow_dec || g == data->arrow_inc;
    BOOL down = m->Class == IDCMP_GADGETDOWN, up = m->Class == IDCMP_GADGETUP, news;
    struct Window *win = m->IDCMPWindow;

    if (gt_is_knob(data, g) && (down || up))
        data->held = down ? g : NULL;

    if (arrow || (data->kind == GT_KIND_LISTVIEW && g == data->main))
    {
        if (down)
        {
            data->held = g;
            data->held_ticks = 0;
        }
        if (down && arrow)
            gt_arrow_step(data, win);
        else if (down)
        {
            if (!data->lv_showsel)
                data->value = ~0;
            gt_lv_follow(data, win, TRUE);
        }
        else if (up && !arrow)
            return gt_lv_release(data, win, m);
        else if (up)
            data->held = NULL;
    }
    else if (data->kind == GT_KIND_LISTVIEW && data->lv_prop && data->lv_prop->SpecialInfo)
    {
        WORD top = data->lv_top;

        data->lv_top = (WORD)_gadtools_PropLevel(data->lv_prop);
        gt_lv_clamp_top(data);
        if (data->lv_top != top)
            gt_redraw(data, win, GT_DRAW_LINES);
    }

    switch (data->kind)
    {
        case GT_KIND_LISTVIEW:
            if (g != data->main)
                m->Code = (UWORD)data->lv_top;
            return FALSE;       /* scrolling it is GadTools' business */
        case GT_KIND_PALETTE:
            if (down)
                return FALSE;
            m->Code = (UWORD)data->value;
            break;
        case GT_KIND_SCROLLER:
            if (!arrow && data->main->SpecialInfo)
                data->value = _gadtools_PropLevel(data->main);
            m->Code = (UWORD)data->value;
            /* fall through */
        case GT_KIND_SLIDER:
            if (data->kind == GT_KIND_SLIDER && data->main->SpecialInfo)
                m->Code = (UWORD)_gadtools_PropLevel(data->main);
            news = (WORD)m->Code != (WORD)data->told;
            data->told = (WORD)m->Code;
            if (up ? !data->tell_up : !news && !(down && data->tell_down))
                return FALSE;
            if (down && !data->tell_down)
                m->Class = IDCMP_MOUSEMOVE;
            break;
    }
    m->IAddress = (APTR)data->pub;
    return TRUE;
}

/* FALSE: GadTools consumed the message */
static BOOL gt_translate_imsg(struct IntuiMessage *m)
{
    struct Window *win = m->IDCMPWindow;
    struct GTGadgetData *held, *data = NULL;
    BOOL area;

    if (!(m->Class & (IDCMP_GADGETUP | IDCMP_GADGETDOWN | IDCMP_MOUSEMOVE | IDCMP_MOUSEBUTTONS |
                      IDCMP_INTUITICKS)))
        return TRUE;
    held = gt_held(win);
    if (m->Class & (IDCMP_GADGETUP | IDCMP_GADGETDOWN))
        data = gt_get_data((struct Gadget *)m->IAddress);
    if (m->Class == IDCMP_GADGETDOWN && held)
        held->held = NULL;      /* nothing has told of its release */
    if (data && data->pub)
        return gt_gadget_imsg(data, (struct Gadget *)m->IAddress, m);
    if (!held)
        return TRUE;
    if (gt_is_knob(held, held->held))
    {
        if (m->Class == IDCMP_MOUSEMOVE)
            return gt_gadget_imsg(held, held->held, m);
        if (m->Class == IDCMP_MOUSEBUTTONS && m->Code == SELECTUP)
            held->held = NULL;
        return TRUE;
    }

    area = held->held == held->main;
    switch (m->Class)
    {
        case IDCMP_MOUSEMOVE:
            if (area)
                gt_lv_follow(held, win, FALSE);
            return !area;
        case IDCMP_MOUSEBUTTONS:
            if (m->Code != SELECTUP)
                return TRUE;
            if (area)
                return gt_lv_release(held, win, m);
            held->held = NULL;
            return TRUE;
        case IDCMP_INTUITICKS:
            if (area)
                gt_lv_follow(held, win, TRUE);
            else if (held->held_ticks < GT_HELD_TICKS)
                held->held_ticks++;
            else if (held->held->Flags & GFLG_SELECTED)
            {
                BOOL moved = gt_arrow_step(held, win), scroller = held->kind == GT_KIND_SCROLLER;

                m->Code = (UWORD)(scroller ? held->value : held->lv_top);
                if (moved && scroller)
                {
                    held->told = held->value;
                    m->Class = IDCMP_MOUSEMOVE;
                    m->IAddress = (APTR)held->pub;
                    return TRUE;
                }
            }
            return FALSE;
    }
    return TRUE;
}

static struct IntuiMessage *gt_filter_imsg(struct IntuiMessage *imsg)
{
    struct GTIMsgCopy *c;

    if (!imsg)
        return NULL;

    c = AllocMem(sizeof(struct GTIMsgCopy), MEMF_PUBLIC | MEMF_CLEAR);
    if (!c)
        return imsg;  /* out of memory: hand out the original */

    CopyMem(imsg, &c->copy, sizeof(struct IntuiMessage));
    c->original = imsg;
    c->magic = GT_IMSG_MAGIC;
    if (!gt_translate_imsg(&c->copy.eim_IntuiMessage))
    {
        imsg->Code = c->copy.eim_IntuiMessage.Code;
        c->magic = 0;
        FreeMem(c, sizeof(struct GTIMsgCopy));
        return NULL;
    }
    return &c->copy.eim_IntuiMessage;
}

static struct IntuiMessage *gt_postfilter_imsg(struct IntuiMessage *imsg)
{
    struct GTIMsgCopy *c = gt_imsg_copy(imsg);
    struct IntuiMessage *orig;

    if (!c)
        return imsg;

    orig = c->original;
    orig->Code = c->copy.eim_IntuiMessage.Code;
    c->magic = 0;
    FreeMem(c, sizeof(struct GTIMsgCopy));
    return orig;
}

/* GT_GetIMsg - Get an IntuiMessage, filtering GadTools messages */
struct IntuiMessage * _gadtools_GT_GetIMsg ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                                             register struct MsgPort *iport __asm("a0") )
{
    struct IntuiMessage *imsg;

    DPRINTF (LOG_DEBUG, "_gadtools: GT_GetIMsg() iport=0x%08lx\n", (ULONG)iport);

    if (!iport)
        return NULL;

    while ((imsg = (struct IntuiMessage *)GetMsg(iport)) != NULL)
    {
        struct IntuiMessage *filtered = gt_filter_imsg(imsg);

        if (filtered)
            return filtered;
        ReplyMsg((struct Message *)imsg);
    }

    return NULL;
}

/* GT_ReplyIMsg - Reply to an IntuiMessage from GT_GetIMsg */
void _gadtools_GT_ReplyIMsg ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                              register struct IntuiMessage *imsg __asm("a1") )
{
    DPRINTF (LOG_DEBUG, "_gadtools: GT_ReplyIMsg() imsg=0x%08lx\n", (ULONG)imsg);
    if (imsg) {
        ReplyMsg((struct Message *)gt_postfilter_imsg(imsg));
    }
}

/* GT_RefreshWindow - Refresh all GadTools gadgets in a window */
void _gadtools_GT_RefreshWindow ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                                  register struct Window *win __asm("a0"),
                                  register struct Requester *req __asm("a1") )
{
    DPRINTF (LOG_DEBUG, "_gadtools: GT_RefreshWindow() win=0x%08lx\n", (ULONG)win);

    if (!win)
        return;

    gt_draw_own(req ? req->ReqGadget : win->FirstGadget, win, req);
}

/* GT_BeginRefresh - Begin a refresh operation */
void _gadtools_GT_BeginRefresh ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                                 register struct Window *win __asm("a0") )
{
    DPRINTF (LOG_DEBUG, "_gadtools: GT_BeginRefresh() win=0x%08lx\n", (ULONG)win);

    if (!win)
        return;

    BeginRefresh(win);
    gt_draw_own(win->FirstGadget, win, NULL);
}

/* GT_EndRefresh - End a refresh operation */
void _gadtools_GT_EndRefresh ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                               register struct Window *win __asm("a0"),
                               register BOOL complete __asm("d0") )
{
    DPRINTF (LOG_DEBUG, "_gadtools: GT_EndRefresh() win=0x%08lx, complete=%d\n", (ULONG)win, complete);

    if (!win)
        return;

    EndRefresh(win, complete);
}

/* GT_FilterIMsg - Filter an IntuiMessage */
struct IntuiMessage * _gadtools_GT_FilterIMsg ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                                                register struct IntuiMessage *imsg __asm("a1") )
{
    DPRINTF (LOG_DEBUG, "_gadtools: GT_FilterIMsg() imsg=0x%08lx\n", (ULONG)imsg);
    return gt_filter_imsg(imsg);
}

/* GT_PostFilterIMsg - Post-filter an IntuiMessage */
struct IntuiMessage * _gadtools_GT_PostFilterIMsg ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                                                    register struct IntuiMessage *imsg __asm("a1") )
{
    DPRINTF (LOG_DEBUG, "_gadtools: GT_PostFilterIMsg() imsg=0x%08lx\n", (ULONG)imsg);
    return gt_postfilter_imsg(imsg);
}

/* CreateContext - Create a gadget list context */
struct Gadget * _gadtools_CreateContext ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                                          register struct Gadget **glistptr __asm("a0") )
{
    struct GTGad *block;
    struct Gadget *context;

    DPRINTF (LOG_DEBUG, "_gadtools: CreateContext() glistptr=0x%08lx\n", (ULONG)glistptr);

    if (!glistptr)
        return NULL;

    block = AllocMem(sizeof(struct GTGad), MEMF_CLEAR | MEMF_PUBLIC);
    if (!block)
        return NULL;

    context = (struct Gadget *)&block->eg;
    block->magic = GT_GAD_MAGIC;
    block->role = GT_ROLE_CONTEXT;

    /* Invisible, zero-size placeholder that stays in the window's gadget
     * list (it is the list head the application passes to WA_Gadgets). */
    context->GadgetType = LXA_GTYP_GADTOOLS;
    context->Flags = GFLG_GADGHNONE;

    *glistptr = context;

    DPRINTF (LOG_DEBUG, "_gadtools: CreateContext() -> 0x%08lx\n", (ULONG)context);
    return context;
}

/*
 * Rendering Functions
 */

/* DrawBevelBoxA - Draw a 3D beveled box
 *
 * Supported tags:
 *   GTBB_Recessed  - Draw recessed (sunken) instead of raised box
 *   GT_VisualInfo  - VisualInfo for pen colors
 *   GTBB_FrameType - Frame type (BBFT_BUTTON, BBFT_RIDGE, etc.)
 */
void _gadtools_DrawBevelBoxA ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                               register struct RastPort *rport __asm("a0"),
                               register WORD left __asm("d0"),
                               register WORD top __asm("d1"),
                               register WORD width __asm("d2"),
                               register WORD height __asm("d3"),
                               register struct TagItem *taglist __asm("a1") )
{
    struct VisualInfo *vi = NULL;
    BOOL recessed = FALSE;
    ULONG frameType = BBFT_BUTTON;
    const UWORD *pens = NULL;
    UBYTE savedAPen;
    struct TagItem *tag;

    DPRINTF (LOG_DEBUG, "_gadtools: DrawBevelBoxA() at %d,%d size %dx%d\n",
             left, top, width, height);

    if (!rport || width <= 0 || height <= 0)
        return;

    /* Parse tags manually without NextTagItem to avoid UtilityBase dependency */
    if (taglist) {
        for (tag = taglist; tag->ti_Tag != TAG_DONE; tag++) {
            if (tag->ti_Tag == TAG_SKIP) {
                tag += tag->ti_Data;
                continue;
            }
            if (tag->ti_Tag == TAG_IGNORE)
                continue;
            if (tag->ti_Tag == TAG_MORE) {
                tag = (struct TagItem *)tag->ti_Data;
                if (!tag) break;
                tag--;  /* Will be incremented by loop */
                continue;
            }

            switch (tag->ti_Tag) {
                case GTBB_Recessed:
                    /* AmigaOS 3.1 reference: the presence of the tag makes
                     * the box recessed, whatever its value */
                    recessed = TRUE;
                    break;
                case GT_VisualInfo:
                    vi = (struct VisualInfo *)tag->ti_Data;
                    break;
                case GTBB_FrameType:
                    frameType = tag->ti_Data;
                    break;
            }
        }
    }

    if (vi && vi->vi_DrawInfo && vi->vi_DrawInfo->dri_Pens)
        pens = vi->vi_DrawInfo->dri_Pens;

    savedAPen = rport->FgPen;

    /* BBFT_* match the frameiclass FRAME_* types (BUTTON 1, RIDGE 2,
     * ICONDROPBOX 3); the box is drawn exactly like the frameiclass frame */
    switch (frameType) {
        case BBFT_RIDGE:
            lxa_draw_frame(rport, FRAME_RIDGE, recessed, left, top, width, height,
                           IDS_NORMAL, TRUE, pens);
            break;
        case BBFT_ICONDROPBOX:
            lxa_draw_frame(rport, FRAME_ICONDROPBOX, recessed, left, top, width, height,
                           IDS_NORMAL, TRUE, pens);
            break;
        default:
            lxa_draw_frame(rport, FRAME_BUTTON, recessed, left, top, width, height,
                           IDS_NORMAL, TRUE, pens);
            break;
    }

    /* Restore pen */
    SetAPen(rport, savedAPen);
}

/*
 * VisualInfo Functions
 */

/* GetVisualInfoA - Get visual info for a screen */
APTR _gadtools_GetVisualInfoA ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                                register struct Screen *screen __asm("a0"),
                                register struct TagItem *taglist __asm("a1") )
{
    struct VisualInfo *vi;

    DPRINTF (LOG_DEBUG, "_gadtools: GetVisualInfoA() screen=0x%08lx\n", (ULONG)screen);

    vi = AllocMem(sizeof(struct VisualInfo), MEMF_CLEAR | MEMF_PUBLIC);
    if (!vi)
        return NULL;

    vi->vi_Screen = screen;
    /* the screen's pens - preferences pens on the Workbench (Phase 236) */
    vi->vi_DrawInfo = screen ? GetScreenDrawInfo(screen) : NULL;

    DPRINTF (LOG_DEBUG, "_gadtools: GetVisualInfoA() -> 0x%08lx\n", (ULONG)vi);
    return vi;
}

/* FreeVisualInfo - Free visual info */
void _gadtools_FreeVisualInfo ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                                register APTR vi __asm("a0") )
{
    DPRINTF (LOG_DEBUG, "_gadtools: FreeVisualInfo() vi=0x%08lx\n", (ULONG)vi);
    if (vi) {
        struct VisualInfo *v = (struct VisualInfo *)vi;
        if (v->vi_DrawInfo && v->vi_Screen)
            FreeScreenDrawInfo(v->vi_Screen, v->vi_DrawInfo);
        FreeMem(vi, sizeof(struct VisualInfo));
    }
}

/*
 * Private/Reserved Functions
 */

static void _gadtools_Private1 ( void ) { PRIVATE_FUNCTION_ERROR("_gadtools", "Private1"); }
static void _gadtools_Private2 ( void ) { PRIVATE_FUNCTION_ERROR("_gadtools", "Private2"); }
static void _gadtools_Private3 ( void ) { PRIVATE_FUNCTION_ERROR("_gadtools", "Private3"); }
static void _gadtools_Private4 ( void ) { PRIVATE_FUNCTION_ERROR("_gadtools", "Private4"); }
static void _gadtools_Private5 ( void ) { PRIVATE_FUNCTION_ERROR("_gadtools", "Private5"); }
static void _gadtools_Private6 ( void ) { PRIVATE_FUNCTION_ERROR("_gadtools", "Private6"); }

/* one attribute of a gadget: FALSE if its kind has no such attribute (AmigaOS
 * 3.1, probe gadtools/getattrs) */
static BOOL gt_get_attr(struct Gadget *gad, struct GTGadgetData *data, Tag tag, ULONG *result)
{
    struct StringInfo *si = (struct StringInfo *)gad->SpecialInfo;

    if (!data)
        return FALSE;
    if (tag == GA_Disabled && data->kind != GT_KIND_TEXT && data->kind != GT_KIND_NUMBER)
    {
        if (data->kind == GT_KIND_MX && data->nitems > 0)
            gad = data->items[0];
        *result = (gad->Flags & GFLG_DISABLED) ? TRUE : FALSE;
        return TRUE;
    }

#define GT_ATTR(k, t, v) if (data->kind == (k) && tag == (t)) { *result = (ULONG)(v); return TRUE; }
    GT_ATTR(GT_KIND_CHECKBOX, GTCB_Checked, data->value ? TRUE : FALSE)
    GT_ATTR(GT_KIND_CYCLE, GTCY_Active, data->value)
    GT_ATTR(GT_KIND_CYCLE, GTCY_Labels, data->aux)
    GT_ATTR(GT_KIND_LISTVIEW, GTLV_Top, data->lv_top)
    GT_ATTR(GT_KIND_LISTVIEW, GTLV_Labels, data->aux)
    GT_ATTR(GT_KIND_LISTVIEW, GTLV_Selected, gt_lv_shows_selected(data) ? data->value : ~0L)
    GT_ATTR(GT_KIND_MX, GTMX_Active, data->value)
    GT_ATTR(GT_KIND_NUMBER, GTNM_Number, data->value)
    GT_ATTR(GT_KIND_PALETTE, GTPA_Color, data->value)
    GT_ATTR(GT_KIND_PALETTE, GTPA_ColorOffset, data->pal_offset)
    GT_ATTR(GT_KIND_PALETTE, GTPA_ColorTable, data->pal_table)
    GT_ATTR(GT_KIND_SCROLLER, GTSC_Top, data->value)
    GT_ATTR(GT_KIND_SCROLLER, GTSC_Total, data->max)
    GT_ATTR(GT_KIND_SCROLLER, GTSC_Visible, data->min)
    GT_ATTR(GT_KIND_SLIDER, GTSL_Min, data->min)
    GT_ATTR(GT_KIND_SLIDER, GTSL_Max, data->max)
    GT_ATTR(GT_KIND_SLIDER, GTSL_Level, data->value)
    GT_ATTR(GT_KIND_TEXT, GTTX_Text, data->level_buffer)
    if (si)
    {
        GT_ATTR(GT_KIND_INTEGER, GTIN_Number, si->LongInt)
        GT_ATTR(GT_KIND_STRING, GTST_String, si->Buffer)
    }
#undef GT_ATTR
    return FALSE;
}

/* GT_GetGadgetAttrsA - Get gadget attributes (V39+) */
LONG _gadtools_GT_GetGadgetAttrsA ( register struct GadToolsBase *GadToolsBase __asm("a6"),
                                    register struct Gadget *gad __asm("a0"),
                                    register struct Window *win __asm("a1"),
                                    register struct Requester *req __asm("a2"),
                                    register struct TagItem *taglist __asm("a3") )
{
    struct GTGadgetData *data;
    LONG count = 0;
    struct TagItem *tag;

    DPRINTF (LOG_DEBUG, "_gadtools: GT_GetGadgetAttrsA() gad=0x%08lx\n", (ULONG)gad);

    if (!gad || !taglist)
        return 0;

    data = gt_get_data(gad);
    gad = gt_main(gad);

    for (tag = taglist; tag; )
    {
        switch (tag->ti_Tag)
        {
            case TAG_DONE:
                return count;

            case TAG_IGNORE:
                tag++;
                continue;

            case TAG_SKIP:
                tag += tag->ti_Data + 1;
                continue;

            case TAG_MORE:
                tag = (struct TagItem *)tag->ti_Data;
                continue;
        }

        if (tag->ti_Data && gt_get_attr(gad, data, tag->ti_Tag, (ULONG *)tag->ti_Data))
            count++;
        tag++;
    }

    return count;
}

/*
 * Library structure definitions
 */

struct MyDataInit
{
    UWORD ln_Type_Init     ; UWORD ln_Type_Offset     ; UWORD ln_Type_Content     ;
    UBYTE ln_Name_Init     ; UBYTE ln_Name_Offset     ; ULONG ln_Name_Content     ;
    UWORD lib_Flags_Init   ; UWORD lib_Flags_Offset   ; UWORD lib_Flags_Content   ;
    UWORD lib_Version_Init ; UWORD lib_Version_Offset ; UWORD lib_Version_Content ;
    UWORD lib_Revision_Init; UWORD lib_Revision_Offset; UWORD lib_Revision_Content;
    UBYTE lib_IdString_Init; UBYTE lib_IdString_Offset; ULONG lib_IdString_Content;
    ULONG ENDMARK;
};

extern APTR              __g_lxa_gadtools_FuncTab [];
extern struct MyDataInit __g_lxa_gadtools_DataTab;
extern struct InitTable  __g_lxa_gadtools_InitTab;
extern APTR              __g_lxa_gadtools_EndResident;

static struct Resident __aligned ROMTag =
{
    RTC_MATCHWORD,                      // UWORD rt_MatchWord
    &ROMTag,                            // struct Resident *rt_MatchTag
    &__g_lxa_gadtools_EndResident,      // APTR  rt_EndSkip
    RTF_AUTOINIT,                       // UBYTE rt_Flags
    VERSION,                            // UBYTE rt_Version
    NT_LIBRARY,                         // UBYTE rt_Type
    0,                                  // BYTE  rt_Pri
    &_g_gadtools_ExLibName[0],          // char  *rt_Name
    &_g_gadtools_ExLibID[0],            // char  *rt_IdString
    &__g_lxa_gadtools_InitTab           // APTR  rt_Init
};

APTR __g_lxa_gadtools_EndResident;
struct Resident *__lxa_gadtools_ROMTag = &ROMTag;

struct InitTable __g_lxa_gadtools_InitTab =
{
    (ULONG)               sizeof(struct GadToolsBase),
    (APTR              *) &__g_lxa_gadtools_FuncTab[0],
    (APTR)                &__g_lxa_gadtools_DataTab,
    (APTR)                __g_lxa_gadtools_InitLib
};

/* Function table - from gadtools_lib.fd
 * Bias starts at -30 (first function after standard lib funcs)
 */
APTR __g_lxa_gadtools_FuncTab [] =
{
    __g_lxa_gadtools_OpenLib,           // -6   Standard
    __g_lxa_gadtools_CloseLib,          // -12  Standard
    __g_lxa_gadtools_ExpungeLib,        // -18  Standard
    __g_lxa_gadtools_ExtFuncLib,        // -24  Standard (reserved)
    _gadtools_CreateGadgetA,            // -30  CreateGadgetA
    _gadtools_FreeGadgets,              // -36  FreeGadgets
    _gadtools_GT_SetGadgetAttrsA,       // -42  GT_SetGadgetAttrsA
    _gadtools_CreateMenusA,             // -48  CreateMenusA
    _gadtools_FreeMenus,                // -54  FreeMenus
    _gadtools_LayoutMenuItemsA,         // -60  LayoutMenuItemsA
    _gadtools_LayoutMenusA,             // -66  LayoutMenusA
    _gadtools_GT_GetIMsg,               // -72  GT_GetIMsg
    _gadtools_GT_ReplyIMsg,             // -78  GT_ReplyIMsg
    _gadtools_GT_RefreshWindow,         // -84  GT_RefreshWindow
    _gadtools_GT_BeginRefresh,          // -90  GT_BeginRefresh
    _gadtools_GT_EndRefresh,            // -96  GT_EndRefresh
    _gadtools_GT_FilterIMsg,            // -102 GT_FilterIMsg
    _gadtools_GT_PostFilterIMsg,        // -108 GT_PostFilterIMsg
    _gadtools_CreateContext,            // -114 CreateContext
    _gadtools_DrawBevelBoxA,            // -120 DrawBevelBoxA
    _gadtools_GetVisualInfoA,           // -126 GetVisualInfoA
    _gadtools_FreeVisualInfo,           // -132 FreeVisualInfo
    _gadtools_Private1,                 // -138 SetDesignFontA (V47) - stub
    _gadtools_Private2,                 // -144 ScaleGadgetRectA (V47) - stub
    _gadtools_Private3,                 // -150 gadtoolsPrivate1
    _gadtools_Private4,                 // -156 gadtoolsPrivate2
    _gadtools_Private5,                 // -162 gadtoolsPrivate3
    _gadtools_Private6,                 // -168 gadtoolsPrivate4
    _gadtools_GT_GetGadgetAttrsA,       // -174 GT_GetGadgetAttrsA (V39)
    (APTR) ((LONG)-1)
};

struct MyDataInit __g_lxa_gadtools_DataTab =
{
    /* ln_Type      */ INITBYTE(OFFSET(Node,         ln_Type),      NT_LIBRARY),
    /* ln_Name      */ 0x80, (UBYTE) (ULONG) OFFSET(Node,    ln_Name), (ULONG) &_g_gadtools_ExLibName[0],
    /* lib_Flags    */ INITBYTE(OFFSET(Library,      lib_Flags),    LIBF_SUMUSED|LIBF_CHANGED),
    /* lib_Version  */ INITWORD(OFFSET(Library,      lib_Version),  VERSION),
    /* lib_Revision */ INITWORD(OFFSET(Library,      lib_Revision), REVISION),
    /* lib_IdString */ 0x80, (UBYTE) (ULONG) OFFSET(Library, lib_IdString), (ULONG) &_g_gadtools_ExLibID[0],
    (ULONG) 0
};
