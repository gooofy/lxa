/*
 * lxa_images.c - Intuition's built-in BOOPSI image classes (Phase 223):
 * imageclass, sysiclass and frameiclass, plus the drawing helpers the
 * window chrome, the screen bar and GadTools share with them.
 *
 * Appearance is taken from real AmigaOS 3.1 (reference-driven development):
 *  - sysiclass images are table driven (g_look, lxa_look.h);
 *  - frameiclass frames follow the edge rules observed in the frame gallery
 *    (tests/scenarios/gallery-frames.yaml).
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>

#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/imageclass.h>
#include <intuition/pointerclass.h>
#include <intuition/screens.h>

#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <graphics/clip.h>
#include <graphics/gfxmacros.h>
#include <clib/graphics_protos.h>
#include <inline/graphics.h>

#include <utility/tagitem.h>
#include <clib/utility_protos.h>
#include <inline/utility.h>

#include "util.h"
#include "lxa_images.h"
#include "lxa_look.h"

extern struct GfxBase *GfxBase;
extern struct UtilityBase *UtilityBase;
extern struct ExecBase *SysBase;

/* pens used when no DrawInfo is available: the Workbench 3.1 defaults */
static const UWORD g_default_pens[NUMDRIPENS + 1] = {
    0, 1, 1, 2, 1, 3, 1, 0, 2, 1, 2, 1, 1, (UWORD)~0
};

const UWORD *lxa_default_pens(void)
{
    return g_default_pens;
}

static const UWORD *pens_of(const struct DrawInfo *dri)
{
    return (dri && dri->dri_Pens) ? dri->dri_Pens : g_default_pens;
}

/* ------------------------------------------------------------------------ */
/* sysiclass images                                                          */
/* ------------------------------------------------------------------------ */

static const struct LookImage *sysi_find(UWORD which, UWORD size)
{
    const struct LookImage *e = LOOK_AT(struct LookImage, LOOK->images);
    UWORD i;

    for (i = LOOK->image_count; i > 0; i--, e++)
        if (e->which == which && e->size == size)
            return e;
    return NULL;
}

/* size: SYSISIZE_* optionally ORed with LXA_SYSI_OLDLOOK (the images of an
 * old-look DrawInfo, i.e. one without DRIF_NEWLOOK) or LXA_SYSI_TWOCOL (those
 * of a DrawInfo with one plane, whatever its look: probe intuition/monopens) */
static const struct LookImage *sysi_entry(UWORD which, UWORD size)
{
    UWORD look = size & LXA_SYSI_LOOK;
    const struct LookImage *e;

    size &= ~LXA_SYSI_LOOK;
    if (size > SYSISIZE_HIRES)
        size = SYSISIZE_MEDRES;
    e = look ? sysi_find(which, size | look) : NULL;
    return e ? e : sysi_find(which, size);
}

BOOL lxa_sysi_dims(UWORD which, UWORD size, UWORD *width, UWORD *height)
{
    const struct LookImage *e = sysi_entry(which, size);

    if (!e)
        return FALSE;
    if (width)
        *width = e->width;
    if (height)
        *height = e->height;
    return TRUE;
}

static UWORD state_index(ULONG state)
{
    switch (state)
    {
        case IDS_SELECTED:
        case IDS_INACTIVESELECTED:
        case IDS_SELECTEDDISABLED:
            return 1;
        case IDS_INACTIVENORMAL:
        case IDS_INACTIVEDISABLED:
            return 2;
        case IDS_DISABLED:
            return 3;
        default:
            return 0;
    }
}

static UWORD role_pen(UBYTE role, const UWORD *pens)
{
    switch (role)
    {
        case LOOK_ROLE_BACKGROUND: return pens[BACKGROUNDPEN];
        case LOOK_ROLE_SHINE: return pens[SHINEPEN];
        case LOOK_ROLE_SHADOW: return pens[SHADOWPEN];
        case LOOK_ROLE_FILL: return pens[FILLPEN];
        case LOOK_ROLE_BARDETAIL: return pens[BARDETAILPEN];
        case LOOK_ROLE_BARBLOCK: return pens[BARBLOCKPEN];
        default: return pens[TEXTPEN];
    }
}

/* draws the packed bitmap at bm in g_look (w x h pixels) at x, y */
static void sysi_blit(struct RastPort *rp, UWORD bm, WORD w, WORD h, WORD x, WORD y,
                      const UWORD *pens)
{
    const UBYTE *p = LOOK_AT(UBYTE, bm);
    WORD px = 0, py = 0;
    UBYTE oldpen = rp->FgPen;

    while (py < h)
    {
        UBYTE code = *p++;
        WORD run = code >> 3;
        UBYTE role = code & 7;

        while (run > 0 && py < h)
        {
            WORD n = w - px;

            if (n > run)
                n = run;
            if (role)
            {
                SetAPen(rp, role_pen(role, pens));
                RectFill(rp, x + px, y + py, x + px + n - 1, y + py);
            }
            px += n;
            run -= n;
            if (px >= w)
            {
                px = 0;
                py++;
            }
        }
    }
    SetAPen(rp, oldpen);
}

/* the role of pixel (px, py) of the packed bitmap bm, w pixels wide */
static UBYTE sysi_role_at(UWORD bm, WORD w, WORD px, WORD py)
{
    const UBYTE *p = LOOK_AT(UBYTE, bm);
    LONG i = (LONG)py * w + px;

    for (;;)
    {
        WORD run = *p >> 3;

        if (i < run)
            return *p & 7;
        i -= run;
        p++;
    }
}

/* draws row src of the packed bitmap bm (w pixels wide) as row y; pens NULL: in
 * the RastPort's pen */
static void sysi_blit_row(struct RastPort *rp, UWORD bm, WORD w, WORD src, WORD x, WORD y,
                          const UWORD *pens)
{
    const UBYTE *p = LOOK_AT(UBYTE, bm);
    LONG skip = (LONG)src * w;
    WORD px = 0;
    WORD run = *p >> 3;

    while (skip >= run)
    {
        skip -= run;
        run = *++p >> 3;
    }
    run -= (WORD)skip;
    while (px < w)
    {
        UBYTE role = *p & 7;
        WORD n = w - px;

        if (n > run)
            n = run;
        if (role)
        {
            if (pens)
                SetAPen(rp, role_pen(role, pens));
            RectFill(rp, x + px, y, x + px + n - 1, y);
        }
        px += n;
        run = *++p >> 3;
    }
}

/* the rows of the image's bitmap that make up the image stretched to
 * height h (AmigaOS 3.1, probe intuition/sysiheight); for heights outside
 * the image's list, the inner rows are spread evenly */
static void sysi_rows(const struct LookImage *e, WORD h, UBYTE *rows)
{
    const UBYTE *p;
    WORD n, m, j;

    for (p = LOOK_AT(UBYTE, e->rows); *p; p += 1 + *p)
        if (*p == h)
        {
            for (j = 0; j < h; j++)
                rows[j] = p[1 + j];
            return;
        }
    n = e->dh - 2;
    m = h - 2;
    rows[0] = 0;
    for (j = 0; j < m; j++)
        rows[j + 1] = (UBYTE)(1 + ((2 * j + 1) * n) / (2 * m));
    rows[h - 1] = (UBYTE)(e->dh - 1);
}

/* the window and screen gadget images that follow IA_Height */
BOOL lxa_sysi_stretches(UWORD which, UWORD size)
{
    return !(size & LXA_SYSI_OLDLOOK) &&
           (which == DEPTHIMAGE || which == ZOOMIMAGE || which == CLOSEIMAGE ||
            which == SDEPTHIMAGE);
}

BOOL lxa_sysi_draw_h(struct RastPort *rp, UWORD which, UWORD size, WORD x, WORD y, WORD h,
                     ULONG state, const UWORD *pens)
{
    const struct LookImage *e = sysi_entry(which, size);
    UBYTE rows[64];
    UBYTE oldpen;
    WORD j;

    if (!rp || !e)
        return FALSE;
    if (!pens)
        pens = g_default_pens;
    if (h <= 2 || h == e->height || h > 64 || e->dy != 0 || e->dh != e->height ||
        !lxa_sysi_stretches(which, size))
    {
        sysi_blit(rp, e->state[state_index(state)], e->dw, e->dh, x + e->dx, y + e->dy, pens);
        return TRUE;
    }
    sysi_rows(e, h, rows);
    oldpen = rp->FgPen;
    for (j = 0; j < h; j++)
        sysi_blit_row(rp, e->state[state_index(state)], e->dw, rows[j], x + e->dx, y + j, pens);
    SetAPen(rp, oldpen);
    return TRUE;
}

BOOL lxa_sysi_draw(struct RastPort *rp, UWORD which, UWORD size, WORD x, WORD y,
                   ULONG state, const UWORD *pens)
{
    return lxa_sysi_draw_h(rp, which, size, x, y, 0, state, pens);
}

/* MENUCHECK and AMIGAKEY follow the screen font (AmigaOS 3.1, probe
 * intuition/sysiscaled): the check mark is as wide as the font's 'm' plus
 * 7, the Amiga key twice that minus 7, both as high as the baseline but at
 * least 8 pixels. */
BOOL lxa_sysi_menu_size(UWORD which, const struct TextFont *tf, UWORD *width, UWORD *height)
{
    WORD m = 8, base = 6, w;

    if (which != MENUCHECK && which != AMIGAKEY)
        return FALSE;
    if (tf)
    {
        m = tf->tf_XSize;
        if (tf->tf_CharSpace && 'm' >= tf->tf_LoChar && 'm' <= tf->tf_HiChar)
        {
            UWORD k = 'm' - tf->tf_LoChar;

            m = ((const WORD *)tf->tf_CharSpace)[k];
            if (tf->tf_CharKern)
                m += ((const WORD *)tf->tf_CharKern)[k];
        }
        base = tf->tf_Baseline;
    }
    w = m + 7;
    if (which == AMIGAKEY)
        w = 2 * w - 7;
    if (width)
        *width = w;
    if (height)
        *height = base > 8 ? base : 8;
    return TRUE;
}

/* draws MENUCHECK/AMIGAKEY in the given size: the look's bitmap of that
 * size (every Workbench 3.1 font), otherwise the nearest one scaled */
BOOL lxa_sysi_menu_draw(struct RastPort *rp, UWORD which, UWORD width, UWORD height,
                        WORD x, WORD y, const UWORD *pens)
{
    const struct LookMenu *best = NULL, *m = LOOK_AT(struct LookMenu, LOOK->menus);
    LONG bestd = 0x7fffffff;
    UWORD i;
    UBYTE oldpen;
    WORD px, py;

    if (!rp || !width || !height)
        return FALSE;
    if (!pens)
        pens = g_default_pens;
    for (i = LOOK->menu_count; i > 0; i--, m++)
    {
        LONG d;

        if (m->which != which)
            continue;
        d = (LONG)(m->width > width ? m->width - width : width - m->width)
          + (LONG)(m->height > height ? m->height - height : height - m->height);
        if (d < bestd)
        {
            bestd = d;
            best = m;
        }
    }
    if (!best)
        return FALSE;
    if (!bestd)
    {
        sysi_blit(rp, best->bitmap, best->dw, best->dh, x + best->dx, y + best->dy, pens);
        return TRUE;
    }
    oldpen = rp->FgPen;
    for (py = 0; py < (WORD)height; py++)
        for (px = 0; px < (WORD)width; px++)
        {
            WORD sx = (WORD)((LONG)px * best->width / width) - best->dx;
            WORD sy = (WORD)((LONG)py * best->height / height) - best->dy;
            UBYTE role;

            if (sx < 0 || sy < 0 || sx >= best->dw || sy >= best->dh)
                continue;
            role = sysi_role_at(best->bitmap, best->dw, sx, sy);
            if (role)
            {
                /* not WritePixel(): on the board that keeps the pen's bits
                 * above the planes (probe rtg/fewplanes) */
                SetAPen(rp, role_pen(role, pens));
                RectFill(rp, x + px, y + py, x + px, y + py);
            }
        }
    SetAPen(rp, oldpen);
    return TRUE;
}

/* draws a shape of the look (LOOK_CYCLE, LOOK_CHECK26X13) h rows high at x, y
 * in the RastPort's pen */
void lxa_shape_draw(struct RastPort *rp, UWORD which, WORD x, WORD y, WORD h)
{
    const struct LookShape *s = &LOOK->shape[which];
    WORD more = h - s->height, j;

    for (j = 0; j < h; j++)
    {
        WORD src = j <= s->repeat ? j : (j <= s->repeat + more ? s->repeat : j - more);

        sysi_blit_row(rp, s->bitmap, s->width, src, x, y + j, NULL);
    }
}

/* ------------------------------------------------------------------------ */
/* frames (frameiclass, DrawBevelBox, GadTools)                              */
/* ------------------------------------------------------------------------ */

static void hline(struct RastPort *rp, WORD x0, WORD x1, WORD y)
{
    if (x1 >= x0)
        RectFill(rp, x0, y, x1, y);
}

static void vline(struct RastPort *rp, WORD x, WORD y0, WORD y1)
{
    if (y1 >= y0)
        RectFill(rp, x, y0, x, y1);
}

/* 3.1 "button" edge: two pixels wide at the sides, one at top and bottom. */
static void button_edge(struct RastPort *rp, WORD x, WORD y, WORD w, WORD h, UWORD tl, UWORD br)
{
    if (w < 2 || h < 2)
        return;
    SetAPen(rp, tl);
    hline(rp, x, x + w - 2, y);
    vline(rp, x, y, y + h - 1);
    vline(rp, x + 1, y + 1, y + h - 2);
    SetAPen(rp, br);
    vline(rp, x + w - 1, y, y + h - 1);
    hline(rp, x + 1, x + w - 1, y + h - 1);
    vline(rp, x + w - 2, y + 1, y + h - 2);
}

void lxa_clean_rp(struct RastPort *to, const struct RastPort *from)
{
    CopyMem((APTR)from, to, sizeof(*to));
    BNDRYOFF(to);
    SetAfPt(to, NULL, 0);
    SetDrMd(to, JAM1);
}

/* 3.1 draws the edges in JAM1, then the inside in JAM2, without the program's pattern, and
 * leaves the RastPort like that (probe gadtools/imagestate) */
void lxa_frame_rp(struct RastPort *rp, UWORD pen, UBYTE mode)
{
    SetAfPt(rp, NULL, 0);
    SetAPen(rp, pen);
    SetBPen(rp, 0);
    SetDrMd(rp, mode);
}

UWORD lxa_draw_frame(struct RastPort *rp, ULONG type, BOOL recessed, WORD x, WORD y,
                    WORD w, WORD h, ULONG state, BOOL edges_only, const UWORD *pens)
{
    UWORD shine, shadow, inside, t;
    BOOL selected = (state == IDS_SELECTED || state == IDS_INACTIVESELECTED ||
                     state == IDS_SELECTEDDISABLED);
    UBYTE oldpen;

    if (!rp || w <= 0 || h <= 0)
        return 0;
    if (!pens)
        pens = g_default_pens;
    oldpen = rp->FgPen;
    shine = pens[SHINEPEN];
    shadow = pens[SHADOWPEN];
    inside = pens[selected ? FILLPEN : BACKGROUNDPEN];
    if (recessed)
    {
        t = shine; shine = shadow; shadow = t;
    }
    if (selected)
    {
        t = shine; shine = shadow; shadow = t;
    }

    switch (type)
    {
        case FRAME_BUTTON:
            if (!edges_only)
            {
                SetAPen(rp, inside);
                if (w > 4 && h > 2)
                    RectFill(rp, x + 2, y + 1, x + w - 3, y + h - 2);
            }
            button_edge(rp, x, y, w, h, shine, shadow);
            break;

        case FRAME_RIDGE:
            if (!edges_only)
            {
                SetAPen(rp, inside);
                if (w > 8 && h > 4)
                    RectFill(rp, x + 4, y + 2, x + w - 5, y + h - 3);
            }
            button_edge(rp, x, y, w, h, shine, shadow);
            button_edge(rp, x + 2, y + 1, w - 4, h - 2, shadow, shine);
            break;

        case FRAME_ICONDROPBOX:
            if (!edges_only)
            {
                SetAPen(rp, inside);
                if (w > 12 && h > 6)
                    RectFill(rp, x + 6, y + 3, x + w - 7, y + h - 4);
            }
            button_edge(rp, x, y, w, h, shine, shadow);
            button_edge(rp, x + 4, y + 2, w - 8, h - 4, shadow, shine);
            break;

        default:    /* FRAME_DEFAULT */
            if (!edges_only)
            {
                SetAPen(rp, inside);
                if (w > 2 && h > 2)
                    RectFill(rp, x + 1, y + 1, x + w - 2, y + h - 2);
            }
            SetAPen(rp, shine);
            hline(rp, x, x + w - 2, y);
            vline(rp, x, y, y + h - 2);
            SetAPen(rp, shadow);
            vline(rp, x + w - 1, y + 1, y + h - 1);
            hline(rp, x + 1, x + w - 1, y + h - 1);
            break;
    }
    SetAPen(rp, oldpen);
    return edges_only ? shadow : inside;
}

/*
 * Ghosting of disabled gadgets: AmigaOS 3.1 overlays a sparse dot pattern
 * in BLOCKPEN (one dot every four pixels, alternate rows offset by two):
 * 0x4444 on even, 0x1111 on odd rows of the window (probe
 * graphics/patternlayer).  Menus are drawn on the screen and pass the row
 * phase_y their rows count from, with the two swapped.
 */
void lxa_ghost_rect(struct RastPort *rp, WORD x0, WORD y0, WORD x1, WORD y1, const UWORD *pens)
{
    lxa_ghost_rect_pen(rp, x0, y0, x1, y1, (pens ? pens : g_default_pens)[BLOCKPEN], 1);
}

/* the same pattern in any pen (menus ghost with BARBLOCKPEN) */
void lxa_ghost_rect_pen(struct RastPort *rp, WORD x0, WORD y0, WORD x1, WORD y1, UWORD pen, WORD phase_y)
{
    UWORD pat[1];
    UWORD *oldpat;
    BYTE oldsz;
    UBYTE oldpen, olddm;
    WORD y;

    if (!rp || x1 < x0 || y1 < y0)
        return;
    oldpat = rp->AreaPtrn;
    oldsz = rp->AreaPtSz;
    oldpen = rp->FgPen;
    olddm = rp->DrawMode;
    SetAPen(rp, pen);
    SetDrMd(rp, JAM1);
    for (y = y0; y <= y1; y++)
    {
        pat[0] = ((y - phase_y) & 1) ? 0x4444 : 0x1111;
        SetAfPt(rp, pat, 0);
        RectFill(rp, x0, y, x1, y);
    }
    SetAfPt(rp, oldpat, oldsz);
    SetAPen(rp, oldpen);
    SetDrMd(rp, olddm);
}

/* number of characters of s (len) that fit into width pixels */
WORD lxa_text_fit(struct RastPort *rp, CONST_STRPTR s, WORD len, WORD width)
{
    WORD n = 0, w = 0;

    if (!rp || !s)
        return 0;
    while (n < len)
    {
        WORD cw = TextLength(rp, (STRPTR)s + n, 1);
        if (w + cw > width)
            break;
        w += cw;
        n++;
    }
    return n;
}

/* ------------------------------------------------------------------------ */
/* BOOPSI dispatchers                                                        */
/* ------------------------------------------------------------------------ */

static ULONG do_super(struct IClass *cl, Object *obj, Msg msg)
{
    struct IClass *super = cl->cl_Super;
    typedef ULONG (*DispatchEntry)(register struct IClass *cl __asm("a0"),
                                   register Object *obj __asm("a2"),
                                   register Msg msg __asm("a1"));

    if (!super || !super->cl_Dispatcher.h_Entry)
        return 0;
    return ((DispatchEntry)super->cl_Dispatcher.h_Entry)(super, obj, msg);
}

/* imageclass: the Image structure is the instance data */
static void image_set(struct Image *im, struct TagItem *tags)
{
    struct TagItem *ts = tags, *tag;

    while ((tag = NextTagItem(&ts)))
    {
        switch (tag->ti_Tag)
        {
            case IA_Left:   im->LeftEdge = (WORD)tag->ti_Data; break;
            case IA_Top:    im->TopEdge = (WORD)tag->ti_Data; break;
            case IA_Width:  im->Width = (WORD)tag->ti_Data; break;
            case IA_Height: im->Height = (WORD)tag->ti_Data; break;
            case IA_FGPen:  im->PlanePick = (UBYTE)tag->ti_Data; break;
            case IA_BGPen:  im->PlaneOnOff = (UBYTE)tag->ti_Data; break;
            case IA_Data:   im->ImageData = (UWORD *)tag->ti_Data; break;
            default: break;
        }
    }
}

ULONG lxa_imageclass_dispatch(register struct IClass *cl __asm("a0"),
                              register Object *obj __asm("a2"),
                              register Msg msg __asm("a1"))
{
    struct Image *im = (struct Image *)obj;

    switch (msg->MethodID)
    {
        case OM_NEW:
            obj = (Object *)do_super(cl, obj, msg);
            if (obj)
            {
                im = (struct Image *)obj;
                /* AmigaOS 3.1: an image without IA_Width/IA_Height is
                 * 80x40 (probe intuition/iclassnew) */
                im->Width = 80;
                im->Height = 40;
                im->Depth = CUSTOMIMAGEDEPTH;
                im->PlanePick = 1;      /* IA_FGPen default */
                im->PlaneOnOff = 0;     /* IA_BGPen default */
                image_set(im, ((struct opSet *)msg)->ops_AttrList);
            }
            return (ULONG)obj;

        case OM_SET:
        case OM_UPDATE:
            image_set(im, ((struct opSet *)msg)->ops_AttrList);
            return 1;

        case OM_GET:
        {
            struct opGet *og = (struct opGet *)msg;
            switch (og->opg_AttrID)
            {
                case IA_Left:   *og->opg_Storage = (ULONG)(LONG)im->LeftEdge; return 1;
                case IA_Top:    *og->opg_Storage = (ULONG)(LONG)im->TopEdge; return 1;
                case IA_Width:  *og->opg_Storage = (ULONG)(LONG)im->Width; return 1;
                case IA_Height: *og->opg_Storage = (ULONG)(LONG)im->Height; return 1;
                case IA_FGPen:  *og->opg_Storage = im->PlanePick; return 1;
                case IA_BGPen:  *og->opg_Storage = im->PlaneOnOff; return 1;
                case IA_Data:   *og->opg_Storage = (ULONG)im->ImageData; return 1;
            }
            return do_super(cl, obj, msg);
        }

        case IM_DRAW:
        case IM_DRAWFRAME:
            return 0;

        case IM_ERASE:
        case IM_ERASEFRAME:
        {
            struct impErase *ie = (struct impErase *)msg;
            WORD w = im->Width, h = im->Height;
            WORD x = ie->imp_Offset.X + im->LeftEdge, y = ie->imp_Offset.Y + im->TopEdge;

            if (msg->MethodID == IM_ERASEFRAME)
            {
                w = ie->imp_Dimensions.Width;
                h = ie->imp_Dimensions.Height;
            }
            if (ie->imp_RPort && w > 0 && h > 0)
                EraseRect(ie->imp_RPort, x, y, x + w - 1, y + h - 1);
            return 1;
        }

        case IM_HITTEST:
        case IM_HITFRAME:
        {
            struct impHitTest *ih = (struct impHitTest *)msg;
            WORD w = im->Width, h = im->Height;
            WORD px = ih->imp_Point.X - im->LeftEdge, py = ih->imp_Point.Y - im->TopEdge;

            if (msg->MethodID == IM_HITFRAME)
            {
                w = ih->imp_Dimensions.Width;
                h = ih->imp_Dimensions.Height;
            }
            return (px >= 0 && py >= 0 && px < w && py < h) ? TRUE : FALSE;
        }

        default:
            return do_super(cl, obj, msg);
    }
}

/* fillrectclass (probe intuition/fillrect): the box filled with the
 * IA_FGPen/IA_BGPen pens, IA_Mode draw mode and an IA_APattern area
 * pattern of 2^IA_APatSize rows; the RastPort's pens, mode and pattern are
 * left as they were.  Without IA_FGPen the fill pen is 0.  reqtools.library
 * builds its requester backgrounds from it. */
struct FillRectData
{
    UWORD *pattern;
    UWORD patsize;
    UWORD mode;
};

const ULONG lxa_fillrectclass_instsize = sizeof(struct FillRectData);

static void fillrect_set(struct FillRectData *fd, struct TagItem *tags)
{
    struct TagItem *ts = tags, *tag;

    while ((tag = NextTagItem(&ts)))
    {
        switch (tag->ti_Tag)
        {
            case IA_APattern: fd->pattern = (UWORD *)tag->ti_Data; break;
            case IA_APatSize: fd->patsize = (UWORD)tag->ti_Data; break;
            case IA_Mode:     fd->mode = (UWORD)tag->ti_Data; break;
            default: break;
        }
    }
}

ULONG lxa_fillrectclass_dispatch(register struct IClass *cl __asm("a0"),
                                 register Object *obj __asm("a2"),
                                 register Msg msg __asm("a1"))
{
    struct FillRectData *fd;
    struct Image *im;

    switch (msg->MethodID)
    {
        case OM_NEW:
            obj = (Object *)do_super(cl, obj, msg);
            if (obj)
            {
                struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList;

                fd = INST_DATA(cl, obj);
                fd->pattern = NULL;
                fd->patsize = 0;
                fd->mode = JAM2;
                if (!FindTagItem(IA_FGPen, tags))
                    ((struct Image *)obj)->PlanePick = 0;
                fillrect_set(fd, tags);
            }
            return (ULONG)obj;

        case OM_SET:
        case OM_UPDATE:
            fd = INST_DATA(cl, obj);
            fillrect_set(fd, ((struct opSet *)msg)->ops_AttrList);
            return do_super(cl, obj, msg);

        case IM_DRAW:
        case IM_DRAWFRAME:
        {
            struct impDraw *id = (struct impDraw *)msg;
            struct RastPort *rp = id->imp_RPort;
            WORD x, y, w, h;
            UBYTE apen, bpen, drmd;
            UWORD *optrn;
            BYTE osize;

            fd = INST_DATA(cl, obj);
            im = (struct Image *)obj;
            if (!rp)
                return 0;
            w = im->Width;
            h = im->Height;
            if (msg->MethodID == IM_DRAWFRAME)
            {
                w = id->imp_Dimensions.Width;
                h = id->imp_Dimensions.Height;
            }
            if (w <= 0 || h <= 0)
                return 1;
            x = id->imp_Offset.X + im->LeftEdge;
            y = id->imp_Offset.Y + im->TopEdge;
            apen = rp->FgPen;
            bpen = rp->BgPen;
            drmd = rp->DrawMode;
            optrn = rp->AreaPtrn;
            osize = rp->AreaPtSz;
            SetAPen(rp, im->PlanePick);
            SetBPen(rp, im->PlaneOnOff);
            SetDrMd(rp, fd->mode);
            rp->AreaPtrn = fd->pattern;
            rp->AreaPtSz = fd->pattern ? (BYTE)fd->patsize : 0;
            RectFill(rp, x, y, x + w - 1, y + h - 1);
            rp->AreaPtrn = optrn;
            rp->AreaPtSz = osize;
            SetAPen(rp, apen);
            SetBPen(rp, bpen);
            SetDrMd(rp, drmd);
            return 1;
        }

        default:
            return do_super(cl, obj, msg);
    }
}

/* sysiclass */
struct SysIData
{
    UWORD which;
    UWORD size;             /* SYSISIZE_* | LXA_SYSI_LOOK flags */
    struct DrawInfo *dri;
    UWORD mw, mh;           /* MENUCHECK/AMIGAKEY: the size for the font */
};

const ULONG lxa_sysiclass_instsize = sizeof(struct SysIData);

ULONG lxa_sysiclass_dispatch(register struct IClass *cl __asm("a0"),
                             register Object *obj __asm("a2"),
                             register Msg msg __asm("a1"))
{
    struct SysIData *sd;
    struct Image *im;

    switch (msg->MethodID)
    {
        case OM_NEW:
        {
            struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList;
            UWORD w = 0, h = 0;

            obj = (Object *)do_super(cl, obj, msg);
            if (!obj)
                return 0;
            sd = INST_DATA(cl, obj);
            im = (struct Image *)obj;
            sd->which = (UWORD)GetTagData(SYSIA_Which, (ULONG)~0, tags);
            sd->size = (UWORD)GetTagData(SYSIA_Size, SYSISIZE_MEDRES, tags);
            sd->dri = (struct DrawInfo *)GetTagData(SYSIA_DrawInfo, 0, tags);
            /* Intuition's own window gadgets pass LXA_SYSI_LOOK flags */
            if ((sd->size & ~LXA_SYSI_LOOK) > SYSISIZE_HIRES)
                sd->size = SYSISIZE_MEDRES;
            if (sd->dri && sd->dri->dri_Depth == 1)
                sd->size = (sd->size & ~LXA_SYSI_LOOK) | LXA_SYSI_TWOCOL;
            else if (sd->dri && !(sd->dri->dri_Flags & DRIF_NEWLOOK))
                sd->size |= LXA_SYSI_OLDLOOK;
            sd->mw = sd->mh = 0;
            if (lxa_sysi_menu_size(sd->which, sd->dri ? sd->dri->dri_Font : NULL, &sd->mw, &sd->mh))
            {
                w = sd->mw;
                h = sd->mh;
            }
            else if (!lxa_sysi_dims(sd->which, sd->size, &w, &h))
            {
                /* AmigaOS 3.1: unknown SYSIA_Which values fail */
                struct { ULONG MethodID; } dm = { OM_DISPOSE };
                do_super(cl, obj, (Msg)&dm);
                return 0;
            }
            /* IA_Width/IA_Height given by the caller win; the depth and
             * zoom images stand one pixel left of their box (LeftEdge -1) */
            if (!FindTagItem(IA_Left, tags) && !sd->mw)
                im->LeftEdge = sysi_entry(sd->which, sd->size)->dx;
            if (!FindTagItem(IA_Width, tags))
                im->Width = w;
            /* the size gadget keeps its own height (probe sysiheight) */
            if (!FindTagItem(IA_Height, tags) || sd->which == SIZEIMAGE)
                im->Height = h;
            return (ULONG)obj;
        }

        case IM_DRAW:
        case IM_DRAWFRAME:
        {
            struct impDraw *id = (struct impDraw *)msg;
            const struct DrawInfo *dri = id->imp_DrInfo ? id->imp_DrInfo : NULL;

            sd = INST_DATA(cl, obj);
            im = (struct Image *)obj;
            if (!dri)
                dri = sd->dri;
            if (sd->mw)
            {
                lxa_sysi_menu_draw(id->imp_RPort, sd->which, sd->mw, sd->mh,
                                   id->imp_Offset.X + im->LeftEdge, id->imp_Offset.Y + im->TopEdge,
                                   pens_of(dri));
                return 1;
            }
            /* lxa_sysi_draw() adds the image's own offset again */
            lxa_sysi_draw_h(id->imp_RPort, sd->which, sd->size,
                            id->imp_Offset.X + im->LeftEdge - sysi_entry(sd->which, sd->size)->dx,
                            id->imp_Offset.Y + im->TopEdge - sysi_entry(sd->which, sd->size)->dy,
                            im->Height, id->imp_State, pens_of(dri));
            return 1;
        }

        default:
            return do_super(cl, obj, msg);
    }
}

/* frameiclass */
struct FrameIData
{
    ULONG type;
    BOOL recessed;
    BOOL edges_only;
};

const ULONG lxa_frameiclass_instsize = sizeof(struct FrameIData);

static void frame_set(struct FrameIData *fd, struct TagItem *tags)
{
    struct TagItem *ts = tags, *tag;

    while ((tag = NextTagItem(&ts)))
    {
        switch (tag->ti_Tag)
        {
            case IA_FrameType: fd->type = tag->ti_Data; break;
            case IA_Recessed:  fd->recessed = tag->ti_Data ? TRUE : FALSE; break;
            case IA_EdgesOnly: fd->edges_only = tag->ti_Data ? TRUE : FALSE; break;
            default: break;
        }
    }
}

ULONG lxa_frameiclass_dispatch(register struct IClass *cl __asm("a0"),
                               register Object *obj __asm("a2"),
                               register Msg msg __asm("a1"))
{
    struct FrameIData *fd;
    struct Image *im;

    switch (msg->MethodID)
    {
        case OM_NEW:
            obj = (Object *)do_super(cl, obj, msg);
            if (obj)
            {
                fd = INST_DATA(cl, obj);
                fd->type = FRAME_DEFAULT;
                frame_set(fd, ((struct opSet *)msg)->ops_AttrList);
            }
            return (ULONG)obj;

        case OM_SET:
        case OM_UPDATE:
            fd = INST_DATA(cl, obj);
            frame_set(fd, ((struct opSet *)msg)->ops_AttrList);
            return do_super(cl, obj, msg);

        case IM_DRAW:
        case IM_DRAWFRAME:
        {
            struct impDraw *id = (struct impDraw *)msg;
            struct RastPort own;
            UWORD pen;
            WORD w, h;

            fd = INST_DATA(cl, obj);
            im = (struct Image *)obj;
            w = im->Width;
            h = im->Height;
            if (msg->MethodID == IM_DRAWFRAME)
            {
                w = id->imp_Dimensions.Width;
                h = id->imp_Dimensions.Height;
            }
            lxa_clean_rp(&own, id->imp_RPort);
            pen = lxa_draw_frame(&own, fd->type, fd->recessed,
                                 id->imp_Offset.X + im->LeftEdge, id->imp_Offset.Y + im->TopEdge,
                                 w, h, id->imp_State, fd->edges_only, pens_of(id->imp_DrInfo));
            lxa_frame_rp(id->imp_RPort, pen, fd->edges_only ? JAM1 : JAM2);
            return 1;
        }

        case IM_FRAMEBOX:
        {
            struct impFrameBox *fb = (struct impFrameBox *)msg;
            WORD hh, vv;

            struct IBox *c = fb->imp_ContentsBox, *f = fb->imp_FrameBox;

            fd = INST_DATA(cl, obj);
            if (fb->imp_FrameFlags & FRAMEF_SPECIFY)
            {
                /* the frame's size is given: centre it on the contents */
                f->Left = c->Left + (c->Width - f->Width) / 2;
                f->Top = c->Top + (c->Height - f->Height) / 2;
                return 1;
            }
            /* AmigaOS 3.1 (probe intuition/iclassnew): the space the frame
             * leaves around its contents on each side, with or without a
             * DrawInfo */
            switch (fd->type)
            {
                case FRAME_BUTTON:      hh = 4; vv = 2; break;
                case FRAME_RIDGE:       hh = 6; vv = 3; break;
                case FRAME_ICONDROPBOX: hh = 8; vv = 4; break;
                default:                hh = 2; vv = 2; break;
            }
            f->Left = c->Left - hh;
            f->Top = c->Top - vv;
            f->Width = c->Width + 2 * hh;
            f->Height = c->Height + 2 * vv;
            return 1;
        }

        default:
            return do_super(cl, obj, msg);
    }
}

VOID _intuition_PrintIText(register struct IntuitionBase *IntuitionBase __asm("a6"),
                           register struct RastPort *rp __asm("a0"),
                           register const struct IntuiText *iText __asm("a1"),
                           register WORD left __asm("d0"),
                           register WORD top __asm("d1"));

/* itexticlass: an image that prints the IntuiText chain of IA_Data at its
 * box's corner.  AmigaOS 3.1 (probe intuition/iclassnew) draws every text
 * in the image's IA_FGPen (default 0) in JAM1, whatever the IntuiTexts'
 * own pens and modes, the same in every state. */
ULONG lxa_itexticlass_dispatch(register struct IClass *cl __asm("a0"),
                               register Object *obj __asm("a2"),
                               register Msg msg __asm("a1"))
{
    struct Image *im = (struct Image *)obj;

    switch (msg->MethodID)
    {
        case OM_NEW:
            obj = (Object *)do_super(cl, obj, msg);
            if (obj && !FindTagItem(IA_FGPen, ((struct opSet *)msg)->ops_AttrList))
                ((struct Image *)obj)->PlanePick = 0;
            return (ULONG)obj;

        case IM_DRAW:
        case IM_DRAWFRAME:
        {
            struct impDraw *id = (struct impDraw *)msg;
            const struct IntuiText *it;

            if (!id->imp_RPort)
                return 0;
            for (it = (const struct IntuiText *)im->ImageData; it; it = it->NextText)
            {
                struct IntuiText one = *it;
                one.FrontPen = im->PlanePick;
                one.DrawMode = JAM1;
                one.NextText = NULL;
                _intuition_PrintIText(NULL, id->imp_RPort, &one,
                                      id->imp_Offset.X + im->LeftEdge, id->imp_Offset.Y + im->TopEdge);
            }
            return 1;
        }

        default:
            return do_super(cl, obj, msg);
    }
}

/*
 * pointerclass: a mouse pointer made from a BitMap (POINTERA_BitMap, the
 * first two planes) for WA_Pointer / SetWindowPointer(), which reads the bitmap;
 * OM_NEW gets the memory for that.  None of the POINTERA_* attributes can be read
 * back (AmigaOS 3.1, probes intuition/iclassnew, pointerobj).
 */
const ULONG lxa_pointerclass_instsize = sizeof(struct LxaPointerImage);

/* Memory for the pointer that `bm` has, `words` * 16 pixels wide if the hardware can.
 * The caller sets the offsets and resolutions.  FALSE: no memory, or no bitmap */
BOOL lxa_pointer_image(struct LxaPointerImage *image, struct BitMap *bm, LONG words)
{
    image->object = TRUE;
    image->data = NULL;
    image->bitmap = bm;
    image->height = bm ? bm->Rows : 0;
    image->words = words < 2 ? 1 : words < 3 ? 2 : 4;
    if (image->height)
        image->data = AllocVec((ULONG)(image->height + 2) * image->words * 4, MEMF_CHIP | MEMF_CLEAR);
    if (!image->data)
        image->height = 0;
    return image->data != NULL;
}

ULONG lxa_pointerclass_dispatch(register struct IClass *cl __asm("a0"),
                                register Object *obj __asm("a2"),
                                register Msg msg __asm("a1"))
{
    struct LxaPointerImage *image;

    switch (msg->MethodID)
    {
        case OM_NEW:
            obj = (Object *)do_super(cl, obj, msg);
            if (obj)
            {
                struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList;

                image = INST_DATA(cl, obj);
                image->x = GetTagData(POINTERA_XOffset, 0, tags);
                image->y = GetTagData(POINTERA_YOffset, 0, tags);
                image->xres = GetTagData(POINTERA_XResolution, 0, tags);
                image->yres = GetTagData(POINTERA_YResolution, 0, tags);
                lxa_pointer_image(image, (struct BitMap *)GetTagData(POINTERA_BitMap, 0, tags),
                                  GetTagData(POINTERA_WordWidth, 1, tags));
            }
            return (ULONG)obj;

        case OM_DISPOSE:
            image = INST_DATA(cl, obj);
            FreeVec(image->data);
            return do_super(cl, obj, msg);

        case OM_GET:
            return 0;

        default:
            return do_super(cl, obj, msg);
    }
}
