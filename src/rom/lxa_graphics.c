#include <exec/types.h>
//#include <exec/memory.h>
//#include <exec/libraries.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <exec/initializers.h>
#include <exec/tasks.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>

#include <stdint.h>

#include <graphics/sprite.h>
#include <graphics/view.h>
#include <graphics/modeid.h>
#include <graphics/videocontrol.h>
#include <graphics/gfxbase.h>
#include <graphics/gfxnodes.h>
#include <graphics/monitor.h>
#include <graphics/rastport.h>
#include <graphics/gfx.h>
#include <graphics/regions.h>
#include <graphics/clip.h>
#include <graphics/layers.h>
#include <graphics/gels.h>
#include <graphics/collide.h>
#include <graphics/scale.h>
#include <graphics/text.h>
#include <hardware/blit.h>

#include <clib/utility_protos.h>
#include <inline/utility.h>
#include <clib/layers_protos.h>
#include <inline/layers.h>

#include <intuition/intuitionbase.h>

#include "lxa_layers.h"
#include "util.h"
#include "lxa_look.h"

/* Forward declaration for input processing (defined in lxa_intuition.c) */
extern VOID _intuition_ProcessInputEvents(struct Screen *screen);

/* Global IntuitionBase (defined in exec.c) - used to avoid OpenLibrary from interrupt context */
extern struct IntuitionBase *IntuitionBase;
extern struct ExecBase *SysBase;
extern struct UtilityBase *UtilityBase;

#define LXA_RTG_M68K
#include "lxa_rtg.h"

/* Forward declarations for Topaz font (defined later in this file) */
static struct TextFont g_topaz8_font, g_topaz9_font;
static void init_topaz8_font(void);

/* Screen position of a layer's coordinate origin: rendering honours the
 * layer's scroll offset (AmigaOS 3.1: x_screen = x + MinX - Scroll_X,
 * verified with ScrollLayer() in Phase 220).  SuperBitMap layers keep
 * their own Sync/CopySBitMap based scrolling. */
#define LAYER_ORIGIN_X(l) ((l)->bounds.MinX - (((l)->Flags & LAYERSUPER) ? 0 : (l)->Scroll_X))
#define LAYER_ORIGIN_Y(l) ((l)->bounds.MinY - (((l)->Flags & LAYERSUPER) ? 0 : (l)->Scroll_Y))

#define GFXASSOCIATE_HASHSIZE 8
#define GRAPHICS_TFE_MATCHWORD 0x4E1B   /* value AmigaOS 3.1 uses (reference) */

static BOOL ClipIntersectRects(WORD minX1, WORD minY1, WORD maxX1, WORD maxY1,
                                WORD minX2, WORD minY2, WORD maxX2, WORD maxY2,
                                WORD *outMinX, WORD *outMinY, WORD *outMaxX, WORD *outMaxY);
static LONG BltBitMapCore(CONST struct BitMap *srcBitMap,
                          WORD xSrc,
                          WORD ySrc,
                          struct BitMap *destBitMap,
                          WORD xDest,
                          WORD yDest,
                          WORD xSize,
                          WORD ySize,
                          UBYTE minterm,
                          UBYTE mask,
                          CONST PLANEPTR bltMask,
                          UWORD maskBytesPerRow);
static LONG _graphics_BltBitMap(register struct GfxBase *GfxBase __asm("a6"),
                                register CONST struct BitMap *srcBitMap __asm("a0"),
                                register WORD xSrc __asm("d0"),
                                register WORD ySrc __asm("d1"),
                                register struct BitMap *destBitMap __asm("a1"),
                                register WORD xDest __asm("d2"),
                                register WORD yDest __asm("d3"),
                                register WORD xSize __asm("d4"),
                                register WORD ySize __asm("d5"),
                                register UBYTE minterm __asm("d6"),
                                register UBYTE mask __asm("d7"),
                                register PLANEPTR tempA __asm("a2"));
static VOID _graphics_EraseRect(register struct GfxBase *GfxBase __asm("a6"),
                                register struct RastPort *rp __asm("a1"),
                                register LONG xMin __asm("d0"),
                                register LONG yMin __asm("d1"),
                                register LONG xMax __asm("d2"),
                                register LONG yMax __asm("d3"));
static VOID graphics_screen_adopt_bitmap(struct Screen *screen,
                                         struct BitMap *bm);
static VOID _graphics_AddVSprite(register struct GfxBase *GfxBase __asm("a6"),
                                 register struct VSprite *vSprite __asm("a0"),
                                 register struct RastPort *rp __asm("a1"));
static VOID _graphics_RemVSprite(register struct GfxBase *GfxBase __asm("a6"),
                                 register struct VSprite *vSprite __asm("a0"));
static UBYTE GetPlaneBit(CONST PLANEPTR plane, UWORD bytesPerRow, WORD x, WORD y);
static void SetPlaneBit(PLANEPTR plane, UWORD bytesPerRow, WORD x, WORD y, UBYTE value);
static WORD graphics_vsprite_words_per_line(CONST struct VSprite *vSprite);
static WORD graphics_vsprite_mask_depth(CONST struct VSprite *vSprite);

static WORD graphics_reserve_sprite_slots(struct GfxBase *GfxBase,
                                          WORD requested_num,
                                          BOOL attached,
                                          UWORD *primary_num,
                                          UWORD *secondary_num)
{
    UBYTE reserved_mask;
    WORD result = -1;

    if (!GfxBase || !primary_num)
        return -1;

    *primary_num = (UWORD)-1;
    if (secondary_num)
        *secondary_num = (UWORD)-1;

    Disable();

    reserved_mask = GfxBase->SpriteReserved;

    if (attached)
    {
        WORD pair_base = -1;

        if (requested_num == -1)
        {
            WORD candidate;

            for (candidate = 0; candidate <= 6; candidate += 2)
            {
                UBYTE pair_mask = (UBYTE)(0x03U << candidate);

                if ((reserved_mask & pair_mask) == 0)
                {
                    pair_base = candidate;
                    reserved_mask |= pair_mask;
                    break;
                }
            }
        }
        else if (requested_num >= 0 && requested_num <= 6 && (requested_num & 1) == 0)
        {
            UBYTE pair_mask = (UBYTE)(0x03U << requested_num);

            if ((reserved_mask & pair_mask) == 0)
            {
                pair_base = requested_num;
                reserved_mask |= pair_mask;
            }
        }

        if (pair_base >= 0)
        {
            *primary_num = (UWORD)pair_base;
            if (secondary_num)
                *secondary_num = (UWORD)(pair_base + 1);
            result = pair_base;
        }
    }
    else
    {
        if (requested_num == -1)
        {
            WORD candidate;

            for (candidate = 0; candidate < 8; candidate++)
            {
                UBYTE sprite_mask = (UBYTE)(0x01U << candidate);

                if ((reserved_mask & sprite_mask) == 0)
                {
                    reserved_mask |= sprite_mask;
                    *primary_num = (UWORD)candidate;
                    result = candidate;
                    break;
                }
            }
        }
        else if (requested_num >= 0 && requested_num < 8)
        {
            UBYTE sprite_mask = (UBYTE)(0x01U << requested_num);

            if ((reserved_mask & sprite_mask) == 0)
            {
                reserved_mask |= sprite_mask;
                *primary_num = (UWORD)requested_num;
                result = requested_num;
            }
        }
    }

    if (result >= 0)
        GfxBase->SpriteReserved = reserved_mask;

    Enable();
    return result;
}

static WORD graphics_anim_fixed_to_coord(WORD anim_coord, WORD comp_trans)
{
    LONG coord = ((LONG)anim_coord + (LONG)comp_trans) >> 5;

    if (coord & 1)
        coord += 2;

    return (WORD)(coord >> 1);
}

static ULONG graphics_vsprite_shadow_size(CONST struct VSprite *vSprite)
{
    WORD words_per_line = graphics_vsprite_words_per_line(vSprite);

    if (!vSprite || vSprite->Height <= 0 || words_per_line <= 0)
        return 0;

    return (ULONG)vSprite->Height * (ULONG)words_per_line * sizeof(WORD);
}

/* RKRM: the SaveBuffer holds every plane of the RastPort's BitMap */
static ULONG graphics_vsprite_savebuffer_size(CONST struct VSprite *vSprite, CONST struct RastPort *rp)
{
    ULONG shadow_size = graphics_vsprite_shadow_size(vSprite);
    WORD depth = (rp && rp->BitMap) ? rp->BitMap->Depth : graphics_vsprite_mask_depth(vSprite);

    if (shadow_size == 0 || depth <= 0)
        return 0;

    return shadow_size * (ULONG)depth;
}

struct BlitWaitQNode
{
    struct Node node;
    struct Task *task;
};

static BOOL graphics_blit_queues_empty(struct GfxBase *GfxBase)
{
    return GfxBase && (GfxBase->blthd == NULL) && (GfxBase->bsblthd == NULL);
}

static void graphics_signal_next_blit_waiter_locked(struct GfxBase *GfxBase)
{
    struct BlitWaitQNode *waiter;

    if (!GfxBase || IsListEmpty(&GfxBase->BlitWaitQ))
        return;

    waiter = (struct BlitWaitQNode *)GfxBase->BlitWaitQ.lh_Head;
    if (waiter && waiter->task)
    {
        Signal(waiter->task, 1UL << SIGB_BLIT);
    }
}

static void graphics_process_queued_blits(struct GfxBase *GfxBase)
{
    struct Task *me;

    if (!GfxBase)
        return;

    me = FindTask(NULL);
    if (!me)
        return;

    for (;;)
    {
        struct bltnode *blit = NULL;

        Disable();

        if (GfxBase->BlitOwner != NULL)
        {
            Enable();
            return;
        }

        /* Blits queued while the blitter was owned run in queue order:
         * AmigaOS 3.1 runs a pending QBlit() before a later QBSBlit()
         * (verified on the reference machine). */
        if (GfxBase->blthd)
        {
            blit = GfxBase->blthd;
            GfxBase->blthd = blit->n;
            if (!GfxBase->blthd)
                GfxBase->blttl = NULL;
        }
        else if (GfxBase->bsblthd)
        {
            blit = GfxBase->bsblthd;
            GfxBase->bsblthd = blit->n;
            if (!GfxBase->bsblthd)
                GfxBase->bsblttl = NULL;
        }
        else
        {
            graphics_signal_next_blit_waiter_locked(GfxBase);
            Enable();
            return;
        }

        GfxBase->BlitOwner = me;
        Enable();

        DPRINTF(LOG_DEBUG, "_graphics: processing queued blit node=0x%08lx\n", (ULONG)blit);

        if (blit->function)
        {
            while (blit->function() != 0)
            {
            }
        }

        if ((blit->stat & CLEANUP) && blit->cleanup)
        {
            blit->cleanup();
        }

        Disable();
        if (GfxBase->BlitOwner == me)
            GfxBase->BlitOwner = NULL;
        if (graphics_blit_queues_empty(GfxBase))
            graphics_signal_next_blit_waiter_locked(GfxBase);
        Enable();
    }
}

/* Forward declarations for graphics functions */
static VOID _graphics_SetRGB4CM ( register struct GfxBase * GfxBase __asm("a6"),
                                  register struct ColorMap * colorMap __asm("a0"),
                                  register LONG index __asm("d0"),
                                  register ULONG red __asm("d1"),
                                  register ULONG green __asm("d2"),
                                  register ULONG blue __asm("d3"));
static VOID _graphics_SetRGB32CM ( register struct GfxBase * GfxBase __asm("a6"),
                                   register struct ColorMap * cm __asm("a0"),
                                   register ULONG n __asm("d0"),
                                   register ULONG r __asm("d1"),
                                   register ULONG g __asm("d2"),
                                   register ULONG b __asm("d3"));
static ULONG _graphics_ObtainPen ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ColorMap * cm __asm("a0"),
                                                        register ULONG n __asm("d0"),
                                                        register ULONG r __asm("d1"),
                                                        register ULONG g __asm("d2"),
                                                        register ULONG b __asm("d3"),
                                                        register LONG f __asm("d4"));

#define GRAPHICS_PEN_NONE ((UWORD)0xFFFF)

static VOID graphics_cm_store_rgb32(struct ColorMap *cm, ULONG n, ULONG r, ULONG g, ULONG b);

/*
 * PaletteExtra as AmigaOS 3.1 keeps it (reference, Phase 222b): pe_RefCnt
 * is an array of UWORD reference counts, pe_AllocList an array of UBYTE
 * links (255 ends a list) whatever view.h declares.  pe_FirstFree and
 * pe_FirstShared head the free and shared lists; an empty list reads as
 * 255 (from a link) or 0xFFFF (never used).  Exclusive pens are in no
 * list; their links are left as they were.
 */
#define GRAPHICS_PEN_END 0xFF

static UWORD *graphics_palette_ref_counts(struct PaletteExtra *pe)
{
    return (UWORD *)pe->pe_RefCnt;
}

static UBYTE *graphics_palette_alloc_list(struct PaletteExtra *pe)
{
    return (UBYTE *)pe->pe_AllocList;
}

static VOID graphics_color_get(CONST struct ColorMap *cm,
                               ULONG index,
                               ULONG *r,
                               ULONG *g,
                               ULONG *b)
{
    UWORD hibits;
    ULONG red8;
    ULONG green8;
    ULONG blue8;

    hibits = ((CONST UWORD *)cm->ColorTable)[index];
    red8 = (hibits & 0x0f00) >> 4;
    green8 = (hibits & 0x00f0);
    blue8 = (hibits & 0x000f) << 4;

    if ((cm->Type > COLORMAP_TYPE_V1_2) && cm->LowColorBits)
    {
        UWORD lobits = ((CONST UWORD *)cm->LowColorBits)[index];

        red8 |= (lobits & 0x0f00) >> 8;
        green8 |= (lobits & 0x00f0) >> 4;
        blue8 |= (lobits & 0x000f);
    }

    *r = red8 * 0x01010101UL;
    *g = green8 * 0x01010101UL;
    *b = blue8 * 0x01010101UL;
}

/*
 * How far a pen's colour is from a wanted one, as AmigaOS 3.1 measures it
 * (probe graphics/nearpen): the largest gun difference and a half of the
 * middle one and a quarter of the smallest, here times four.  FindColor()
 * takes the wanted guns with all their bits, the pen's with 8.
 */
static ULONG graphics_color_distance(CONST struct ColorMap *cm, ULONG pen, CONST ULONG want[3], ULONG shift)
{
    ULONG have[3], max = 0, min = (ULONG)-1, sum = 0;
    WORD i;

    graphics_color_get(cm, pen, &have[0], &have[1], &have[2]);
    for (i = 0; i < 3; i++)
    {
        ULONG h = (have[i] & 0xff000000) >> shift;
        ULONG w = want[i] >> shift;
        ULONG d = h > w ? h - w : w - h;

        if (d > max)
            max = d;
        if (d < min)
            min = d;
        sum += d;
    }

    /* 4 * max + 2 * mid + min */
    return 2 * (sum + max) - min;
}

/*
 * Unlink pen from the list at *head, which holds count pens; FALSE if it is
 * not in it.  The lists are walked by their counts (pe_NFree, pe_NShared):
 * with 256 colours the end marker 255 is also a pen (AmigaOS 3.1, probe
 * graphics/rgb32: the free list of an 8-bit screen starts at pen 255).
 */
static BOOL graphics_palette_remove_pen(struct PaletteExtra *pe,
                                        UWORD *head,
                                        UWORD pen,
                                        UWORD count)
{
    UBYTE *alloc_list = graphics_palette_alloc_list(pe);
    UWORD prev = 0xFFFF;
    UWORD cur = *head;
    UWORD n = 0;

    while (n++ < count && cur < 256)
    {
        if (cur == pen)
        {
            if (prev == 0xFFFF)
                *head = alloc_list[cur];
            else
                alloc_list[prev] = alloc_list[cur];
            return TRUE;
        }

        prev = cur;
        cur = alloc_list[cur];
    }

    return FALSE;
}

static VOID graphics_palette_push_pen(struct PaletteExtra *pe,
                                      UWORD *head,
                                      UWORD pen)
{
    UBYTE *alloc_list = graphics_palette_alloc_list(pe);

    alloc_list[pen] = (UBYTE)*head;
    *head = pen;
}

/* the LVO: D0 = 0, D1 and A1 as the caller passed them, the flags X only
 * (AmigaOS 3.1, probe graphics/bltclearcc; Fred Fish AmigaCOMAL branches on
 * Z after it) */
extern void _graphics_BltClear_Regs(void);
asm(".text\n\t.even\n"
    "__graphics_BltClear_Regs:\n\t"
    "movem.l d1/a1,-(sp)\n\t"
    "jsr __graphics_BltClear\n\t"
    "movem.l (sp)+,d1/a1\n\t"
    "moveq #0,d0\n\t"
    "move.w #0x10,ccr\n\t"
    "rts\n");

/* called from GFX_LOCKED() */
#define GFX_ENTRY __attribute__((used))

static VOID _graphics_RectFill ( register struct GfxBase * GfxBase __asm("a6"),
                                 register struct RastPort * rp __asm("a1"),
                                 register WORD xMin __asm("d0"),
                                 register WORD yMin __asm("d1"),
                                 register WORD xMax __asm("d2"),
                                 register WORD yMax __asm("d3"));
static PLANEPTR _graphics_AllocRaster ( register struct GfxBase * GfxBase __asm("a6"),
                                        register UWORD width __asm("d0"),
                                        register UWORD height __asm("d1"));
static VOID _graphics_FreeRaster ( register struct GfxBase * GfxBase __asm("a6"),
                                   register PLANEPTR p __asm("a0"),
                                   register UWORD width __asm("d0"),
                                   register UWORD height __asm("d1"));
static BOOL region_OrRegionRegion_abs ( register struct GfxBase * GfxBase __asm("a6"),
                                       register CONST struct Region * srcRegion __asm("a0"),
                                       register struct Region * destRegion __asm("a1"));
static BOOL region_ClearRectRegion_abs ( register struct GfxBase * GfxBase __asm("a6"),
                                       register struct Region * region __asm("a0"),
                                       register CONST struct Rectangle * rectangle __asm("a1"));
static VOID _graphics_ClearEOL ( register struct GfxBase * GfxBase __asm("a6"),
                                 register struct RastPort * rp __asm("a1"));
static VOID _graphics_RemFont ( register struct GfxBase * GfxBase __asm("a6"),
                                register struct TextFont * textFont __asm("a1"));
static VOID _graphics_StripFont ( register struct GfxBase * GfxBase __asm("a6"),
                                  register struct TextFont * font __asm("a0"));
static LONG _graphics_WritePixel ( register struct GfxBase * GfxBase __asm("a6"),
                                   register struct RastPort * rp __asm("a1"),
                                   register WORD x __asm("d0"),
                                   register WORD y __asm("d1"));
static ULONG _graphics_ReadPixel ( register struct GfxBase * GfxBase __asm("a6"),
                                   register struct RastPort * rp __asm("a1"),
                                   register WORD x __asm("d0"),
                                   register WORD y __asm("d1"));
static LONG _graphics_AreaMove ( register struct GfxBase * GfxBase __asm("a6"),
                                 register struct RastPort * rp __asm("a1"),
                                 register LONG x __asm("d0"),
                                 register LONG y __asm("d1"));
static LONG _graphics_AreaDraw ( register struct GfxBase * GfxBase __asm("a6"),
                                 register struct RastPort * rp __asm("a1"),
                                 register LONG x __asm("d0"),
                                 register LONG y __asm("d1"));
static VOID _graphics_Draw ( register struct GfxBase * GfxBase __asm("a6"),
                             register struct RastPort * rp __asm("a1"),
                             register WORD x __asm("d0"),
                             register WORD y __asm("d1"));
static VOID _graphics_Move ( register struct GfxBase * GfxBase __asm("a6"),
                             register struct RastPort * rp __asm("a1"),
                             register WORD x __asm("d0"),
                             register WORD y __asm("d1"));
static LONG _graphics_ReadPixelArray8 ( register struct GfxBase * GfxBase __asm("a6"),
                                         register struct RastPort * rp __asm("a0"),
                                         register UWORD xstart __asm("d0"),
                                         register UWORD ystart __asm("d1"),
                                         register UWORD xstop __asm("d2"),
                                         register UWORD ystop __asm("d3"),
                                         register UBYTE * array __asm("a2"),
                                         register struct RastPort * temprp __asm("a1"));
static LONG _graphics_WritePixelArray8 ( register struct GfxBase * GfxBase __asm("a6"),
                                          register struct RastPort * rp __asm("a0"),
                                          register UWORD xstart __asm("d0"),
                                          register UWORD ystart __asm("d1"),
                                          register UWORD xstop __asm("d2"),
                                          register UWORD ystop __asm("d3"),
                                         register UBYTE * array __asm("a2"),
                                         register struct RastPort * temprp __asm("a1"));
static ULONG _graphics_GetAPen ( register struct GfxBase * GfxBase __asm("a6"),
                                 register struct RastPort * rp __asm("a0"));
static ULONG _graphics_GetOutlinePen ( register struct GfxBase * GfxBase __asm("a6"),
                                       register struct RastPort * rp __asm("a0"));
static VOID _graphics_SetAPen ( register struct GfxBase * GfxBase __asm("a6"),
                                register struct RastPort * rp __asm("a1"),
                                register UBYTE pen __asm("d0"));
static VOID _graphics_SetDrMd ( register struct GfxBase * GfxBase __asm("a6"),
                                register struct RastPort * rp __asm("a1"),
                                register UBYTE drawMode __asm("d0"));
static UWORD _graphics_ScalerDiv ( register struct GfxBase * GfxBase __asm("a6"),
                                   register ULONG factor __asm("d0"),
                                   register ULONG numerator __asm("d1"),
                                   register ULONG denominator __asm("d2"));
static VOID _graphics_EraseRect ( register struct GfxBase * GfxBase __asm("a6"),
                                  register struct RastPort * rp __asm("a1"),
                                  register LONG xMin __asm("d0"),
                                  register LONG yMin __asm("d1"),
                                  register LONG xMax __asm("d2"),
                                  register LONG yMax __asm("d3"));

/* Drawing modes from rastport.h */
#ifndef JAM1
#define JAM1        0
#define JAM2        1
#define COMPLEMENT  2
#define INVERSVID   4
#endif

static void gfx_fill_rect(struct RastPort *rp, WORD xMin, WORD yMin, WORD xMax, WORD yMax,
                          BYTE pen, UBYTE drawmode, BOOL usePattern);

/* RastPort flags */
#ifndef FRST_DOT
#define FRST_DOT    0x01
#define ONE_DOT     0x02
#define DBUFFER     0x04
#define AREAOUTLINE 0x08
#define NOCROSSFILL 0x20
#endif

/*
 * Interleaved bitmaps (AmigaOS 3.1, probe graphics/bmattr): the rows of all
 * planes follow each other, BytesPerRow covers one row of every plane and
 * Planes[i] = Planes[0] + i * row bytes.  graphics marks such a bitmap with
 * 0x805c in BitMap.pad; a single-plane bitmap is never interleaved.  All
 * pixel code addresses Planes[p] + y * BytesPerRow, which is right for both
 * layouts - only the width differs.  y * BytesPerRow needs 32 bits: 640 pixels
 * in 16 colours pass 64 KB at row 205 (probe graphics/bigplanes).
 */
#define LXA_BM_INTERLEAVED 0x805c

static inline BOOL gfx_bm_interleaved(const struct BitMap *bm)
{
    return bm->pad == LXA_BM_INTERLEAVED && bm->Depth > 1;
}

/* bytes of one row of one plane */
static inline UWORD gfx_bm_rowbytes(const struct BitMap *bm)
{
    return gfx_bm_interleaved(bm) ? (UWORD)(bm->BytesPerRow / bm->Depth) : bm->BytesPerRow;
}

/* width of a bitmap in pixels (RTG: the chunky width) */
static inline LONG gfx_bm_width(const struct BitMap *bm)
{
    ULONG bytes;

    if (lxa_rtg_is(bm))
        return (LONG)LXA_RTG_EXTL(bm, LXA_RTG_EXT_WIDTH);
    bytes = gfx_bm_rowbytes(bm);
    /* Without this m68k GCC multiplied the low word only and compared all 32
     * bits of the register, whose upper half was whatever the caller left
     * there (ScrollRasterBF() with a negative distance; AGENTS.md 6.1). */
    __asm__ ("" : "+d" (bytes));
    return (LONG)(bytes << 3);
}

/* Move(), SetAPen(), SetBPen(), SetDrMd() and SetABPenDrMd() restart the
 * line pattern and the first-dot handling (observed on AmigaOS 3.1). */
static inline void gfx_reset_line(struct RastPort *rp)
{
    rp->linpatcnt = 15;
    rp->Flags |= FRST_DOT;
}

/* BitMap flags */
#ifndef BMF_STANDARD
#define BMF_STANDARD (1L << 3)   /* BMB_STANDARD = 3 */
#endif

/* tags of the AreaInfo flag table (see gfx_area_append()) */
#define GFX_AREA_MOVE     0   /* start of a polygon */
#define GFX_AREA_LINE     1   /* line end (AreaDraw) */
#define GFX_AREA_CLOSE    2   /* closing line added by the next shape */
#define GFX_AREA_ELLIPSE  3   /* centre, then radii (two entries) */

/*
 * The vector table of an AreaInfo (graphics.doc InitArea()): AreaMove(),
 * AreaDraw() and AreaEllipse() append one coordinate pair per entry and tag
 * it with one byte in the flag table; AreaEnd() walks both tables.  The tag
 * values are lxa's own (the table is private to graphics.library).
 */
static inline BOOL gfx_area_room(const struct AreaInfo *ai, WORD entries)
{
    return (LONG)ai->Count + entries <= (LONG)ai->MaxCount;
}

static inline BYTE gfx_area_last_tag(const struct AreaInfo *ai)
{
    return ai->FlagPtr[-1];
}

static void gfx_area_append(struct AreaInfo *ai, WORD x, WORD y, BYTE tag)
{
    WORD *vec = ai->VctrPtr;

    vec[0] = x;
    vec[1] = y;
    ai->VctrPtr = vec + 2;
    *ai->FlagPtr++ = tag;
    ai->Count++;
}

/* A polygon still open (its last entry is a line end away from the start
 * point) gets a closing line back to FirstX/FirstY before the next shape
 * starts; with the table full it stays open. */
static void gfx_area_close_shape(struct AreaInfo *ai)
{
    if (ai->Count == 0 || gfx_area_last_tag(ai) != GFX_AREA_LINE)
        return;
    if (ai->VctrPtr[-2] == ai->FirstX && ai->VctrPtr[-1] == ai->FirstY)
        return;
    if (gfx_area_room(ai, 1))
        gfx_area_append(ai, ai->FirstX, ai->FirstY, GFX_AREA_CLOSE);
}

/* Macros for flood fill tmpras access */
#define WIDTH_TO_BYTES(w) ((((w) + 15) >> 4) << 1)
#define COORD_TO_BYTEIDX(x, y, bpr) ((y) * (bpr) + ((x) >> 3))
#define XCOORD_TO_MASK(x) (0x80 >> ((x) & 7))

/* Use lxa_memset instead of memset to avoid conflict with libnix string.h */
static void lxa_memset(void *s, int c, ULONG n)
{
    UBYTE *p = (UBYTE *)s;
    while (n--)
        *p++ = (UBYTE)c;
}

static void lxa_memcpy(void *dest, const void *src, ULONG n)
{
    UBYTE *d = (UBYTE *)dest;
    const UBYTE *s = (const UBYTE *)src;

    while (n--)
        *d++ = *s++;
}

static ULONG graphics_sprite_data_word_count(UWORD wordwidth, UWORD height)
{
    return 4UL + ((ULONG)wordwidth * 2UL * (ULONG)height);
}

struct LxaExtSpriteData
{
    struct ExtSprite sprite;
    struct BitMap *bitmap;
};

static struct LxaExtSpriteData *graphics_extsprite_private(struct ExtSprite *sprite)
{
    if (!sprite)
        return NULL;

    return (struct LxaExtSpriteData *)sprite;
}

static LONG graphics_sprite_source_coord(UWORD dest_coord, LONG replication)
{
    if (replication >= 0)
        return (LONG)(dest_coord >> replication);

    return (LONG)((ULONG)dest_coord << (ULONG)(-replication));
}

static UBYTE graphics_bitmap_plane_bit(CONST struct BitMap *bm, UWORD plane, LONG x, LONG y)
{
    if (!bm || x < 0 || y < 0 || x >= (LONG)(gfx_bm_width(bm)) || y >= (LONG)bm->Rows)
        return 0;

    if (plane >= bm->Depth)
        return 0;

    return GetPlaneBit(bm->Planes[plane], bm->BytesPerRow, (WORD)x, (WORD)y);
}

static UBYTE graphics_old_sprite_plane_bit(CONST UWORD *old_data,
                                           UWORD source_height,
                                           UWORD plane,
                                           LONG x,
                                           LONG y)
{
    CONST UWORD *row;

    if (!old_data || plane > 1 || x < 0 || x >= 16 || y < 0 || y >= source_height)
        return 0;

    row = old_data + 2 + ((ULONG)y * 2UL);
    return (row[plane] & (0x8000U >> (UWORD)x)) ? 1 : 0;
}

static ULONG graphics_calc_hash_index(uintptr_t value, UWORD hashsize)
{
    UBYTE index = (value & 0xff)
                + ((value >> 8) & 0xff)
                + ((value >> 16) & 0xff)
                + ((value >> 24) & 0xff);

    index &= (UBYTE)(hashsize - 1);
    return index;
}

static LONG graphics_dummy_init(struct ExtendedNode *node, UWORD reserved)
{
    (void)node;
    (void)reserved;
    return 0;
}

static ULONG graphics_gfx_node_size(ULONG node_type)
{
    switch (node_type)
    {
        case VIEW_EXTRA_TYPE:
            return sizeof(struct ViewExtra);
        case VIEWPORT_EXTRA_TYPE:
            return sizeof(struct ViewPortExtra);
        case SPECIAL_MONITOR_TYPE:
            return sizeof(struct SpecialMonitor);
        case MONITOR_SPEC_TYPE:
            return sizeof(struct MonitorSpec);
        default:
            return 0;
    }
}

static APTR *graphics_hash_bucket_ptr(struct GfxBase *GfxBase, CONST APTR associateNode)
{
    ULONG index;

    if (!GfxBase || !GfxBase->hash_table || !associateNode)
        return NULL;

    index = graphics_calc_hash_index((uintptr_t)associateNode, GFXASSOCIATE_HASHSIZE);
    return (APTR *)&GfxBase->hash_table[index];
}

static struct TextFontExtension *graphics_text_font_extension(struct TextFont *font)
{
    struct TextFontExtension *tfe;

    if (!font)
        return NULL;

    tfe = (struct TextFontExtension *)font->tf_Extension;
    if (!tfe)
        return NULL;

    if ((tfe->tfe_MatchWord != GRAPHICS_TFE_MATCHWORD) || (tfe->tfe_BackPtr != font))
        return NULL;

    return tfe;
}

static ULONG graphics_query_header_length(ULONG size)
{
    return (size + 7) / 8;
}

/*
 * Phase 129: Full ECS display-mode database.
 *
 * The original 6-entry table caused CloantoScreenManager (PPaint) and
 * FinalWriter to exit immediately because their mode probes found no mode
 * with valid DimensionInfo ranges.  We now advertise the complete set of ECS
 * standard modes so that typical probe sequences (FindDisplayInfo /
 * GetDisplayInfoData / BestModeIDA) return plausible results regardless of
 * which specific mode combination the app asks for.
 *
 * All modes here are virtualized to lxa's physical 640×256 (HIRES PAL)
 * backing display — any OpenScreen request that maps to one of these IDs is
 * accepted and rendered at the closest physical resolution (HIRES or LORES,
 * interlaced doubled to single if needed).
 */
static const ULONG g_known_display_ids[] = {
    /* --- DEFAULT (no explicit monitor) --- */
    LORES_KEY,               /* 0x00000000 */
    LORESLACE_KEY,           /* 0x00000004 */
    EXTRAHALFBRITE_KEY,      /* 0x00000080 */
    EXTRAHALFBRITELACE_KEY,  /* 0x00000084 */
    HAM_KEY,                 /* 0x00000800 */
    HAMLACE_KEY,             /* 0x00000804 */
    HIRES_KEY,               /* 0x00008000 */
    HIRESLACE_KEY,           /* 0x00008004 */
    SUPER_KEY,               /* 0x00008020 */
    SUPERLACE_KEY,           /* 0x00008024 */
    HIRESHAM_KEY,            /* 0x00008800 */
    HIRESHAMLACE_KEY,        /* 0x00008804 */
    /* --- NTSC monitor --- */
    NTSC_MONITOR_ID | LORES_KEY,
    NTSC_MONITOR_ID | LORESLACE_KEY,
    NTSC_MONITOR_ID | EXTRAHALFBRITE_KEY,
    NTSC_MONITOR_ID | EXTRAHALFBRITELACE_KEY,
    NTSC_MONITOR_ID | HAM_KEY,
    NTSC_MONITOR_ID | HAMLACE_KEY,
    NTSC_MONITOR_ID | HIRES_KEY,
    NTSC_MONITOR_ID | HIRESLACE_KEY,
    NTSC_MONITOR_ID | SUPER_KEY,
    NTSC_MONITOR_ID | SUPERLACE_KEY,
    NTSC_MONITOR_ID | HIRESHAM_KEY,
    NTSC_MONITOR_ID | HIRESHAMLACE_KEY,
    /* --- PAL monitor --- */
    PAL_MONITOR_ID | LORES_KEY,
    PAL_MONITOR_ID | LORESLACE_KEY,
    PAL_MONITOR_ID | EXTRAHALFBRITE_KEY,
    PAL_MONITOR_ID | EXTRAHALFBRITELACE_KEY,
    PAL_MONITOR_ID | HAM_KEY,
    PAL_MONITOR_ID | HAMLACE_KEY,
    PAL_MONITOR_ID | HIRES_KEY,
    PAL_MONITOR_ID | HIRESLACE_KEY,
    PAL_MONITOR_ID | SUPER_KEY,
    PAL_MONITOR_ID | SUPERLACE_KEY,
    PAL_MONITOR_ID | HIRESHAM_KEY,
    PAL_MONITOR_ID | HIRESHAMLACE_KEY,
};

/*
 * RTG (Phase 241): with RTG enabled the display database also lists the
 * modes of an emulated Picasso96 uaegfx board (monitor IDs 0x5xxx0000 and
 * 0xfff00000, src/lxa/lxa_rtg.c).  The host owns that part of the database.
 */
ULONG graphics_rtg_call(ULONG op, ULONG a, ULONG b, ULONG c, ULONG d)
{
    return emucall5(EMU_CALL_GFX_RTG, op, a, b, c, d);
}

/* RTG_OP_RENDER: let the host draw into an RTG bitmap (src/lxa/lxa_rtg.c) */
ULONG graphics_rtg_render(ULONG op, CONST struct BitMap *bm, LONG x, LONG y, LONG w, LONG h,
                          ULONG fg, ULONG bg, ULONG mode, CONST APTR src, LONG srcmod,
                          LONG srcx, LONG srcy)
{
    ULONG a[RTGA_SIZE / 4];

    a[RTGA_BM / 4] = (ULONG)bm;
    a[RTGA_X / 4] = (ULONG)x;
    a[RTGA_Y / 4] = (ULONG)y;
    a[RTGA_W / 4] = (ULONG)w;
    a[RTGA_H / 4] = (ULONG)h;
    a[RTGA_FG / 4] = fg;
    a[RTGA_BG / 4] = bg;
    a[RTGA_MODE / 4] = mode;
    a[RTGA_CMAP / 4] = 0;
    a[RTGA_SRC / 4] = (ULONG)src;
    a[RTGA_SRCMOD / 4] = (ULONG)srcmod;
    a[RTGA_SRCX / 4] = (ULONG)srcx;
    a[RTGA_SRCY / 4] = (ULONG)srcy;
    a[RTGA_FMT / 4] = 0;
    a[RTGA_EXTRA / 4] = 0;
    return graphics_rtg_call(RTG_OP_RENDER, op, (ULONG)a, 0, 0);
}

static BOOL graphics_is_native_monitor(ULONG display_id)
{
    ULONG mon = display_id & MONITOR_ID_MASK;

    return mon == DEFAULT_MONITOR_ID || mon == PAL_MONITOR_ID || mon == NTSC_MONITOR_ID;
}

/* ~0: no RTG mode, else its DI_AVAIL_* flags */
static ULONG graphics_rtg_avail(ULONG display_id)
{
    if (display_id == INVALID_ID || graphics_is_native_monitor(display_id))
        return INVALID_ID;
    return graphics_rtg_call(RTG_OP_AVAIL, display_id, 0, 0, 0);
}

static BOOL graphics_display_id_is_known(ULONG display_id)
{
    ULONG i;

    if (display_id == INVALID_ID)
        return FALSE;
    if (!graphics_is_native_monitor(display_id))
        return graphics_rtg_avail(display_id) != INVALID_ID;

    for (i = 0; i < (sizeof(g_known_display_ids) / sizeof(g_known_display_ids[0])); i++)
    {
        if (g_known_display_ids[i] == display_id)
            return TRUE;
    }
    /* every mode key of the 3.1 ROM database (dual playfield, super-hires
     * HAM/EHB, scan-doubled, ...) on one of the known monitors
     * (tests/probes/graphics/modedb) */
    {
        static const UWORD keys[] = {
            0x0000, 0x8000, 0x8020, 0x0800, 0x0080, 0x0004, 0x8004, 0x8024,
            0x0804, 0x0084, 0x0400, 0x8400, 0x8420, 0x0404, 0x8404, 0x8424,
            0x0440, 0x8440, 0x8460, 0x0444, 0x8444, 0x8464, 0x8800, 0x8820,
            0x8804, 0x8824, 0x8080, 0x80a0, 0x8084, 0x80a4, 0x0008, 0x0808,
            0x0088, 0x8808
        };
        ULONG mon = display_id & MONITOR_ID_MASK;

        if (mon != DEFAULT_MONITOR_ID && mon != PAL_MONITOR_ID && mon != NTSC_MONITOR_ID)
            return FALSE;
        for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
            if ((display_id & ~MONITOR_ID_MASK) == keys[i])
                return TRUE;
    }

    return FALSE;
}

/*
 * Which display IDs exist on the emulated machine (AmigaOS 3.1, PAL, no
 * DEVS:Monitors - reference-verified by tests/probes/intuition/screenmodes):
 * the display database knows the default, PAL and NTSC monitors; IDs of
 * any other monitor (RTG, DblPAL, ...) do not exist (FindDisplayInfo()
 * NULL, ModeNotAvailable() ~0, OpenScreen() OSERR_UNKNOWNMODE).  NTSC
 * modes exist but have no monitor (DI_AVAIL_NOMONITOR, OSERR_NOMONITOR).
 * Unknown mode keys of an existing monitor are mapped to the closest
 * physical mode (graphics_virtualize_display_id).
 */
BOOL graphics_display_id_exists(ULONG display_id)
{
    if (display_id == INVALID_ID)
        return FALSE;
    if (graphics_is_native_monitor(display_id))
        return TRUE;
    return graphics_rtg_avail(display_id) != INVALID_ID;
}

/* DI_AVAIL_* flags of an existing display ID (0: available) */
ULONG graphics_display_id_not_available(ULONG display_id)
{
    if (!graphics_is_native_monitor(display_id))
        return graphics_rtg_avail(display_id);
    if ((display_id & MONITOR_ID_MASK) == NTSC_MONITOR_ID)
        return DI_AVAIL_NOMONITOR;
    return 0;
}

/*
 * Phase 129: Virtualization helper.
 * Maps any known (or unknown) display ID to a canonical "physical" ID
 * that our display layer can render.  We map to PAL HIRES or PAL LORES
 * depending on the HIRES bit of the requested mode.
 *
 * This is the Wine-style strategy: accept any mode that is at least
 * conceptually renderable on our hardware and silently downgrade it to
 * the closest physical mode we support.
 */
static ULONG graphics_virtualize_display_id(ULONG display_id)
{
    /* Keep HAM/LACE/EHB bits for property reporting, but treat all
     * SUPER_KEY modes the same as HIRES for geometry purposes. */
    if (display_id == INVALID_ID)
        return PAL_MONITOR_ID | HIRES_KEY;

    /* If it has HIRES (bit 15) or SUPER (HIRES | bit 5), use HIRES geometry */
    if (display_id & HIRES)
        return PAL_MONITOR_ID | HIRES_KEY;

    return PAL_MONITOR_ID | LORES_KEY;
}

static UWORD graphics_display_nominal_width(ULONG display_id)
{
    if ((display_id & SUPER_KEY) == SUPER_KEY)
        return 1280;
    return (display_id & HIRES) ? 640 : 320;
}

/* pixel width scale: 1 lores, 2 hires, 4 superhires */
static WORD graphics_display_xscale(ULONG display_id)
{
    if ((display_id & SUPER_KEY) == SUPER_KEY)
        return 4;
    return (display_id & HIRES) ? 2 : 1;
}

static UWORD graphics_display_nominal_height(ULONG display_id)
{
    UWORD height = ((display_id & MONITOR_ID_MASK) == NTSC_MONITOR_ID) ? 200 : 256;

    if (display_id & LACE)
        height *= 2;
    if (display_id & 0x8)       /* scan-doubled: half the lines */
        height /= 2;
    return height;
}

/* Overscan preferences (Phase 236): the text and standard overscan of a
 * monitor, written through SetDisplayInfoData(DTAG_DIMS) - by IPrefs from
 * ENV:Sys/overscan.prefs.  Kept per monitor in hires non-interlaced pixels
 * and scaled to each mode's resolution. */
struct GfxOscanPrefs
{
    BOOL             valid;
    struct Rectangle txt;
    struct Rectangle std;
};

#define GFX_OSCAN_MONITORS 2    /* 0: PAL (and the default monitor), 1: NTSC */
static struct GfxOscanPrefs *g_oscan_prefs;     /* AllocMem'd on first use */

static int graphics_oscan_slot(ULONG display_id)
{
    return ((display_id & MONITOR_ID_MASK) == NTSC_MONITOR_ID) ? 1 : 0;
}

/* one coordinate between mode pixels and hires non-interlaced pixels */
static WORD graphics_oscan_conv(WORD v, WORD xscale, BOOL is_max, BOOL is_x, BOOL lace, BOOL to_mode)
{
    LONG r = v;
    BOOL halve, twice;

    if (is_x)
    {
        halve = (xscale == 1) == to_mode;
        twice = (xscale == 4) == to_mode;
        if (xscale == 2)
            return v;
    }
    else
    {
        if (!lace)
            return v;
        halve = !to_mode;
        twice = to_mode;
    }
    if (halve && !twice)
        r = is_max ? ((r + 1) / 2) - 1 : r / 2;
    else if (twice && !halve)
        r = is_max ? (r + 1) * 2 - 1 : r * 2;
    return (WORD)r;
}

static VOID graphics_oscan_rect(struct Rectangle *dst, const struct Rectangle *src,
                                WORD xscale, BOOL lace, BOOL to_mode)
{
    dst->MinX = graphics_oscan_conv(src->MinX, xscale, FALSE, TRUE, lace, to_mode);
    dst->MinY = graphics_oscan_conv(src->MinY, xscale, FALSE, FALSE, lace, to_mode);
    dst->MaxX = graphics_oscan_conv(src->MaxX, xscale, TRUE, TRUE, lace, to_mode);
    dst->MaxY = graphics_oscan_conv(src->MaxY, xscale, TRUE, FALSE, lace, to_mode);
}

static UWORD graphics_display_total_rows(ULONG display_id)
{
    if ((display_id & MONITOR_ID_MASK) == PAL_MONITOR_ID)
        return 312;

    if ((display_id & MONITOR_ID_MASK) == NTSC_MONITOR_ID)
        return 262;

    return 262;
}

static ULONG graphics_copy_query(void *dest, ULONG dest_size, const void *src, ULONG src_size)
{
    ULONG copy_size;

    if (!dest || dest_size == 0)
        return 0;

    copy_size = (dest_size < src_size) ? dest_size : src_size;
    lxa_memcpy(dest, src, copy_size);
    return copy_size;
}

static struct CopList *graphics_alloc_placeholder_coplist(void)
{
    struct CopList *cop_list;

    cop_list = AllocMem(sizeof(struct CopList), MEMF_PUBLIC | MEMF_CLEAR);
    if (!cop_list)
        return NULL;

    cop_list->MaxCount = 1;
    return cop_list;
}

static struct cprlist *graphics_alloc_placeholder_cprlist(void)
{
    struct cprlist *cpr_list;

    cpr_list = AllocMem(sizeof(struct cprlist), MEMF_PUBLIC | MEMF_CLEAR);
    if (!cpr_list)
        return NULL;

    cpr_list->MaxCount = 1;
    cpr_list->start = AllocMem(2 * sizeof(UWORD), MEMF_PUBLIC | MEMF_CLEAR);
    if (!cpr_list->start)
    {
        FreeMem(cpr_list, sizeof(struct cprlist));
        return NULL;
    }

    return cpr_list;
}

static VOID graphics_free_placeholder_coplist(struct CopList *cop_list)
{
    if (cop_list)
        FreeMem(cop_list, sizeof(struct CopList));
}

static VOID graphics_free_placeholder_cprlist(struct cprlist *cpr_list)
{
    if (!cpr_list)
        return;

    if (cpr_list->start)
        FreeMem(cpr_list->start, 2 * sizeof(UWORD));

    FreeMem(cpr_list, sizeof(struct cprlist));
}

static ULONG graphics_vsprite_sort_key(CONST struct VSprite *vSprite)
{
    return (((ULONG)(UWORD)vSprite->Y) << 16) | (UWORD)vSprite->X;
}

static WORD graphics_vsprite_words_per_line(CONST struct VSprite *vSprite)
{
    if (!vSprite || vSprite->Width <= 0)
        return 0;

    if (vSprite->Flags & VSPRITE)
        return (WORD)((vSprite->Width + 15) >> 4);

    return vSprite->Width;
}

static WORD graphics_vsprite_mask_depth(CONST struct VSprite *vSprite)
{
    if (!vSprite)
        return 0;

    if (vSprite->Depth > 0)
        return vSprite->Depth;

    if (vSprite->Flags & VSPRITE)
        return 2;

    return 0;
}

static BOOL graphics_collmask_pixel_is_set(CONST UWORD *row, WORD words_per_line, WORD x)
{
    WORD word_index;
    WORD bit_index;

    if (!row || words_per_line <= 0 || x < 0 || x >= (words_per_line << 4))
        return FALSE;

    word_index = (WORD)(x >> 4);
    bit_index = (WORD)(x & 0x0f);

    return (row[word_index] & (0x8000U >> bit_index)) != 0;
}

static BOOL graphics_vsprite_get_occupied_bounds(CONST struct VSprite *vSprite,
                                                 WORD *left,
                                                 WORD *top,
                                                 WORD *right,
                                                 WORD *bottom)
{
    WORD words_per_line;
    WORD row;
    BOOL found = FALSE;

    if (!vSprite || !left || !top || !right || !bottom || vSprite->Height <= 0)
        return FALSE;

    words_per_line = graphics_vsprite_words_per_line(vSprite);
    if (words_per_line <= 0)
        return FALSE;

    *left = 0;
    *top = 0;
    *right = (WORD)((words_per_line << 4) - 1);
    *bottom = (WORD)(vSprite->Height - 1);

    if (!vSprite->CollMask)
        return TRUE;

    for (row = 0; row < vSprite->Height; row++)
    {
        CONST UWORD *coll_row = (CONST UWORD *)(CONST VOID *)(vSprite->CollMask + (row * words_per_line));
        WORD column;

        for (column = 0; column < (words_per_line << 4); column++)
        {
            if (!graphics_collmask_pixel_is_set(coll_row, words_per_line, column))
                continue;

            if (!found)
            {
                *left = column;
                *right = column;
                *top = row;
                *bottom = row;
                found = TRUE;
            }
            else
            {
                if (column < *left)
                    *left = column;
                if (column > *right)
                    *right = column;
                if (row < *top)
                    *top = row;
                if (row > *bottom)
                    *bottom = row;
            }
        }
    }

    return found;
}

static WORD graphics_vsprite_boundary_flags(CONST struct GelsInfo *gelsInfo,
                                            CONST struct VSprite *vSprite)
{
    WORD left;
    WORD top;
    WORD right;
    WORD bottom;
    WORD flags = 0;

    /* AmigaOS 3.1 (verified on the reference machine) checks the
     * boundary for every VSprite with a non-zero HitMask, not only for
     * those with the BORDERHIT bit set. */
    if (!gelsInfo || !vSprite || vSprite->HitMask == 0)
        return 0;

    if (!graphics_vsprite_get_occupied_bounds(vSprite, &left, &top, &right, &bottom))
        return 0;

    if ((WORD)(vSprite->Y + top) < gelsInfo->topmost)
        flags |= TOPHIT;
    if ((WORD)(vSprite->Y + bottom) > gelsInfo->bottommost)
        flags |= BOTTOMHIT;
    if ((WORD)(vSprite->X + left) < gelsInfo->leftmost)
        flags |= LEFTHIT;
    if ((WORD)(vSprite->X + right) > gelsInfo->rightmost)
        flags |= RIGHTHIT;

    return flags;
}

static BOOL graphics_vsprites_collide(CONST struct VSprite *left_vsprite,
                                      CONST struct VSprite *right_vsprite)
{
    WORD left_words;
    WORD right_words;
    WORD y_start;
    WORD y_end;
    WORD x_start;
    WORD x_end;
    WORD y;

    if (!left_vsprite || !right_vsprite || !left_vsprite->CollMask || !right_vsprite->CollMask ||
        left_vsprite->Height <= 0 || right_vsprite->Height <= 0)
    {
        return FALSE;
    }

    left_words = graphics_vsprite_words_per_line(left_vsprite);
    right_words = graphics_vsprite_words_per_line(right_vsprite);
    if (left_words <= 0 || right_words <= 0)
        return FALSE;

    y_start = (left_vsprite->Y > right_vsprite->Y) ? left_vsprite->Y : right_vsprite->Y;
    y_end = ((WORD)(left_vsprite->Y + left_vsprite->Height - 1) <
             (WORD)(right_vsprite->Y + right_vsprite->Height - 1))
                ? (WORD)(left_vsprite->Y + left_vsprite->Height - 1)
                : (WORD)(right_vsprite->Y + right_vsprite->Height - 1);
    x_start = (left_vsprite->X > right_vsprite->X) ? left_vsprite->X : right_vsprite->X;
    x_end = ((WORD)(left_vsprite->X + (left_words << 4) - 1) <
             (WORD)(right_vsprite->X + (right_words << 4) - 1))
                ? (WORD)(left_vsprite->X + (left_words << 4) - 1)
                : (WORD)(right_vsprite->X + (right_words << 4) - 1);

    if (y_start > y_end || x_start > x_end)
        return FALSE;

    for (y = y_start; y <= y_end; y++)
    {
        CONST UWORD *left_row = (CONST UWORD *)(CONST VOID *)(left_vsprite->CollMask + ((y - left_vsprite->Y) * left_words));
        CONST UWORD *right_row = (CONST UWORD *)(CONST VOID *)(right_vsprite->CollMask + ((y - right_vsprite->Y) * right_words));
        WORD x;

        for (x = x_start; x <= x_end; x++)
        {
            if (graphics_collmask_pixel_is_set(left_row, left_words, (WORD)(x - left_vsprite->X)) &&
                graphics_collmask_pixel_is_set(right_row, right_words, (WORD)(x - right_vsprite->X)))
            {
                return TRUE;
            }
        }
    }

    return FALSE;
}

static BOOL graphics_vsprites_old_bounds_overlap(CONST struct VSprite *left_vsprite,
                                                 CONST struct VSprite *right_vsprite)
{
    WORD left_left;
    WORD left_top;
    WORD left_right;
    WORD left_bottom;
    WORD right_left;
    WORD right_top;
    WORD right_right;
    WORD right_bottom;

    if (!left_vsprite || !right_vsprite || left_vsprite->Width <= 0 || left_vsprite->Height <= 0 ||
        right_vsprite->Width <= 0 || right_vsprite->Height <= 0)
    {
        return FALSE;
    }

    left_left = left_vsprite->OldX;
    left_top = left_vsprite->OldY;
    left_right = (WORD)(left_left + (left_vsprite->Width << 4) - 1);
    left_bottom = (WORD)(left_top + left_vsprite->Height - 1);

    right_left = right_vsprite->OldX;
    right_top = right_vsprite->OldY;
    right_right = (WORD)(right_left + (right_vsprite->Width << 4) - 1);
    right_bottom = (WORD)(right_top + right_vsprite->Height - 1);

    return !(left_right < right_left || right_right < left_left ||
             left_bottom < right_top || right_bottom < left_top);
}

/*
 * Bob background save/restore (AmigaOS 3.1, measured on the reference):
 * a SAVEBACK Bob's SaveBuffer holds the Width*16 x Height pixels at its
 * position, every plane of the RastPort's BitMap one after the other
 * (Width*Height words each, unaligned pixels shifted to bit 15).
 */
static BOOL graphics_bob_save_bitmap(struct RastPort *rp, struct VSprite *vSprite,
                                     struct BitMap *save_bm)
{
    struct Bob *bob = vSprite->VSBob;
    ULONG plane_size;
    WORD depth;
    WORD i;

    if (!rp || !rp->BitMap || !bob || !bob->SaveBuffer || vSprite->Width <= 0 ||
        vSprite->Height <= 0)
        return FALSE;

    depth = rp->BitMap->Depth > 8 ? 8 : rp->BitMap->Depth;
    lxa_memset(save_bm, 0, sizeof(*save_bm));
    save_bm->BytesPerRow = (UWORD)(vSprite->Width * 2);
    save_bm->Rows = (UWORD)vSprite->Height;
    save_bm->Depth = (UBYTE)depth;
    plane_size = (ULONG)save_bm->BytesPerRow * save_bm->Rows;
    for (i = 0; i < depth; i++)
        save_bm->Planes[i] = (PLANEPTR)((UBYTE *)bob->SaveBuffer + i * plane_size);
    return TRUE;
}

/*
 * Copy a GEL between bm, which has its size, and x, y of the RastPort, through
 * the RastPort's layer (probe graphics/boblayer; Final Writer's pop-up menus
 * are Bobs in a window).
 */
static VOID graphics_gel_blit(struct RastPort *rp, CONST struct VSprite *vSprite, WORD x, WORD y,
                              struct BitMap *bm, BOOL save, UBYTE planes, PLANEPTR mask)
{
    WORD x1 = x + (vSprite->Width << 4) - 1;
    WORD y1 = y + vSprite->Height - 1;
    struct ClipRect whole, *cr = &whole;

    if (rp->Layer)
    {
        x += LAYER_ORIGIN_X(rp->Layer);
        y += LAYER_ORIGIN_Y(rp->Layer);
        x1 += LAYER_ORIGIN_X(rp->Layer);
        y1 += LAYER_ORIGIN_Y(rp->Layer);
        cr = rp->Layer->ClipRect;
    }
    else
    {
        lxa_memset(&whole, 0, sizeof(whole));
        whole.bounds.MinX = x;
        whole.bounds.MinY = y;
        whole.bounds.MaxX = x1;
        whole.bounds.MaxY = y1;
    }
    for (; cr; cr = cr->Next)
    {
        struct BitMap *dest = cr->obscured ? cr->BitMap : rp->BitMap;
        WORD cx0, cy0, cx1, cy1, dx, dy;

        if (!dest || !ClipIntersectRects(x, y, x1, y1, cr->bounds.MinX, cr->bounds.MinY,
                                         cr->bounds.MaxX, cr->bounds.MaxY, &cx0, &cy0, &cx1, &cy1))
            continue;
        dx = cr->obscured ? cx0 - cr->bounds.MinX : cx0;
        dy = cr->obscured ? cy0 - cr->bounds.MinY : cy0;
        if (save)
            BltBitMapCore(dest, dx, dy, bm, cx0 - x, cy0 - y, cx1 - cx0 + 1, cy1 - cy0 + 1, 0xC0, planes, NULL, 0);
        else
            BltBitMapCore(bm, cx0 - x, cy0 - y, dest, dx, dy, cx1 - cx0 + 1, cy1 - cy0 + 1, 0xC0, planes, mask,
                          bm->BytesPerRow);
    }
}

static VOID graphics_save_bob_background(struct RastPort *rp, struct VSprite *vSprite)
{
    struct BitMap save_bm;

    if (!graphics_bob_save_bitmap(rp, vSprite, &save_bm))
        return;

    graphics_gel_blit(rp, vSprite, vSprite->X, vSprite->Y, &save_bm, TRUE, 0xFF, NULL);
}

/* put back the background a SAVEBACK Bob covered at OldX/OldY */
static VOID graphics_restore_bob_background(struct RastPort *rp, struct VSprite *vSprite)
{
    struct BitMap save_bm;
    struct Bob *bob = vSprite->VSBob;

    if (!bob || (vSprite->Flags & VSPRITE))
        return;

    if ((vSprite->Flags & (SAVEBACK | BACKSAVED)) == (SAVEBACK | BACKSAVED) &&
        (bob->Flags & SAVEBOB) == 0 && graphics_bob_save_bitmap(rp, vSprite, &save_bm))
    {
        graphics_gel_blit(rp, vSprite, vSprite->OldX, vSprite->OldY, &save_bm, FALSE, 0xFF, NULL);
    }
    vSprite->Flags &= ~BACKSAVED;
}

/*
 * RemIBob(): the Bob and every Bob drawn after it that overlaps it get
 * their backgrounds back (last drawn first) and lose BACKSAVED; Bobs
 * without SAVEBACK are not erased at all (AmigaOS 3.1, reference).
 */
static VOID graphics_clear_bob_immediately(struct GfxBase *GfxBase,
                                           struct RastPort *rp,
                                           struct VSprite *vSprite,
                                           struct VSprite *tail,
                                           BOOL retire)
{
    struct Bob *bob;
    struct VSprite *other;

    (void)GfxBase;

    if (!vSprite || !vSprite->VSBob)
        return;

    bob = vSprite->VSBob;
    if (bob->Flags & (BWAITING | BOBNIX))
    {
        bob->Flags &= ~BWAITING;
        return;
    }

    if (tail)
    {
        for (other = tail->PrevVSprite; other && other != vSprite; other = other->PrevVSprite)
        {
            if (other->VSBob && graphics_vsprites_old_bounds_overlap(vSprite, other))
                graphics_restore_bob_background(rp, other);
        }
    }
    graphics_restore_bob_background(rp, vSprite);

    if (retire)
    {
        bob->Flags &= ~(BWAITING | BDRAWN);
        bob->Flags |= BOBNIX;
    }
}

static VOID graphics_init_gels_sentinel(struct VSprite *vSprite, WORD x, WORD y)
{
    if (!vSprite)
        return;

    vSprite->OldX = x;
    vSprite->OldY = y;
    vSprite->X = x;
    vSprite->Y = y;
    vSprite->DrawPath = NULL;
    vSprite->ClearPath = NULL;
}

static VOID graphics_insert_vsprite_sorted(struct VSprite *head,
                                           struct VSprite *tail,
                                           struct VSprite *vSprite)
{
    struct VSprite *cursor;
    ULONG key;

    if (!head || !tail || !vSprite)
        return;

    key = graphics_vsprite_sort_key(vSprite);
    cursor = head;

    while (cursor->NextVSprite && cursor->NextVSprite != tail)
    {
        if (graphics_vsprite_sort_key(cursor->NextVSprite) >= key)
            break;
        cursor = cursor->NextVSprite;
    }

    vSprite->PrevVSprite = cursor;
    vSprite->NextVSprite = cursor->NextVSprite ? cursor->NextVSprite : tail;
    if (vSprite->NextVSprite)
        vSprite->NextVSprite->PrevVSprite = vSprite;
    cursor->NextVSprite = vSprite;
}

static BOOL graphics_build_vsprite_bitmap(CONST struct VSprite *vSprite,
                                          struct BitMap *bm)
{
    ULONG plane_size;
    ULONG plane;
    UBYTE *image_data;

    if (!vSprite || !bm || !vSprite->ImageData || vSprite->Width <= 0 ||
        vSprite->Height <= 0 || vSprite->Depth <= 0 || vSprite->Depth > 8)
    {
        return FALSE;
    }

    lxa_memset(bm, 0, sizeof(*bm));
    bm->BytesPerRow = (UWORD)(vSprite->Width * 2);
    bm->Rows = (UWORD)vSprite->Height;
    bm->Depth = (UWORD)vSprite->Depth;
    plane_size = (ULONG)bm->BytesPerRow * (ULONG)bm->Rows;
    image_data = (UBYTE *)vSprite->ImageData;

    for (plane = 0; plane < (ULONG)bm->Depth; plane++)
        bm->Planes[plane] = image_data + (plane * plane_size);

    return TRUE;
}

static VOID graphics_draw_vsprite(struct GfxBase *GfxBase,
                                  struct RastPort *rp,
                                  struct VSprite *vSprite)
{
    struct BitMap src_bm;

    if (!rp || !rp->BitMap || !vSprite)
        return;

    if (!graphics_build_vsprite_bitmap(vSprite, &src_bm))
        return;

    /*
     * A Bob (AmigaOS 3.1, reference): the image planes go to the planes
     * selected by PlanePick - through the ImageShadow with OVERLAY, as a
     * whole rectangle without - and the other planes get their PlaneOnOff
     * bit wherever the ImageShadow is set.
     */
    if (!(vSprite->Flags & VSPRITE) && vSprite->VSBob)
    {
        struct BitMap pick_bm;
        PLANEPTR shadow = (PLANEPTR)vSprite->VSBob->ImageShadow;
        UBYTE pick = vSprite->PlanePick;
        WORD depth = rp->BitMap->Depth > 8 ? 8 : rp->BitMap->Depth;
        WORD plane;
        WORD image_plane = 0;

        lxa_memset(&pick_bm, 0, sizeof(pick_bm));
        pick_bm.BytesPerRow = src_bm.BytesPerRow;
        pick_bm.Rows = src_bm.Rows;
        pick_bm.Depth = (UBYTE)depth;
        for (plane = 0; plane < depth; plane++)
        {
            if (pick & (1 << plane))
                pick_bm.Planes[plane] = image_plane < src_bm.Depth ?
                                        src_bm.Planes[image_plane++] : NULL;
            else
                pick_bm.Planes[plane] = (vSprite->PlaneOnOff & (1 << plane)) ?
                                        (PLANEPTR)0xFFFFFFFF : NULL;
        }

        graphics_gel_blit(rp, vSprite, vSprite->X, vSprite->Y, &pick_bm, FALSE, pick,
                          (vSprite->Flags & OVERLAY) ? shadow : NULL);
        if (shadow)
            graphics_gel_blit(rp, vSprite, vSprite->X, vSprite->Y, &pick_bm, FALSE, (UBYTE)~pick, shadow);
        return;
    }

    graphics_gel_blit(rp, vSprite, vSprite->X, vSprite->Y, &src_bm, FALSE, 0xFF,
                      vSprite->VSBob ? (PLANEPTR)vSprite->VSBob->ImageShadow : NULL);

    (void)GfxBase;
}

/*
 * Helper: Find the Intuition screen that owns a ViewPort.
 */
static struct Screen *graphics_viewport_screen(struct ViewPort *vp)
{
    struct Screen *screen;

    if (!vp || !IntuitionBase)
        return NULL;

    /* Search the screen list for a screen whose ViewPort matches */
    for (screen = IntuitionBase->FirstScreen; screen; screen = screen->NextScreen)
    {
        if (&screen->ViewPort == vp)
            return screen;
    }

    return NULL;
}

static ULONG graphics_viewport_display_handle(struct ViewPort *vp)
{
    struct Screen *screen = graphics_viewport_screen(vp);

    return screen ? (ULONG)screen->ExtData : 0;
}

VOID graphics_screen_sync_viewport_bitmap(struct Screen *screen)
{
    struct BitMap *bitmap;

    if (!screen || !screen->ViewPort.RasInfo)
        return;

    bitmap = screen->ViewPort.RasInfo->BitMap;
    if (!bitmap)
        return;

    if (bitmap != &screen->BitMap)
    {
        DPRINTF(LOG_DEBUG,
                "_graphics: sync viewport bitmap screen=0x%08lx old=0x%08lx new=0x%08lx rows=%u bpr=%u depth=%u\n",
                (ULONG)screen,
                (ULONG)&screen->BitMap,
                (ULONG)bitmap,
                (unsigned)bitmap->Rows,
                (unsigned)bitmap->BytesPerRow,
                (unsigned)bitmap->Depth);
        graphics_screen_adopt_bitmap(screen, bitmap);
    }
}

static VOID graphics_screen_adopt_bitmap(struct Screen *screen,
                                         struct BitMap *bm)
{
    ULONG handle;
    ULONG bpr_depth;

    if (!screen || !bm)
        return;

    screen->BitMap = *bm;
    screen->RastPort.BitMap = &screen->BitMap;

    if (screen->ViewPort.RasInfo)
        screen->ViewPort.RasInfo->BitMap = &screen->BitMap;

    handle = (ULONG)screen->ExtData;
    if (handle)
    {
        bpr_depth = ((ULONG)screen->BitMap.BytesPerRow << 16) |
                    (ULONG)screen->BitMap.Depth;
        DPRINTF(LOG_DEBUG,
                "_graphics: adopt bitmap screen=0x%08lx bitmap=0x%08lx planes0=0x%08lx rows=%u bpr=%u depth=%u handle=0x%08lx\n",
                (ULONG)screen,
                (ULONG)bm,
                (ULONG)screen->BitMap.Planes[0],
                (unsigned)screen->BitMap.Rows,
                (unsigned)screen->BitMap.BytesPerRow,
                (unsigned)screen->BitMap.Depth,
                handle);
        emucall3(EMU_CALL_INT_SET_SCREEN_BITMAP,
                 handle,
                 (ULONG)&screen->BitMap.Planes[0],
                 bpr_depth);
    }
}

static VOID graphics_viewport_attach_colormap(struct ViewPort *vp)
{
    if (vp && vp->ColorMap)
        vp->ColorMap->cm_vp = vp;
}

static VOID graphics_viewport_set_origin(struct ViewPort *vp)
{
    struct ViewPortExtra *vpe;

    if (!vp || !vp->ColorMap || !vp->ColorMap->cm_vpe)
        return;

    vpe = vp->ColorMap->cm_vpe;
    vpe->Origin[0].x = vp->DxOffset;
    vpe->Origin[0].y = vp->DyOffset;
    vpe->Origin[1].x = vp->DxOffset;
    vpe->Origin[1].y = vp->DyOffset;
}

static VOID graphics_viewport_set_bitmap(struct ViewPort *vp, struct BitMap *bm)
{
    struct Screen *screen;

    if (!vp || !vp->RasInfo || !bm)
        return;

    screen = graphics_viewport_screen(vp);
    if (screen)
    {
        /* Keep the embedded Screen bitmap and host-visible bitmap metadata in
         * sync with viewport swaps so custom-screen applications like SysInfo
         * do not present an all-black rootless window. */
        graphics_screen_adopt_bitmap(screen, bm);
        vp->RasInfo->BitMap = &screen->BitMap;
        return;
    }

    vp->RasInfo->BitMap = bm;
}

static VOID graphics_viewport_push_color(struct ViewPort *vp,
                                         ULONG index,
                                         ULONG red8,
                                         ULONG green8,
                                         ULONG blue8)
{
    ULONG handle;

    handle = graphics_viewport_display_handle(vp);
    if (handle)
    {
        ULONG rgb = (red8 << 16) | (green8 << 8) | blue8;
        emucall3(EMU_CALL_GFX_SET_COLOR, handle, index, rgb);
    }
}

/*
 * Helper: Calculate intersection of two rectangles (for clipping)
 * Returns TRUE if intersection exists, FALSE otherwise
 */
static BOOL ClipIntersectRects(WORD minX1, WORD minY1, WORD maxX1, WORD maxY1,
                                WORD minX2, WORD minY2, WORD maxX2, WORD maxY2,
                                WORD *outMinX, WORD *outMinY, WORD *outMaxX, WORD *outMaxY)
{
    *outMinX = (minX1 > minX2) ? minX1 : minX2;
    *outMinY = (minY1 > minY2) ? minY1 : minY2;
    *outMaxX = (maxX1 < maxX2) ? maxX1 : maxX2;
    *outMaxY = (maxY1 < maxY2) ? maxY1 : maxY2;

    return (*outMinX <= *outMaxX && *outMinY <= *outMaxY);
}

/*
 * JAM2 | COMPLEMENT inverts the clear bits of a pattern, template or text as
 * well as the set ones: the whole area, with INVERSVID or without (probe
 * graphics/drawmodes).
 */
#define DM_INVERT_ALL(dm) (((dm) & (JAM2 | COMPLEMENT)) == (JAM2 | COMPLEMENT))

/*
 * Helper: resolve the pen and plane operation of a solid (pattern-less)
 * primitive (WritePixel, Draw, RectFill), as real AmigaOS renders it:
 * the solid source pattern is inverted by INVERSVID, JAM1 draws only the
 * set pattern bits with FgPen, JAM2 draws clear bits with BgPen, and
 * COMPLEMENT inverts every plane enabled in rp->Mask where the pattern is
 * set (independent of FgPen).  Returns FALSE when nothing is drawn
 * (JAM1|INVERSVID, COMPLEMENT|INVERSVID).
 */
static BOOL gfx_solid_pen(const struct RastPort *rp, BYTE *pen, UBYTE *drawmode)
{
    UBYTE dm = rp->DrawMode;

    if (dm & COMPLEMENT)
    {
        if ((dm & INVERSVID) && !(dm & JAM2))
            return FALSE;
        *pen = (BYTE)rp->Mask;
        *drawmode = COMPLEMENT;
        return TRUE;
    }
    if (dm & INVERSVID)
    {
        if (!(dm & JAM2))
            return FALSE;
        *pen = rp->BgPen;
    }
    else
    {
        *pen = rp->FgPen;
    }
    *drawmode = JAM2;
    return TRUE;
}

/*
 * Helper: Set a single pixel in a bitmap (no layer handling)
 * Used by layer-aware drawing functions to set individual pixels
 */
static void SetPixelDirect(struct BitMap *bm, WORD x, WORD y, BYTE pen, UBYTE drawmode, UBYTE mask)
{
    ULONG byteOffset;
    UBYTE bitMask;
    UBYTE plane;
    UBYTE basemode = drawmode & ~INVERSVID;

    if (lxa_rtg_is(bm))
    {
        graphics_rtg_render(RTG_R_WRITEPIXEL, bm, x, y, 1, 1, (UBYTE)pen, 0,
                            basemode | ((ULONG)mask << 8), NULL, 0, 0, 0);
        return;
    }
    if (x < 0 || y < 0 || x >= (gfx_bm_width(bm)) || y >= bm->Rows)
        return;

    byteOffset = (ULONG)y * bm->BytesPerRow + (x >> 3);
    bitMask = 0x80 >> (x & 7);

    for (plane = 0; plane < bm->Depth; plane++)
    {
        if (!(mask & (1 << plane)))
            continue;
        if (bm->Planes[plane])
        {
            if (basemode == COMPLEMENT)
            {
                if (pen & (1 << plane))
                {
                    bm->Planes[plane][byteOffset] ^= bitMask;
                }
            }
            else
            {
                if (pen & (1 << plane))
                {
                    bm->Planes[plane][byteOffset] |= bitMask;
                }
                else
                {
                    bm->Planes[plane][byteOffset] &= ~bitMask;
                }
            }
        }
    }
}

/*
 * Helper: Fill a rectangle directly in a bitmap (no layer handling)
 * Coordinates are already in absolute screen space, clipped to bitmap bounds
 */
static void FillRectDirect(struct BitMap *bm, WORD xMin, WORD yMin, WORD xMax, WORD yMax,
                           BYTE pen, UBYTE drawmode, UBYTE mask)
{
    WORD y;
    WORD bmMaxX = gfx_bm_width(bm);
    WORD bmMaxY = bm->Rows;
    UWORD bpr = bm->BytesPerRow;
    UBYTE plane;
    UBYTE basemode = drawmode & ~INVERSVID;

    DPRINTF(LOG_DEBUG, "_graphics: FillRectDirect() bm=%08lx bpr=%d rows=%d depth=%d\n",
            (ULONG)bm, bm->BytesPerRow, bm->Rows, bm->Depth);
    DPRINTF(LOG_DEBUG, "_graphics: FillRectDirect() rect (%d,%d)-(%d,%d) pen=%d dm=%d\n",
            xMin, yMin, xMax, yMax, pen, drawmode);

    if (lxa_rtg_is(bm))
    {
        graphics_rtg_render(RTG_R_FILL, bm, xMin, yMin, (LONG)xMax - xMin + 1, (LONG)yMax - yMin + 1,
                            (UBYTE)pen, 0, basemode | ((ULONG)mask << 8), NULL, 0, 0, 0);
        return;
    }

    /* Clamp to bitmap bounds */
    if (xMin < 0) xMin = 0;
    if (yMin < 0) yMin = 0;
    if (xMax >= bmMaxX) xMax = bmMaxX - 1;
    if (yMax >= bmMaxY) yMax = bmMaxY - 1;

    if (xMin > xMax || yMin > yMax)
        return;

    /*
     * The bytes at both ends of a row by themselves, for other pixels are in them:
     * nothing outside of the rectangle is written, not even with what it had (another
     * task may be drawing there), and each end is changed by one instruction.  What is between them in long words.
     */
    WORD first = xMin >> 3;
    WORD between = (xMax >> 3) - first - 1;     /* -1: both ends are in one byte */
    UBYTE left = 0xFF >> (xMin & 7);
    UBYTE right = 0xFF << (7 - (xMax & 7));

    if (between < 0)
        left &= right;
    for (plane = 0; plane < bm->Depth; plane++)
    {
        UBYTE *row = bm->Planes[plane], *p;
        LONG value = (pen & (1 << plane)) ? -1 : 0;
        ULONG *l;
        WORD n, k;

        if (!row || row == (UBYTE *)-1 || !(mask & (1 << plane)) || (basemode == COMPLEMENT && !value))
            continue;
        row += (ULONG)yMin * bpr + first;
        for (y = yMin; y <= yMax; y++, row += bpr)
        {
            p = row;
            n = between;
            if (basemode == COMPLEMENT)
            {
                *p++ ^= left;
                if (n < 0)
                    continue;
                for (; n > 0 && ((ULONG)p & 3); n--, p++)
                    *p = ~*p;
                for (l = (ULONG *)p, k = n >> 2; --k >= 0; l++)
                    *l = ~*l;
                for (p = (UBYTE *)l, n &= 3; --n >= 0; p++)
                    *p = ~*p;
                *p ^= right;
                continue;
            }
            if (value)
                *p |= left;
            else
                *p &= ~left;
            if (n < 0)
                continue;
            for (p++; n > 0 && ((ULONG)p & 3); n--)
                *p++ = value;
            for (l = (ULONG *)p, k = n >> 5; --k >= 0; )
            {
                *l++ = value; *l++ = value; *l++ = value; *l++ = value;
                *l++ = value; *l++ = value; *l++ = value; *l++ = value;
            }
            for (k = (n >> 2) & 7; --k >= 0; )
                *l++ = value;
            for (p = (UBYTE *)l, n &= 3; --n >= 0; )
                *p++ = value;
            if (value)
                *p |= right;
            else
                *p &= ~right;
        }
    }
}

/*
 * FillRectPattern - like FillRectDirect but applies the RastPort's area
 * pattern (rp->AreaPtrn / rp->AreaPtSz), as AmigaOS 3.1 does:
 *
 *  - the pattern is anchored to the RastPort's coordinates, so in a layer it
 *    moves and scrolls with it (probe graphics/patternlayer): pixel (X,Y)
 *    uses bit 15 - (X & 15) of row (Y & (rows - 1)); offX/offY give the
 *    position of bm's pixel (0,0) in that coordinate space;
 *  - AreaPtSz >= 0: one pattern of 2^AreaPtSz rows for all planes;
 *    AreaPtSz < 0: a multicolour pattern of 2^-AreaPtSz rows per plane,
 *    one after the other for the planes enabled in rp->Mask (3.1, test
 *    graphics/fill_edges);
 *  - JAM1 draws FgPen where the pattern is set, JAM2 BgPen elsewhere,
 *    COMPLEMENT inverts where it is set, INVERSVID inverts the pattern;
 *    only the planes enabled in rp->Mask are written.
 */
static void FillRectPattern(struct RastPort *rp, struct BitMap *bm,
                            WORD xMin, WORD yMin, WORD xMax, WORD yMax,
                            WORD offX, WORD offY)
{
    UWORD *pat;
    WORD   rows;
    BOOL   multi;
    WORD   y;
    WORD   bmMaxX = gfx_bm_width(bm);
    WORD   bmMaxY = bm->Rows;
    UWORD  bpr    = bm->BytesPerRow;
    UBYTE  fgPen  = (UBYTE)rp->FgPen;
    UBYTE  bgPen  = (UBYTE)rp->BgPen;
    UBYTE  dm     = rp->DrawMode;
    UBYTE  plane;

    if (!rp->AreaPtrn)
        return;

    if (lxa_rtg_is(bm))
    {
        graphics_rtg_render(RTG_R_PATTERN, bm, xMin, yMin, (LONG)xMax - xMin + 1, (LONG)yMax - yMin + 1,
                            fgPen, bgPen, dm | ((ULONG)rp->Mask << 8), rp->AreaPtrn, rp->AreaPtSz,
                            offX, offY);
        return;
    }

    pat   = rp->AreaPtrn;
    multi = rp->AreaPtSz < 0;
    rows  = (WORD)(1 << (multi ? -rp->AreaPtSz : rp->AreaPtSz) & 0x7fff);
    if (rows <= 0)
        rows = 1;

    /* Clamp to bitmap bounds */
    if (xMin < 0) xMin = 0;
    if (yMin < 0) yMin = 0;
    if (xMax >= bmMaxX) xMax = bmMaxX - 1;
    if (yMax >= bmMaxY) yMax = bmMaxY - 1;
    if (xMin > xMax || yMin > yMax)
        return;

    /*
     * Every pixel becomes (pixel & keep) ^ flip.  The pattern is the same every 16
     * pixels, so one pair does for a row of a plane; the ends and what is between
     * them as in FillRectDirect().
     */
    WORD  first   = xMin >> 3;
    WORD  between = (xMax >> 3) - first - 1;
    UBYTE left    = 0xFF >> (xMin & 7);
    UBYTE right   = (UBYTE)(0xFF << (7 - (xMax & 7)));
    /* the pattern's bit of the first byte's first pixel */
    WORD  turn    = ((first << 3) + offX) & 15;
    ULONG step    = (ULONG)rows * bpr;

    if (between < 0)
        left &= right;
    for (plane = 0; plane < bm->Depth; plane++)
    {
        UBYTE *line = bm->Planes[plane];
        const UWORD *rowpat = pat;
        BOOL fg = (fgPen >> plane) & 1, bg = (bgPen >> plane) & 1;

        if (!(rp->Mask & (1 << plane)))
            continue;
        if (multi)
            pat += rows;
        if (!line || line == (PLANEPTR)-1)
            continue;
        line += (ULONG)yMin * bpr + first;
        /* one row of the pattern after the other, each wherever it is drawn */
        for (y = yMin; y <= yMax && y - yMin < rows; y++, line += bpr)
        {
            UBYTE *row = line;
            ULONG w = rowpat[(y + offY) & (rows - 1)], keep, flip;
            UBYTE keep0, flip0, keep1, flip1;
            LONG k;

            if (DM_INVERT_ALL(dm))
                w = 0xffff;
            else if (dm & INVERSVID)
                w ^= 0xffff;
            w |= w << 16;
            w = (w << turn) | (w >> 1 >> (31 - turn));      /* its first byte is the row's first */
            keep = ~0;
            flip = w;
            if (!(dm & COMPLEMENT))
            {
                keep = (dm & JAM2) ? 0 : ~w;
                if (!fg)
                    flip = 0;
                if ((dm & JAM2) && bg)
                    flip |= ~w;
            }
            keep0 = (UBYTE)(keep >> 8) | (UBYTE)~left;      /* the third byte is as the first */
            flip0 = (UBYTE)(flip >> 8) & left;
            keep1 = (UBYTE)((between & 1) ? keep >> 8 : keep) | (UBYTE)~right;
            flip1 = (UBYTE)((between & 1) ? flip >> 8 : flip) & right;
            keep = (keep << 8) | (UBYTE)(keep >> 8);        /* now from the second byte on */
            flip = (flip << 8) | (UBYTE)(flip >> 8);

            for (k = y; k <= yMax; k += rows, row += step)
            {
                UBYTE *p = row;
                WORD n;

                *p &= keep0;
                *p++ ^= flip0;
                if (between < 0)
                    continue;
                for (n = between; n >= 4; n -= 4, p += 4)
                    *(ULONG *)p = (*(ULONG *)p & keep) ^ flip;
                if (n & 2)
                {
                    *(UWORD *)p = (*(UWORD *)p & (UWORD)keep) ^ (UWORD)flip;
                    p += 2;
                }
                if (n & 1)
                {
                    *p = (*p & (UBYTE)(keep >> 8)) ^ (UBYTE)(flip >> 8);
                    p++;
                }
                *p &= keep1;
                *p ^= flip1;
            }
        }
    }
}

static UBYTE GetPlaneBit(CONST PLANEPTR plane, UWORD bytesPerRow, WORD x, WORD y)
{
    ULONG byteOffset;
    UBYTE bitMask;

    if (plane == NULL)
        return 0;

    if (plane == (PLANEPTR)-1)
        return 1;

    byteOffset = (ULONG)y * bytesPerRow + (x >> 3);
    bitMask = 0x80 >> (x & 7);

    return (plane[byteOffset] & bitMask) ? 1 : 0;
}

static void SetPlaneBit(PLANEPTR plane, UWORD bytesPerRow, WORD x, WORD y, UBYTE value)
{
    ULONG byteOffset;
    UBYTE bitMask;

    if (!plane || plane == (PLANEPTR)-1)
        return;

    byteOffset = (ULONG)y * bytesPerRow + (x >> 3);
    bitMask = 0x80 >> (x & 7);

    if (value)
        plane[byteOffset] |= bitMask;
    else
        plane[byteOffset] &= ~bitMask;
}

/*
 * Argument struct for the EMU_CALL_GFX_BLT_BITMAP host emucall.
 *
 * Phase 112: rather than executing the per-bit blit loop in interpreted
 * m68k (very slow under Musashi - a single 146x56 plain-copy blit cost
 * enough cycles to throw test timing off), we marshal the parameters
 * into this packed struct on the m68k stack and dispatch to a native-C
 * implementation in src/lxa/lxa.c, much like an emulator's "fast blit"
 * mode (BLTSIZE write -> entire blit on the host CPU in one shot).
 *
 * Layout MUST match the field offsets read in lxa.c
 * (case EMU_CALL_GFX_BLT_BITMAP). Total size: 32 bytes.
 */
#define LXA_BLT_TIMED 1     /* a BltBitMap() call: costs what it costs on 3.1 */
struct LxaBltBitMapArgs
{
    struct BitMap       *srcBM;     /* +0  */
    WORD                 xSrc;      /* +4  */
    WORD                 ySrc;      /* +6  */
    struct BitMap       *destBM;    /* +8  */
    WORD                 xDest;     /* +12 */
    WORD                 yDest;     /* +14 */
    WORD                 xSize;     /* +16 */
    WORD                 ySize;     /* +18 */
    UBYTE                minterm;   /* +20 */
    UBYTE                planeMask; /* +21 */
    UWORD                pixelMaskBpr; /* +22 */
    PLANEPTR             pixelMask; /* +24 */
    UWORD                maskMode;  /* +28: 1 = BltMaskBitMapRastPort semantics */
    UWORD                flags;     /* +30: LXA_BLT_TIMED */
};

static LONG BltBitMapCoreMode(CONST struct BitMap *srcBitMap,
                              WORD xSrc,
                              WORD ySrc,
                              struct BitMap *destBitMap,
                              WORD xDest,
                              WORD yDest,
                              WORD xSize,
                              WORD ySize,
                              UBYTE minterm,
                              UBYTE planeMask,
                              CONST PLANEPTR pixelMask,
                              UWORD pixelMaskBpr,
                              UWORD maskMode,
                              UWORD flags);

static LONG BltBitMapCore(CONST struct BitMap *srcBitMap,
                          WORD xSrc,
                          WORD ySrc,
                          struct BitMap *destBitMap,
                          WORD xDest,
                          WORD yDest,
                          WORD xSize,
                          WORD ySize,
                          UBYTE minterm,
                          UBYTE planeMask,
                          CONST PLANEPTR pixelMask,
                          UWORD pixelMaskBpr)
{
    return BltBitMapCoreMode(srcBitMap, xSrc, ySrc, destBitMap, xDest, yDest, xSize, ySize,
                             minterm, planeMask, pixelMask, pixelMaskBpr, 0, 0);
}

static LONG BltBitMapCoreMode(CONST struct BitMap *srcBitMap,
                              WORD xSrc,
                              WORD ySrc,
                              struct BitMap *destBitMap,
                              WORD xDest,
                              WORD yDest,
                              WORD xSize,
                              WORD ySize,
                              UBYTE minterm,
                              UBYTE planeMask,
                              CONST PLANEPTR pixelMask,
                              UWORD pixelMaskBpr,
                              UWORD maskMode,
                              UWORD flags)
{
    /*
     * Phase 112: dispatch to host-side native-C implementation.
     * Allocates the args struct on the stack so it lives in chip RAM
     * accessible by the emulator.
     */
    struct LxaBltBitMapArgs args;
    args.srcBM        = (struct BitMap *)srcBitMap;
    args.xSrc         = xSrc;
    args.ySrc         = ySrc;
    args.destBM       = destBitMap;
    args.xDest        = xDest;
    args.yDest        = yDest;
    args.xSize        = xSize;
    args.ySize        = ySize;
    args.minterm      = minterm;
    args.planeMask    = planeMask;
    args.pixelMaskBpr = pixelMaskBpr;
    args.pixelMask    = (PLANEPTR)pixelMask;
    args.maskMode     = maskMode;
    args.flags        = flags;

    return (LONG)emucall1(EMU_CALL_GFX_BLT_BITMAP, (ULONG)&args);
}


#define VERSION    40
#define REVISION   24
#define EXLIBNAME  "graphics"
#define EXLIBVER   " 40.24 (18.5.93)\r\n"

char __aligned _g_graphics_ExLibName [] = EXLIBNAME ".library";
char __aligned _g_graphics_ExLibID   [] = EXLIBNAME EXLIBVER;
char __aligned _g_graphics_Copyright [] = "(C)opyright 2022 by G. Bartsch. Licensed under the MIT License.";

char __aligned _g_graphics_VERSTRING [] = "\0$VER: " EXLIBNAME EXLIBVER;

extern struct ExecBase      *SysBase;

// libBase: GfxBase
// baseType: struct GfxBase *
// libname: graphics.library

struct GfxBase * __g_lxa_graphics_InitLib    ( register struct GfxBase *graphicsb    __asm("d0"),
                                                      register BPTR               seglist __asm("a0"),
                                                      register struct ExecBase   *sysb    __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_graphics: InitLib() initializing GfxBase\n");

    /* Initialize the built-in Topaz-8 font */
    init_topaz8_font();

    /* Initialize the public font list and register the built-in default font. */
    NEWLIST(&graphicsb->BlitWaitQ);
    NEWLIST(&graphicsb->TOF_WaitQ);
    NEWLIST(&graphicsb->TextFonts);
    graphicsb->blthd = NULL;
    graphicsb->blttl = NULL;
    graphicsb->bsblthd = NULL;
    graphicsb->bsblttl = NULL;
    graphicsb->BlitOwner = NULL;
    graphicsb->BlitNest = 0;
    AddTail(&graphicsb->TextFonts, (struct Node *)&g_topaz8_font);
    AddTail(&graphicsb->TextFonts, (struct Node *)&g_topaz9_font);

    /* Set the default font for the system */
    graphicsb->DefaultFont = &g_topaz8_font;
    graphicsb->hash_table = (LONG *)AllocMem(GFXASSOCIATE_HASHSIZE * sizeof(APTR), MEMF_PUBLIC | MEMF_CLEAR);

    DPRINTF (LOG_DEBUG, "_graphics: InitLib() DefaultFont set to 0x%08lx (g_topaz8_font at 0x%08lx)\n", 
             (ULONG)graphicsb->DefaultFont, (ULONG)&g_topaz8_font);

    return graphicsb;
}

struct GfxBase * __g_lxa_graphics_OpenLib ( register struct GfxBase  *GfxBase __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_graphics: OpenLib() called\n");
    /* AmigaOS 3.1 keeps lib_OpenCnt of this never-expunged ROM library
     * constant at 1 (reference-verified, Phase 220) */
    GfxBase->LibNode.lib_OpenCnt = 1;
    GfxBase->LibNode.lib_Flags &= ~LIBF_DELEXP;
    return GfxBase;
}

BPTR __g_lxa_graphics_CloseLib ( register struct GfxBase  *graphicsb __asm("a6"))
{
    (void)graphicsb;   /* lib_OpenCnt stays constant, see OpenLib */
    return NULL;
}

BPTR __g_lxa_graphics_ExpungeLib ( register struct GfxBase  *graphicsb      __asm("a6"))
{
    return NULL;
}

ULONG __g_lxa_graphics_ExtFuncLib(void)
{
    PRIVATE_FUNCTION_ERROR("_graphics", "ExtFuncLib");
    return 0;
}

static LONG _graphics_BltBitMap ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register CONST struct BitMap * srcBitMap __asm("a0"),
                                                        register WORD xSrc __asm("d0"),
                                                        register WORD ySrc __asm("d1"),
                                                        register struct BitMap * destBitMap __asm("a1"),
                                                        register WORD xDest __asm("d2"),
                                                        register WORD yDest __asm("d3"),
                                                        register WORD xSize __asm("d4"),
                                                        register WORD ySize __asm("d5"),
                                                        register UBYTE minterm __asm("d6"),
                                                        register UBYTE mask __asm("d7"),
                                                        register PLANEPTR tempA __asm("a2"))
{
    LONG planesAffected;
    LONG lxSrc = xSrc, lySrc = ySrc, lxDest = xDest, lyDest = yDest;
    LONG lxSize = xSize, lySize = ySize;

    DPRINTF (LOG_DEBUG, "_graphics: BltBitMap() src=0x%08lx (%ld,%ld) dest=0x%08lx (%ld,%ld) size=%ldx%ld minterm=0x%02x mask=0x%02x\n",
             (ULONG)srcBitMap, lxSrc, lySrc, (ULONG)destBitMap, lxDest, lyDest, lxSize, lySize, (unsigned)minterm, (unsigned)mask);

    (void)GfxBase;
    (void)tempA;

    if (!srcBitMap || !destBitMap)
    {
        LPRINTF (LOG_ERROR, "_graphics: BltBitMap() NULL bitmap\n");
        return 0;
    }

    planesAffected = BltBitMapCoreMode(srcBitMap,
                                       xSrc,
                                       ySrc,
                                       destBitMap,
                                       xDest,
                                       yDest,
                                       xSize,
                                       ySize,
                                       minterm,
                                       mask,
                                       NULL,
                                       0,
                                       0,
                                       LXA_BLT_TIMED);

    return planesAffected;
}

static void gfx_template_blit(struct RastPort *rp, const UBYTE *src, LONG xSrc, LONG srcMod,
                              LONG xDest, LONG yDest, LONG xSize, LONG ySize);

static GFX_ENTRY VOID _graphics_BltTemplate ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register CONST PLANEPTR source __asm("a0"),
                                                        register LONG xSrc __asm("d0"),
                                                        register LONG srcMod __asm("d1"),
                                                        register struct RastPort * destRP __asm("a1"),
                                                        register LONG xDest __asm("d2"),
                                                        register LONG yDest __asm("d3"),
                                                        register LONG xSize __asm("d4"),
                                                        register LONG ySize __asm("d5"))
{
    /* GCC m68k inline stubs may use move.w to set d-register args, leaving
     * the upper 16 bits with residual data.  Sign-extend coordinates. */
    DPRINTF (LOG_DEBUG, "_graphics: BltTemplate() source=0x%08lx xSrc=%ld srcMod=%ld dest=(%ld,%ld) size=%ldx%ld\n",
             (ULONG)source, xSrc, srcMod, xDest, yDest, xSize, ySize);

    if (!source || !destRP || !destRP->BitMap)
        return;

    gfx_template_blit(destRP, (const UBYTE *)source, (LONG)(WORD)xSrc, (LONG)(WORD)srcMod,
                      (LONG)(WORD)xDest, (LONG)(WORD)yDest, (LONG)(WORD)xSize, (LONG)(WORD)ySize);
}

static GFX_ENTRY VOID _graphics_ClearEOL ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"))
{
    UBYTE oldDrMd;
    WORD width;
    WORD ymin, ymax;

    DPRINTF (LOG_DEBUG, "_graphics: ClearEOL() rp=0x%08lx\n", (ULONG)rp);

    if (!rp || !rp->BitMap || !rp->Font)
        return;

    /* Get width of bitmap */
    width = (WORD)(gfx_bm_width(rp->BitMap));

    /* Calculate vertical range: from current position (minus baseline) to font height */
    ymin = rp->cp_y - rp->TxBaseline;
    ymax = ymin + rp->Font->tf_YSize - 1;

    /* Fill from current x position to end of line with the background pen */
    (void)oldDrMd;
    gfx_fill_rect(rp, rp->cp_x, ymin, width - 1, ymax, (rp->DrawMode & INVERSVID) ? rp->FgPen : rp->BgPen, JAM2, FALSE);
}

static GFX_ENTRY VOID _graphics_ClearScreen ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"))
{
    UBYTE oldDrMd;
    WORD width, height;
    WORD ymin;

    DPRINTF (LOG_DEBUG, "_graphics: ClearScreen() rp=0x%08lx\n", (ULONG)rp);

    if (!rp || !rp->BitMap || !rp->Font)
        return;

    /* Get bitmap dimensions */
    width = (WORD)(gfx_bm_width(rp->BitMap));
    height = rp->BitMap->Rows;

    /* First clear end of current line */
    _graphics_ClearEOL(GfxBase, rp);

    /* Calculate where to start clearing (line after current text line) */
    ymin = rp->cp_y - rp->TxBaseline + rp->Font->tf_YSize;

    /* If there are more lines below, clear them */
    if (height >= ymin)
    {
        /* Fill from beginning of next line to end of screen (background pen) */
        (void)oldDrMd;
        gfx_fill_rect(rp, 0, ymin, width - 1, height - 1, (rp->DrawMode & INVERSVID) ? rp->FgPen : rp->BgPen, JAM2, FALSE);
    }
}

/*
 * The ROM fonts topaz 8 and topaz 9 (Phase 225), whose fields, CharLoc tables
 * and glyph strikes are in g_look (lxa_look.h).  Both live in
 * GfxBase->TextFonts in that order; topaz 8 is the default font.
 */
static char g_topaz_name[] = "topaz.font";

static BOOL g_topaz8_initialized;     /* Starts as FALSE (BSS is zeroed) */

static void init_rom_font(struct TextFont *tf, const struct LookFont *lf)
{
    lxa_memset(tf, 0, sizeof(*tf));
    tf->tf_Message.mn_Node.ln_Type = NT_FONT;
    tf->tf_Message.mn_Node.ln_Pri = lf->pri;
    tf->tf_Message.mn_Node.ln_Name = g_topaz_name;
    tf->tf_YSize = lf->ysize;
    tf->tf_Style = lf->style;
    tf->tf_Flags = lf->flags;
    tf->tf_XSize = lf->xsize;
    tf->tf_Baseline = lf->baseline;
    tf->tf_BoldSmear = lf->boldsmear;
    tf->tf_LoChar = LOOK_LOCHAR;
    tf->tf_HiChar = LOOK_HICHAR;
    tf->tf_CharData = (APTR)LOOK_AT(UBYTE, lf->data);
    tf->tf_Modulo = lf->modulo;
    tf->tf_CharLoc = (APTR)LOOK_AT(UBYTE, lf->loc);
}

static void init_topaz8_font(void)
{
    if (g_topaz8_initialized)
        return;

    init_rom_font(&g_topaz8_font, &LOOK->font[LOOK_TOPAZ8]);
    init_rom_font(&g_topaz9_font, &LOOK->font[LOOK_TOPAZ9]);

    g_topaz8_initialized = TRUE;
}

static struct TextFont *get_default_font(void)
{
    init_topaz8_font();
    return &g_topaz8_font;
}

#define NUMCHARS(tf) (((tf)->tf_HiChar - (tf)->tf_LoChar) + 2)

static BOOL graphics_text_is_colorfont(CONST struct TextFont *font)
{
    return font && (font->tf_Style & FSF_COLORFONT);
}

static WORD graphics_text_char_index(CONST struct TextFont *font, UBYTE c)
{
    WORD defaultidx;

    if (!font)
        return 0;

    defaultidx = NUMCHARS(font) - 1;

    if (c < font->tf_LoChar || c > font->tf_HiChar)
        return defaultidx;

    return (WORD)(c - font->tf_LoChar);
}

WORD _graphics_TextLength ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register CONST_STRPTR string __asm("a0"),
                                                        register UWORD count __asm("d0"))
{
    struct TextFont *font;
    WORD width;

    DPRINTF (LOG_DEBUG, "_graphics: TextLength() rp=0x%08lx, string='%s', count=%lu\n",
             (ULONG)rp, string ? (char *)string : "(null)", count);

    if (!rp || !string || count == 0)
    {
        return 0;
    }

    /* Get the font from the RastPort, or use default */
    font = rp->Font;
    if (!font)
    {
        font = get_default_font();
    }

    if ((font->tf_Flags & FPF_PROPORTIONAL) || font->tf_CharKern || font->tf_CharSpace)
    {
        width = 0;

        while (count--)
        {
            WORD idx = graphics_text_char_index(font, *string++);

            if (font->tf_CharKern)
                width += ((WORD *)font->tf_CharKern)[idx];

            if (font->tf_CharSpace)
                width += ((WORD *)font->tf_CharSpace)[idx];
            else
                width += font->tf_XSize;

            width += rp->TxSpacing;
        }
    }
    else
    {
        /* For fixed-width fonts, it's simply count * XSize */
        width = (WORD)(count * (font->tf_XSize + rp->TxSpacing));
    }

    return width;
}

/*
 * OR n bits of src, from bit sbit on, into the row of tw bits at dst, at bit
 * dbit (which may lie outside): 8 bits at a time, as Text() composes its glyphs.
 */
static void gfx_or_bits(UBYTE *dst, WORD tw, WORD dbit, const UBYTE *src, WORD sbit, WORD n)
{
    if (dbit < 0)
    {
        sbit = (WORD)(sbit - dbit);
        n = (WORD)(n + dbit);
        dbit = 0;
    }
    if (n > tw - dbit)
        n = (WORD)(tw - dbit);
    if (n <= 0)
        return;
    src += sbit >> 3;
    dst += dbit >> 3;
    sbit &= 7;
    dbit &= 7;
    for (;;)
    {
        WORD k = n > 8 ? 8 : n;
        UBYTE bits = (UBYTE)(src[0] << sbit);

        if (sbit + k > 8)
            bits |= (UBYTE)(src[1] >> (8 - sbit));
        bits &= (UBYTE)(0xff << (8 - k));
        if (bits)
        {
            dst[0] |= (UBYTE)(bits >> dbit);
            if (dbit)
                dst[1] |= (UBYTE)(bits << (8 - dbit));
        }
        n = (WORD)(n - k);
        if (n <= 0)
            return;
        src++;
        dst++;
    }
}

/* line/template pixel writer (defined with Draw()) */
struct gfx_line_ctx
{
    struct BitMap   *bm;
    struct Layer    *layer;
    struct ClipRect *cr;        /* ClipRect of the last pixel (or NULL) */
    WORD             bmw, bmh;
    UBYTE            mask;
};

static void gfx_line_plot(struct gfx_line_ctx *c, WORD x, WORD y, UBYTE pen, BOOL complement);
static void gfx_text_style_extra(struct RastPort *rp, struct TextFont *tf, WORD *left, WORD *right);
static void gfx_bltbitmaprastport(struct GfxBase *GfxBase, CONST struct BitMap *srcBitMap, LONG xSrc, LONG ySrc,
                                  struct RastPort *destRP, LONG xDest, LONG yDest, LONG xSize, LONG ySize, ULONG minterm,
                                  UBYTE mask);
static WORD gfx_text_plain_extent(struct RastPort *rp, struct TextFont *tf,
                                  CONST_STRPTR string, LONG count, WORD *minx, WORD *maxx);

/*
 * A one-bit template in the rectangle x0..x1, h rows from y0 on, of a planar bitmap,
 * which it is in; the pixel for x = 0 of that byte in which x0 lies is bit `shift' of
 * *tmpl.  Other tasks may draw beside it: nothing outside of the rectangle is written,
 * and the bytes at its ends are never written back with what they had before.
 */
#define TMPL_PARMS const struct RastPort *rp, const struct BitMap *bm, const UBYTE *tmpl, LONG tbpr, \
                   WORD shift, WORD x0, WORD y0, WORD x1, WORD h, UBYTE mask
#define TMPL_BYTE(s) ((UBYTE)((((s)[0] << shift) | ((s)[1] >> (8 - shift))) ^ x))
#define TMPL_LONG(s) (((*(const ULONG *)(s) << shift) | ((s)[4] >> (8 - shift))) ^ x)
#define TMPL_ROWS(edge, byte, lng)                                              \
        for (y = h; --y >= 0; row += bm->BytesPerRow, src += tbpr)              \
        {                                                                       \
            const UBYTE *s = src;                                               \
            UBYTE *d = row, v = TMPL_BYTE(s);                                   \
            WORD n;                                                             \
                                                                                \
            edge(left);                                                         \
            if (between < 0)                                                    \
                continue;                                                       \
            for (s++, d++, n = between >> 2; --n >= 0; s += 4, d += 4)          \
                lng;                                                            \
            for (n = between & 3; --n >= 0; s++, d++)                           \
                byte;                                                           \
            v = TMPL_BYTE(s);                                                   \
            edge(right);                                                        \
        }
#define TMPL_EDGES                                                              \
    WORD first = x0 >> 3;                                                       \
    WORD between = (WORD)((x1 >> 3) - first - 1);   /* -1: both ends are in one byte */ \
    UBYTE left = (UBYTE)(0xff >> (x0 & 7)), right = (UBYTE)(0xff << (7 - (x1 & 7))); \
                                                                                \
    if (between < 0)                                                            \
        left &= right;

/* JAM2, into planes that get different bits from both pens (two functions, for each
 * needs less of the stack than one would for both) */
static __attribute__((noinline, noclone)) void gfx_template_copy(TMPL_PARMS)
{
    WORD plane, y;
    TMPL_EDGES

    for (plane = 0; plane < bm->Depth && plane < 8; plane++)
    {
        UBYTE *row = bm->Planes[plane];
        const UBYTE *src = tmpl;
        ULONG x;

        if (!(mask & (1 << plane)) || !row || row == (UBYTE *)-1)
            continue;
        x = (rp->DrawMode & INVERSVID) ? ~0UL : 0;
        if (!(rp->FgPen & (1 << plane)))
            x = ~x;                             /* BgPen has the bit instead */
        row += (ULONG)y0 * bm->BytesPerRow + first;
#define EDGE_COPY(e) *d |= (UBYTE)(v & (e)); *d &= (UBYTE)(v | ~(e))
        TMPL_ROWS(EDGE_COPY, *d = TMPL_BYTE(s), *(ULONG *)d = TMPL_LONG(s))
#undef EDGE_COPY
    }
}

/* JAM1 and COMPLEMENT: only where the template is set */
static __attribute__((noinline, noclone)) void gfx_template_change(TMPL_PARMS)
{
    BOOL complement = (rp->DrawMode & COMPLEMENT) != 0;
    ULONG x = (rp->DrawMode & INVERSVID) ? ~0UL : 0;
    WORD plane, y;
    TMPL_EDGES

    for (plane = 0; plane < bm->Depth && plane < 8; plane++)
    {
        UBYTE *row = bm->Planes[plane];
        const UBYTE *src = tmpl;
        /* the bit goes off, unless it is to be inverted, and then changes, unless
         * FgPen does not have it */
        ULONG off = complement ? 0 : ~0UL;
        ULONG change = complement || (rp->FgPen & (1 << plane)) ? ~0UL : 0, w;

        if (!(mask & (1 << plane)) || !row || row == (UBYTE *)-1)
            continue;
        row += (ULONG)y0 * bm->BytesPerRow + first;
#define EDGE_CHANGE(e) *d &= (UBYTE)~(v & (e) & off); *d ^= (UBYTE)(v & (e) & change)
        TMPL_ROWS(EDGE_CHANGE, (w = TMPL_BYTE(s), *d = (UBYTE)((*d & ~(w & off)) ^ (w & change))),
                  (w = TMPL_LONG(s), *(ULONG *)d = (*(ULONG *)d & ~(w & off)) ^ (w & change)))
#undef EDGE_CHANGE
    }
}
#undef TMPL_EDGES
#undef TMPL_ROWS
#undef TMPL_LONG
#undef TMPL_BYTE
#undef TMPL_PARMS

/*
 * Draw a one-bit template of w x h pixels, whose rows are tbpr bytes apart, at
 * (x,y) of the RastPort, as BltTemplate() does: JAM2 gives BgPen to the pixels that
 * are not set, INVERSVID inverts the template, COMPLEMENT the planes in Mask.
 */
static __attribute__((noinline)) void gfx_template_blit(struct RastPort *rp, const UBYTE *tmpl, LONG xsrc, LONG tbpr,
                                                        LONG x, LONG y, LONG w, LONG h)
{
    const struct Layer *layer = rp->Layer;
    const struct ClipRect *cr = NULL;
    UBYTE dm = rp->DrawMode, mask = rp->Mask, same = 0;
    LONG x1, y1;

    if (w <= 0 || h <= 0)
        return;
    if (DM_INVERT_ALL(dm))
    {
        gfx_fill_rect(rp, (WORD)x, (WORD)y, (WORD)(x + w - 1), (WORD)(y + h - 1), (BYTE)mask, COMPLEMENT, FALSE);
        return;
    }
    if (layer)
    {
        cr = layer->ClipRect;
        if (!cr)
            return;
        x += LAYER_ORIGIN_X(layer);
        y += LAYER_ORIGIN_Y(layer);
    }
    x1 = x + w - 1;
    y1 = y + h - 1;
    if ((dm & (JAM2 | COMPLEMENT)) == JAM2)
        same = (UBYTE)(mask & ~(rp->FgPen ^ rp->BgPen));    /* planes that get the same from both pens */

    do
    {
        LONG cx0 = x, cy0 = y, cx1 = x1, cy1 = y1;
        LONG left = 0, top = 0;         /* where the bitmap's pixel (0,0) is on the screen */
        LONG bit;
        struct BitMap *bm = rp->BitMap;

        if (cr)
        {
            if (cr->bounds.MinX > cx0)
                cx0 = cr->bounds.MinX;
            if (cr->bounds.MinY > cy0)
                cy0 = cr->bounds.MinY;
            if (cr->bounds.MaxX < cx1)
                cx1 = cr->bounds.MaxX;
            if (cr->bounds.MaxY < cy1)
                cy1 = cr->bounds.MaxY;
            if (cr->obscured)
            {
                bm = cr->BitMap;
                if (!bm)
                    continue;
                left = cr->bounds.MinX;
                top = cr->bounds.MinY;
            }
        }
        cx0 = cx0 > left ? cx0 - left : 0;
        cy0 = cy0 > top ? cy0 - top : 0;
        cx1 -= left;
        cy1 -= top;
        if (cx1 >= gfx_bm_width(bm))
            cx1 = gfx_bm_width(bm) - 1;
        if (cy1 >= bm->Rows)
            cy1 = (LONG)bm->Rows - 1;
        if (cx0 > cx1 || cy0 > cy1)
            continue;

        /* the template's row and pixel for (cx0,cy0) */
        top = (cy0 + top - y) * tbpr;
        bit = cx0 + left - x + xsrc;
        if (lxa_rtg_is(bm))
        {
            graphics_rtg_render(RTG_R_TEMPLATE, bm, cx0, cy0, cx1 - cx0 + 1, cy1 - cy0 + 1,
                                (dm & COMPLEMENT) ? mask : (UBYTE)rp->FgPen, (UBYTE)rp->BgPen,
                                ((dm & COMPLEMENT) ? COMPLEMENT : dm & JAM2) | (dm & INVERSVID) | ((ULONG)mask << 8),
                                (APTR)(tmpl + top), tbpr, bit, 0);
            continue;
        }
        /* not from gfx_template_copy(): what both need of the stack would add up */
        if (same)
            FillRectDirect(bm, (WORD)cx0, (WORD)cy0, (WORD)cx1, (WORD)cy1, (BYTE)rp->FgPen, JAM2, same);
        bit -= cx0 & 7;                 /* may lie before the row, in bits that are masked */
        ((dm & (JAM2 | COMPLEMENT)) == JAM2 ? gfx_template_copy : gfx_template_change)
            (rp, bm, tmpl + top + (bit >> 3), tbpr, (WORD)(bit & 7), (WORD)cx0, (WORD)cy0, (WORD)cx1,
             (WORD)(cy1 - cy0 + 1), (UBYTE)(mask & ~same));
    } while (cr && (cr = cr->Next));
}

/*
 * The usual text by a short way: a font whose characters are all 8 pixels wide,
 * without a style.  Glyph by glyph into a template of some 20 characters, and that
 * at once to the screen (it lies on the stack, of which a task may have little); the
 * parts of a string do not touch each other.
 * Returns how many characters it drew (cp_x is behind them); the rest, from a
 * glyph on that is not such a cell, is Text()'s.
 */
#define TMPL_CELLS 160           /* bytes */
static __attribute__((noinline)) UWORD gfx_text_cells(struct RastPort *rp, const struct TextFont *font,
                                                      CONST_STRPTR string, UWORD count)
{
    UBYTE tmpl[TMPL_CELLS + 4];     /* TMPL_LONG() may read 4 bytes behind the last row */
    const ULONG *charloc = (const ULONG *)font->tf_CharLoc;
    WORD height = (WORD)font->tf_YSize;
    WORD tbpr, k = 0, r;
    UWORD done = 0;

    if (font->tf_XSize != 8 || (font->tf_Flags & FPF_PROPORTIONAL) || font->tf_CharKern || font->tf_CharSpace ||
        !font->tf_CharData || !charloc || rp->TxSpacing || height <= 0 || height > 32 || count > 4000 ||
        (rp->AlgoStyle & (FSF_UNDERLINED | FSF_BOLD | FSF_ITALIC)))
        return 0;

    tbpr = (WORD)(TMPL_CELLS / height);
    do
    {
        ULONG loc = 0;

        if (done + k < count)
            loc = charloc[graphics_text_char_index(font, (UBYTE)string[done + k])];
        if ((loc & 0x0007ffff) == 8 && k < tbpr)
        {
            const UBYTE *src = (const UBYTE *)font->tf_CharData + (loc >> 19);
            UBYTE *d = tmpl + k++;

            for (r = height; --r >= 0; d += tbpr, src += font->tf_Modulo)
                *d = *src;
            continue;
        }
        if (k == 0)
            break;
        gfx_template_blit(rp, tmpl, 0, tbpr, rp->cp_x, (LONG)rp->cp_y - font->tf_Baseline, 8 * (LONG)k, height);
        rp->cp_x = (WORD)(rp->cp_x + 8 * k);
        done = (UWORD)(done + k);
        k = 0;
    } while (done < count);
    return done;
}

/* underline a row of tw pixels: the whole extent, except next to glyph pixels; from
 * left to right, with what the byte before was, so that it needs no second row */
static __attribute__((noinline, optimize("Os"))) void gfx_text_underline(UBYTE *row, WORD tw)
{
    UBYTE before = 0;
    WORD k;

    row[tw >> 3] &= (UBYTE)(0xff00 >> (tw & 7));        /* bold may go on behind the extent */
    for (k = 0; k < (WORD)((tw + 7) >> 3); k++)
    {
        UBYTE b = row[k];

        row[k] |= (UBYTE)~(b | (b >> 1) | (b << 1) | (before << 7) | (row[k + 1] >> 7));
        before = b;
    }
}

/*
 * Composes rows first to first + h - 1 of a string, without the underline: the glyphs
 * of each of the planes at data into a template of tw pixels, bpr bytes a row, whose
 * first column is at ox.
 */
static __attribute__((noinline)) void gfx_text_compose(const struct RastPort *rp, const struct TextFont *font,
                                                       CONST_STRPTR string, UWORD count, const APTR *data, WORD planes,
                                                       WORD first, WORD h, UBYTE *rows, WORD bpr, WORD ox, WORD tw)
{
    const ULONG *charloc = (const ULONG *)font->tf_CharLoc;
    BOOL prop = (font->tf_Flags & FPF_PROPORTIONAL) || font->tf_CharKern || font->tf_CharSpace;
    ULONG skip = (ULONG)first * (UWORD)font->tf_Modulo;
    WORD xx = (WORD)-ox, k, p, r;

    lxa_memset(rows, 0, (ULONG)planes * h * bpr);
    for (k = 0; k < (WORD)count && charloc; k++)
    {
        WORD idx = graphics_text_char_index(font, (UBYTE)string[k]);
        ULONG loc = charloc[idx];
        WORD gx = xx, gw = (WORD)loc;
        UBYTE *row = rows, byte;

        if (prop && font->tf_CharKern)
            gx += ((WORD *)font->tf_CharKern)[idx];
        xx = (WORD)(gx + (prop && font->tf_CharSpace ? ((WORD *)font->tf_CharSpace)[idx] : font->tf_XSize) +
                    rp->TxSpacing);
        if (gw <= 0)
            continue;
        byte = 0;
        if ((loc >> 16 & 7) + gw <= 8 && gx >= 0 && gx + gw <= tw && !(rp->AlgoStyle & FSF_ITALIC))
            byte = (UBYTE)(0xff00 >> gw);
        for (p = 0; p < planes; p++)
        {
            const UBYTE *src = (const UBYTE *)data[p];

            if (!src)
            {
                row += h * (LONG)bpr;
                continue;
            }
            src += skip;
            if (byte)                   /* the usual glyph: in one byte of the font, all of it to be seen */
            {
                UBYTE *d = row + (gx >> 3);
                WORD up = (WORD)(loc >> 16 & 7), down = (WORD)(gx & 7);

                src += loc >> 19;
                for (r = h; --r >= 0; src += (UWORD)font->tf_Modulo, d += bpr)
                {
                    UBYTE bits = (UBYTE)((*src << up) & byte);

                    d[0] |= (UBYTE)(bits >> down);
                    if (down)
                        d[1] |= (UBYTE)(bits << (8 - down));
                }
                row += h * (LONG)bpr;
                continue;
            }
            for (r = first; r < first + h; r++, src += (UWORD)font->tf_Modulo, row += bpr)
            {
                WORD shift = 0;

                if (rp->AlgoStyle & FSF_ITALIC)
                {
                    WORD d = (WORD)(font->tf_Baseline - r);
                    shift = (WORD)(d >= 0 ? d / 2 : -((1 - d) / 2));
                }
                gfx_or_bits(row, tw, (WORD)(gx + shift), src, (WORD)(loc >> 16), gw);
            }
        }
    }

    /* bold: each row ORed with itself shifted tf_BoldSmear
     * pixels to the right (one copy, not a smear run), from
     * its end on, so that it needs no second row */
    if ((rp->AlgoStyle & FSF_BOLD) && font->tf_BoldSmear > 0)
    {
        WORD whole = (WORD)(font->tf_BoldSmear >> 3), bits = (WORD)(font->tf_BoldSmear & 7);

        for (r = (WORD)(planes * h); --r >= 0; rows += bpr)
        {
            for (k = (WORD)(bpr - 1); k > whole; k--)
                rows[k] |= (UBYTE)((rows[k - whole] >> bits) | (rows[k - whole - 1] << (8 - bits)));
            if (k == whole)
                rows[k] |= (UBYTE)(rows[0] >> bits);
        }
    }
}

#define TEXT_BAND 2048          /* bytes of a template at a time (of each plane) */

/*
 * Plain (non-colour) fonts are rendered the way AmigaOS 3.1 does it
 * (observed on the reference): the string is composed into
 * a one-bit template covering its TextExtent() - glyphs at their kerned
 * positions, italic rows shifted right by floor((Baseline - row) / 2),
 * bold ORed tf_BoldSmear pixels to the right, the underline row
 * (Baseline + 1) filled except next to glyph pixels - and the template
 * is drawn like BltTemplate(): JAM2 fills the whole extent with BgPen,
 * INVERSVID inverts it, COMPLEMENT inverts the planes in Mask; layers
 * clip and Mask is honoured.
 *
 * One difference: with a tf_CharKern that is set after AddFont() 3.1 places the
 * letters by it, too, but the background that JAM2 fills does not follow; here both do.
 */
static __attribute__((noinline, optimize("Os"))) void gfx_text_template(struct RastPort *rp, struct TextFont *font,
                                                        CONST_STRPTR string, UWORD count)
{
    WORD minx, maxx, left, right, adv, ox, tw, bpr, rows, r, h;
    UBYTE stackbuf[96];             /* a task may have little stack */
    UBYTE *row = NULL;

    adv = gfx_text_plain_extent(rp, font, string, count, &minx, &maxx);
    gfx_text_style_extra(rp, font, &left, &right);
    ox = (WORD)(minx - left);
    tw = (WORD)(maxx + right - ox + 1);

    if (tw > 0 && (WORD)font->tf_YSize > 0)
    {
        bpr = (WORD)((((tw + 15) >> 4) << 1) + 2);
        rows = (WORD)(TEXT_BAND / bpr);
        if (rows > (WORD)font->tf_YSize)
            rows = (WORD)font->tf_YSize;
        if (rows < 1)
            rows = 1;
        if (rows * (LONG)bpr > (LONG)sizeof(stackbuf) &&
            !(row = (UBYTE *)AllocMem(rows * (LONG)bpr, MEMF_ANY)))
            rows = 1;                   /* little memory */
        if (!row)
            row = rows * (LONG)bpr > (LONG)sizeof(stackbuf) ? (UBYTE *)AllocMem(bpr, MEMF_ANY) : stackbuf;
        if (row)
        {
            for (r = 0; r < font->tf_YSize; r = (WORD)(r + h))
            {
                WORD line = (WORD)(font->tf_Baseline + 1 - r);

                h = font->tf_YSize - r < rows ? (WORD)(font->tf_YSize - r) : rows;
                gfx_text_compose(rp, font, string, count, &font->tf_CharData, 1, r, h, row, bpr, ox, tw);
                if ((rp->AlgoStyle & FSF_UNDERLINED) && line >= 0 && line < h)
                    gfx_text_underline(row + line * (LONG)bpr, tw);
                gfx_template_blit(rp, row, 0, bpr, (LONG)rp->cp_x + ox, (LONG)rp->cp_y - font->tf_Baseline + r, tw, h);
            }
            if (row != stackbuf)
                FreeMem(row, rows * (LONG)bpr);
        }
    }
    rp->cp_x = (WORD)(rp->cp_x + adv);
}

/*
 * A color font.  Compared with AmigaOS 3.1: the probes graphics/colorfont,
 * colorfontdepth, colorfontpairs, colorfontstyle and rtg/colorfont.
 *
 * Every plane of the font is composed like a plain font's only one, so each pixel of
 * the TextExtent() has a color, those between the letters 0.  FgPen takes the place of
 * ctf_FgColor and is the pen of the underline, which only the letters as a whole keep
 * off.  INVERSVID inverts the pens.  JAM1 leaves out pen 0, COMPLEMENT inverts the
 * planes that the pens have.  All that is done with as many planes as the font or the
 * bitmap has, whichever has more: a pen that the bitmap cannot show is not pen 0.
 * When FgPen is not 0 and differs from ctf_FgColor in no plane of the bitmap, that
 * color stays, and so it does without CT_COLORFONT in ctf_Flags.  ctf_PlanePick and
 * ctf_PlaneOnOff say nothing.
 *
 * True color bitmaps get what P96 makes of the same steps with a blitter: the colors
 * of the pens are combined, not the pens, but for a Mask that leaves planes out.
 */
struct color_text
{
    struct RastPort rp;                 /* for the template of one plane */
    struct BitMap bm;                   /* the pens; then `opaque' in all planes */
    UBYTE same[8];                      /* the bitmap's planes that each plane is for */
    ULONG bits[1];                      /* planes, pen, opaque */
};

/* Makes the pens of n longs out of the composed colors.  `pen': where FgPen goes besides
 * ctf_FgColor; `opaque' gets where the pen is not 0. */
static __attribute__((noinline)) void gfx_color_pens(struct color_text *c, const struct RastPort *rp,
                                                     const struct ColorTextFont *font, WORD depth, WORD planes, WORD n)
{
    ULONG *bits = c->bits, *pen = bits + planes * (LONG)n, *opaque = pen + n, *b;
    ULONG inv = (rp->DrawMode & INVERSVID) ? ~0UL : 0;
    WORD p, k, shown = rp->BitMap->Depth;
    UBYTE color = font->ctf_FgColor;

    color &= (UBYTE)(0xff >> (8 - planes));
    if ((font->ctf_Flags & CT_COLORFONT) && !(color >> depth) &&
        (!rp->FgPen || (UBYTE)((rp->FgPen ^ color) << (shown < 8 ? 8 - shown : 0))))
    {
        lxa_memset(opaque, 0xff, (ULONG)n * 4);
        for (p = 0, b = bits; p < depth; p++, b += n)
        {
            ULONG x = (color >> p & 1) ? 0 : ~0UL;

            for (k = 0; k < n; k++)
                opaque[k] &= b[k] ^ x;
        }
        for (k = 0; k < n; k++)
            pen[k] |= opaque[k];
    }
    lxa_memset(opaque, 0, (ULONG)n * 4);
    for (p = 0, b = bits; p < planes; p++, b += n)
    {
        ULONG x = (rp->FgPen >> p & 1) ? ~0UL : 0;

        if (!c->same[p])
            continue;                   /* like another, or empty */
        for (k = 0; k < n; k++)
            opaque[k] |= b[k] = ((b[k] & ~pen[k]) | (pen[k] & x)) ^ inv;
    }
}

/* Draws h rows of w pixels, bpr bytes each, which gfx_color_pens() made. */
static __attribute__((noinline, optimize("Os"))) void gfx_color_blit(struct GfxBase *GfxBase, struct color_text *c,
                                                                     struct RastPort *rp, WORD planes, WORD bpr,
                                                                     WORD x, WORD y, WORD w, WORD h)
{
    const LONG n = (LONG)bpr * h / 4;
    ULONG *opaque = c->bits + (planes + 1) * n, *bits;
    BOOL complement = (rp->DrawMode & (COMPLEMENT | JAM2)) == COMPLEMENT;
    BOOL rtg = lxa_rtg_is(rp->BitMap);
    WORD p, k;

    if (rtg && LXA_RTG_EXTL(rp->BitMap, LXA_RTG_EXT_BPP) > 1)
    {
        lxa_memset(&c->bm, 0, sizeof(c->bm));
        c->bm.BytesPerRow = bpr;
        c->bm.Rows = h;
        c->bm.Depth = (UBYTE)planes;
        if (!complement && !(rp->DrawMode & JAM2))
        {
            for (k = 0; k < n; k++)
                opaque[k] = ~opaque[k];
            for (p = 0; p < planes; p++)
                c->bm.Planes[p] = (PLANEPTR)opaque;
            gfx_bltbitmaprastport(GfxBase, &c->bm, 0, 0, rp, x, y, w, h, 0x80, rp->Mask);
        }
        for (p = 0; p < planes; p++)
        {
            c->bm.Planes[p] = NULL;
            for (k = 0; k < planes; k++)
                if (c->same[k] >> p & 1)
                    c->bm.Planes[p] = (PLANEPTR)(c->bits + k * n);
        }
        gfx_bltbitmaprastport(GfxBase, &c->bm, 0, 0, rp, x, y, w, h,
                              complement ? 0x60 : (rp->DrawMode & JAM2) ? 0xc0 : 0xe0, rp->Mask);
        return;
    }
    c->rp.FgPen = 0;
    c->rp.BgPen = 0;
    c->rp.DrawMode = rp->DrawMode & JAM2;
    if (rtg && c->rp.Mask != 0xff && (rp->DrawMode & JAM2))
        c->rp.Mask = 0xff;              /* P96 writes whole bytes then: 0 into the other planes */
    else if (complement || (rp->DrawMode & JAM2))
        opaque = NULL;
    if (opaque)
        gfx_template_blit(&c->rp, (UBYTE *)opaque, 0, bpr, x, y, w, h);
    c->rp.FgPen = (BYTE)0xff;
    c->rp.DrawMode = complement ? COMPLEMENT : rp->DrawMode & JAM2;
    for (p = 0, bits = c->bits; p < planes; p++, bits += n)
    {
        c->rp.Mask = rp->Mask & c->same[p];
        if (c->rp.Mask)
            gfx_template_blit(&c->rp, (UBYTE *)bits, 0, bpr, x, y, w, h);
    }
    c->rp.Mask = rp->Mask;
}

static __attribute__((noinline, optimize("Os"))) void gfx_text_color(struct GfxBase *GfxBase, struct RastPort *rp,
                                                     const struct ColorTextFont *font, CONST_STRPTR string, UWORD count)
{
    struct color_text *c;
    const struct TextFont *tf = &font->ctf_TF;
    WORD depth = font->ctf_Depth > 8 ? 8 : font->ctf_Depth;
    WORD planes = rp->BitMap->Depth > 8 ? 8 : rp->BitMap->Depth;
    WORD minx, maxx, left, right, tw, bpr, rows, done, h, r, p, k;
    WORD adv = gfx_text_plain_extent(rp, (struct TextFont *)tf, string, count, &minx, &maxx);
    WORD top = (WORD)(rp->cp_y - tf->tf_Baseline);
    ULONG size;

    if (planes < depth)
        planes = depth;
    gfx_text_style_extra(rp, (struct TextFont *)tf, &left, &right);
    minx = (WORD)(minx - left);
    tw = (WORD)(maxx + right - minx + 1);
    bpr = (WORD)(((tw + 7) / 8 + 1 + 3) & ~3);
    if (tw <= 0)
        ;
    else if (DM_INVERT_ALL(rp->DrawMode))
        gfx_template_blit(rp, NULL, 0, 0, (LONG)rp->cp_x + minx, top, tw, tf->tf_YSize);
    else
    {
        rows = TEXT_BAND / bpr;
        if (rows > tf->tf_YSize)
            rows = tf->tf_YSize;
        if (rows < 1)
            rows = 1;
        do                              /* with little memory row by row */
            size = sizeof(*c) + 4 + (planes + 2) * (LONG)rows * bpr;   /* TMPL_LONG() reads on */
        while (!(c = (struct color_text *)AllocMem(size, MEMF_ANY)) && rows > 1 && (rows = 1));
        if (c)
        {
            c->rp = *rp;
            /* what the font does not have is of two kinds: with FgPen's bit, and without
             * it, which is empty, if not inverted */
            for (p = 0; p < planes; p++)
            {
                UBYTE same = (UBYTE)(1 << p);

                if (p >= depth)
                {
                    same = (UBYTE)((rp->FgPen & same ? rp->FgPen : ~rp->FgPen) & (0xff << depth));
                    if ((same & ((1 << p) - 1)) ||
                        (!(rp->FgPen & same) && !(rp->DrawMode & (JAM2 | INVERSVID))))
                        same = 0;
                }
                c->same[p] = same;
            }
            for (done = 0; done < tf->tf_YSize; done = (WORD)(done + h))
            {
                LONG n;
                ULONG *pen;

                h = tf->tf_YSize - done < rows ? (WORD)(tf->tf_YSize - done) : rows;
                n = (LONG)h * bpr / 4;
                pen = c->bits + planes * n;
                lxa_memset(c->bits + depth * n, 0, (ULONG)(planes + 1 - depth) * n * 4);
                gfx_text_compose(rp, tf, string, count, font->ctf_CharData, depth, done, h,
                                 (UBYTE *)c->bits, bpr, minx, tw);
                r = (WORD)(tf->tf_Baseline + 1 - done);
                if ((rp->AlgoStyle & FSF_UNDERLINED) && r >= 0 && r < h)
                {
                    ULONG *line = pen + r * (LONG)(bpr / 4), *all = line + n;   /* `opaque' is not in use yet */

                    for (k = 0; k < bpr / 4; k++)
                    {
                        all[k] = 0;
                        for (p = 0; p < depth; p++)
                            all[k] |= c->bits[p * n + r * (LONG)(bpr / 4) + k];
                        line[k] = all[k];
                    }
                    gfx_text_underline((UBYTE *)line, tw);
                    for (k = 0; k < bpr / 4; k++)
                        line[k] &= ~all[k];
                }
                gfx_color_pens(c, rp, font, depth, planes, (WORD)n);
                gfx_color_blit(GfxBase, c, rp, planes, bpr, (WORD)(rp->cp_x + minx), (WORD)(top + done), tw, h);
            }
            FreeMem(c, size);
        }
    }
    rp->cp_x = (WORD)(rp->cp_x + adv);
}

static GFX_ENTRY LONG _graphics_Text ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register CONST_STRPTR string __asm("a0"),
                                                        register UWORD count __asm("d0"))
{
    struct TextFont *font;
    struct BitMap *bm;
    UWORD drawn;

    DPRINTF (LOG_DEBUG, "_graphics: Text() string='%s' count=%u pos=(%d,%d) fg=%d bg=%d dm=%d\n",
             string ? (char *)string : "(null)", (unsigned int)count,
             rp ? (int)rp->cp_x : 0, rp ? (int)rp->cp_y : 0,
             rp ? (int)rp->FgPen : 0, rp ? (int)rp->BgPen : 0,
             rp ? (int)rp->DrawMode : 0);

    if (!rp || !string || count == 0)
    {
        return 0;
    }

    /* Phase 130: notify host-side text interception hook (if registered).
     * Pass the raw string pointer, count, and RastPort pen position.
     * D1=string ptr, D2=count, D3=cp_x (raw), D4=cp_y (raw). */
    emucall4(EMU_CALL_GFX_TEXT_HOOK,
             (ULONG)string, (ULONG)count,
             (ULONG)(LONG)(WORD)rp->cp_x,
             (ULONG)(LONG)(WORD)rp->cp_y);

    bm = rp->BitMap;
    if (!bm)
    {
        LPRINTF (LOG_ERROR, "_graphics: Text() RastPort has no BitMap\n");
        return 0;
    }

    /* Get the font from the RastPort, or use default */
    font = rp->Font;
    if (!font)
    {
        font = get_default_font();
    }

    if (graphics_text_is_colorfont(font))
        gfx_text_color(GfxBase, rp, (struct ColorTextFont *)font, string, count);
    else
    {
        drawn = gfx_text_cells(rp, font, string, count);
        if (drawn < count)
            gfx_text_template(rp, font, string + drawn, (UWORD)(count - drawn));
    }
    return (LONG)count;
}

static LONG _graphics_SetFont ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register CONST struct TextFont * textFont __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_graphics: SetFont() rp=0x%08lx, font=0x%08lx\n",
             (ULONG)rp, (ULONG)textFont);

    if (!rp)
    {
        return 0;
    }

    /* Allow NULL to reset to default font */
    if (!textFont)
    {
        textFont = get_default_font();
    }

    rp->Font = (struct TextFont *)textFont;
    rp->TxWidth = textFont->tf_XSize;
    rp->TxHeight = textFont->tf_YSize;
    rp->TxBaseline = textFont->tf_Baseline;
    /* the style goes, TxFlags and TxSpacing stay (AmigaOS 3.1, probe graphics/setfont) */
    rp->AlgoStyle = 0;

    return 1;  /* Success */
}

#define ABS_DIFF(a, b) ((a) > (b) ? (a) - (b) : (b) - (a))

static struct TextFont * _graphics_OpenFont ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct TextAttr * textAttr __asm("a0"))
{
    struct TextFont *font;
    struct Node *node;
    struct TextFont *best_font;

    DPRINTF (LOG_DEBUG, "_graphics: OpenFont() textAttr=0x%08lx\n", (ULONG)textAttr);

    /* ta_YSize 0 matches no font on AmigaOS 3.1 (romfont probe) */
    if (!textAttr || !textAttr->ta_Name || textAttr->ta_YSize == 0)
    {
        return NULL;
    }

    DPRINTF (LOG_DEBUG, "_graphics: OpenFont() name='%s', size=%d\n",
             textAttr->ta_Name ? (char *)textAttr->ta_Name : "(null)",
             (int)textAttr->ta_YSize);

    best_font = NULL;

    /* until it is open: diskfont.library's Expunge frees closed fonts */
    Forbid();
    for (node = GETHEAD(&GfxBase->TextFonts); node; node = GETSUCC(node))
    {
        font = (struct TextFont *)node;

        if (!font->tf_Message.mn_Node.ln_Name)
        {
            continue;
        }

        if (strcmp(font->tf_Message.mn_Node.ln_Name, (const char *)textAttr->ta_Name) != 0)
        {
            continue;
        }

        if (font->tf_YSize == textAttr->ta_YSize)
        {
            best_font = font;
            break;
        }

        /* AmigaOS 3.1 (romfont probe): without an exact size the font of
         * the closest size is returned (topaz 5/7 -> 8, 10..20 -> 9) */
        if (!best_font ||
            ABS_DIFF(font->tf_YSize, textAttr->ta_YSize) < ABS_DIFF(best_font->tf_YSize, textAttr->ta_YSize))
        {
            best_font = font;
        }
    }

    if (best_font)
        best_font->tf_Accessors++;
    Permit();

    if (!best_font)
    {
        DPRINTF (LOG_DEBUG, "_graphics: OpenFont() font not found\n");
        return NULL;
    }

    return best_font;
}

static VOID _graphics_CloseFont ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct TextFont * textFont __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_graphics: CloseFont() font=0x%08lx\n", (ULONG)textFont);

    if (!textFont)
    {
        return;
    }

    /* AmigaOS 3.1 (verified on the reference machine) only drops the
     * accessor count: a font stays in the public list until RemFont()
     * (diskfont.library frees its closed fonts when it is expunged). */
    Forbid();
    if (textFont->tf_Accessors > 0)
    {
        textFont->tf_Accessors--;
    }
    Permit();
}

static ULONG _graphics_AskSoftStyle ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"))
{
    /*
     * The styles that can still be added algorithmically: every bit the
     * font does not have intrinsically (AmigaOS 3.1 returns 0xffffffff for
     * a plain font, so the complement is not limited to the style bits).
     */
    struct TextFont *tf;

    DPRINTF (LOG_DEBUG, "_graphics: AskSoftStyle() rp=0x%08lx\n", rp);
    if (!rp)
        return 0;
    tf = rp->Font ? rp->Font : get_default_font();
    return ~(ULONG)tf->tf_Style;
}

static ULONG _graphics_SetSoftStyle ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register ULONG style __asm("d0"),
                                                        register ULONG enable __asm("d1"))
{
    ULONG realEnable;
    ULONG intrinsic_style;

    DPRINTF (LOG_DEBUG, "_graphics: SetSoftStyle() rp=0x%08lx style=0x%08lx enable=0x%08lx\n",
             rp, style, enable);

    if (!rp)
    {
        return 0;
    }

    realEnable = enable & _graphics_AskSoftStyle(GfxBase, rp);
    rp->AlgoStyle = (UBYTE)((~realEnable & rp->AlgoStyle) | (realEnable & style));

    intrinsic_style = rp->Font ? rp->Font->tf_Style : 0;
    return rp->AlgoStyle | intrinsic_style;
}

static VOID _graphics_AddBob ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct Bob * bob __asm("a0"),
                                                        register struct RastPort * rp __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_graphics: AddBob() bob=0x%08lx rp=0x%08lx\n",
             (ULONG)bob, (ULONG)rp);

    if (!bob || !rp || !rp->GelsInfo || !bob->BobVSprite)
        return;

    /* AmigaOS 3.1 (reference) neither sets BWAITING nor VSprite->VSBob
     * (the application links VSBob itself, see RKRM). */
    bob->Flags &= BUSERFLAGS;
    _graphics_AddVSprite(GfxBase, bob->BobVSprite, rp);
}

static VOID _graphics_AddVSprite ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct VSprite * vSprite __asm("a0"),
                                                        register struct RastPort * rp __asm("a1"))
{
    struct GelsInfo *gelsInfo;

    DPRINTF (LOG_DEBUG, "_graphics: AddVSprite() vs=0x%08lx rp=0x%08lx\n",
             (ULONG)vSprite, (ULONG)rp);

    if (!vSprite || !rp || !rp->GelsInfo)
        return;

    gelsInfo = rp->GelsInfo;
    vSprite->Flags &= SUSERFLAGS;
    vSprite->OldX = vSprite->X;
    vSprite->OldY = vSprite->Y;
    vSprite->DrawPath = NULL;
    vSprite->ClearPath = NULL;

    graphics_insert_vsprite_sorted(gelsInfo->gelHead, gelsInfo->gelTail, vSprite);

    (void)GfxBase;
}

static VOID _graphics_DoCollision ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"))
{
    struct GelsInfo *gelsInfo;
    struct VSprite *current;
    struct VSprite *tail;

    DPRINTF (LOG_DEBUG, "_graphics: DoCollision() rp=0x%08lx\n", (ULONG)rp);

    if (!rp || !rp->GelsInfo || !rp->GelsInfo->gelHead || !rp->GelsInfo->gelTail)
        return;

    gelsInfo = rp->GelsInfo;
    current = gelsInfo->gelHead->NextVSprite;
    tail = gelsInfo->gelTail;

    while (current && current != tail)
    {
        WORD boundary_flags = graphics_vsprite_boundary_flags(gelsInfo, current);
        struct VSprite *other = current->NextVSprite;

        if (boundary_flags != 0 && gelsInfo->collHandler && gelsInfo->collHandler->collPtrs[0])
        {
            typedef LONG (*graphics_boundary_collision_t)(struct VSprite *, WORD);
            graphics_boundary_collision_t routine = (graphics_boundary_collision_t)gelsInfo->collHandler->collPtrs[0];
            routine(current, boundary_flags);
        }

        while (other && other != tail)
        {
            if (graphics_vsprites_collide(current, other))
            {
                UWORD mask = (UWORD)(current->MeMask & other->HitMask);
                UWORD bit = 0;

                while (bit < 16 && mask != 0)
                {
                    if (mask & 0x0001)
                    {
                        if (gelsInfo->collHandler && gelsInfo->collHandler->collPtrs[bit])
                        {
                            typedef VOID (*graphics_gel_collision_t)(struct VSprite *, struct VSprite *);
                            graphics_gel_collision_t routine = (graphics_gel_collision_t)gelsInfo->collHandler->collPtrs[bit];
                            routine(current, other);
                        }
                        break;
                    }

                    bit++;
                    mask >>= 1;
                }
            }

            other = other->NextVSprite;
        }

        current = current->NextVSprite;
    }

    (void)GfxBase;
}

static VOID _graphics_DrawGList ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register struct ViewPort * vp __asm("a0"))
{
    struct VSprite *current;
    struct VSprite *tail;

    DPRINTF (LOG_DEBUG, "_graphics: DrawGList() rp=0x%08lx vp=0x%08lx\n",
             (ULONG)rp, (ULONG)vp);

    if (!rp || !rp->GelsInfo || !rp->GelsInfo->gelHead || !rp->GelsInfo->gelTail)
        return;

    current = rp->GelsInfo->gelHead->NextVSprite;
    tail = rp->GelsInfo->gelTail;

    /* AmigaOS 3.1 (reference): first every saved background goes back,
     * last drawn first, then each Bob saves its new background and is
     * drawn; a Bob marked BOBSAWAY is removed from the list */
    {
        struct VSprite *head = rp->GelsInfo->gelHead;
        struct VSprite *prev;

        for (prev = tail->PrevVSprite; prev && prev != head; prev = prev->PrevVSprite)
        {
            if (prev->VSBob)
                graphics_restore_bob_background(rp, prev);
        }
    }

    while (current && current != tail)
    {
        struct VSprite *next = current->NextVSprite;

        if (current->VSBob && (current->VSBob->Flags & BOBSAWAY))
        {
            _graphics_RemVSprite(GfxBase, current);
            current->VSBob->Flags |= BOBNIX;
            current->VSBob->Flags &= ~BDRAWN;
            current = next;
            continue;
        }

        if ((current->Flags & GELGONE) == 0)
        {
            if (current->VSBob && (current->Flags & SAVEBACK))
                graphics_save_bob_background(rp, current);
            graphics_draw_vsprite(GfxBase, rp, current);
        }

        current->OldX = current->X;
        current->OldY = current->Y;

        /* AmigaOS 3.1 (reference): the Bob flags are not changed by a
         * normal draw; a saved background is marked in the VSprite */
        if (current->VSBob)
        {
            current->VSBob->Flags &= ~(BOBNIX | BWAITING);
            if (current->Flags & SAVEBACK)
                current->Flags |= BACKSAVED;
        }

        current = next;
    }

    (void)vp;
}

static VOID _graphics_InitGels ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct VSprite * head __asm("a0"),
                                                        register struct VSprite * tail __asm("a1"),
                                                        register struct GelsInfo * gelsInfo __asm("a2"))
{
    DPRINTF (LOG_DEBUG, "_graphics: InitGels() head=0x%08lx tail=0x%08lx gelsInfo=0x%08lx\n",
             (ULONG)head, (ULONG)tail, (ULONG)gelsInfo);

    if (!gelsInfo)
        return;

    gelsInfo->sprRsrvd = 0;
    gelsInfo->Flags = 0;
    gelsInfo->gelHead = head;
    gelsInfo->gelTail = tail;
    gelsInfo->nextLine = NULL;
    gelsInfo->lastColor = NULL;
    gelsInfo->collHandler = NULL;
    gelsInfo->leftmost = 0;
    gelsInfo->rightmost = 0;
    gelsInfo->topmost = 0;
    gelsInfo->bottommost = 0;
    gelsInfo->firstBlissObj = NULL;
    gelsInfo->lastBlissObj = NULL;

    /* AmigaOS 3.1 uses 0x8001 (-32767) for the head sentinel (reference) */
    graphics_init_gels_sentinel(head, -32767, -32767);
    graphics_init_gels_sentinel(tail, 32767, 32767);

    if (head)
    {
        head->NextVSprite = tail;
        head->PrevVSprite = NULL;
        head->ClearPath = tail;
    }

    if (tail)
    {
        tail->PrevVSprite = head;
        tail->NextVSprite = NULL;
    }

    (void)GfxBase;
}

static VOID _graphics_InitMasks ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct VSprite * vSprite __asm("a0"))
{
    WORD words_per_line;
    WORD depth;
    WORD words_per_plane;
    WORD count;

    DPRINTF (LOG_DEBUG, "_graphics: InitMasks() vs=0x%08lx\n", (ULONG)vSprite);

    if (!vSprite || !vSprite->ImageData || !vSprite->CollMask || !vSprite->BorderLine ||
        vSprite->Height <= 0)
    {
        return;
    }

    words_per_line = graphics_vsprite_words_per_line(vSprite);
    depth = graphics_vsprite_mask_depth(vSprite);
    if (words_per_line <= 0 || depth <= 0)
        return;

    words_per_plane = (WORD)(vSprite->Height * words_per_line);

    /* A hardware VSprite stores its two planes interleaved per line */
    if (vSprite->Flags & VSPRITE)
    {
        for (count = 0; count < vSprite->Height; count++)
            vSprite->CollMask[count] = vSprite->ImageData[2 * count] | vSprite->ImageData[2 * count + 1];
    }
    else
    for (count = 0; count < words_per_plane; count++)
    {
        WORD data = vSprite->ImageData[count];
        WORD plane;

        for (plane = 1; plane < depth; plane++)
            data |= vSprite->ImageData[count + (plane * words_per_plane)];

        vSprite->CollMask[count] = data;
    }

    /* AmigaOS 3.1 (verified on the reference machine) builds the
     * BorderLine from the first Height lines of ImageData (the first plane
     * of a Bob, the interleaved plane words of a VSprite). */
    for (count = 0; count < words_per_line; count++)
    {
        WORD data = vSprite->ImageData[count];
        WORD row;

        for (row = 1; row < vSprite->Height; row++)
            data |= vSprite->ImageData[count + (row * words_per_line)];

        vSprite->BorderLine[count] = data;
    }

    (void)GfxBase;
}

static VOID _graphics_RemIBob ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct Bob * bob __asm("a0"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register struct ViewPort * vp __asm("a2"))
{
    struct VSprite *vSprite;
    struct VSprite *tail;

    DPRINTF (LOG_DEBUG, "_graphics: RemIBob() bob=0x%08lx rp=0x%08lx vp=0x%08lx\n",
             (ULONG)bob, (ULONG)rp, (ULONG)vp);

    if (!bob || !bob->BobVSprite)
        return;

    vSprite = bob->BobVSprite;
    tail = (rp && rp->GelsInfo) ? rp->GelsInfo->gelTail : NULL;

    graphics_clear_bob_immediately(GfxBase, rp, vSprite, tail, TRUE);
    _graphics_RemVSprite(GfxBase, vSprite);

    (void)vp;
}

static VOID _graphics_RemVSprite ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct VSprite * vSprite __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_graphics: RemVSprite() vs=0x%08lx\n", (ULONG)vSprite);

    if (!vSprite)
        return;

    /* AmigaOS 3.1 unlinks the VSprite but leaves its own NextVSprite /
     * PrevVSprite pointers unchanged (verified on the reference). */
    if (vSprite->PrevVSprite)
        vSprite->PrevVSprite->NextVSprite = vSprite->NextVSprite;
    if (vSprite->NextVSprite)
        vSprite->NextVSprite->PrevVSprite = vSprite->PrevVSprite;

    (void)GfxBase;
}

static VOID _graphics_SetCollision ( register struct GfxBase  *GfxBase   __asm("a6"),
                                              register ULONG             num       __asm("d0"),
                                              register void            (*routine) __asm("a0"),
                                              register struct GelsInfo *GInfo     __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_graphics: SetCollision() num=%lu routine=0x%08lx ginfo=0x%08lx\n",
             num, (ULONG)routine, (ULONG)GInfo);

    if (!GInfo || !GInfo->collHandler || num >= 16)
        return;

    GInfo->collHandler->collPtrs[num] = (LONG (*)(struct VSprite *, struct VSprite *))routine;

    (void)GfxBase;
}

static VOID _graphics_SortGList ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"))
{
    struct VSprite *head;
    struct VSprite *tail;
    struct VSprite *current;

    DPRINTF (LOG_DEBUG, "_graphics: SortGList() rp=0x%08lx\n", (ULONG)rp);

    if (!rp || !rp->GelsInfo || !rp->GelsInfo->gelHead || !rp->GelsInfo->gelTail)
        return;

    head = rp->GelsInfo->gelHead;
    tail = rp->GelsInfo->gelTail;
    current = head->NextVSprite;

    head->NextVSprite = tail;
    tail->PrevVSprite = head;

    while (current && current != tail)
    {
        struct VSprite *next = current->NextVSprite;

        current->PrevVSprite = NULL;
        current->NextVSprite = NULL;
        graphics_insert_vsprite_sorted(head, tail, current);

        if (current->VSBob)
            current->VSBob->Flags &= ~BDRAWN;

        current = next;
    }

    (void)GfxBase;
}

static VOID _graphics_AddAnimOb ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct AnimOb * anOb __asm("a0"),
                                                        register struct AnimOb ** anKey __asm("a1"),
                                                        register struct RastPort * rp __asm("a2"))
{
    struct AnimComp *current;

    DPRINTF (LOG_DEBUG, "_graphics: AddAnimOb() anOb=0x%08lx anKey=0x%08lx rp=0x%08lx\n",
             (ULONG)anOb, (ULONG)anKey, (ULONG)rp);

    if (!anOb || !anKey)
        return;

    if (*anKey)
    {
        anOb->NextOb = *anKey;
        anOb->PrevOb = NULL;
        (*anKey)->PrevOb = anOb;
    }
    else
    {
        anOb->NextOb = NULL;
        anOb->PrevOb = NULL;
    }

    *anKey = anOb;

    current = anOb->HeadComp;
    while (current)
    {
        current->Timer = current->TimeSet;

        if (current->AnimBob)
            _graphics_AddBob(GfxBase, current->AnimBob, rp);

        current = current->NextComp;
    }
}

static VOID _graphics_Animate ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct AnimOb ** anKey __asm("a0"),
                                                        register struct RastPort * rp __asm("a1"))
{
    struct AnimOb *current_animob;

    DPRINTF (LOG_DEBUG, "_graphics: Animate() anKey=0x%08lx rp=0x%08lx\n",
             (ULONG)anKey, (ULONG)rp);

    if (!anKey)
        return;

    current_animob = *anKey;
    while (current_animob)
    {
        struct AnimComp *current_comp = current_animob->HeadComp;

        current_animob->Clock += 1;
        current_animob->AnOldY = current_animob->AnY;
        current_animob->AnOldX = current_animob->AnX;
        current_animob->AnY += current_animob->YVel;
        current_animob->AnX += current_animob->XVel;
        current_animob->YVel += current_animob->YAccel;
        current_animob->XVel += current_animob->XAccel;

        if (current_animob->AnimORoutine)
        {
            typedef WORD (*graphics_animob_routine_t)(struct AnimOb *);
            graphics_animob_routine_t routine = (graphics_animob_routine_t)current_animob->AnimORoutine;

            routine(current_animob);
        }

        while (current_comp)
        {
            struct AnimComp *sequence_comp = current_comp;
            struct VSprite *current_vsprite = NULL;

            if (sequence_comp->AnimBob)
                current_vsprite = sequence_comp->AnimBob->BobVSprite;

            sequence_comp->Timer -= 1;

            if (sequence_comp->Timer == 0 && sequence_comp->NextSeq)
            {
                struct AnimComp *next_sequence = sequence_comp->NextSeq;
                struct VSprite *new_vsprite = NULL;

                if (sequence_comp == current_animob->HeadComp)
                    current_animob->HeadComp = next_sequence;

                next_sequence->NextComp = sequence_comp->NextComp;
                next_sequence->PrevComp = sequence_comp->PrevComp;

                if (sequence_comp->PrevComp)
                    sequence_comp->PrevComp->NextComp = next_sequence;

                if (sequence_comp->NextComp)
                    sequence_comp->NextComp->PrevComp = next_sequence;

                next_sequence->Timer = next_sequence->TimeSet;
                if (next_sequence->AnimBob)
                {
                    _graphics_AddBob(GfxBase, next_sequence->AnimBob, rp);
                    new_vsprite = next_sequence->AnimBob->BobVSprite;
                }

                if (current_vsprite && new_vsprite)
                {
                    new_vsprite->OldY = current_vsprite->Y;
                    new_vsprite->OldX = current_vsprite->X;
                }

                /* the ring motion is triggered by the component that
                 * becomes current (AmigaOS 3.1, reference) */
                if (next_sequence->Flags & RINGTRIGGER)
                {
                    current_animob->AnY += current_animob->RingYTrans;
                    current_animob->AnX += current_animob->RingXTrans;
                }

                if (new_vsprite)
                {
                    new_vsprite->Y = graphics_anim_fixed_to_coord(current_animob->AnY, next_sequence->YTrans);
                    new_vsprite->X = graphics_anim_fixed_to_coord(current_animob->AnX, next_sequence->XTrans);
                }

                if (current_vsprite)
                {
                    current_vsprite->Y = 0x8001;
                    current_vsprite->X = 0x8001;
                }

                if (sequence_comp->AnimBob)
                    sequence_comp->AnimBob->Flags |= BOBSAWAY;

                /* the routine of the component that is now current runs
                 * (AmigaOS 3.1, verified on the reference machine) */
                sequence_comp = next_sequence;
                current_comp = next_sequence;
            }
            else if (current_vsprite)
            {
                current_vsprite->Y = graphics_anim_fixed_to_coord(current_animob->AnY, sequence_comp->YTrans);
                current_vsprite->X = graphics_anim_fixed_to_coord(current_animob->AnX, sequence_comp->XTrans);
            }

            if (sequence_comp->AnimCRoutine)
            {
                typedef WORD (*graphics_animcomp_routine_t)(struct AnimComp *);
                graphics_animcomp_routine_t routine = (graphics_animcomp_routine_t)sequence_comp->AnimCRoutine;

                routine(sequence_comp);
            }

            current_comp = current_comp->NextComp;
        }

        current_animob = current_animob->NextOb;
    }
}

static BOOL _graphics_GetGBuffers ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct AnimOb * anOb __asm("a0"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register LONG flag __asm("d0"))
{
    struct AnimComp *current_comp;
    BOOL double_buffer;

    flag = (LONG)(WORD)flag;    /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_graphics: GetGBuffers() anOb=0x%08lx rp=0x%08lx flag=%ld\n",
             (ULONG)anOb, (ULONG)rp, flag);

    if (!anOb)
        return FALSE;

    double_buffer = (flag != 0) ? TRUE : FALSE;
    current_comp = anOb->HeadComp;

    while (current_comp)
    {
        struct AnimComp *sequence_comp = current_comp;

        do
        {
            struct Bob *bob = sequence_comp->AnimBob;
            struct VSprite *vSprite = bob ? bob->BobVSprite : NULL;
            ULONG shadow_size;
            ULONG savebuffer_size;

            if (!bob || !vSprite)
                return FALSE;

            shadow_size = graphics_vsprite_shadow_size(vSprite);
            savebuffer_size = graphics_vsprite_savebuffer_size(vSprite, rp);

            if (shadow_size == 0 || savebuffer_size == 0)
                return FALSE;

            bob->ImageShadow = (WORD *)AllocMem(shadow_size, MEMF_CHIP | MEMF_CLEAR);
            if (!bob->ImageShadow)
                return FALSE;

            vSprite->CollMask = bob->ImageShadow;

            bob->SaveBuffer = (WORD *)AllocMem(savebuffer_size, MEMF_CHIP | MEMF_CLEAR);
            if (!bob->SaveBuffer)
                return FALSE;

            vSprite->BorderLine = (WORD *)AllocMem((ULONG)graphics_vsprite_words_per_line(vSprite) * sizeof(WORD),
                                                   MEMF_CHIP | MEMF_CLEAR);
            if (!vSprite->BorderLine)
                return FALSE;

            if (double_buffer)
            {
                bob->DBuffer = (struct DBufPacket *)AllocMem(sizeof(struct DBufPacket), MEMF_PUBLIC | MEMF_CLEAR);
                if (!bob->DBuffer)
                    return FALSE;

                bob->DBuffer->BufBuffer = (WORD *)AllocMem(savebuffer_size, MEMF_CHIP | MEMF_CLEAR);
                if (!bob->DBuffer->BufBuffer)
                    return FALSE;
            }

            sequence_comp = sequence_comp->NextSeq;
        }
        while (sequence_comp && sequence_comp != current_comp);

        current_comp = current_comp->NextComp;
    }

    (void)GfxBase;
    (void)rp;
    return TRUE;
}

static VOID _graphics_InitGMasks ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct AnimOb * anOb __asm("a0"))
{
    struct AnimComp *current_comp;

    DPRINTF (LOG_DEBUG, "_graphics: InitGMasks() anOb=0x%08lx\n", (ULONG)anOb);

    if (!anOb)
        return;

    current_comp = anOb->HeadComp;
    while (current_comp)
    {
        struct AnimComp *sequence_comp = current_comp;

        do
        {
            if (sequence_comp->AnimBob && sequence_comp->AnimBob->BobVSprite)
                _graphics_InitMasks(GfxBase, sequence_comp->AnimBob->BobVSprite);

            sequence_comp = sequence_comp->NextSeq;
        }
        while (sequence_comp && sequence_comp != current_comp);

        current_comp = current_comp->NextComp;
    }
}

/*
 * Ellipse rasterisation observed on AmigaOS 3.1: one quadrant is traced
 * from (a,0) to (0,b); each step goes up, left or diagonally up-left,
 * whichever point has the smallest |b^2*x^2 + a^2*y^2 - a^2*b^2| (first
 * minimum in that order).  plot() receives every distinct pixel offset of
 * the full outline once.
 */
typedef void (*gfx_ellipse_plot)(void *ctx, WORD dx, WORD dy);

static void gfx_ellipse_trace(WORD radius_x, WORD radius_y, gfx_ellipse_plot plot, void *ctx)
{
    LONG a = radius_x < 0 ? -(LONG)radius_x : radius_x;
    LONG b = radius_y < 0 ? -(LONG)radius_y : radius_y;
    LONG x, y, a2, b2, f;

    /* a line, or a dot if the other radius is negative (probe graphics/hugeellipse) */
    if (radius_x == 0 || radius_y == 0)
    {
        x = radius_x < 0 ? 0 : radius_x;
        y = radius_y < 0 ? 0 : radius_y;
        for (b = -y; b <= y; b++)
            for (a = -x; a <= x; a++)
                plot(ctx, (WORD)a, (WORD)b);
        return;
    }

    a2 = a * a;
    b2 = b * b;
    x = a;
    y = 0;
    f = 0;                      /* F(x,y) = b2*x^2 + a2*y^2 - a2*b2 */

    for (;;)
    {
        LONG fn, fw, fd, an, aw, ad, best;
        WORD choice;

        plot(ctx, (WORD)x, (WORD)-y);
        if (x)
            plot(ctx, (WORD)-x, (WORD)-y);
        if (y)
        {
            plot(ctx, (WORD)x, (WORD)y);
            if (x)
                plot(ctx, (WORD)-x, (WORD)y);
        }
        if (x == 0 && y == b)
            break;

        fn = f + a2 * (2 * y + 1);          /* (x, y+1)   */
        fw = f - b2 * (2 * x - 1);          /* (x-1, y)   */
        fd = fn - b2 * (2 * x - 1);         /* (x-1, y+1) */
        an = fn < 0 ? -fn : fn;
        aw = fw < 0 ? -fw : fw;
        ad = fd < 0 ? -fd : fd;

        /* candidates in order up, diagonal, left; the first minimum wins */
        choice = 0;
        best = 0;
        if (y < b)
        {
            choice = 1;
            best = an;
        }
        if (x > 0 && y < b && (!choice || ad < best))
        {
            choice = 2;
            best = ad;
        }
        if (x > 0 && (!choice || aw < best))
            choice = 3;

        if (choice == 1)
        {
            y++;
            f = fn;
        }
        else if (choice == 2)
        {
            x--;
            y++;
            f = fd;
        }
        else
        {
            x--;
            f = fw;
        }
    }
}

struct gfx_ellipse_draw_ctx
{
    struct GfxBase  *gfx;
    struct RastPort *rp;
    WORD             cx, cy;
};

static void gfx_ellipse_draw_plot(void *ctx, WORD dx, WORD dy)
{
    struct gfx_ellipse_draw_ctx *c = (struct gfx_ellipse_draw_ctx *)ctx;
    _graphics_WritePixel(c->gfx, c->rp, (WORD)(c->cx + dx), (WORD)(c->cy + dy));
}

static GFX_ENTRY VOID _graphics_DrawEllipse ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register WORD xCenter __asm("d0"),
                                                        register WORD yCenter __asm("d1"),
                                                        register WORD a __asm("d2"),
                                                        register WORD b __asm("d3"))
{
    /* Every pixel is drawn exactly once (COMPLEMENT draws a clean outline);
     * the line pattern and the current position are not used. */
    struct gfx_ellipse_draw_ctx c;

    if (!rp)
        return;

    c.gfx = GfxBase;
    c.rp = rp;
    c.cx = xCenter;
    c.cy = yCenter;
    gfx_ellipse_trace(a, b, gfx_ellipse_draw_plot, &c);
}

static LONG _graphics_AreaEllipse ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register WORD xCenter __asm("d0"),
                                                        register WORD yCenter __asm("d1"),
                                                        register WORD a __asm("d2"),
                                                        register WORD b __asm("d3"))
{
    struct AreaInfo *ai;

    DPRINTF (LOG_DEBUG, "_graphics: AreaEllipse() rp=0x%08lx, center=(%ld,%ld), a=%ld, b=%ld\n",
             (ULONG)rp, xCenter, yCenter, a, b);

    if (!rp || !rp->AreaInfo)
        return -1;
    ai = rp->AreaInfo;

    /* an ellipse takes two entries: centre, then the two radii */
    if (!gfx_area_room(ai, 2))
        return -1;

    if (ai->Count > 0)
    {
        gfx_area_close_shape(ai);
        if (!gfx_area_room(ai, 2))
            return -1;

        /* a pending AreaMove() has no use any more: drop it */
        if (gfx_area_last_tag(ai) == GFX_AREA_MOVE)
        {
            ai->VctrPtr -= 2;
            ai->FlagPtr--;
            ai->Count--;
        }
    }

    gfx_area_append(ai, xCenter, yCenter, GFX_AREA_ELLIPSE);
    gfx_area_append(ai, a, b, GFX_AREA_ELLIPSE);
    return 0;
}

static VOID __attribute__((used)) _graphics_LoadRGB4 ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ViewPort * vp __asm("a0"),
                                                        register CONST UWORD * colors __asm("a1"),
                                                        register LONG count __asm("d0"))
{
    /*
     * LoadRGB4 loads color palette entries from an array of 4-bit per gun colors.
     * Each UWORD contains 0x0RGB format (4 bits per component).
     * Per RKRM: Loads 'count' colors starting from register 0.
     */
    LONG i;
    UWORD color_count;

    count = (LONG)(WORD)count;  /* sign-extend: GCC m68k move.w workaround */
    
    DPRINTF (LOG_DEBUG, "_graphics: LoadRGB4() vp=0x%08lx colors=0x%08lx count=%ld\n",
             (ULONG)vp, (ULONG)colors, count);

    color_count = (UWORD)count;

    if (!vp || !colors || color_count == 0)
        return;

    /* Update ColorMap entries */
    if (vp->ColorMap)
    {
        for (i = 0; i < color_count && i < vp->ColorMap->Count; i++)
        {
            UWORD c = colors[i];
            ULONG r = (c >> 8) & 0xF;
            ULONG g = (c >> 4) & 0xF;
            ULONG b = c & 0xF;
            _graphics_SetRGB4CM(GfxBase, vp->ColorMap, i, r, g, b);
        }
    }

    /* Propagate to host display */
    graphics_viewport_attach_colormap(vp);

    if (vp->ColorMap)
    {
        for (i = 0; i < color_count; i++)
        {
            UWORD c = colors[i];
            ULONG r8 = ((c >> 8) & 0xF) * 17;
            ULONG g8 = ((c >> 4) & 0xF) * 17;
            ULONG b8 = (c & 0xF) * 17;
            graphics_viewport_push_color(vp, (ULONG)i, r8, g8, b8);
        }
    }
}

static VOID _graphics_InitRastPort ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_graphics: InitRastPort() rp=0x%08lx\n", (ULONG)rp);

    if (!rp)
        return;

    /* Zero out the entire RastPort structure */
    lxa_memset(rp, 0, sizeof(struct RastPort));

    /* Explicitly NULL critical pointers (belt and suspenders) */
    rp->Layer = NULL;
    rp->BitMap = NULL;
    rp->Font = NULL;
    rp->AreaPtrn = NULL;
    rp->TmpRas = NULL;
    rp->AreaInfo = NULL;
    rp->GelsInfo = NULL;

    /* Defaults as AmigaOS 3.1 sets them (tests/graphics/init_rastport,
     * expected output captured on the reference) */
    rp->Mask = 0xFF;           /* All planes enabled for writing */
    rp->FgPen = -1;            /* Foreground pen 0xFF */
    rp->BgPen = 0;             /* Background pen = 0 */
    rp->AOlPen = -1;           /* Outline pen 0xFF */
    rp->DrawMode = JAM2;       /* Default drawing mode */
    rp->LinePtrn = 0xFFFF;     /* Solid line pattern */
    rp->Flags = 0;             /* AmigaOS 3.1 leaves Flags, PenWidth and PenHeight zero */
    rp->PenWidth = 0;
    rp->PenHeight = 0;

    /* Set font to GfxBase->DefaultFont if available */
    if (GfxBase && GfxBase->DefaultFont)
    {
        rp->Font = GfxBase->DefaultFont;
        rp->TxHeight = GfxBase->DefaultFont->tf_YSize;
        rp->TxBaseline = GfxBase->DefaultFont->tf_Baseline;
        DPRINTF (LOG_DEBUG, "_graphics: InitRastPort() Font set to 0x%08lx\n", (ULONG)rp->Font);
    }
    else
    {
        DPRINTF (LOG_DEBUG, "_graphics: InitRastPort() GfxBase=0x%08lx, DefaultFont=0x%08lx - no font set!\n",
                 (ULONG)GfxBase, GfxBase ? (ULONG)GfxBase->DefaultFont : 0);
    }
}

static VOID _graphics_InitVPort ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ViewPort * vp __asm("a0"))
{
    /* graphics.doc InitVPort(): every field cleared, sprite priorities
     * set to their default (0x24).
     */
    DPRINTF (LOG_DEBUG, "_graphics: InitVPort(vp=%p)\n", vp);
    
    if (!vp)
        return;
    
    vp->Next = NULL;
    vp->ColorMap = NULL;
    vp->DspIns = NULL;
    vp->SprIns = NULL;
    vp->ClrIns = NULL;
    vp->UCopIns = NULL;
    vp->DWidth = 0;
    vp->DHeight = 0;
    vp->DxOffset = 0;
    vp->DyOffset = 0;
    vp->Modes = 0;
    vp->SpritePriorities = 0x24;  /* Default sprite priorities */
    vp->ExtendedModes = 0;
    vp->RasInfo = NULL;
}

static ULONG _graphics_MrgCop ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct View * view __asm("a1"))
{
    LXA_UNIMPLEMENTED("graphics", "MrgCop", "partial: builds empty placeholder copper lists, UCopLists ignored (Phase 256)");

    struct cprlist *lof_list;
    struct cprlist *shf_list = NULL;

    DPRINTF (LOG_DEBUG, "_graphics: MrgCop() view=0x%08lx\n", (ULONG)view);

    if (!view)
        return MVP_OK;

    lof_list = graphics_alloc_placeholder_cprlist();
    if (!lof_list)
        return MVP_NO_MEM;

    if (view->Modes & LACE)
    {
        shf_list = graphics_alloc_placeholder_cprlist();
        if (!shf_list)
        {
            graphics_free_placeholder_cprlist(lof_list);
            return MVP_NO_MEM;
        }
    }

    graphics_free_placeholder_cprlist(view->LOFCprList);
    graphics_free_placeholder_cprlist(view->SHFCprList);
    view->LOFCprList = lof_list;
    view->SHFCprList = shf_list;

    return MVP_OK;
}

static ULONG _graphics_MakeVPort ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct View * view __asm("a0"),
                                                        register struct ViewPort * vp __asm("a1"))
{
    LXA_UNIMPLEMENTED("graphics", "MakeVPort", "partial: builds empty placeholder copper list, UCopIns ignored (Phase 256)");

    struct CopList *dsp_list;

    DPRINTF (LOG_DEBUG, "_graphics: MakeVPort() view=0x%08lx, vp=0x%08lx\n", (ULONG)view, (ULONG)vp);

    if (!vp)
        return MVP_OK;

    dsp_list = graphics_alloc_placeholder_coplist();
    if (!dsp_list)
        return MVP_NO_MEM;

    graphics_free_placeholder_coplist(vp->DspIns);
    vp->DspIns = dsp_list;

    graphics_viewport_attach_colormap(vp);

    return MVP_OK;
}

static VOID _graphics_LoadView ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct View * view __asm("a1"))
{
    LXA_UNIMPLEMENTED("graphics", "LoadView", "partial: only updates GfxBase->ActiView (Phase 256)");

    /* LoadView() loads the View's copper list into the hardware.
     * In lxa, we use SDL-based rendering through Intuition screens/windows.
     * For direct View manipulation (like RGBBoxes sample), we update GfxBase->ActiView
     * but actual display is handled by Intuition's screen system.
     */
    DPRINTF (LOG_DEBUG, "_graphics: LoadView() view=0x%08lx (stub - updates ActiView only)\n", (ULONG)view);
    
    if (GfxBase) {
        GfxBase->ActiView = view;
    }
}

static __attribute__((used)) VOID _graphics_WaitBlit ( register struct GfxBase * GfxBase __asm("a6"))
{
    DPRINTF(LOG_DEBUG, "_graphics: WaitBlit()\n");

    if (!GfxBase)
        return;

    /*
     * WaitBlit() waits for the blit currently running in the hardware to
     * finish.  It does not wait for another task's OwnBlitter() to end
     * (verified on the reference machine).  lxa's blits complete
     * synchronously, so only pending queued blits are run (if the blitter
     * is free).
     */
    graphics_process_queued_blits(GfxBase);
}

static GFX_ENTRY VOID _graphics_SetRast ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register UBYTE pen __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_graphics: SetRast() rp=0x%08lx, pen=%u\n", (ULONG)rp, (unsigned)pen);

    if (!rp || !rp->BitMap)
        return;

    if (rp->Layer)
    {
        /* the layer's visible part, whatever draw mode, pattern and outline
         * say; the RastPort stays as it is.  A SuperBitMap is filled as a
         * whole, whatever part of it the layer shows, clip region or not
         * (probe graphics/setrast) */
        struct Layer *layer = rp->Layer;
        struct RastPort fill = *rp;

        fill.FgPen = pen;
        fill.DrawMode = JAM1;
        fill.AreaPtrn = NULL;
        fill.AreaPtSz = 0;
        fill.Flags &= ~AREAOUTLINE;
        if ((layer->Flags & LAYERSUPER) && layer->SuperBitMap)
        {
            struct RastPort super = fill;

            super.Layer = NULL;
            super.BitMap = layer->SuperBitMap;
            _graphics_SetRast(GfxBase, &super, pen);
        }
        _graphics_RectFill(GfxBase, &fill, layer->bounds.MinX - LAYER_ORIGIN_X(layer),
                           layer->bounds.MinY - LAYER_ORIGIN_Y(layer),
                           layer->bounds.MaxX - LAYER_ORIGIN_X(layer),
                           layer->bounds.MaxY - LAYER_ORIGIN_Y(layer));
        return;
    }

    struct BitMap *bm = rp->BitMap;
    ULONG planeSize = bm->BytesPerRow * bm->Rows;
    BOOL interleaved = gfx_bm_interleaved(bm);
    UWORD rowbytes = gfx_bm_rowbytes(bm);

    if (lxa_rtg_is(bm))
    {
        graphics_rtg_render(RTG_R_FILL, bm, 0, 0, gfx_bm_width(bm), bm->Rows, pen, 0,
                            JAM1 | (rp->Mask << 8), NULL, 0, 0, 0);
        return;
    }

    /* Fill each plane with 0x00 or 0xFF depending on pen bit */
    for (UBYTE plane = 0; plane < bm->Depth; plane++)
    {
        if ((rp->Mask & (1 << plane)) && bm->Planes[plane] && bm->Planes[plane] != (PLANEPTR)-1)
        {
            UBYTE fillByte = (pen & (1 << plane)) ? 0xFF : 0x00;
            if (interleaved)
            {
                UBYTE *row = bm->Planes[plane];
                for (UWORD y = 0; y < bm->Rows; y++, row += bm->BytesPerRow)
                    lxa_memset(row, fillByte, rowbytes);
            }
            else
                lxa_memset(bm->Planes[plane], fillByte, planeSize);
        }
    }
}

static VOID _graphics_Move ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register WORD x __asm("d0"),
                                                        register WORD y __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_graphics: Move() rp=0x%08lx, x=%d, y=%d\n", (ULONG)rp, (int)x, (int)y);

    if (rp)
    {
        rp->cp_x = (WORD)x;
        rp->cp_y = (WORD)y;
        /* a new line starts the pattern over and draws its first dot */
        gfx_reset_line(rp);
    }
}

/*
 * Pixel writer for lines: absolute bitmap coordinates, honouring the
 * layer's ClipRects (visible part or SMART_REFRESH backing store).  The
 * ClipRect of the previous pixel is remembered, so a line costs one list
 * walk per ClipRect it crosses instead of one per pixel.
 */

static void gfx_line_plot(struct gfx_line_ctx *c, WORD x, WORD y, UBYTE pen, BOOL complement)
{
    struct BitMap *bm = c->bm;
    struct ClipRect *cr;
    ULONG off;
    UBYTE bit, p;

    if (x < 0 || y < 0 || x >= c->bmw || y >= c->bmh)
        return;
    if (c->layer)
    {
        cr = c->cr;
        if (!cr || x < cr->bounds.MinX || x > cr->bounds.MaxX ||
            y < cr->bounds.MinY || y > cr->bounds.MaxY)
        {
            for (cr = c->layer->ClipRect; cr != NULL; cr = cr->Next)
            {
                if (x >= cr->bounds.MinX && x <= cr->bounds.MaxX &&
                    y >= cr->bounds.MinY && y <= cr->bounds.MaxY)
                    break;
            }
            c->cr = cr;
        }
        if (!cr)
            return;
        if (cr->obscured)
        {
            if (!cr->BitMap)
                return;
            bm = cr->BitMap;
            x -= cr->bounds.MinX;
            y -= cr->bounds.MinY;
            if (x >= gfx_bm_width(bm) || y >= bm->Rows)
                return;
        }
    }

    if (lxa_rtg_is(bm))
    {
        SetPixelDirect(bm, x, y, (BYTE)pen, complement ? COMPLEMENT : JAM1, c->mask);
        return;
    }
    off = (ULONG)y * bm->BytesPerRow + (x >> 3);
    bit = (UBYTE)(0x80 >> (x & 7));
    for (p = 0; p < bm->Depth && p < 8; p++)
    {
        UBYTE *plane = bm->Planes[p];
        if (!(c->mask & (1 << p)) || !plane || plane == (UBYTE *)-1)
            continue;
        if (complement)
        {
            if (pen & (1 << p))
                plane[off] ^= bit;
        }
        else if (pen & (1 << p))
            plane[off] |= bit;
        else
            plane[off] &= (UBYTE)~bit;
    }
}

/*
 * Draw() as AmigaOS 3.1 renders it (observed on the reference):
 *  - every pixel from the current position to (x,y) is drawn, stepping
 *    along the major axis; pixel i uses LinePtrn bit ((linpatcnt - i) & 15)
 *    and linpatcnt decreases by the major-axis length, so a pattern
 *    continues across consecutive Draw() calls;
 *  - in COMPLEMENT mode, unless FRST_DOT is set (Move() and SetDrPt() set
 *    it, Draw() clears it), the first pixel is toggled once more before the
 *    line is drawn, so connected solid lines do not toggle their shared
 *    vertex twice (with a pattern the vertex toggles where the bit is 0);
 *  - INVERSVID inverts the pattern; JAM2 draws clear bits with BgPen,
 *    COMPLEMENT inverts the planes enabled in Mask.
 */
static GFX_ENTRY VOID _graphics_Draw ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register WORD x __asm("d0"),
                                                        register WORD y __asm("d1"))
{
    struct gfx_line_ctx c;
    UBYTE dm;
    WORD x0, y0, x1, y1;
    WORD dx, dy, sx, sy, err, i, len;
    BYTE cnt;
    UWORD ptrn;

    DPRINTF (LOG_DEBUG, "_graphics: Draw() rp=0x%08lx, from (%d,%d) to (%d,%d)\n",
             (ULONG)rp, rp ? rp->cp_x : 0, rp ? rp->cp_y : 0, (int)x, (int)y);

    if (!rp)
        return;

    x0 = rp->cp_x;
    y0 = rp->cp_y;
    dx = x > x0 ? x - x0 : x0 - x;
    dy = y > y0 ? y - y0 : y0 - y;
    len = dx > dy ? dx : dy;
    cnt = rp->linpatcnt;
    ptrn = rp->LinePtrn;
    dm = rp->DrawMode;

    if (rp->BitMap)
    {
        BOOL complement = (dm & COMPLEMENT) != 0;
        BOOL jam2 = (dm & JAM2) != 0;
        UBYTE fg = complement ? rp->Mask : (UBYTE)rp->FgPen;
        UBYTE bg = (UBYTE)rp->BgPen;

        if (DM_INVERT_ALL(dm))
            ptrn = 0xffff;
        else if (dm & INVERSVID)
            ptrn = (UWORD)~ptrn;

        /* fast path: horizontal and vertical lines drawn in one pen are
         * one-pixel rectangles (the common case for frames and boxes) */
        if ((x0 == x || y0 == y) &&
            (ptrn == 0xffff || (ptrn == 0 && jam2 && !complement)))
        {
            WORD ax = x0, ay = y0;
            if (complement && !(rp->Flags & FRST_DOT))
            {
                /* the first pixel is toggled twice: leave it out */
                if (len == 0)
                    goto done;
                if (x0 == x)
                    ay += (y > y0) ? 1 : -1;
                else
                    ax += (x > x0) ? 1 : -1;
            }
            gfx_fill_rect(rp, ax < x ? ax : x, ay < y ? ay : y, ax > x ? ax : x, ay > y ? ay : y,
                          (BYTE)(ptrn ? fg : bg), complement ? COMPLEMENT : JAM2, FALSE);
            goto done;
        }

        c.bm = rp->BitMap;
        c.layer = rp->Layer;
        c.cr = NULL;
        c.bmw = (WORD)(gfx_bm_width(c.bm));
        c.bmh = (WORD)c.bm->Rows;
        c.mask = rp->Mask;

        if (c.layer)
        {
            x0 += LAYER_ORIGIN_X(c.layer);
            y0 += LAYER_ORIGIN_Y(c.layer);
            x1 = x + LAYER_ORIGIN_X(c.layer);
            y1 = y + LAYER_ORIGIN_Y(c.layer);
        }
        else
        {
            x1 = x;
            y1 = y;
        }
        sx = x0 < x1 ? 1 : -1;
        sy = y0 < y1 ? 1 : -1;
        dy = -dy;
        err = dx + dy;

        for (i = 0; ; i++)
        {
            BOOL bit = (ptrn >> ((cnt - i) & 15)) & 1;

            if (i == 0 && complement && !(rp->Flags & FRST_DOT))
                bit = !bit;     /* the shared vertex is toggled back first */
            if (bit)
                gfx_line_plot(&c, x0, y0, fg, complement);
            else if (jam2 && !complement)
                gfx_line_plot(&c, x0, y0, bg, FALSE);

            if (x0 == x1 && y0 == y1)
                break;
            {
                WORD e2 = 2 * err;
                if (e2 >= dy)
                {
                    err += dy;
                    x0 += sx;
                }
                if (e2 <= dx)
                {
                    err += dx;
                    y0 += sy;
                }
            }
        }
    }

done:
    rp->linpatcnt = (BYTE)(cnt - len);
    rp->Flags &= ~FRST_DOT;
    rp->cp_x = (WORD)x;
    rp->cp_y = (WORD)y;
}

static LONG _graphics_AreaMove ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register LONG x __asm("d0"),
                                                        register LONG y __asm("d1"))
{
    struct AreaInfo *ai;
    WORD px = (WORD)x;      /* coordinates arrive as WORDs (GCC m68k move.w) */
    WORD py = (WORD)y;

    DPRINTF (LOG_DEBUG, "_graphics: AreaMove() rp=0x%08lx, x=%ld, y=%ld\n",
             (ULONG)rp, (LONG)px, (LONG)py);

    if (!rp || !rp->AreaInfo)
    {
        LPRINTF (LOG_ERROR, "_graphics: AreaMove() NULL RastPort or AreaInfo\n");
        return -1;
    }
    ai = rp->AreaInfo;

    if (!gfx_area_room(ai, 1))
        return -1;

    if (ai->Count > 0 && gfx_area_last_tag(ai) == GFX_AREA_MOVE)
    {
        /* two moves in a row: the later one replaces the pending start */
        ai->VctrPtr[-2] = px;
        ai->VctrPtr[-1] = py;
    }
    else
    {
        if (ai->Count > 0)
        {
            gfx_area_close_shape(ai);
            if (!gfx_area_room(ai, 1))      /* the closing line took the room */
                return -1;
        }
        gfx_area_append(ai, px, py, GFX_AREA_MOVE);
    }

    ai->FirstX = px;
    ai->FirstY = py;
    return 0;
}

static LONG _graphics_AreaDraw ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register LONG x __asm("d0"),
                                                        register LONG y __asm("d1"))
{
    WORD px = (WORD)x;      /* coordinates arrive as WORDs (GCC m68k move.w) */
    WORD py = (WORD)y;

    DPRINTF (LOG_DEBUG, "_graphics: AreaDraw() rp=0x%08lx, x=%ld, y=%ld\n",
             (ULONG)rp, (LONG)px, (LONG)py);

    if (!rp || !rp->AreaInfo)
    {
        LPRINTF (LOG_ERROR, "_graphics: AreaDraw() NULL RastPort or AreaInfo\n");
        return -1;
    }

    if (!gfx_area_room(rp->AreaInfo, 1))
        return -1;

    gfx_area_append(rp->AreaInfo, px, py, GFX_AREA_LINE);
    return 0;
}

/*
 * AreaEnd - fill the polygons and ellipses collected by AreaMove/AreaDraw/
 * AreaEllipse, the way AmigaOS 3.1 does (observed on the reference):
 *
 *  1. A one-bit mask covering the bounding box is built in the TmpRas
 *     (bit offset x & 15, rows of whole words, like the blitter uses it).
 *  2. Every non-horizontal polygon edge, taken from its upper to its lower
 *     end, toggles one dot per row (the first pixel of each row of the
 *     line, the lower end row excluded).
 *  3. Each row is filled right to left, exclusive fill: a dot toggles the
 *     fill state, and pixels are set while it is on.  Overlapping polygons
 *     therefore cancel (even-odd rule over all polygons).
 *  4. Ellipses (spans plus their outline) and the full edge lines of every
 *     polygon are added, so thin and degenerate shapes stay visible.
 *  5. The mask is drawn with FgPen/BgPen, AreaPtrn and the draw mode.
 *  6. With AREAOUTLINE set, the outline is drawn on top with AOlPen as a
 *     line (pattern, current position and linpatcnt are updated as by
 *     Move()/Draw()); COMPLEMENT and INVERSVID do not apply to it.
 */

struct gfx_area_mask
{
    UBYTE *buf;
    WORD   minx, miny, maxx, maxy;
    WORD   wx0;         /* first word column (minx >> 4) */
    WORD   bpr;
    BOOL   clear;       /* gfx_am_set() clears instead of setting */
};

static UBYTE *gfx_am_byte(struct gfx_area_mask *m, WORD x, WORD y, UBYTE *bit)
{
    if (x < m->minx || x > m->maxx || y < m->miny || y > m->maxy)
        return NULL;
    *bit = (UBYTE)(0x80 >> (x & 7));
    return m->buf + (LONG)(y - m->miny) * m->bpr + (((x >> 4) - m->wx0) << 1) + ((x & 15) >> 3);
}

static void gfx_am_set(struct gfx_area_mask *m, WORD x, WORD y)
{
    UBYTE bit, *p = gfx_am_byte(m, x, y, &bit);
    if (p)
    {
        if (m->clear)
            *p &= (UBYTE)~bit;
        else
            *p |= bit;
    }
}

/* the first bit from x on, up to end, that differs from the run `same` (0x00 or
 * 0xff); end + 1 when there is none */
static LONG gfx_am_run(const UBYTE *row, LONG x, LONG end, UBYTE same)
{
    ULONG all = same ? ~0UL : 0UL;

    while (x <= end)
    {
        UBYTE diff;

        if (!(x & 7))
            while (x + 31 <= end && *(const ULONG *)(row + (x >> 3)) == all)
                x += 32;
        diff = (UBYTE)((row[x >> 3] ^ same) & (0xff >> (x & 7)));
        x &= ~7;
        if (diff)
        {
            while (!(diff & 0x80))
            {
                diff <<= 1;
                x++;
            }
            return x <= end ? x : end + 1;
        }
        x += 8;
    }
    return end + 1;
}

/* TRUE if a row of the mask is the same as the one above it */
static BOOL gfx_am_same_row(const UBYTE *row, WORD bpr)
{
    const UBYTE *above = row - bpr;

    for (; bpr >= 4; bpr -= 4, row += 4, above += 4)
        if (*(const ULONG *)row != *(const ULONG *)above)
            return FALSE;
    return bpr == 0 || *(const UWORD *)row == *(const UWORD *)above;
}

struct gfx_am_ellipse_ctx
{
    struct gfx_area_mask *m;
    WORD cx, cy;
    WORD lasty;
};

static void gfx_am_ellipse_point(void *ctx, WORD dx, WORD dy)
{
    struct gfx_am_ellipse_ctx *c = (struct gfx_am_ellipse_ctx *)ctx;
    gfx_am_set(c->m, (WORD)(c->cx + dx), (WORD)(c->cy + dy));
}

static void gfx_am_toggle(struct gfx_area_mask *m, WORD x, WORD y)
{
    UBYTE bit, *p = gfx_am_byte(m, x, y, &bit);
    if (p)
        *p ^= bit;
}

/* fill edges of an ellipse: the outermost outline pixel on both sides of
 * every row toggles one dot (the first point of each quadrant step that
 * reaches a new row is the outermost one) */
static void gfx_am_ellipse_dots(void *ctx, WORD dx, WORD dy)
{
    struct gfx_am_ellipse_ctx *c = (struct gfx_am_ellipse_ctx *)ctx;
    WORD y = (WORD)-dy;

    if (dx < 0 || dy > 0 || y == c->lasty)
        return;
    c->lasty = y;
    if (dx == 0)
        return;                 /* both dots on the same pixel */
    gfx_am_toggle(c->m, (WORD)(c->cx + dx), (WORD)(c->cy - y));
    gfx_am_toggle(c->m, (WORD)(c->cx - dx), (WORD)(c->cy - y));
    if (y)
    {
        gfx_am_toggle(c->m, (WORD)(c->cx + dx), (WORD)(c->cy + y));
        gfx_am_toggle(c->m, (WORD)(c->cx - dx), (WORD)(c->cy + y));
    }
}

/* Bresenham pixels of a line in Draw() order; dots_only toggles the first
 * pixel of each row (lower end row excluded), otherwise all pixels are set.
 * Where the line passes exactly between two pixels a dot is the left one,
 * whatever the line's direction (probe graphics/polygons) */
static void gfx_am_line(struct gfx_area_mask *m, WORD x0, WORD y0, WORD x1, WORD y1, BOOL dots_only)
{
    LONG dx, dy, err, x_from, y_to;     /* WORD is too small for 2 * err */
    WORD sx, sy, row, down;
    UBYTE bit, *p;

    if (dots_only)
    {
        if (y0 == y1)
            return;
        if (y0 > y1)
        {
            WORD t;
            t = x0; x0 = x1; x1 = t;
            t = y0; y0 = y1; y1 = t;
        }
    }

    dx = x1 > x0 ? (LONG)x1 - x0 : (LONG)x0 - x1;
    dy = y1 > y0 ? (LONG)y0 - y1 : (LONG)y1 - y0;
    sx = x0 < x1 ? 1 : -1;
    sy = y0 < y1 ? 1 : -1;
    err = dx + dy;
    row = (WORD)(y0 - 1);
    x_from = dy;
    y_to = dx;
    if (dots_only && sx > 0 && dx < -dy)
        x_from++;       /* steep, to the right: x goes on later */
    if (dots_only && sx < 0 && dx > -dy)
        y_to--;         /* flat, to the left: y goes on later */

    /* a line between two pixels of the mask does not leave it; one that would
     * is left out: nothing is ever written outside the TmpRas */
    if (!gfx_am_byte(m, x1, y1, &bit))
        return;
    p = gfx_am_byte(m, x0, y0, &bit);
    if (!p)
        return;
    down = sy > 0 ? m->bpr : -m->bpr;

    for (;;)
    {
        LONG e2;

        if (dots_only)
        {
            if (y0 == y1)
                break;
            if (y0 != row)
                *p ^= bit;
            row = y0;
        }
        else if (m->clear)
            *p &= (UBYTE)~bit;
        else
            *p |= bit;
        if (x0 == x1 && y0 == y1)
            break;
        e2 = 2 * err;
        if (e2 >= x_from)
        {
            err += dy;
            x0 += sx;
            if (sx > 0)
            {
                bit >>= 1;
                if (!bit)
                {
                    bit = 0x80;
                    p++;
                }
            }
            else
            {
                bit <<= 1;
                if (!bit)
                {
                    bit = 0x01;
                    p--;
                }
            }
        }
        if (e2 <= y_to)
        {
            err += dx;
            y0 += sy;
            p += down;
        }
    }
}

/* walk the vector table: op 0 = edge dots, 1 = full edges, 2 = ellipses.
 * A shape without an AreaMove() of its own, after an ellipse, begins and ends
 * at the last one's point (probe graphics/areanomove).  Without any AreaMove()
 * AmigaOS 3.1 damages memory; here the shape begins with its first vertex, so
 * that all points of all lines are in the table and thereby in the mask. */
static void gfx_am_walk(struct gfx_area_mask *m, struct AreaInfo *ai, UWORD count, WORD op)
{
    WORD *v = ai->VctrTbl;
    BYTE *f = ai->FlagTbl;
    WORD firstx = 0, firsty = 0, lastx = 0, lasty = 0;
    BOOL open = FALSE, moved = FALSE;

    while (count > 0)
    {
        UBYTE flag = (UBYTE)f[0];

        if (flag == GFX_AREA_ELLIPSE)
        {
            if (count < 2)
                break;
            if (open && op != 2)
                gfx_am_line(m, lastx, lasty, firstx, firsty, op == 0);
            open = FALSE;
            if (op != 1)
            {
                struct gfx_am_ellipse_ctx c;

                c.m = m;
                c.cx = v[0];
                c.cy = v[1];
                c.lasty = -1;
                gfx_ellipse_trace(v[2], v[3], op == 0 ? gfx_am_ellipse_dots : gfx_am_ellipse_point, &c);
            }
            v += 4;
            f += 2;
            count -= 2;
            continue;
        }

        if (flag == GFX_AREA_MOVE)
        {
            if (open && op != 2)
                gfx_am_line(m, lastx, lasty, firstx, firsty, op == 0);
            firstx = lastx = v[0];
            firsty = lasty = v[1];
            open = moved = TRUE;
        }
        else
        {
            if (!open)
            {
                if (!moved)
                {
                    firstx = v[0];
                    firsty = v[1];
                    moved = TRUE;
                }
                lastx = firstx;
                lasty = firsty;
                open = TRUE;
            }
            if (op != 2)
                gfx_am_line(m, lastx, lasty, v[0], v[1], op == 0);
            lastx = v[0];
            lasty = v[1];
        }
        v += 2;
        f++;
        count--;
    }
    if (open && op != 2)
        gfx_am_line(m, lastx, lasty, firstx, firsty, op == 0);
}

static GFX_ENTRY LONG _graphics_AreaEnd ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"))
{
    struct AreaInfo *ai;
    struct gfx_area_mask m;
    UWORD count, i;
    WORD *v;
    BYTE *f;
    LONG need, rc = 0;

    DPRINTF (LOG_DEBUG, "_graphics: AreaEnd() rp=0x%08lx\n", (ULONG)rp);

    if (!rp || !rp->AreaInfo)
        return -1;

    ai = rp->AreaInfo;
    count = ai->Count;

    if (count == 0)
        goto done;
    if (!rp->TmpRas || !rp->TmpRas->RasPtr)
        goto done;              /* 3.1 returns 0 (tests/graphics/area_fill) */

    /* the last polygon is closed through the vector table: with no room
     * left for the closing vertex, 3.1 fails and draws nothing */
    if (count >= ai->MaxCount && (UBYTE)ai->FlagPtr[-1] != GFX_AREA_ELLIPSE &&
        (ai->VctrPtr[-2] != ai->FirstX || ai->VctrPtr[-1] != ai->FirstY))
    {
        rc = -1;
        goto done;
    }

    /* an AreaMove() at the end draws nothing (probe graphics/areanomove) */
    if ((UBYTE)ai->FlagTbl[count - 1] == GFX_AREA_MOVE && --count == 0)
        goto done;

    /* bounding box; the edges of an ellipse may lie beyond a WORD */
    m.minx = m.miny = 0x7fff;
    m.maxx = m.maxy = -0x8000;
    v = ai->VctrTbl;
    f = ai->FlagTbl;
    for (i = 0; i < count; )
    {
        LONG x0, y0, x1, y1;
        if ((UBYTE)f[i] == GFX_AREA_ELLIPSE && i + 1 < count)
        {
            LONG a = v[2] < 0 ? -(LONG)v[2] : v[2];
            LONG b = v[3] < 0 ? -(LONG)v[3] : v[3];
            x0 = v[0] - a; x1 = v[0] + a;
            y0 = v[1] - b; y1 = v[1] + b;
            if (x0 < -0x8000) x0 = -0x8000;
            if (y0 < -0x8000) y0 = -0x8000;
            if (x1 > 0x7fff) x1 = 0x7fff;
            if (y1 > 0x7fff) y1 = 0x7fff;
            v += 4;
            i += 2;
        }
        else
        {
            x0 = x1 = v[0];
            y0 = y1 = v[1];
            v += 2;
            i++;
        }
        if (x0 < m.minx) m.minx = x0;
        if (x1 > m.maxx) m.maxx = x1;
        if (y0 < m.miny) m.miny = y0;
        if (y1 > m.maxy) m.maxy = y1;
    }

    m.wx0 = (WORD)(m.minx >> 4);
    m.bpr = (WORD)((((m.maxx >> 4) - m.wx0) + 1) << 1);
    need = (LONG)m.bpr * ((LONG)m.maxy - m.miny + 1);
    if (need > (LONG)rp->TmpRas->Size)
    {
        rc = -1;
        goto done;
    }
    m.buf = (UBYTE *)rp->TmpRas->RasPtr;
    m.clear = FALSE;
    {
        UWORD *p = (UWORD *)m.buf;
        LONG   k;
        for (k = need >> 2; k; k--, p += 2)
            *(ULONG *)p = 0;
        if (need & 2)
            *p = 0;
    }

    /* edges -> fill -> ellipses and full edges */
    gfx_am_walk(&m, ai, count, 0);
    {
        LONG y;
        for (y = m.miny; y <= m.maxy; y++)
        {
            UBYTE *row = m.buf + (LONG)(y - m.miny) * m.bpr;
            WORD   b;
            UBYTE  st = 0;
            for (b = m.bpr - 1; b >= 0; b--)
            {
                UBYTE in = row[b], out = 0;
                WORD  k;
                /* no dot in it: nearly all of a large area */
                if (b >= 3 && !*(ULONG *)(row + b - 3))
                {
                    *(ULONG *)(row + b - 3) = st ? ~0UL : 0UL;
                    b -= 3;
                    continue;
                }
                if (!in)
                {
                    row[b] = st ? 0xff : 0;
                    continue;
                }
                for (k = 0; k < 8; k++)
                {
                    UBYTE bit = (UBYTE)(1 << k);
                    if (in & bit)
                        st ^= 1;
                    if (st)
                        out |= bit;
                }
                row[b] = out;
            }
        }
    }
    gfx_am_walk(&m, ai, count, 2);
    gfx_am_walk(&m, ai, count, 1);

    /* AmigaOS 3.1 quirk (observed): with DrawMode JAM1 and a 4-row area
     * pattern (AreaPtSz 2, no other size or mode) only the interior is
     * drawn - the outline pixels of every polygon and ellipse are left out */
    if (rp->AreaPtrn && rp->AreaPtSz == 2 && rp->DrawMode == JAM1)
    {
        m.clear = TRUE;
        gfx_am_walk(&m, ai, count, 2);
        gfx_am_walk(&m, ai, count, 1);
        m.clear = FALSE;
    }

    /* draw the mask */
    {
        BYTE  pen = rp->FgPen;
        UBYTE dm = rp->DrawMode;
        BOOL  pattern = rp->AreaPtrn != NULL;
        BOOL  draw = TRUE;
        WORD  left = (WORD)(m.wx0 << 4);        /* x of the mask's first bit */
        LONG  end = (LONG)m.maxx - left;
        LONG  rxs = 0, rxe = -1;                /* rows drawn as one rectangle */
        WORD  ry = 0;
        LONG  y;

        if (!pattern)
            draw = gfx_solid_pen(rp, &pen, &dm);
        for (y = m.miny; draw && y <= m.maxy; y++)
        {
            const UBYTE *row = m.buf + (LONG)(y - m.miny) * m.bpr;
            LONG xs, xe, next;

            if (rxe >= rxs && gfx_am_same_row(row, m.bpr))
                continue;
            xs = gfx_am_run(row, (LONG)m.minx - left, end, 0x00);
            xe = gfx_am_run(row, xs, end, 0xff);
            next = gfx_am_run(row, xe, end, 0x00);
            if (next > end && xs == rxs && xe - 1 == rxe)
                continue;                       /* the same as the row above */
            if (rxe >= rxs)
                gfx_fill_rect(rp, (WORD)(rxs + left), ry, (WORD)(rxe + left), (WORD)(y - 1), pen, dm, pattern);
            rxs = xs;
            rxe = xe - 1;
            ry = (WORD)y;
            while (next <= end)                 /* more runs: each by itself */
            {
                gfx_fill_rect(rp, (WORD)(rxs + left), (WORD)y, (WORD)(rxe + left), (WORD)y, pen, dm, pattern);
                rxs = next;
                rxe = gfx_am_run(row, next, end, 0xff) - 1;
                next = gfx_am_run(row, rxe + 1, end, 0x00);
                if (next > end)
                {
                    gfx_fill_rect(rp, (WORD)(rxs + left), (WORD)y, (WORD)(rxe + left), (WORD)y, pen, dm, pattern);
                    rxs = 0;
                    rxe = -1;
                }
            }
        }
        if (draw && rxe >= rxs)
            gfx_fill_rect(rp, (WORD)(rxs + left), ry, (WORD)(rxe + left), m.maxy, pen, dm, pattern);
    }

    /* outline */
    if (rp->Flags & AREAOUTLINE)
    {
        BYTE  oldFg = rp->FgPen;
        UBYTE oldDm = rp->DrawMode;
        WORD  firstx = 0, firsty = 0;
        BOOL  open = FALSE, moved = FALSE;

        rp->FgPen = rp->AOlPen;
        rp->DrawMode = (UBYTE)(oldDm & JAM2);
        v = ai->VctrTbl;
        f = ai->FlagTbl;
        for (i = 0; i < count; )
        {
            UBYTE flag = (UBYTE)f[i];
            if (flag == GFX_AREA_ELLIPSE && i + 1 < count)
            {
                if (open)
                    _graphics_Draw(GfxBase, rp, firstx, firsty);
                open = FALSE;
                _graphics_DrawEllipse(GfxBase, rp, v[0], v[1], v[2], v[3]);
                v += 4;
                i += 2;
                continue;
            }
            if (flag == GFX_AREA_MOVE)
            {
                if (open)
                    _graphics_Draw(GfxBase, rp, firstx, firsty);
                firstx = v[0];
                firsty = v[1];
                open = moved = TRUE;
                _graphics_Move(GfxBase, rp, v[0], v[1]);
            }
            else
            {
                if (!open)      /* begins as in gfx_am_walk() */
                {
                    if (!moved)
                    {
                        firstx = v[0];
                        firsty = v[1];
                        moved = TRUE;
                    }
                    open = TRUE;
                    _graphics_Move(GfxBase, rp, firstx, firsty);
                }
                _graphics_Draw(GfxBase, rp, v[0], v[1]);
            }
            v += 2;
            i++;
        }
        if (open)
            _graphics_Draw(GfxBase, rp, firstx, firsty);
        rp->FgPen = oldFg;
        rp->DrawMode = oldDm;
    }

done:
    ai->VctrPtr = ai->VctrTbl;
    ai->FlagPtr = ai->FlagTbl;
    ai->Count = 0;
    return rc;
}

/*
 * Block the calling task until the next vertical blank.
 *
 * The task is queued on GfxBase->TOF_WaitQ (ln_Name = task) and sleeps on
 * SIGF_SINGLE; _graphics_VBlankHook(), called from the level-3 interrupt,
 * signals every queued task.  A VBlank arriving between queueing and Wait()
 * just leaves SIGF_SINGLE set, so no frame is ever missed.
 */
static void graphics_wait_vblank(struct GfxBase *GfxBase)
{
    struct Node waiter;
    struct Task *me = FindTask(NULL);

    waiter.ln_Name = (char *)me;
    waiter.ln_Type = NT_UNKNOWN;
    waiter.ln_Pri = 0;

    Disable();
    AddTail(&GfxBase->TOF_WaitQ, &waiter);
    SetSignal(0, SIGF_SINGLE);
    Enable();

    Wait(SIGF_SINGLE);

    Disable();
    Remove(&waiter);
    Enable();
}

/* Called from the level-3 (VBlank) interrupt: wake all WaitTOF() callers. */
VOID _graphics_VBlankHook(void)
{
    extern struct GfxBase *GfxBase;
    struct Node *node;

    if (!GfxBase || !GfxBase->TOF_WaitQ.lh_Head)
        return;

    for (node = GfxBase->TOF_WaitQ.lh_Head; node->ln_Succ; node = node->ln_Succ)
        Signal((struct Task *)node->ln_Name, SIGF_SINGLE);
}

/*
 * Push every Intuition screen's planar bitmap to its host display.  That is
 * all: it is called with locks held (console.device), so it must not let
 * Intuition handle input, which moves, sizes and arranges windows and waits
 * for their layers.  Waiting input wakes input.device's task at the VBlank.
 */
VOID _graphics_RefreshAllScreens(void)
{
    struct Screen *screen;

    /* IMPORTANT: Use global IntuitionBase instead of OpenLibrary() to avoid
     * reentrancy issues when VBlank interrupts fire during library calls.
     * The global is set up at ROM initialization time (exec.c). */
    if (!IntuitionBase)
    {
        return;
    }
    
    for (screen = IntuitionBase->FirstScreen; screen; screen = screen->NextScreen)
    {
        graphics_screen_sync_viewport_bitmap(screen);

        /* Refresh the screen's display from its planar bitmap */
        ULONG display_handle = (ULONG)screen->ExtData;
        if (display_handle)
        {
            /* The screen's BitMap.Planes[] array contains the plane addresses.
             * Pack bpr and depth into single parameter: (bpr << 16) | depth */
            ULONG bpr = screen->BitMap.BytesPerRow;
            ULONG depth = screen->BitMap.Depth;
            ULONG bpr_depth = (bpr << 16) | (depth & 0xFFFF);
            
            emucall3(EMU_CALL_INT_REFRESH_SCREEN, display_handle, 
                     (ULONG)&screen->BitMap.Planes[0], bpr_depth);
        }
    }
}

static VOID _graphics_WaitTOF ( register struct GfxBase * GfxBase __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_graphics: WaitTOF()\n");

    /* WaitTOF() waits for the next vertical blank (top of frame). */
    graphics_wait_vblank(GfxBase);

    /* WaitTOF is called in most main loops: a good point to deliver input
     * and refresh the host displays. */
    _graphics_RefreshAllScreens();
}

static VOID _graphics_QBlit ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct bltnode * blit __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_graphics: QBlit() blit=0x%08lx\n", (ULONG)blit);

    if (!GfxBase || !blit)
        return;

    blit->n = NULL;

    Disable();
    if (GfxBase->blttl)
    {
        GfxBase->blttl->n = blit;
        GfxBase->blttl = blit;
    }
    else
    {
        GfxBase->blthd = blit;
        GfxBase->blttl = blit;
    }
    Enable();

    graphics_process_queued_blits(GfxBase);
}

static VOID _graphics_InitArea ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct AreaInfo * areaInfo __asm("a0"),
                                                        register APTR vectorBuffer __asm("a1"),
                                                        register LONG maxVectors __asm("d0"))
{
    /*
     * InitArea() initializes an AreaInfo structure for area fill operations.
     * The vectorBuffer must be maxVectors*5 bytes (each vertex takes 5 bytes:
     * 2 WORDs for X,Y coords + 1 BYTE for flags).
     */

    maxVectors = (LONG)(WORD)maxVectors;    /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_graphics: InitArea() areaInfo=0x%08lx vectorBuffer=0x%08lx maxVectors=%ld\n",
             areaInfo, vectorBuffer, maxVectors);

    if (!areaInfo || !vectorBuffer)
        return;

    /* VctrTbl and VctrPtr point to the vertex coordinate storage */
    areaInfo->VctrTbl = (WORD *)vectorBuffer;
    areaInfo->VctrPtr = (WORD *)vectorBuffer;

    /* FlagTbl and FlagPtr point to the flags portion (after coordinate data) */
    /* Each vertex uses 2 WORDs (4 bytes), flags follow the coord data.  The
     * distance is a signed word: from 8192 vectors on the flags lie before the
     * vectors, and programs have their memory there (probe graphics/areainfo) */
    areaInfo->FlagTbl = (BYTE *)vectorBuffer + (LONG)(WORD)(maxVectors * 4);
    areaInfo->FlagPtr = areaInfo->FlagTbl;

    areaInfo->Count = 0;
    areaInfo->MaxCount = (WORD)maxVectors;
    areaInfo->FirstX = 0;
    areaInfo->FirstY = 0;
}

static VOID __attribute__((used)) _graphics_SetRGB4 ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ViewPort * vp __asm("a0"),
                                                        register LONG index __asm("d0"),
                                                        register ULONG red __asm("d1"),
                                                        register ULONG green __asm("d2"),
                                                        register ULONG blue __asm("d3"))
{
    /* GCC m68k inline stubs may use move.w for the index d-register arg,
     * leaving upper 16 bits with garbage.  Sign-extend from WORD to LONG. */
    index = (LONG)(WORD)index;

    DPRINTF (LOG_DEBUG, "_graphics: SetRGB4() vp=0x%08lx index=%ld RGB=(%lu,%lu,%lu)\n",
             (ULONG)vp, index, red, green, blue);

    if (!vp)
        return;

    /* A gun of more than 4 bits is not cut off: GFA-BASIC's 0xe4 stays 0xe4
     * (probe graphics/rgb4wide) */
    red   = (UBYTE)(red << 4 | red >> 28 | red);
    green = (UBYTE)(green << 4 | green >> 28 | green);
    blue  = (UBYTE)(blue << 4 | blue >> 28 | blue);

    graphics_cm_store_rgb32(vp->ColorMap, index, red << 24, green << 24, blue << 24);

    /* Propagate to host display */
    graphics_viewport_push_color(vp, (ULONG)index, red, green, blue);
}

static VOID _graphics_QBSBlit ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct bltnode * blit __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_graphics: QBSBlit() blit=0x%08lx\n", (ULONG)blit);

    if (!GfxBase || !blit)
        return;

    blit->n = NULL;

    Disable();
    if (GfxBase->bsblttl)
    {
        GfxBase->bsblttl->n = blit;
        GfxBase->bsblttl = blit;
    }
    else
    {
        GfxBase->bsblthd = blit;
        GfxBase->bsblttl = blit;
    }
    Enable();

    graphics_process_queued_blits(GfxBase);
}

static __attribute__((used)) VOID _graphics_BltClear ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register PLANEPTR memBlock __asm("a1"),
                                                        register ULONG byteCount __asm("d0"),
                                                        register ULONG flags __asm("d1"))
{
    /*
     * BltClear() (RKRM; probe graphics/bltclear):
     *   flags bit 0: return before the blit is done (no difference here)
     *   flags bit 1: byteCount = rows << 16 | bytes per row, else bytes
     *   flags bit 2: fill with the upper word of flags instead of 0
     * The blitter works in words: odd byte counts (per row) are rounded
     * down.  The fill runs on the host.
     */
    ULONG totalBytes;
    UWORD pattern;

    DPRINTF (LOG_DEBUG, "_graphics: BltClear() memBlock=0x%08lx byteCount=0x%08lx flags=0x%08lx\n",
             (ULONG)memBlock, byteCount, flags);

    if (!memBlock)
        return;

    pattern = (flags & 0x04) ? (UWORD)(flags >> 16) : 0;
    if (flags & 0x02)
        totalBytes = ((byteCount >> 16) & 0xFFFF) * ((byteCount & 0xFFFF) & ~1UL);
    else
        totalBytes = byteCount & ~1UL;

    if (totalBytes)
        emucall3(EMU_CALL_GFX_BLT_CLEAR, (ULONG)memBlock, totalBytes, pattern);
}

static GFX_ENTRY VOID _graphics_RectFill ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register WORD xMin __asm("d0"),
                                                        register WORD yMin __asm("d1"),
                                                        register WORD xMax __asm("d2"),
                                                        register WORD yMax __asm("d3"))
{
    BYTE pen;
    UBYTE drawmode;

    DPRINTF (LOG_DEBUG, "_graphics: RectFill() rp=0x%08lx, (%d,%d)-(%d,%d)\n",
             (ULONG)rp, (int)xMin, (int)yMin, (int)xMax, (int)yMax);
    if (!rp || !rp->BitMap)
        return;

    if (xMin <= xMax && yMin <= yMax)
    {
        if (rp->AreaPtrn)
            gfx_fill_rect(rp, xMin, yMin, xMax, yMax, rp->FgPen, rp->DrawMode, TRUE);
        else if (gfx_solid_pen(rp, &pen, &drawmode))
            gfx_fill_rect(rp, xMin, yMin, xMax, yMax, pen, drawmode, FALSE);
    }

    /* AREAOUTLINE (SetOutlinePen): 3.1 draws a frame in AOlPen on top,
     * counter-clockwise from the top left corner, as lines (so the line
     * pattern applies and cp/linpatcnt change); COMPLEMENT and INVERSVID
     * do not apply to it.  This also happens for an empty rectangle. */
    if (rp->Flags & AREAOUTLINE)
    {
        BYTE  oldFg = rp->FgPen;
        UBYTE oldDm = rp->DrawMode;

        rp->FgPen = rp->AOlPen;
        rp->DrawMode = (UBYTE)(oldDm & JAM2);
        _graphics_Move(GfxBase, rp, xMin, yMin);
        _graphics_Draw(GfxBase, rp, xMin, yMax);
        _graphics_Draw(GfxBase, rp, xMax, yMax);
        _graphics_Draw(GfxBase, rp, xMax, yMin);
        _graphics_Draw(GfxBase, rp, xMin, yMin);
        rp->FgPen = oldFg;
        rp->DrawMode = oldDm;
    }
}

/*
 * Fill a rectangle (rastport-relative coordinates) through the layer's
 * ClipRects.  usePattern selects rp->AreaPtrn rendering; otherwise the
 * rectangle is filled with pen using drawmode (JAM2 = set, COMPLEMENT =
 * invert the planes selected by pen), limited to the planes in rp->Mask.
 */
static void gfx_fill_rect(struct RastPort *rp, WORD xMin, WORD yMin, WORD xMax, WORD yMax,
                          BYTE pen, UBYTE drawmode, BOOL usePattern)
{
    struct BitMap *bm = rp->BitMap;
    UBYTE mask = rp->Mask;

    /* If RastPort has a Layer, use ClipRect-aware drawing */
    if (rp->Layer)
    {
        struct Layer *layer = rp->Layer;
        struct ClipRect *cr;
        WORD absXMin, absYMin, absXMax, absYMax;

        /* Convert to absolute screen coordinates */
        absXMin = xMin + LAYER_ORIGIN_X(layer);
        absYMin = yMin + LAYER_ORIGIN_Y(layer);
        absXMax = xMax + LAYER_ORIGIN_X(layer);
        absYMax = yMax + LAYER_ORIGIN_Y(layer);

        /* For each ClipRect, fill the intersection */
        for (cr = layer->ClipRect; cr != NULL; cr = cr->Next)
        {
            WORD clipXMin, clipYMin, clipXMax, clipYMax;

            /* Skip obscured ClipRects without backing store (SIMPLE_REFRESH) */
            if (cr->obscured && !cr->BitMap)
                continue;

            /* Calculate intersection between fill rect and ClipRect */
            if (ClipIntersectRects(absXMin, absYMin, absXMax, absYMax,
                                   cr->bounds.MinX, cr->bounds.MinY,
                                   cr->bounds.MaxX, cr->bounds.MaxY,
                                   &clipXMin, &clipYMin, &clipXMax, &clipYMax))
            {
                struct BitMap *to = bm;
                WORD left = 0, top = 0;     /* where its pixel (0,0) is on the screen */

                if (cr->obscured)
                {
                    /* SMART_REFRESH: into the backing store */
                    to = cr->BitMap;
                    left = cr->bounds.MinX;
                    top = cr->bounds.MinY;
                    clipXMin -= left;
                    clipXMax -= left;
                    clipYMin -= top;
                    clipYMax -= top;
                }
                if (usePattern)
                    FillRectPattern(rp, to, clipXMin, clipYMin, clipXMax, clipYMax,
                                    (WORD)(left - LAYER_ORIGIN_X(layer)), (WORD)(top - LAYER_ORIGIN_Y(layer)));
                else
                    FillRectDirect(to, clipXMin, clipYMin, clipXMax, clipYMax, pen, drawmode, mask);
            }
        }
        return;
    }

    /* No layer - simple drawing with just bitmap bounds check */
    if (usePattern)
        FillRectPattern(rp, bm, xMin, yMin, xMax, yMax, 0, 0);
    else
        FillRectDirect(bm, xMin, yMin, xMax, yMax, pen, drawmode, mask);
}

static GFX_ENTRY VOID _graphics_BltPattern ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register CONST PLANEPTR mask __asm("a0"),
                                                        register LONG xMin __asm("d0"),
                                                        register LONG yMin __asm("d1"),
                                                        register LONG xMax __asm("d2"),
                                                        register LONG yMax __asm("d3"),
                                                        register ULONG maskBPR __asm("d4"))
{
    /*
     * The rectangle (or the pixels of it selected by the mask, whose bit 0
     * of each row is xMin) is filled using the area fill rules: FgPen/BgPen,
     * the area pattern (anchored to the RastPort), DrawMode and Mask - the
     * same rendering as RectFill(), without its AREAOUTLINE frame.
     */
    WORD x0 = (WORD)xMin, y0 = (WORD)yMin, x1 = (WORD)xMax, y1 = (WORD)yMax;
    WORD bpr = (WORD)maskBPR;
    BYTE pen;
    UBYTE dm;
    BOOL pattern;
    WORD y;

    DPRINTF (LOG_DEBUG, "_graphics: BltPattern() rp=0x%08lx, mask=0x%08lx, rect=(%d,%d)-(%d,%d), bpr=%d\n",
             (ULONG)rp, (ULONG)mask, x0, y0, x1, y1, bpr);

    if (!rp || !rp->BitMap || x0 > x1 || y0 > y1)
        return;

    pen = rp->FgPen;
    dm = rp->DrawMode;
    pattern = rp->AreaPtrn != NULL;
    if (!pattern && !gfx_solid_pen(rp, &pen, &dm))
        return;

    if (!mask)
    {
        gfx_fill_rect(rp, x0, y0, x1, y1, pen, dm, pattern);
        return;
    }

    for (y = y0; y <= y1; y++)
    {
        const UBYTE *row = (const UBYTE *)mask + (LONG)(y - y0) * bpr;
        WORD x = 0, w = (WORD)(x1 - x0 + 1);

        while (x < w)
        {
            WORD xs;
            if (!(row[x >> 3] & (0x80 >> (x & 7))))
            {
                x++;
                continue;
            }
            xs = x;
            while (x < w && (row[x >> 3] & (0x80 >> (x & 7))))
                x++;
            gfx_fill_rect(rp, (WORD)(x0 + xs), y, (WORD)(x0 + x - 1), y, pen, dm, pattern);
        }
    }
}

static GFX_ENTRY ULONG _graphics_ReadPixel ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register WORD x __asm("d0"),
                                                        register WORD y __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_graphics: ReadPixel() rp=0x%08lx, x=%d, y=%d\n", (ULONG)rp, (int)x, (int)y);

    if (!rp || !rp->BitMap)
        return (ULONG)-1;  /* Error */

    struct BitMap *bm = rp->BitMap;
    WORD absX = x;
    WORD absY = y;

    /* If RastPort has a Layer, translate coordinates and check ClipRects */
    if (rp->Layer)
    {
        struct Layer *layer = rp->Layer;
        struct ClipRect *cr;
        absX = x + LAYER_ORIGIN_X(layer);
        absY = y + LAYER_ORIGIN_Y(layer);

        /* Check ClipRects for SMART_REFRESH backing store reads */
        for (cr = layer->ClipRect; cr != NULL; cr = cr->Next)
        {
            if (absX >= cr->bounds.MinX && absX <= cr->bounds.MaxX &&
                absY >= cr->bounds.MinY && absY <= cr->bounds.MaxY)
            {
                if (cr->obscured && cr->BitMap)
                {
                    /* SMART_REFRESH: read from backing store */
                    WORD relX = absX - cr->bounds.MinX;
                    WORD relY = absY - cr->bounds.MinY;
                    ULONG off = (ULONG)relY * cr->BitMap->BytesPerRow + (relX >> 3);
                    if (lxa_rtg_is(cr->BitMap))
                        return graphics_rtg_render(RTG_R_READPIXEL, cr->BitMap, relX, relY, 1, 1,
                                                   0, 0, 0, NULL, 0, 0, 0);
                    UBYTE mask = 0x80 >> (relX & 7);
                    ULONG color = 0;
                    UBYTE p;

                    for (p = 0; p < cr->BitMap->Depth; p++)
                    {
                        if (cr->BitMap->Planes[p] && (cr->BitMap->Planes[p][off] & mask))
                            color |= (1 << p);
                    }
                    return color;
                }
                else if (!cr->obscured)
                {
                    /* Visible CR: read from screen bitmap below */
                    break;
                }
                /* obscured without backing store (SIMPLE_REFRESH): the
                 * pixel cannot be read (AmigaOS returns -1) */
                return (ULONG)-1;
            }
        }

        /* Outside every ClipRect of the layer: AmigaOS returns -1 */
        if (!cr)
            return (ULONG)-1;
    }

    /* Bounds check */
    if (absX < 0 || absY < 0 || absX >= (gfx_bm_width(bm)) || absY >= bm->Rows)
        return (ULONG)-1;
    if (lxa_rtg_is(bm))
        return graphics_rtg_render(RTG_R_READPIXEL, bm, absX, absY, 1, 1, 0, 0, 0, NULL, 0, 0, 0);

    ULONG byteOffset = (ULONG)absY * bm->BytesPerRow + (absX >> 3);
    UBYTE bitMask = 0x80 >> (absX & 7);
    ULONG color = 0;

    /* Read bits from each plane */
    for (UBYTE plane = 0; plane < bm->Depth; plane++)
    {
        if (bm->Planes[plane] && (bm->Planes[plane][byteOffset] & bitMask))
        {
            color |= (1 << plane);
        }
    }

    return color;
}

static GFX_ENTRY LONG _graphics_WritePixel ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register WORD x __asm("d0"),
                                                        register WORD y __asm("d1"))
{
    struct BitMap *bm;
    BYTE pen;
    UBYTE drawmode;
    WORD absX, absY;

    if (!rp || !rp->BitMap)
        return -1;  /* Error */

    bm = rp->BitMap;

    /* JAM1|INVERSVID (and COMPLEMENT|INVERSVID) draw nothing */
    if (!gfx_solid_pen(rp, &pen, &drawmode))
        return 0;

    /* If RastPort has a Layer, use ClipRect-aware drawing */
    if (rp->Layer)
    {
        struct Layer *layer = rp->Layer;
        struct ClipRect *cr;

        /* Convert to absolute screen coordinates */
        absX = x + LAYER_ORIGIN_X(layer);
        absY = y + LAYER_ORIGIN_Y(layer);

        /* Bounds check against bitmap */
        if (absX < 0 || absY < 0 || absX >= (gfx_bm_width(bm)) || absY >= bm->Rows)
            return -1;

        /* Check each ClipRect to see if the pixel is visible */
        for (cr = layer->ClipRect; cr != NULL; cr = cr->Next)
        {
            /* Skip obscured ClipRects without backing store (SIMPLE_REFRESH) */
            if (cr->obscured && !cr->BitMap)
                continue;

            /* Check if pixel falls within this ClipRect */
            if (absX >= cr->bounds.MinX && absX <= cr->bounds.MaxX &&
                absY >= cr->bounds.MinY && absY <= cr->bounds.MaxY)
            {
                if (cr->obscured && cr->BitMap)
                {
                    /* SMART_REFRESH: write to backing store bitmap */
                    SetPixelDirect(cr->BitMap,
                                   (WORD)(absX - cr->bounds.MinX),
                                   (WORD)(absY - cr->bounds.MinY),
                                   pen, drawmode, rp->Mask);
                }
                else
                {
                    /* Visible: draw directly on screen */
                    SetPixelDirect(bm, absX, absY, pen, drawmode, rp->Mask);
                }
                return 0;  /* Success */
            }
        }

        /* Pixel not in any visible ClipRect - don't draw */
        return -1;
    }

    /* No layer - simple drawing with just bitmap bounds check */
    if (x < 0 || y < 0 || x >= (gfx_bm_width(bm)) || y >= bm->Rows)
        return -1;

    SetPixelDirect(bm, x, y, pen, drawmode, rp->Mask);
    return 0;  /* Success */
}

/* Flood fill helper structures and functions */
struct FloodFillInfo
{
    struct GfxBase *gfxbase;
    struct RastPort *rp;
    BYTE *rasptr;        /* TmpRas buffer (PLANEPTR) */
    ULONG bpr;           /* Bytes per row in tmpras */
    ULONG fillpen;       /* Pen to compare against */
    ULONG orig_apen;     /* Original APen */
    UWORD rp_width;
    UWORD rp_height;
    BOOL overflow;       /* the span stack ran full */
    BOOL (*is_fillable)(struct FloodFillInfo *, LONG, LONG);
};

#define FLOOD_STACK_SIZE 100

struct FloodStack
{
    ULONG current;
    struct {
        LONG x, y;
    } items[FLOOD_STACK_SIZE];
};

static void SetTmpRasPixel(BYTE *rasptr, LONG x, LONG y, ULONG bpr, BOOL state)
{
    ULONG idx = COORD_TO_BYTEIDX(x, y, bpr);
    UBYTE mask = XCOORD_TO_MASK(x);
    
    if (state)
        rasptr[idx] |= mask;
    else
        rasptr[idx] &= ~mask;
}

static BOOL GetTmpRasPixel(BYTE *rasptr, LONG x, LONG y, ULONG bpr)
{
    ULONG idx = COORD_TO_BYTEIDX(x, y, bpr);
    UBYTE mask = XCOORD_TO_MASK(x);
    return ((rasptr[idx] & mask) != 0);
}

static BOOL FloodIsFillable_Outline(struct FloodFillInfo *fi, LONG x, LONG y)
{
    /* mode 0: fill until we hit a pixel with the outline pen color */
    if (x < 0 || y < 0 || x >= fi->rp_width || y >= fi->rp_height)
        return FALSE;
    
    if (GetTmpRasPixel(fi->rasptr, x, y, fi->bpr))
        return FALSE;  /* Already checked */
    
    return (fi->fillpen != _graphics_ReadPixel(fi->gfxbase, fi->rp, x, y));
}

static BOOL FloodIsFillable_Color(struct FloodFillInfo *fi, LONG x, LONG y)
{
    /* mode 1: fill while pixels have same color as starting pixel */
    if (x < 0 || y < 0 || x >= fi->rp_width || y >= fi->rp_height)
        return FALSE;
    
    if (GetTmpRasPixel(fi->rasptr, x, y, fi->bpr))
        return FALSE;  /* Already checked */
    
    return (fi->fillpen == _graphics_ReadPixel(fi->gfxbase, fi->rp, x, y));
}

static void FloodPutPixel(struct FloodFillInfo *fi, LONG x, LONG y)
{
    /* Only the TmpRas mask is built here; it is drawn afterwards */
    SetTmpRasPixel(fi->rasptr, x, y, fi->bpr, TRUE);
}

/*
 * Finish a flood whose span stack ran full: grow the mask row by row
 * (horizontally, and from marked pixels above/below) until it is stable.
 * Slower than the span fill, but needs no memory.
 */
static void FloodComplete(struct FloodFillInfo *fi)
{
    BOOL changed = TRUE;

    while (changed)
    {
        WORD pass;
        changed = FALSE;
        for (pass = 0; pass < 2; pass++)
        {
            LONG y;
            for (y = 0; y < fi->rp_height; y++)
            {
                LONG yy = pass ? fi->rp_height - 1 - y : y;
                LONG x;
                for (x = 0; x < fi->rp_width; x++)
                {
                    BOOL seed;
                    if (GetTmpRasPixel(fi->rasptr, x, yy, fi->bpr))
                        continue;
                    seed = (x > 0 && GetTmpRasPixel(fi->rasptr, x - 1, yy, fi->bpr)) ||
                           (x + 1 < fi->rp_width && GetTmpRasPixel(fi->rasptr, x + 1, yy, fi->bpr)) ||
                           (yy > 0 && GetTmpRasPixel(fi->rasptr, x, yy - 1, fi->bpr)) ||
                           (yy + 1 < fi->rp_height && GetTmpRasPixel(fi->rasptr, x, yy + 1, fi->bpr));
                    if (seed && fi->is_fillable(fi, x, yy))
                    {
                        FloodPutPixel(fi, x, yy);
                        changed = TRUE;
                        /* run to the right in the same row */
                        while (x + 1 < fi->rp_width && fi->is_fillable(fi, x + 1, yy))
                            FloodPutPixel(fi, ++x, yy);
                    }
                }
            }
        }
    }
}

static void FloodInitStack(struct FloodStack *s)
{
    s->current = 0;
}

static BOOL FloodPush(struct FloodStack *s, LONG x, LONG y)
{
    if (s->current >= FLOOD_STACK_SIZE)
        return FALSE;
    
    s->items[s->current].x = x;
    s->items[s->current].y = y;
    s->current++;
    return TRUE;
}

static BOOL FloodPop(struct FloodStack *s, LONG *x, LONG *y)
{
    if (s->current == 0)
        return FALSE;
    
    s->current--;
    *x = s->items[s->current].x;
    *y = s->items[s->current].y;
    return TRUE;
}

static BOOL FloodFillScanline(struct FloodFillInfo *fi, LONG start_x, LONG start_y)
{
    LONG x;
    LONG rightmost_above, rightmost_below;
    LONG leftmost_above, leftmost_below;
    struct FloodStack stack;
    
    FloodInitStack(&stack);

    /* If the initial seed pixel is not fillable, the flood is a no-op.
     * For mode 0 (outline): seed on outline pen → stop immediately.
     * For mode 1 (color): seed on a different color → stop immediately.
     */
    if (!fi->is_fillable(fi, start_x, start_y))
        return TRUE;

    for (;;)
    {
        /* Scan right */
        rightmost_above = start_x;
        rightmost_below = start_x;
        
        for (x = start_x + 1; ; x++)
        {
            if (fi->is_fillable(fi, x, start_y))
            {
                FloodPutPixel(fi, x, start_y);
                
                /* Check above */
                if (x > rightmost_above)
                {
                    if (fi->is_fillable(fi, x, start_y - 1))
                    {
                        /* Find rightmost fillable pixel above */
                        for (rightmost_above = x; ; rightmost_above++)
                        {
                            if (!fi->is_fillable(fi, rightmost_above + 1, start_y - 1))
                                break;
                        }
                        
                        if (!FloodPush(&stack, rightmost_above, start_y - 1))
                            fi->overflow = TRUE;  /* finished by flood_complete() */
                    }
                }
                
                /* Check below */
                if (x > rightmost_below)
                {
                    if (fi->is_fillable(fi, x, start_y + 1))
                    {
                        /* Find rightmost fillable pixel below */
                        for (rightmost_below = x; ; rightmost_below++)
                        {
                            if (!fi->is_fillable(fi, rightmost_below + 1, start_y + 1))
                                break;
                        }
                        
                        if (!FloodPush(&stack, rightmost_below, start_y + 1))
                            fi->overflow = TRUE;  /* finished by flood_complete() */
                    }
                }
            }
            else
                break;
        }
        
        /* Scan left */
        leftmost_above = start_x + 1;
        leftmost_below = start_x + 1;
        
        for (x = start_x; ; x--)
        {
            if (fi->is_fillable(fi, x, start_y))
            {
                FloodPutPixel(fi, x, start_y);
                
                /* Check above */
                if (x <= leftmost_above)
                {
                    if (fi->is_fillable(fi, x, start_y - 1))
                    {
                        /* Find leftmost fillable pixel above */
                        for (leftmost_above = x; ; leftmost_above--)
                        {
                            if (!fi->is_fillable(fi, leftmost_above - 1, start_y - 1))
                                break;
                        }
                        
                        if (!FloodPush(&stack, leftmost_above, start_y - 1))
                            fi->overflow = TRUE;  /* finished by flood_complete() */
                    }
                }
                
                /* Check below */
                if (x < leftmost_below)
                {
                    if (fi->is_fillable(fi, x, start_y + 1))
                    {
                        /* Find leftmost fillable pixel below */
                        for (leftmost_below = x; ; leftmost_below--)
                        {
                            if (!fi->is_fillable(fi, leftmost_below - 1, start_y + 1))
                                break;
                        }
                        
                        if (!FloodPush(&stack, leftmost_below, start_y + 1))
                            fi->overflow = TRUE;  /* finished by flood_complete() */
                    }
                }
            }
            else
                break;
        }
        
        /* Pop next scanline from stack */
        if (!FloodPop(&stack, &start_x, &start_y))
            break;  /* Done */
    }
    
    return TRUE;
}

static GFX_ENTRY BOOL _graphics_Flood ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register ULONG mode __asm("d2"),
                                                        register LONG x __asm("d0"),
                                                        register LONG y __asm("d1"))
{
    /* Sign-extend coordinates — GCC m68k stubs may use move.w */
    LONG _x = (LONG)(WORD)x;
    LONG _y = (LONG)(WORD)y;
    ULONG _mode = mode;
    struct TmpRas *tmpras;
    struct FloodFillInfo fi;
    ULONG bpr, needed_size;
    BOOL success;
    
    DPRINTF (LOG_DEBUG, "_graphics: Flood() rp=0x%08lx, mode=%lu, x=%ld, y=%ld\n", 
             (ULONG)rp, _mode, _x, _y);
    
    if (!rp)
        return FALSE;
    
    /* Require TmpRas for flood fill */
    tmpras = rp->TmpRas;
    if (!tmpras || !tmpras->RasPtr)
    {
        DPRINTF(LOG_ERROR, "_graphics: Flood() requires TmpRas\n");
        return FALSE;
    }
    
    /* Get rastport dimensions */
    if (rp->Layer)
    {
        fi.rp_width = rp->Layer->Width;
        fi.rp_height = rp->Layer->Height;
    }
    else if (rp->BitMap)
    {
        fi.rp_width = gfx_bm_width(rp->BitMap);
        fi.rp_height = rp->BitMap->Rows;
    }
    else
    {
        DPRINTF(LOG_ERROR, "_graphics: Flood() no bitmap\n");
        return FALSE;
    }
    
    /* Check coordinates */
    if (_x < 0 || _y < 0 || _x >= fi.rp_width || _y >= fi.rp_height)
    {
        DPRINTF(LOG_DEBUG, "_graphics: Flood() coordinates out of bounds\n");
        return FALSE;
    }
    
    /* Calculate tmpras requirements */
    bpr = WIDTH_TO_BYTES(fi.rp_width);
    needed_size = bpr * fi.rp_height;
    
    if (tmpras->Size < needed_size)
    {
        DPRINTF(LOG_ERROR, "_graphics: Flood() tmpras too small (%lu < %lu)\n", 
                tmpras->Size, needed_size);
        return FALSE;
    }
    
    /* Clear tmpras */
    lxa_memset(tmpras->RasPtr, 0, needed_size);
    
    /* Setup fill info */
    fi.gfxbase = GfxBase;
    fi.rp = rp;
    fi.rasptr = tmpras->RasPtr;
    fi.bpr = bpr;
    fi.orig_apen = _graphics_GetAPen(GfxBase, rp);
    
    if (_mode == 0)
    {
        /* Outline mode: fill until we hit outline pen */
        fi.fillpen = _graphics_GetOutlinePen(GfxBase, rp);
        fi.is_fillable = FloodIsFillable_Outline;
    }
    else
    {
        /* Color mode: fill while same color */
        fi.fillpen = _graphics_ReadPixel(GfxBase, rp, _x, _y);
        fi.is_fillable = FloodIsFillable_Color;
    }
    
    /* Build the mask in the TmpRas, then draw it like an area fill: with
     * FgPen/BgPen, the area pattern (anchored to the RastPort) and the draw
     * mode (observed on AmigaOS 3.1) */
    fi.overflow = FALSE;
    success = FloodFillScanline(&fi, _x, _y);
    if (fi.overflow)
        FloodComplete(&fi);
    success = TRUE;
    {
        BYTE  pen = rp->FgPen;
        UBYTE dm = rp->DrawMode;
        BOOL  pattern = rp->AreaPtrn != NULL;
        LONG  yy;

        if (pattern || gfx_solid_pen(rp, &pen, &dm))
        {
            for (yy = 0; yy < fi.rp_height; yy++)
            {
                LONG xx = 0;
                while (xx < fi.rp_width)
                {
                    LONG xs;
                    if (!GetTmpRasPixel(fi.rasptr, xx, yy, fi.bpr))
                    {
                        xx++;
                        continue;
                    }
                    xs = xx;
                    while (xx < fi.rp_width && GetTmpRasPixel(fi.rasptr, xx, yy, fi.bpr))
                        xx++;
                    gfx_fill_rect(rp, (WORD)xs, (WORD)yy, (WORD)(xx - 1), (WORD)yy, pen, dm, pattern);
                }
            }
        }
    }
    
    DPRINTF(LOG_DEBUG, "_graphics: Flood() completed %s\n", success ? "successfully" : "with errors");
    
    return success;
}

static GFX_ENTRY VOID _graphics_PolyDraw ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register LONG count __asm("d0"),
                                                        register CONST WORD * polyTable __asm("a0"))
{
    UWORD i;
    UWORD cnt;
    WORD x, y;

    count = (LONG)(WORD)count;  /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_graphics: PolyDraw() rp=0x%08lx, count=%ld\n", (ULONG)rp, count);

    if (!rp || !polyTable)
        return;

    /* Only use low 16 bits of count (official ROM behavior) */
    cnt = (UWORD)count;

    for (i = 0; i < cnt; i++)
    {
        x = *polyTable++;
        y = *polyTable++;
        _graphics_Draw(GfxBase, rp, x, y);
    }
}

static VOID _graphics_SetAPen ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register UBYTE pen __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_graphics: SetAPen() rp=0x%08lx, pen=%u\n", (ULONG)rp, (unsigned)pen);

    if (rp)
    {
        rp->FgPen = (BYTE)pen;
        gfx_reset_line(rp);
    }
}

static VOID _graphics_SetBPen ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register UBYTE pen __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_graphics: SetBPen() rp=0x%08lx, pen=%u\n", (ULONG)rp, (unsigned)pen);

    if (rp)
    {
        rp->BgPen = (BYTE)pen;
        gfx_reset_line(rp);
    }
}

static VOID _graphics_SetDrMd ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register UBYTE drawMode __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_graphics: SetDrMd() rp=0x%08lx, drawMode=%u\n", (ULONG)rp, (unsigned)drawMode);

    if (rp)
    {
        rp->DrawMode = (BYTE)drawMode;
        gfx_reset_line(rp);
    }
}

static VOID _graphics_InitView ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct View * view __asm("a1"))
{
    /* graphics.doc InitView(): no ViewPorts or copper lists, default
     * display window offsets.
     */
    DPRINTF (LOG_DEBUG, "_graphics: InitView(view=%p)\n", view);
    
    if (!view)
        return;
    
    view->ViewPort = NULL;
    view->LOFCprList = NULL;
    view->SHFCprList = NULL;
    /* standard display window start (AmigaOS 3.1, reference machine) */
    view->DyOffset = 0x2C;
    view->DxOffset = 0x81;
    view->Modes = 0;
}

/* Gives a block of a user copper list a buffer for n instructions; without memory it has none */
static BOOL graphics_set_copins(struct CopList *cop_list, LONG n)
{
    if (cop_list->CopIns)
        FreeMem(cop_list->CopIns, (ULONG)cop_list->MaxCount * sizeof(struct CopIns));
    cop_list->CopIns = n > 0 ? AllocMem((ULONG)n * sizeof(struct CopIns), MEMF_PUBLIC | MEMF_CLEAR) : NULL;
    cop_list->MaxCount = cop_list->CopIns ? (WORD)n : 0;
    return cop_list->CopIns != NULL;
}

static struct CopList *graphics_new_coplist(LONG n)
{
    struct CopList *cop_list = AllocMem(sizeof(struct CopList), MEMF_PUBLIC | MEMF_CLEAR);

    if (cop_list && !graphics_set_copins(cop_list, n))
    {
        FreeMem(cop_list, sizeof(struct CopList));
        cop_list = NULL;
    }
    return cop_list;
}

static VOID _graphics_CBump ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct UCopList * copList __asm("a1"))
{
    struct CopList *current;
    struct CopList *next;

    (void)GfxBase;

    DPRINTF (LOG_DEBUG, "_graphics: CBump() copList=0x%08lx\n", (ULONG)copList);

    if (!copList || !copList->CopList)
        return;

    current = copList->CopList;
    if (!current->CopPtr)
        return;
    current->Count++;

    if (current->Count == current->MaxCount)
    {
        next = current->Next;
        if (!next)
        {
            /* AmigaOS 3.1 continues in blocks of 16 instructions (reference) */
            next = graphics_new_coplist(16);
            if (!next)
            {
                /* the next instruction takes this one's place; 3.1 writes it
                 * behind the end of the block */
                current->Count--;
                return;
            }
            current->Next = next;
        }
        /* one that is there from before UCopperListInit() begins anew */
        next->Count = 0;
        next->CopPtr = next->CopIns;

        next->CopPtr->OpCode = current->CopPtr->OpCode;
        next->CopPtr->u3.nxtlist = current->CopPtr->u3.nxtlist;

        current->CopPtr->OpCode = CPRNXTBUF;
        current->CopPtr->u3.nxtlist = next;

        next->CopPtr++;
        next->Count++;
        copList->CopList = next;
    }
    else
    {
        current->CopPtr++;
    }
}

static LONG _graphics_CMove ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct UCopList * copList __asm("a1"),
                                                        register APTR destination __asm("d0"),
                                                        register LONG data __asm("d1"))
{
    struct CopList *current;
    struct CopIns *cop_ins;

    (void)GfxBase;

    data = (LONG)(WORD)data;    /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_graphics: CMove() copList=0x%08lx destination=0x%08lx data=%ld\n",
             (ULONG)copList, (ULONG)destination, data);

    if (!copList || !copList->CopList)
        return FALSE;

    /* AmigaOS 3.1 writes at CopPtr without checking Count: CBump() is
     * what keeps a block from overflowing (reference) */
    current = copList->CopList;
    if (!current->CopPtr)
        return FALSE;

    cop_ins = current->CopPtr;
    cop_ins->OpCode = COPPER_MOVE;
    cop_ins->u3.u4.u1.DestAddr = (WORD)(ULONG)destination;
    cop_ins->u3.u4.u2.DestData = (WORD)data;

    return TRUE;
}

static VOID _graphics_CWait ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct UCopList * copList __asm("a1"),
                                                        register LONG v __asm("d0"),
                                                        register LONG h __asm("d1"))
{
    struct CopList *current;
    struct CopIns *cop_ins;

    (void)GfxBase;

    v = (LONG)(WORD)v;      /* sign-extend: GCC m68k move.w workaround */
    h = (LONG)(WORD)h;

    DPRINTF (LOG_DEBUG, "_graphics: CWait() copList=0x%08lx v=%ld h=%ld\n",
             (ULONG)copList, v, h);

    if (!copList || !copList->CopList)
        return;

    /* no Count check, as CMove() (AmigaOS 3.1, reference) */
    current = copList->CopList;
    if (!current->CopPtr)
        return;

    cop_ins = current->CopPtr;
    cop_ins->OpCode = COPPER_WAIT;
    cop_ins->u3.u4.u1.VWaitPos = (WORD)v;
    cop_ins->u3.u4.u2.HWaitPos = (WORD)h;
}

static LONG _graphics_VBeamPos ( register struct GfxBase * GfxBase __asm("a6"))
{
    /* Return vertical beam position.
     * In emulation, we return a cycling value that simulates beam position.
     * Most applications use this for timing/sync purposes.
     */
    static LONG beam_pos = 0;
    
    /* Simulate a PAL display: 312 lines total */
    beam_pos = (beam_pos + 1) % 312;
    
    DPRINTF (LOG_DEBUG, "_graphics: VBeamPos() returning %ld\n", beam_pos);
    return beam_pos;
}

static VOID _graphics_InitBitMap ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct BitMap * bitMap __asm("a0"),
                                                        register BYTE depth __asm("d0"),
                                                        register WORD width __asm("d1"),
                                                        register WORD height __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_graphics: InitBitMap() bm=0x%08lx, depth=%d, width=%d, height=%d\n",
             (ULONG)bitMap, (int)depth, (int)width, (int)height);

    if (!bitMap)
        return;

    /* rows are whole 16-bit words (graphics.doc InitBitMap()) */
    UWORD bytesPerRow = (UWORD)((((UWORD)width + 15) / 16) * 2);

    bitMap->BytesPerRow = bytesPerRow;
    bitMap->Rows = (UWORD)height;
    bitMap->Flags = 0;             /* AmigaOS 3.1 clears Flags (verified on the reference) */
    bitMap->Depth = (UBYTE)depth;
    bitMap->pad = 0;

    /* Planes[] stay as they are: the caller sets them up (AmigaOS 3.1,
     * tests/graphics/init_bitmap). */
}

static struct BitMap * _graphics_AllocBitMap ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register ULONG sizex __asm("d0"),
                                                        register ULONG sizey __asm("d1"),
                                                        register ULONG depth __asm("d2"),
                                                        register ULONG flags __asm("d3"),
                                                        register const struct BitMap * friend_bitmap __asm("a0"));
static VOID _graphics_FreeBitMap ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct BitMap * bm __asm("a0"));

static struct Region * _graphics_NewRegion ( register struct GfxBase * GfxBase __asm("a6"));
static VOID _graphics_DisposeRegion ( register struct GfxBase * GfxBase __asm("a6"),
                                      register struct Region * region __asm("a0"));
static BOOL _graphics_OrRectRegion ( register struct GfxBase * GfxBase __asm("a6"),
                                     register struct Region * region __asm("a0"),
                                     register CONST struct Rectangle * rectangle __asm("a1"));
static BOOL _graphics_ClearRectRegion ( register struct GfxBase * GfxBase __asm("a6"),
                                        register struct Region * region __asm("a0"),
                                        register CONST struct Rectangle * rectangle __asm("a1"));

/*
 * The area on the layer's bitmap, clipped to the layer.  Scrolling takes its
 * coordinates from the layer's corner whatever ScrollLayer() did (AmigaOS 3.1,
 * probe layers/scrolldamage); only filling the vacated strips goes by the
 * scrolled origin, like all drawing.
 */
static BOOL gfx_scroll_area(const struct Layer *l, LONG xMin, LONG yMin, LONG xMax, LONG yMax,
                            struct Rectangle *a)
{
    return ClipIntersectRects((WORD)(xMin + l->bounds.MinX), (WORD)(yMin + l->bounds.MinY),
                              (WORD)(xMax + l->bounds.MinX), (WORD)(yMax + l->bounds.MinY),
                              l->bounds.MinX, l->bounds.MinY, l->bounds.MaxX, l->bounds.MaxY,
                              &a->MinX, &a->MinY, &a->MaxX, &a->MaxY);
}

/*
 * Move the contents of a rectangle of a layered RastPort by (-dx,-dy) through the layer's ClipRects: visible parts on
 * the screen and SMART_REFRESH backing store both scroll (AmigaOS 3.1).
 * Where the contents would come from a part that has none (obscured in a
 * SIMPLE_REFRESH layer, outside the clip region), nothing is drawn.
 * The vacated strips are left to the caller.
 */
static void gfx_scroll_layer(struct GfxBase *GfxBase, struct RastPort *rp, LONG dx, LONG dy,
                             LONG xMin, LONG yMin, LONG xMax, LONG yMax)
{
    struct Layer *l = rp->Layer;
    struct Rectangle a;
    struct BitMap *img;
    struct ClipRect *cr, *from;

    if (!gfx_scroll_area(l, xMin, yMin, xMax, yMax, &a))
        return;
    img = _graphics_AllocBitMap(GfxBase, a.MaxX - a.MinX + 1, a.MaxY - a.MinY + 1, rp->BitMap->Depth, 0,
                                lxa_rtg_is(rp->BitMap) ? rp->BitMap : NULL);
    if (!img)
        return;

    for (cr = l->ClipRect; cr; cr = cr->Next)
    {
        struct Rectangle is;
        if (!ClipIntersectRects(a.MinX, a.MinY, a.MaxX, a.MaxY, cr->bounds.MinX, cr->bounds.MinY,
                                cr->bounds.MaxX, cr->bounds.MaxY, &is.MinX, &is.MinY, &is.MaxX, &is.MaxY))
            continue;
        if (!cr->obscured)
            _graphics_BltBitMap(GfxBase, rp->BitMap, is.MinX, is.MinY, img, is.MinX - a.MinX, is.MinY - a.MinY,
                                is.MaxX - is.MinX + 1, is.MaxY - is.MinY + 1, 0xC0, 0xFF, NULL);
        else if (cr->BitMap)
            _graphics_BltBitMap(GfxBase, cr->BitMap, is.MinX - cr->bounds.MinX, is.MinY - cr->bounds.MinY,
                                img, is.MinX - a.MinX, is.MinY - a.MinY,
                                is.MaxX - is.MinX + 1, is.MaxY - is.MinY + 1, 0xC0, 0xFF, NULL);
    }

    for (from = l->ClipRect; from; from = from->Next)
    {
        struct Rectangle to;

        if (from->obscured && !from->BitMap)
            continue;
        /* where this part of the area goes, as far as that is in the area */
        if (!ClipIntersectRects(a.MinX, a.MinY, a.MaxX, a.MaxY, from->bounds.MinX, from->bounds.MinY,
                                from->bounds.MaxX, from->bounds.MaxY, &to.MinX, &to.MinY, &to.MaxX, &to.MaxY) ||
            !ClipIntersectRects((WORD)(to.MinX - dx), (WORD)(to.MinY - dy), (WORD)(to.MaxX - dx), (WORD)(to.MaxY - dy),
                                a.MinX, a.MinY, a.MaxX, a.MaxY, &to.MinX, &to.MinY, &to.MaxX, &to.MaxY))
            continue;

        for (cr = l->ClipRect; cr; cr = cr->Next)
        {
            struct Rectangle is;
            WORD ox = 0, oy = 0;

            if (cr->obscured && !cr->BitMap)
                continue;
            if (!ClipIntersectRects(to.MinX, to.MinY, to.MaxX, to.MaxY, cr->bounds.MinX, cr->bounds.MinY,
                                    cr->bounds.MaxX, cr->bounds.MaxY, &is.MinX, &is.MinY, &is.MaxX, &is.MaxY))
                continue;
            if (cr->obscured)
            {
                ox = cr->bounds.MinX;
                oy = cr->bounds.MinY;
            }
            _graphics_BltBitMap(GfxBase, img, is.MinX + dx - a.MinX, is.MinY + dy - a.MinY,
                                cr->obscured ? cr->BitMap : rp->BitMap, is.MinX - ox, is.MinY - oy,
                                is.MaxX - is.MinX + 1, is.MaxY - is.MinY + 1, 0xC0, rp->Mask, NULL);
        }
    }
    _graphics_FreeBitMap(GfxBase, img);
}

/* add the visible parts of a rectangle (bitmap coordinates) to the damage */
static void gfx_damage_visible(struct GfxBase *GfxBase, struct Layer *l, const struct Rectangle *r)
{
    struct ClipRect *cr;

    for (cr = l->ClipRect; cr; cr = cr->Next)
    {
        struct Rectangle is;

        if (cr->obscured ||
            !ClipIntersectRects(r->MinX, r->MinY, r->MaxX, r->MaxY, cr->bounds.MinX, cr->bounds.MinY,
                                cr->bounds.MaxX, cr->bounds.MaxY, &is.MinX, &is.MinY, &is.MaxX, &is.MaxY))
            continue;
        is.MinX -= l->bounds.MinX;
        is.MaxX -= l->bounds.MinX;
        is.MinY -= l->bounds.MinY;
        is.MaxY -= l->bounds.MinY;
        _graphics_OrRectRegion(GfxBase, l->DamageList, &is);
        l->Flags |= LAYERREFRESH;
    }
}

/*
 * The damage of a SIMPLE_REFRESH layer whose contents scroll by (-dx,-dy), as
 * AmigaOS 3.1 keeps it (probe layers/scrolldamage): what is damaged inside the
 * area moves along, and what comes from a part without contents is damaged
 * too, both where they arrive in a visible part.  The old damage stays; so
 * does all of it between BeginUpdate() and EndUpdate().
 * To be called before the contents move, with the layer locked.
 */
static void gfx_scroll_damage(struct GfxBase *GfxBase, struct Layer *l, LONG dx, LONG dy,
                              LONG xMin, LONG yMin, LONG xMax, LONG yMax)
{
    struct Region *lost;
    struct RegionRectangle *rr;
    struct ClipRect *cr;
    struct Rectangle a, r;
    LONG w, h;

    if ((l->Flags & (LAYERSMART | LAYERSUPER | LAYERUPDATING)) || !l->DamageList)
        return;

    /* what lies left of or above the layer has no contents either */
    a.MinX = xMin + l->bounds.MinX;
    a.MinY = yMin + l->bounds.MinY;
    a.MaxX = xMax + l->bounds.MinX;
    a.MaxY = yMax + l->bounds.MinY;
    w = a.MaxX - a.MinX + 1;
    h = a.MaxY - a.MinY + 1;
    if (dx >= w || dx <= -w || dy >= h || dy <= -h)
    {
        /* nothing is left of the contents; 3.1 reports the line (or the
         * pixel) that a distance shorter by one would have moved */
        r = a;
        if (dx > 0)
            r.MaxX -= dx < w ? dx : w - 1;
        else
            r.MinX += -dx < w ? -dx : w - 1;
        if (dy > 0)
            r.MaxY -= dy < h ? dy : h - 1;
        else
            r.MinY += -dy < h ? -dy : h - 1;
        gfx_damage_visible(GfxBase, l, &r);
        return;
    }

    /* the usual case: all of it is visible and nothing damaged */
    if (!l->DamageList->RegionRectangle)
    {
        for (cr = l->ClipRect; cr; cr = cr->Next)
            if (!cr->obscured && cr->bounds.MinX <= a.MinX && cr->bounds.MinY <= a.MinY &&
                cr->bounds.MaxX >= a.MaxX && cr->bounds.MaxY >= a.MaxY)
                return;
    }

    lost = _graphics_NewRegion(GfxBase);
    if (!lost)
        return;
    _graphics_OrRectRegion(GfxBase, lost, &a);
    for (cr = l->ClipRect; cr; cr = cr->Next)
        if (!cr->obscured)
            _graphics_ClearRectRegion(GfxBase, lost, &cr->bounds);
    for (rr = l->DamageList->RegionRectangle; rr; rr = rr->Next)
    {
        WORD ox = l->bounds.MinX + l->DamageList->bounds.MinX;
        WORD oy = l->bounds.MinY + l->DamageList->bounds.MinY;

        if (ClipIntersectRects(rr->bounds.MinX + ox, rr->bounds.MinY + oy, rr->bounds.MaxX + ox, rr->bounds.MaxY + oy,
                               a.MinX, a.MinY, a.MaxX, a.MaxY, &r.MinX, &r.MinY, &r.MaxX, &r.MaxY))
            _graphics_OrRectRegion(GfxBase, lost, &r);
    }
    for (rr = lost->RegionRectangle; rr; rr = rr->Next)
    {
        WORD ox = lost->bounds.MinX - dx;
        WORD oy = lost->bounds.MinY - dy;

        if (ClipIntersectRects(rr->bounds.MinX + ox, rr->bounds.MinY + oy, rr->bounds.MaxX + ox, rr->bounds.MaxY + oy,
                               a.MinX, a.MinY, a.MaxX, a.MaxY, &r.MinX, &r.MinY, &r.MaxX, &r.MaxY))
            gfx_damage_visible(GfxBase, l, &r);
    }
    _graphics_DisposeRegion(GfxBase, lost);
}

/*
 * The time a RastPort blit costs a program on AmigaOS 3.1, beyond what
 * lxa's own code for it takes (probe graphics/rptime: per call about
 * 0.77 ms for ClipBlit(), 0.67 ms for BltBitMapRastPort(), 1.4 ms for
 * BltMaskBitMapRastPort(), 0.9 ms for ScrollRaster(), plus about 4 ns per
 * plane word as BltBitMap(); the copy runs on the host here).  Calls from
 * lxa's own ROM code (console, Intuition) are not charged.
 */
static void gfx_app_charge(ULONG base_us, LONG w, LONG h, struct RastPort *rp, APTR ret)
{
    ULONG words = 0;

    if ((ULONG)ret >= 0x00f80000 && (ULONG)ret < 0x01000000)
        return;
    w = (LONG)(WORD)w;
    h = (LONG)(WORD)h;
    if (w > 0 && h > 0)
        words = (ULONG)(((w + 15) >> 4) + 1) * (ULONG)h *
                (rp && rp->BitMap ? rp->BitMap->Depth : 1);
    emucall2(EMU_CALL_GFX_CHARGE, base_us, words);
}

/* what becomes free: the background pen (no outline, and the line state of
 * the RastPort is left alone), or for ScrollRasterBF() EraseRect() */
static void gfx_scroll_vacate(struct GfxBase *GfxBase, struct RastPort *rp, BOOL erase,
                              LONG xMin, LONG yMin, LONG xMax, LONG yMax)
{
    BYTE savedAPen = rp->FgPen;
    UWORD savedFlags = rp->Flags;

    /* they take WORDs */
    if (xMax > 32767)
        xMax = 32767;
    if (yMax > 32767)
        yMax = 32767;
    if (erase)
    {
        _graphics_EraseRect(GfxBase, rp, xMin, yMin, xMax, yMax);
        return;
    }
    rp->FgPen = rp->BgPen;
    rp->Flags &= ~AREAOUTLINE;
    _graphics_RectFill(GfxBase, rp, xMin, yMin, xMax, yMax);
    rp->FgPen = savedAPen;
    rp->Flags = savedFlags;
}

/*
 * ScrollRaster() and ScrollRasterBF(): dx > 0 moves the contents left, dy > 0
 * up.  A distance that is not smaller than the area empties it in a layer; a
 * RastPort without one is left untouched then (probe layers/scrolldamage).
 */
static void gfx_scroll_raster(struct GfxBase *GfxBase, struct RastPort *rp, LONG dx, LONG dy,
                              LONG xMin, LONG yMin, LONG xMax, LONG yMax, BOOL erase)
{
    struct Layer *l = rp->Layer;
    LONG width, height;
    BOOL all;

    if (l)
    {
        /* 3.1 clips the rectangle to the layer first, but only at the right
         * and at the bottom */
        ObtainSemaphore(&l->Lock);
        if (xMax > l->bounds.MaxX - l->bounds.MinX)
            xMax = l->bounds.MaxX - l->bounds.MinX;
        if (yMax > l->bounds.MaxY - l->bounds.MinY)
            yMax = l->bounds.MaxY - l->bounds.MinY;
    }
    else if (erase)
    {
        if (xMax >= (LONG)gfx_bm_width(rp->BitMap))
            xMax = (LONG)gfx_bm_width(rp->BitMap) - 1;
        if (yMax >= rp->BitMap->Rows)
            yMax = rp->BitMap->Rows - 1;
    }

    width = xMax - xMin + 1;
    height = yMax - yMin + 1;
    all = dx >= width || dx <= -width || dy >= height || dy <= -height;

    if (width > 0 && height > 0 && (dx || dy) && (l || !all))
    {
        if (l)
        {
            gfx_scroll_damage(GfxBase, l, dx, dy, xMin, yMin, xMax, yMax);
            if (!all)
                gfx_scroll_layer(GfxBase, rp, dx, dy, xMin, yMin, xMax, yMax);
        }
        else
        {
            _graphics_BltBitMap(GfxBase, rp->BitMap, dx > 0 ? xMin + dx : xMin, dy > 0 ? yMin + dy : yMin,
                                rp->BitMap, dx < 0 ? xMin - dx : xMin, dy < 0 ? yMin - dy : yMin,
                                width - (dx < 0 ? -dx : dx), height - (dy < 0 ? -dy : dy), 0xC0, rp->Mask, NULL);
        }

        /* the vacated strips; the distance counts from the unclipped corner,
         * and to the right and down it is not limited to the area */
        if (dx > 0)
            gfx_scroll_vacate(GfxBase, rp, erase, dx < width ? xMax - dx + 1 : xMin, yMin, xMax, yMax);
        else if (dx < 0)
            gfx_scroll_vacate(GfxBase, rp, erase, xMin, yMin, xMin - dx - 1, yMax);
        if (dy > 0)
            gfx_scroll_vacate(GfxBase, rp, erase, xMin, dy < height ? yMax - dy + 1 : yMin, xMax, yMax);
        else if (dy < 0)
            gfx_scroll_vacate(GfxBase, rp, erase, xMin, yMin, xMax, yMin - dy - 1);
    }

    if (l)
        ReleaseSemaphore(&l->Lock);
}

static VOID _graphics_ScrollRaster ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register LONG dx __asm("d0"),
                                                        register LONG dy __asm("d1"),
                                                        register LONG xMin __asm("d2"),
                                                        register LONG yMin __asm("d3"),
                                                        register LONG xMax __asm("d4"),
                                                        register LONG yMax __asm("d5"))
{
    gfx_app_charge(475, 0, 0, rp, __builtin_return_address(0));

    /* GCC m68k inline stubs may use move.w for d-register args, leaving
     * upper 16 bits with garbage.  Sign-extend from WORD to LONG. */
    dx   = (LONG)(WORD)dx;
    dy   = (LONG)(WORD)dy;
    xMin = (LONG)(WORD)xMin;
    yMin = (LONG)(WORD)yMin;
    xMax = (LONG)(WORD)xMax;
    yMax = (LONG)(WORD)yMax;
    
    DPRINTF (LOG_DEBUG, "_graphics: ScrollRaster() rp=0x%08lx dx=%ld dy=%ld rect=(%ld,%ld)-(%ld,%ld)\n",
             (ULONG)rp, dx, dy, xMin, yMin, xMax, yMax);
    
    if (!rp || !rp->BitMap) {
        DPRINTF(LOG_ERROR, "_graphics: ScrollRaster() NULL rp or bitmap\n");
        return;
    }

    gfx_scroll_raster(GfxBase, rp, dx, dy, xMin, yMin, xMax, yMax, FALSE);
}

static VOID _graphics_WaitBOVP ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ViewPort * vp __asm("a0"))
{
    (void)vp;

    /* There is no beam position to poll; the bottom of any viewport is
     * passed at the latest by the next vertical blank. */
    graphics_wait_vblank(GfxBase);
}

static WORD _graphics_GetSprite ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct SimpleSprite * sprite __asm("a0"),
                                                        register LONG num __asm("d0"))
{
    UBYTE search_mask;
    WORD result = -1;

    num = (LONG)(WORD)num;  /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_graphics: GetSprite() sprite=0x%08lx num=%ld\n",
             (ULONG)sprite, num);

    if (!sprite || !GfxBase)
        return -1;

    if (num > 7 || num < -1)
        num = -1;

    Disable();

    if (num == -1)
    {
        WORD count;

        search_mask = 0x01;
        for (count = 0; count < 8; count++)
        {
            if ((GfxBase->SpriteReserved & search_mask) == 0)
            {
                GfxBase->SpriteReserved |= search_mask;
                result = count;
                break;
            }
            search_mask <<= 1;
        }
    }
    else
    {
        search_mask = (UBYTE)(0x01 << num);
        if ((GfxBase->SpriteReserved & search_mask) == 0)
        {
            GfxBase->SpriteReserved |= search_mask;
            result = (WORD)num;
        }
    }

    Enable();

    sprite->num = (UWORD)result;
    return result;
}

static VOID _graphics_FreeSprite ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register LONG num __asm("d0"))
{
    num = (LONG)(WORD)num;  /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_graphics: FreeSprite() num=%ld\n", num);

    if (!GfxBase || num < 0 || num > 7)
        return;

    Disable();
    GfxBase->SpriteReserved &= (UBYTE)~(1U << num);
    Enable();
}

/*
 * Write the hardware SPRxPOS/SPRxCTL words of a SimpleSprite.  AmigaOS 3.1
 * (verified on the reference machine) places a sprite at display position
 * x + DxOffset + 0x81, y + DyOffset + 0x2C (lores, non-interlaced
 * ViewPort; a NULL ViewPort means no offset).
 */
static VOID graphics_sprite_write_posctl(struct ViewPort *vp, struct SimpleSprite *sprite)
{
    LONG hstart = sprite->x;
    LONG vstart = sprite->y;
    LONG vstop;

    if (vp)
    {
        hstart += vp->DxOffset;
        vstart += vp->DyOffset;
        if (vp->Modes & SUPERHIRES)
            hstart >>= 2;
        else if (vp->Modes & HIRES)
            hstart >>= 1;
        if (vp->Modes & LACE)
            vstart >>= 1;
    }
    hstart += 0x81;
    vstart += 0x2C;
    vstop = vstart + sprite->height;

    if (!sprite->posctldata)
        return;

    sprite->posctldata[0] = (UWORD)(((vstart & 0xFF) << 8) | ((hstart >> 1) & 0xFF));
    sprite->posctldata[1] = (UWORD)(((vstop & 0xFF) << 8) |
                                    ((vstart & 0x100) ? 0x04 : 0) |
                                    ((vstop & 0x100) ? 0x02 : 0) |
                                    (hstart & 1));
}

static VOID _graphics_ChangeSprite ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ViewPort * vp __asm("a0"),
                                                        register struct SimpleSprite * sprite __asm("a1"),
                                                        register UWORD * newData __asm("a2"))
{
    DPRINTF (LOG_DEBUG, "_graphics: ChangeSprite() vp=0x%08lx sprite=0x%08lx data=0x%08lx\n",
             (ULONG)vp, (ULONG)sprite, (ULONG)newData);

    if (!sprite)
        return;

    sprite->posctldata = newData;
    graphics_sprite_write_posctl(vp, sprite);

    (void)GfxBase;
}

static VOID _graphics_MoveSprite ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ViewPort * vp __asm("a0"),
                                                        register struct SimpleSprite * sprite __asm("a1"),
                                                        register LONG x __asm("d0"),
                                                        register LONG y __asm("d1"))
{
    /* GCC m68k inline stubs may use move.w for d-register args, leaving
     * upper 16 bits with garbage.  Sign-extend from WORD to LONG. */
    x = (LONG)(WORD)x;
    y = (LONG)(WORD)y;

    DPRINTF (LOG_DEBUG, "_graphics: MoveSprite() vp=0x%08lx sprite=0x%08lx x=%ld y=%ld\n",
             (ULONG)vp, (ULONG)sprite, x, y);

    if (!sprite)
        return;

    /* x/y are stored as given (ViewPort relative) */
    sprite->x = (UWORD)x;
    sprite->y = (UWORD)y;
    graphics_sprite_write_posctl(vp, sprite);

    (void)GfxBase;
}

/*
 * What draws in a layer waits while another task holds it (AmigaOS 3.1, probe
 * layers/drawlock): Intuition and layers.library hold the layers while they
 * arrange them, and what a program draws meanwhile must not be lost.
 * The layer pointer is the first field of a RastPort; Lock is at 72 of a Layer.
 */
_Static_assert(__builtin_offsetof(struct RastPort, Layer) == 0 && __builtin_offsetof(struct Layer, Lock) == 72,
               "GFX_LOCKED uses these offsets");

#define GFX_LOCKED(fn, rp)                                     \
    extern void _graphics_##fn##_Locked(void);                 \
    asm(".text\n\t.even\n"                                     \
        "__graphics_" #fn "_Locked:\n\t"                       \
        "cmp.w #0," rp "\n\t"                                  \
        "beq.s 1f\n\t"                                         \
        "move.l (" rp "),-(sp)\n\t"                            \
        "beq.s 2f\n\t"                                         \
        "movem.l a0/a6,-(sp)\n\t"                              \
        "move.l 8(sp),a0\n\t"                                  \
        "lea 72(a0),a0\n\t"                                    \
        "move.l 4.w,a6\n\t"                                    \
        "jsr -564(a6)\n\t"             /* ObtainSemaphore() */ \
        "movem.l (sp)+,a0/a6\n\t"                              \
        "jsr __graphics_" #fn "\n\t"                           \
        "move.l (sp)+,a0\n\t"                                  \
        "lea 72(a0),a0\n\t"                                    \
        "move.l a6,-(sp)\n\t"                                  \
        "move.l 4.w,a6\n\t"                                    \
        "jsr -570(a6)\n\t"             /* ReleaseSemaphore() */ \
        "move.l (sp)+,a6\n\t"                                  \
        "rts\n"                                                \
        "2:\taddq.l #4,sp\n"                                   \
        "1:\tjmp __graphics_" #fn "\n");

/*
 * Programs call these for every pixel, so they do not take a layer that is free
 * or their own: they only keep it from being taken meanwhile (Forbid()).
 */
#define GFX_BRIEF(fn)                                          \
    extern void _graphics_##fn##_Brief(void);                  \
    asm(".text\n\t.even\n"                                     \
        "__graphics_" #fn "_Brief:\n\t"                        \
        "cmp.w #0,a1\n\t"                                      \
        "beq.s 1f\n\t"                                         \
        "movem.l a0/a6,-(sp)\n\t"                              \
        "move.l (a1),a0\n\t"                                   \
        "cmp.w #0,a0\n\t"                                      \
        "beq.s 2f\n\t"                                         \
        "move.l 4.w,a6\n\t"                                    \
        "addq.b #1,295(a6)\n\t"                                \
        "tst.w 116(a0)\n\t"            /* ss_QueueCount */     \
        "bmi.s 3f\n\t"                                         \
        "move.l 112(a0),a0\n\t"        /* ss_Owner */          \
        "cmp.l 276(a6),a0\n\t"                                 \
        "beq.s 3f\n\t"                                         \
        "subq.b #1,295(a6)\n\t"                                \
        "movem.l (sp)+,a0/a6\n\t"                              \
        "bra __graphics_" #fn "_Locked\n"                      \
        "3:\tmovem.l (sp)+,a0/a6\n\t"                          \
        "jsr __graphics_" #fn "\n\t"                           \
        "move.l a6,-(sp)\n\t"                                  \
        "move.l 4.w,a6\n\t"                                    \
        "tst.w 292(a6)\n\t"            /* Permit() */          \
        "bmi.s 4f\n\t"                                         \
        "subq.b #1,295(a6)\n\t"                                \
        "bra.s 5f\n"                                           \
        "4:\tjsr -138(a6)\n"           /* keeps D0 */          \
        "5:\tmove.l (sp)+,a6\n\t"                              \
        "rts\n"                                                \
        "2:\tmovem.l (sp)+,a0/a6\n"                            \
        "1:\tjmp __graphics_" #fn "\n");

GFX_LOCKED(Text, "a1")
GFX_LOCKED(ClearEOL, "a1")
GFX_LOCKED(ClearScreen, "a1")
GFX_LOCKED(Draw, "a1")
GFX_LOCKED(AreaEnd, "a1")
GFX_LOCKED(SetRast, "a1")
GFX_LOCKED(RectFill, "a1")
GFX_LOCKED(BltPattern, "a1")
GFX_LOCKED(ReadPixel, "a1")
GFX_BRIEF(ReadPixel)
GFX_LOCKED(WritePixel, "a1")
GFX_BRIEF(WritePixel)
GFX_LOCKED(Flood, "a1")
GFX_LOCKED(PolyDraw, "a1")
GFX_LOCKED(BltTemplate, "a1")
GFX_LOCKED(DrawEllipse, "a1")
GFX_LOCKED(EraseRect, "a1")
GFX_LOCKED(ReadPixelLine8, "a0")
GFX_LOCKED(WritePixelLine8, "a0")
GFX_LOCKED(ReadPixelArray8, "a0")
GFX_LOCKED(WritePixelArray8, "a0")
GFX_LOCKED(WriteChunkyPixels, "a0")

/* the layer comes in A5, GCC's frame pointer; all registers are kept but D0
 * with the result of the attempt (AmigaOS 3.1, probe graphics/layerromregs) */
asm(".text\n\t.even\n"
    "__graphics_LockLayerRom:\n\t"
    "movem.l d0-d1/a0-a1/a6,-(sp)\n\t"
    "lea 72(a5),a0\n\t"
    "move.l 4.w,a6\n\t"
    "jsr -564(a6)\n\t"
    "movem.l (sp)+,d0-d1/a0-a1/a6\n\t"
    "rts\n"
    "__graphics_UnlockLayerRom:\n\t"
    "movem.l d0-d1/a0-a1/a6,-(sp)\n\t"
    "lea 72(a5),a0\n\t"
    "move.l 4.w,a6\n\t"
    "jsr -570(a6)\n\t"
    "movem.l (sp)+,d0-d1/a0-a1/a6\n\t"
    "rts\n"
    "__graphics_AttemptLockLayerRom:\n\t"
    "movem.l d1/a0-a1/a6,-(sp)\n\t"
    "lea 72(a5),a0\n\t"
    "move.l 4.w,a6\n\t"
    "jsr -576(a6)\n\t"
    "movem.l (sp)+,d1/a0-a1/a6\n\t"
    "rts\n");
extern void _graphics_LockLayerRom(void);
extern void _graphics_UnlockLayerRom(void);
extern void _graphics_AttemptLockLayerRom(void);

/*
 * SuperBitMap layers keep their obscured parts in backing store ClipRects
 * (as on AmigaOS 3.1); SyncSBitMap()/CopySBitMap() transfer the visible
 * parts and the backing store.
 */
static void gfx_sync_superbitmap(struct GfxBase *GfxBase, struct Layer *layer, BOOL to_super)
{
    struct ClipRect *cr;

    if (!layer || !layer->rp || !layer->rp->BitMap)
        return;
    if (!layer->SuperBitMap || ((layer->Flags & LAYERSUPER) == 0))
        return;

    ObtainSemaphore(&layer->Lock);
    for (cr = layer->ClipRect; cr; cr = cr->Next)
    {
        WORD width = cr->bounds.MaxX - cr->bounds.MinX + 1;
        WORD height = cr->bounds.MaxY - cr->bounds.MinY + 1;
        WORD sx = (WORD)(cr->bounds.MinX - layer->bounds.MinX + layer->Scroll_X);
        WORD sy = (WORD)(cr->bounds.MinY - layer->bounds.MinY + layer->Scroll_Y);
        struct BitMap *bm;
        WORD bx, by;

        if (width <= 0 || height <= 0)
            continue;
        if (!cr->obscured)
        {
            bm = layer->rp->BitMap;
            bx = cr->bounds.MinX;
            by = cr->bounds.MinY;
        }
        else if (cr->BitMap)
        {
            bm = cr->BitMap;
            bx = 0;
            by = 0;
        }
        else
            continue;

        if (to_super)
            _graphics_BltBitMap(GfxBase, bm, bx, by, layer->SuperBitMap, sx, sy, width, height, 0xC0, 0xFF, NULL);
        else
            _graphics_BltBitMap(GfxBase, layer->SuperBitMap, sx, sy, bm, bx, by, width, height, 0xC0, 0xFF, NULL);
    }
    ReleaseSemaphore(&layer->Lock);
}

static VOID _graphics_SyncSBitMap ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct Layer * layer __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_graphics: SyncSBitMap() layer=0x%08lx\n", (ULONG)layer);
    gfx_sync_superbitmap(GfxBase, layer, TRUE);
}

static VOID _graphics_CopySBitMap ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct Layer * layer __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_graphics: CopySBitMap() layer=0x%08lx\n", (ULONG)layer);
    gfx_sync_superbitmap(GfxBase, layer, FALSE);
}

static __attribute__((used)) VOID _graphics_OwnBlitter ( register struct GfxBase * GfxBase __asm("a6"))
{
    struct Task *me;
    struct BlitWaitQNode waiter;
    ULONG signal_mask = 1UL << SIGB_BLIT;

    DPRINTF(LOG_DEBUG, "_graphics: OwnBlitter()\n");

    if (!GfxBase)
        return;

    me = FindTask(NULL);
    if (!me)
        return;

    for (;;)
    {
        Disable();

        if (GfxBase->BlitOwner == me)
        {
            GfxBase->BlitNest++;
            Enable();
            return;
        }

        if ((GfxBase->BlitOwner == NULL) && graphics_blit_queues_empty(GfxBase))
        {
            GfxBase->BlitOwner = me;
            GfxBase->BlitNest = 1;
            Enable();
            return;
        }

        waiter.task = me;
        AddTail(&GfxBase->BlitWaitQ, &waiter.node);
        SetSignal(0, signal_mask);
        Enable();

        Wait(signal_mask);

        Disable();
        Remove(&waiter.node);
        Enable();
    }
}

static __attribute__((used)) VOID _graphics_DisownBlitter ( register struct GfxBase * GfxBase __asm("a6"))
{
    struct Task *me;

    DPRINTF(LOG_DEBUG, "_graphics: DisownBlitter()\n");

    if (!GfxBase)
        return;

    me = FindTask(NULL);

    Disable();

    if (!me || (GfxBase->BlitOwner != me))
    {
        Enable();
        return;
    }

    if (GfxBase->BlitNest > 1)
    {
        GfxBase->BlitNest--;
        Enable();
        return;
    }

    GfxBase->BlitNest = 0;
    GfxBase->BlitOwner = NULL;
    Enable();

    graphics_process_queued_blits(GfxBase);

    Disable();
    if ((GfxBase->BlitOwner == NULL) && graphics_blit_queues_empty(GfxBase))
        graphics_signal_next_blit_waiter_locked(GfxBase);
    Enable();
}

/*
 * AmigaOS 3.1 preserves d0/d1/a0/a1 across WaitBlit(), OwnBlitter() and
 * DisownBlitter() (tests/probes/graphics/blitregs.c).  AMOS keeps a0 across
 * WaitBlit() in its screen-clear loop (Fish Planetarium, WhereK) - the C
 * implementations clobber the scratch registers.
 */
extern void _graphics_WaitBlit_regs(void);
extern void _graphics_OwnBlitter_regs(void);
extern void _graphics_DisownBlitter_regs(void);
asm(
"        .text                                       \n"
"        .even                                       \n"
"__graphics_WaitBlit_regs:                           \n"
"        movem.l d0-d1/a0-a1,-(sp)                   \n"
"        jsr     __graphics_WaitBlit                 \n"
"        movem.l (sp)+,d0-d1/a0-a1                   \n"
"        rts                                         \n"
"__graphics_OwnBlitter_regs:                         \n"
"        movem.l d0-d1/a0-a1,-(sp)                   \n"
"        jsr     __graphics_OwnBlitter               \n"
"        movem.l (sp)+,d0-d1/a0-a1                   \n"
"        rts                                         \n"
"__graphics_DisownBlitter_regs:                      \n"
"        movem.l d0-d1/a0-a1,-(sp)                   \n"
"        jsr     __graphics_DisownBlitter            \n"
"        movem.l (sp)+,d0-d1/a0-a1                   \n"
"        rts                                         \n"
);

static struct TmpRas * _graphics_InitTmpRas ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct TmpRas * tmpRas __asm("a0"),
                                                        register PLANEPTR buffer __asm("a1"),
                                                        register LONG size __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_graphics: InitTmpRas() tmpRas=0x%08lx buffer=0x%08lx size=%ld\n",
             (ULONG)tmpRas, (ULONG)buffer, size);

    if (!tmpRas)
        return NULL;

    /* Initialize TmpRas structure */
    tmpRas->RasPtr = (BYTE *)buffer;  /* Cast to BYTE * to match TmpRas.RasPtr type */
    tmpRas->Size = (ULONG)size;

    return tmpRas;
}

static VOID _graphics_AskFont ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register struct TextAttr * textAttr __asm("a0"))
{
    struct TextFont *font;

    /* graphics.doc AskFont(): describe the RastPort's current font
     * in the caller's TextAttr.
     */
    DPRINTF (LOG_DEBUG, "_graphics: AskFont(rp=%p, textAttr=%p)\n", rp, textAttr);
    
    if (!rp || !textAttr)
        return;

    font = rp->Font ? rp->Font : get_default_font();
    
    textAttr->ta_Name  = (STRPTR)font->tf_Message.mn_Node.ln_Name;
    textAttr->ta_YSize = font->tf_YSize;
    textAttr->ta_Style = font->tf_Style;
    textAttr->ta_Flags = font->tf_Flags;
}

static VOID _graphics_AddFont ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct TextFont * textFont __asm("a1"))
{
    /* graphics.doc AddFont(): the font becomes public in GfxBase->TextFonts.
     * It goes to the front of the list so OpenFont() finds it before older
     * fonts of the same name and size. */
    struct Node *node;

    DPRINTF (LOG_DEBUG, "_graphics: AddFont(textFont=%p)\n", textFont);

    if (!textFont)
        return;

    node = &textFont->tf_Message.mn_Node;

    Forbid();
    node->ln_Type = NT_FONT;
    textFont->tf_Flags = (UBYTE)(textFont->tf_Flags & ~FPF_REMOVED);
    textFont->tf_Accessors = 0;
    AddHead(&GfxBase->TextFonts, node);
    Permit();
}

static VOID _graphics_RemFont ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct TextFont * textFont __asm("a1"))
{
    /* graphics.doc RemFont(): take the font out of the public list and
     * drop its TextFontExtension.  A font whose extension says
     * TE0F_NOREMFONT stays where it is; a font already removed is only
     * stripped. */
    struct TextFontExtension *ext;
    BOOL listed;

    DPRINTF (LOG_DEBUG, "_graphics: RemFont(textFont=%p)\n", textFont);

    if (!textFont)
        return;

    Forbid();

    ext = graphics_text_font_extension(textFont);
    if (!ext || !(ext->tfe_Flags0 & TE0F_NOREMFONT))
    {
        listed = (textFont->tf_Flags & FPF_REMOVED) == 0;
        if (listed)
        {
            Remove(&textFont->tf_Message.mn_Node);
            textFont->tf_Flags |= FPF_REMOVED;
        }
        _graphics_StripFont(GfxBase, textFont);
    }

    Permit();
}

static PLANEPTR _graphics_AllocRaster ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register UWORD width __asm("d0"),
                                                        register UWORD height __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_graphics: AllocRaster() width=%u, height=%u\n", (unsigned)width, (unsigned)height);

    /* Calculate size using RASSIZE macro formula */
    ULONG size = (ULONG)height * ((((ULONG)width + 15) >> 3) & 0xFFFE);

    /* Allocate chip memory for a single native bitplane. */
    PLANEPTR raster = (PLANEPTR)AllocMem(size, MEMF_CHIP);

    DPRINTF (LOG_DEBUG, "_graphics: AllocRaster() -> 0x%08lx (size=%lu)\n", (ULONG)raster, size);

    return raster;
}

static VOID _graphics_FreeRaster ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register PLANEPTR p __asm("a0"),
                                                        register UWORD width __asm("d0"),
                                                        register UWORD height __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_graphics: FreeRaster() p=0x%08lx, width=%u, height=%u\n",
             (ULONG)p, (unsigned)width, (unsigned)height);

    if (!p)
        return;

    /* Calculate size using RASSIZE macro formula */
    ULONG size = (ULONG)height * ((((ULONG)width + 15) >> 3) & 0xFFFE);

    FreeMem(p, size);
}

/*
 * Region management functions
 *
 * Regions are used to represent arbitrary collections of rectangles,
 * often used for damage tracking and clipping. The implementation uses
 * a list of RegionRectangles.
 */

/*
 * Helper: Allocate a new RegionRectangle
 */
static struct RegionRectangle *AllocRegionRectangle(void)
{
    struct RegionRectangle *rr = AllocMem(sizeof(struct RegionRectangle), MEMF_PUBLIC | MEMF_CLEAR);
    return rr;
}

/*
 * Helper: Free a RegionRectangle
 */
static void FreeRegionRectangle(struct RegionRectangle *rr)
{
    if (rr)
        FreeMem(rr, sizeof(struct RegionRectangle));
}

static BOOL RectangleIsValid(CONST struct Rectangle *rect)
{
    return rect && (rect->MinX <= rect->MaxX) && (rect->MinY <= rect->MaxY);
}

/*
 * Helper: Check if two rectangles overlap
 */
static BOOL RectanglesOverlap(const struct Rectangle *r1, const struct Rectangle *r2)
{
    return (r1->MinX <= r2->MaxX && r1->MaxX >= r2->MinX &&
            r1->MinY <= r2->MaxY && r1->MaxY >= r2->MinY);
}

static BOOL RectangleIntersection(CONST struct Rectangle *r1,
                                  CONST struct Rectangle *r2,
                                  struct Rectangle *result)
{
    if (!RectangleIsValid(r1) || !RectangleIsValid(r2) || !result || !RectanglesOverlap(r1, r2))
        return FALSE;

    result->MinX = (r1->MinX > r2->MinX) ? r1->MinX : r2->MinX;
    result->MinY = (r1->MinY > r2->MinY) ? r1->MinY : r2->MinY;
    result->MaxX = (r1->MaxX < r2->MaxX) ? r1->MaxX : r2->MaxX;
    result->MaxY = (r1->MaxY < r2->MaxY) ? r1->MaxY : r2->MaxY;

    return TRUE;
}

/*
 * Helper: Check if rect1 fully contains rect2
 */
static BOOL RectangleContains(const struct Rectangle *outer, const struct Rectangle *inner)
{
    return (inner->MinX >= outer->MinX && inner->MaxX <= outer->MaxX &&
            inner->MinY >= outer->MinY && inner->MaxY <= outer->MaxY);
}

static BOOL AppendRegionRectangle(struct Region *region, CONST struct Rectangle *rectangle)
{
    struct RegionRectangle *rr;

    if (!region || !RectangleIsValid(rectangle))
        return TRUE;

    rr = AllocRegionRectangle();
    if (!rr)
        return FALSE;

    rr->bounds = *rectangle;
    rr->Next = NULL;
    rr->Prev = NULL;

    if (!region->RegionRectangle)
    {
        region->RegionRectangle = rr;
        region->bounds = *rectangle;
        return TRUE;
    }

    {
        struct RegionRectangle *last = region->RegionRectangle;
        while (last->Next)
            last = last->Next;
        last->Next = rr;
        rr->Prev = last;
    }

    if (rectangle->MinX < region->bounds.MinX)
        region->bounds.MinX = rectangle->MinX;
    if (rectangle->MinY < region->bounds.MinY)
        region->bounds.MinY = rectangle->MinY;
    if (rectangle->MaxX > region->bounds.MaxX)
        region->bounds.MaxX = rectangle->MaxX;
    if (rectangle->MaxY > region->bounds.MaxY)
        region->bounds.MaxY = rectangle->MaxY;

    return TRUE;
}

static BOOL AppendRectangleDifference(struct Region *dest,
                                      CONST struct Rectangle *source,
                                      CONST struct Rectangle *cut)
{
    struct Rectangle intersect;
    struct Rectangle piece;

    if (!RectangleIsValid(source))
        return TRUE;

    if (!RectangleIntersection(source, cut, &intersect))
        return AppendRegionRectangle(dest, source);

    /* Piece order as AmigaOS 3.1 produces it: below, above, left, right */
    if (intersect.MaxY < source->MaxY)
    {
        piece.MinX = source->MinX;
        piece.MinY = intersect.MaxY + 1;
        piece.MaxX = source->MaxX;
        piece.MaxY = source->MaxY;
        if (!AppendRegionRectangle(dest, &piece))
            return FALSE;
    }

    if (source->MinY < intersect.MinY)
    {
        piece.MinX = source->MinX;
        piece.MinY = source->MinY;
        piece.MaxX = source->MaxX;
        piece.MaxY = intersect.MinY - 1;
        if (!AppendRegionRectangle(dest, &piece))
            return FALSE;
    }

    if (source->MinX < intersect.MinX)
    {
        piece.MinX = source->MinX;
        piece.MinY = intersect.MinY;
        piece.MaxX = intersect.MinX - 1;
        piece.MaxY = intersect.MaxY;
        if (!AppendRegionRectangle(dest, &piece))
            return FALSE;
    }

    if (intersect.MaxX < source->MaxX)
    {
        piece.MinX = intersect.MaxX + 1;
        piece.MinY = intersect.MinY;
        piece.MaxX = source->MaxX;
        piece.MaxY = intersect.MaxY;
        if (!AppendRegionRectangle(dest, &piece))
            return FALSE;
    }

    return TRUE;
}

/*
 * NewRegion - Create a new empty Region (offset -516)
 */
static struct Region * region_NewRegion_abs ( register struct GfxBase * GfxBase __asm("a6"))
{
    DPRINTF(LOG_DEBUG, "_graphics: NewRegion() called\n");

    struct Region *region = AllocMem(sizeof(struct Region), MEMF_PUBLIC | MEMF_CLEAR);
    if (!region)
        return NULL;

    region->bounds.MinX = 0;
    region->bounds.MinY = 0;
    region->bounds.MaxX = 0;
    region->bounds.MaxY = 0;
    region->RegionRectangle = NULL;

    return region;
}

/*
 * ClearRegion - Clear all rectangles from a region (offset -528)
 */
static VOID region_ClearRegion_abs ( register struct GfxBase * GfxBase __asm("a6"),
                                    register struct Region * region __asm("a0"))
{
    DPRINTF(LOG_DEBUG, "_graphics: ClearRegion() called region=0x%08lx\n", (ULONG)region);

    if (!region)
        return;

    /* Free all RegionRectangles */
    struct RegionRectangle *rr = region->RegionRectangle;
    while (rr)
    {
        struct RegionRectangle *next = rr->Next;
        FreeRegionRectangle(rr);
        rr = next;
    }

    region->RegionRectangle = NULL;
    region->bounds.MinX = 0;
    region->bounds.MinY = 0;
    region->bounds.MaxX = 0;
    region->bounds.MaxY = 0;
}

/*
 * DisposeRegion - Free a region and all its rectangles (offset -534)
 */
static VOID region_DisposeRegion_abs ( register struct GfxBase * GfxBase __asm("a6"),
                                      register struct Region * region __asm("a0"))
{
    DPRINTF(LOG_DEBUG, "_graphics: DisposeRegion() called region=0x%08lx\n", (ULONG)region);

    if (!region)
        return;

    /* Free all RegionRectangles first */
    region_ClearRegion_abs(GfxBase, region);

    /* Free the Region structure itself */
    FreeMem(region, sizeof(struct Region));
}

/*
 * OrRectRegion - Add a rectangle to a region (OR operation) (offset -510)
 *
 * Returns TRUE on success, FALSE on failure (out of memory)
 */
static BOOL region_OrRectRegion_abs ( register struct GfxBase * GfxBase __asm("a6"),
                                     register struct Region * region __asm("a0"),
                                     register CONST struct Rectangle * rectangle __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_graphics: OrRectRegion() region=0x%08lx rect=[%d,%d]-[%d,%d]\n",
            (ULONG)region,
            rectangle ? rectangle->MinX : -1, rectangle ? rectangle->MinY : -1,
            rectangle ? rectangle->MaxX : -1, rectangle ? rectangle->MaxY : -1);

    if (!region || !rectangle)
        return FALSE;

    if (!RectangleIsValid(rectangle))
        return TRUE;

    /* AmigaOS 3.1 keeps region rectangles disjoint: only the parts of the
     * new rectangle that are not covered yet are added, in front of the
     * existing rectangles (verified on the reference machine). */
    {
        struct Region add_region;
        struct RegionRectangle *rr;
        struct RegionRectangle *next;

        add_region.bounds.MinX = 0;
        add_region.bounds.MinY = 0;
        add_region.bounds.MaxX = 0;
        add_region.bounds.MaxY = 0;
        add_region.RegionRectangle = NULL;

        if (!AppendRegionRectangle(&add_region, rectangle))
            return FALSE;

        for (rr = region->RegionRectangle; rr && add_region.RegionRectangle; rr = rr->Next)
        {
            if (!region_ClearRectRegion_abs(GfxBase, &add_region, &rr->bounds))
            {
                region_ClearRegion_abs(GfxBase, &add_region);
                return FALSE;
            }
        }

        for (rr = add_region.RegionRectangle; rr; rr = next)
        {
            next = rr->Next;
            if (!region->RegionRectangle)
            {
                region->bounds = rr->bounds;
            }
            else
            {
                if (rr->bounds.MinX < region->bounds.MinX) region->bounds.MinX = rr->bounds.MinX;
                if (rr->bounds.MinY < region->bounds.MinY) region->bounds.MinY = rr->bounds.MinY;
                if (rr->bounds.MaxX > region->bounds.MaxX) region->bounds.MaxX = rr->bounds.MaxX;
                if (rr->bounds.MaxY > region->bounds.MaxY) region->bounds.MaxY = rr->bounds.MaxY;
            }
            rr->Prev = NULL;
            rr->Next = region->RegionRectangle;
            if (region->RegionRectangle)
                region->RegionRectangle->Prev = rr;
            region->RegionRectangle = rr;
        }
    }

    return TRUE;
}

/*
 * AndRectRegion - Intersect region with a rectangle (AND operation) (offset -504)
 *
 * Removes all parts of the region that are outside the rectangle.
 */
static VOID region_AndRectRegion_abs ( register struct GfxBase * GfxBase __asm("a6"),
                                      register struct Region * region __asm("a0"),
                                      register CONST struct Rectangle * rectangle __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_graphics: AndRectRegion() region=0x%08lx rect=[%d,%d]-[%d,%d]\n",
            (ULONG)region,
            rectangle ? rectangle->MinX : -1, rectangle ? rectangle->MinY : -1,
            rectangle ? rectangle->MaxX : -1, rectangle ? rectangle->MaxY : -1);

    if (!region || !rectangle)
        return;

    struct Region temp_region;
    struct RegionRectangle *rr;

    if (!region->RegionRectangle)
        return;

    temp_region.bounds.MinX = 0;
    temp_region.bounds.MinY = 0;
    temp_region.bounds.MaxX = 0;
    temp_region.bounds.MaxY = 0;
    temp_region.RegionRectangle = NULL;

    if (!RectangleIsValid(rectangle))
    {
        region_ClearRegion_abs(GfxBase, region);
        return;
    }

    for (rr = region->RegionRectangle; rr; rr = rr->Next)
    {
        struct Rectangle intersection;

        if (RectangleIntersection(&rr->bounds, rectangle, &intersection))
        {
            if (!AppendRegionRectangle(&temp_region, &intersection))
            {
                region_ClearRegion_abs(GfxBase, &temp_region);
                return;
            }
        }
    }

    region_ClearRegion_abs(GfxBase, region);
    *region = temp_region;
}

/*
 * ClearRectRegion - Remove a rectangle from a region (XOR/subtract) (offset -522)
 *
 * This is more complex as it may split existing rectangles.
 * For simplicity, we implement a basic version that removes fully contained rects.
 * Returns TRUE on success, FALSE on failure.
 */
static BOOL region_ClearRectRegion_abs ( register struct GfxBase * GfxBase __asm("a6"),
                                        register struct Region * region __asm("a0"),
                                        register CONST struct Rectangle * rectangle __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_graphics: ClearRectRegion() region=0x%08lx rect=[%d,%d]-[%d,%d]\n",
            (ULONG)region,
            rectangle ? rectangle->MinX : -1, rectangle ? rectangle->MinY : -1,
            rectangle ? rectangle->MaxX : -1, rectangle ? rectangle->MaxY : -1);

    if (!region || !rectangle)
        return FALSE;

    struct Region temp_region;
    struct RegionRectangle *rr;

    if (!RectangleIsValid(rectangle) || !region->RegionRectangle)
        return TRUE;

    temp_region.bounds.MinX = 0;
    temp_region.bounds.MinY = 0;
    temp_region.bounds.MaxX = 0;
    temp_region.bounds.MaxY = 0;
    temp_region.RegionRectangle = NULL;

    for (rr = region->RegionRectangle; rr; rr = rr->Next)
    {
        if (!AppendRectangleDifference(&temp_region, &rr->bounds, rectangle))
        {
            region_ClearRegion_abs(GfxBase, &temp_region);
            return FALSE;
        }
    }

    region_ClearRegion_abs(GfxBase, region);
    *region = temp_region;

    return TRUE;
}

static VOID _graphics_FreeCopList ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct CopList * copList __asm("a0"))
{
    DPRINTF(LOG_DEBUG, "_graphics: FreeCopList(copList=0x%08lx)\n", (ULONG)copList);

    /* the whole chain of blocks with their instruction buffers */
    while (copList)
    {
        struct CopList *next = copList->Next;

        if (copList->CopIns && copList->MaxCount > 0)
            FreeMem(copList->CopIns, (ULONG)copList->MaxCount * sizeof(struct CopIns));
        FreeMem(copList, sizeof(struct CopList));
        copList = next;
    }
}

static VOID _graphics_FreeVPortCopLists ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ViewPort * vp __asm("a0"))
{
    DPRINTF(LOG_DEBUG, "_graphics: FreeVPortCopLists(vp=0x%08lx)\n", (ULONG)vp);
    
    if (vp)
    {
        graphics_free_placeholder_coplist(vp->DspIns);
        graphics_free_placeholder_coplist(vp->SprIns);
        graphics_free_placeholder_coplist(vp->ClrIns);
        vp->DspIns = NULL;
        vp->SprIns = NULL;
        vp->ClrIns = NULL;
        if (vp->UCopIns)                /* AllocMem() of the program, ours from now on */
        {
            _graphics_FreeCopList(GfxBase, vp->UCopIns->FirstCopList);
            FreeMem(vp->UCopIns, sizeof(struct UCopList));
            vp->UCopIns = NULL;
        }
    }
}

/* ClipBlit source in a layer: copy the parts of the rectangle that the
 * layer has - visible ClipRects from the screen bitmap, obscured ones with
 * backing store (SMART_REFRESH) from it; parts without either are not
 * copied.  x/y are screen coordinates. */
static void ClipBlitFromLayer(struct Layer *layer, struct BitMap *src_bm, LONG x, LONG y,
                              struct BitMap *dst_bm, LONG dx, LONG dy, LONG w, LONG h, UBYTE minterm)
{
    struct ClipRect *cr;

    for (cr = layer->ClipRect; cr != NULL; cr = cr->Next)
    {
        WORD x0, y0, x1, y1;

        if (cr->obscured && !cr->BitMap)
            continue;
        if (!ClipIntersectRects((WORD)x, (WORD)y, (WORD)(x + w - 1), (WORD)(y + h - 1),
                                cr->bounds.MinX, cr->bounds.MinY, cr->bounds.MaxX, cr->bounds.MaxY,
                                &x0, &y0, &x1, &y1))
            continue;
        if (cr->obscured)
            BltBitMapCore(cr->BitMap, (WORD)(x0 - cr->bounds.MinX), (WORD)(y0 - cr->bounds.MinY),
                          dst_bm, (WORD)(dx + x0 - x), (WORD)(dy + y0 - y),
                          (WORD)(x1 - x0 + 1), (WORD)(y1 - y0 + 1), minterm, 0xFF, NULL, 0);
        else
            BltBitMapCore(src_bm, x0, y0, dst_bm, (WORD)(dx + x0 - x), (WORD)(dy + y0 - y),
                          (WORD)(x1 - x0 + 1), (WORD)(y1 - y0 + 1), minterm, 0xFF, NULL, 0);
    }
}

static VOID __attribute__((noinline)) gfx_clipblit ( struct GfxBase * GfxBase,
        struct RastPort * srcRP,
        LONG xSrc,
        LONG ySrc,
        struct RastPort * destRP,
        LONG xDest,
        LONG yDest,
        LONG xSize,
        LONG ySize,
        ULONG minterm)
{
    struct Layer *srcLayer;
    struct Layer *destLayer;

    /* GCC m68k inline stubs may use move.w for d-register args, leaving
     * upper 16 bits with garbage.  Sign-extend from WORD to LONG. */
    xSrc  = (LONG)(WORD)xSrc;
    ySrc  = (LONG)(WORD)ySrc;
    xDest = (LONG)(WORD)xDest;
    yDest = (LONG)(WORD)yDest;
    xSize = (LONG)(WORD)xSize;
    ySize = (LONG)(WORD)ySize;

    DPRINTF (LOG_DEBUG, "_graphics: ClipBlit() srcRP=0x%08lx (%ld,%ld) destRP=0x%08lx (%ld,%ld) size=%ldx%ld mt=0x%02lx\n",
             (ULONG)srcRP, xSrc, ySrc, (ULONG)destRP, xDest, yDest, xSize, ySize, minterm);

    if (!srcRP || !destRP || !srcRP->BitMap || !destRP->BitMap)
    {
        LPRINTF (LOG_ERROR, "_graphics: ClipBlit() NULL pointer\n");
        return;
    }

    srcLayer = srcRP->Layer;
    destLayer = destRP->Layer;

    /* Adjust coordinates for layers if present */
    if (srcLayer)
    {
        xSrc += LAYER_ORIGIN_X(srcLayer);
        ySrc += LAYER_ORIGIN_Y(srcLayer);
    }
    if (destLayer)
    {
        xDest += LAYER_ORIGIN_X(destLayer);
        yDest += LAYER_ORIGIN_Y(destLayer);
    }

    if (destLayer)
    {
        struct ClipRect *cr;

        for (cr = destLayer->ClipRect; cr != NULL; cr = cr->Next)
        {
            WORD clipXMin;
            WORD clipYMin;
            WORD clipXMax;
            WORD clipYMax;

            if (cr->obscured && !cr->BitMap)
                continue;

            if (ClipIntersectRects((WORD)xDest, (WORD)yDest,
                                   (WORD)(xDest + xSize - 1), (WORD)(yDest + ySize - 1),
                                   cr->bounds.MinX, cr->bounds.MinY,
                                   cr->bounds.MaxX, cr->bounds.MaxY,
                                   &clipXMin, &clipYMin, &clipXMax, &clipYMax))
            {
                LONG clipWidth = clipXMax - clipXMin + 1;
                LONG clipHeight = clipYMax - clipYMin + 1;
                LONG srcClipX = xSrc + (clipXMin - xDest);
                LONG srcClipY = ySrc + (clipYMin - yDest);

                struct BitMap *dest_bm = destRP->BitMap;
                WORD dest_x = clipXMin;
                WORD dest_y = clipYMin;

                if (cr->obscured && cr->BitMap)
                {
                    /* SMART_REFRESH: blit into backing store */
                    dest_bm = cr->BitMap;
                    dest_x = (WORD)(clipXMin - cr->bounds.MinX);
                    dest_y = (WORD)(clipYMin - cr->bounds.MinY);
                }

                if (srcLayer)
                {
                    ClipBlitFromLayer(srcLayer, srcRP->BitMap, srcClipX, srcClipY,
                                      dest_bm, dest_x, dest_y, clipWidth, clipHeight, (UBYTE)minterm);
                }
                else
                {
                    BltBitMapCore(srcRP->BitMap,
                                  (WORD)srcClipX,
                                  (WORD)srcClipY,
                                  dest_bm,
                                  dest_x,
                                  dest_y,
                                  (WORD)clipWidth,
                                  (WORD)clipHeight,
                                  (UBYTE)minterm,
                                  0xFF,
                                  NULL,
                                  0);
                }
            }
        }
    }
    else if (srcLayer)
    {
        /* no destination layer: only what the source layer has is copied */
        ClipBlitFromLayer(srcLayer, srcRP->BitMap, xSrc, ySrc, destRP->BitMap, xDest, yDest,
                          xSize, ySize, (UBYTE)minterm);
    }
    else
    {
        BltBitMapCore(srcRP->BitMap,
                      (WORD)xSrc,
                      (WORD)ySrc,
                      destRP->BitMap,
                      (WORD)xDest,
                      (WORD)yDest,
                      (WORD)xSize,
                      (WORD)ySize,
                      (UBYTE)minterm,
                      0xFF,
                      NULL,
                      0);
    }
}

static VOID _graphics_ClipBlit ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * srcRP __asm("a0"),
                                                        register LONG xSrc __asm("d0"),
                                                        register LONG ySrc __asm("d1"),
                                                        register struct RastPort * destRP __asm("a1"),
                                                        register LONG xDest __asm("d2"),
                                                        register LONG yDest __asm("d3"),
                                                        register LONG xSize __asm("d4"),
                                                        register LONG ySize __asm("d5"),
                                                        register ULONG minterm __asm("d6"))
{
    struct LxaAsk ask;

    gfx_app_charge(690, xSize, ySize, destRP, __builtin_return_address(0));
    memset(&ask, 0, sizeof(ask));
    if (srcRP && srcRP->Layer)
        ask.set[0] = &srcRP->Layer->Lock;
    if (destRP && destRP->Layer && &destRP->Layer->Lock != ask.set[0])
        ask.set[ask.set[0] ? 1 : 0] = &destRP->Layer->Lock;
    if (ask.set[1])
        lxa_lock_all(&ask, TRUE);
    else if (ask.set[0])
        ObtainSemaphore(ask.set[0]);
    gfx_clipblit(GfxBase, srcRP, xSrc, ySrc, destRP, xDest, yDest, xSize, ySize, minterm);
    lxa_unlock_all(&ask);
}

/*
 * XorRectRegion - XOR a rectangle with a region (offset -558)
 *
 * Returns TRUE on success, FALSE on failure.
 */
static BOOL region_XorRectRegion_abs ( register struct GfxBase * GfxBase __asm("a6"),
                                      register struct Region * region __asm("a0"),
                                      register CONST struct Rectangle * rectangle __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_graphics: XorRectRegion() region=0x%08lx rect=[%d,%d]-[%d,%d]\n",
            (ULONG)region,
            rectangle ? rectangle->MinX : -1, rectangle ? rectangle->MinY : -1,
            rectangle ? rectangle->MaxX : -1, rectangle ? rectangle->MaxY : -1);

    if (!region || !rectangle)
        return FALSE;

    if (!RectangleIsValid(rectangle))
        return TRUE;

    {
        struct Region result_region;
        struct Region add_region;
        struct RegionRectangle *rr;

        result_region.bounds.MinX = 0;
        result_region.bounds.MinY = 0;
        result_region.bounds.MaxX = 0;
        result_region.bounds.MaxY = 0;
        result_region.RegionRectangle = NULL;

        add_region.bounds.MinX = 0;
        add_region.bounds.MinY = 0;
        add_region.bounds.MaxX = 0;
        add_region.bounds.MaxY = 0;
        add_region.RegionRectangle = NULL;

        for (rr = region->RegionRectangle; rr; rr = rr->Next)
        {
            if (!AppendRectangleDifference(&result_region, &rr->bounds, rectangle))
            {
                region_ClearRegion_abs(GfxBase, &result_region);
                return FALSE;
            }
        }

        if (!AppendRegionRectangle(&add_region, rectangle))
        {
            region_ClearRegion_abs(GfxBase, &result_region);
            return FALSE;
        }

        for (rr = region->RegionRectangle; rr; rr = rr->Next)
        {
            if (!region_ClearRectRegion_abs(GfxBase, &add_region, &rr->bounds))
            {
                region_ClearRegion_abs(GfxBase, &result_region);
                region_ClearRegion_abs(GfxBase, &add_region);
                return FALSE;
            }
        }

        if (!region_OrRegionRegion_abs(GfxBase, &add_region, &result_region))
        {
            region_ClearRegion_abs(GfxBase, &result_region);
            region_ClearRegion_abs(GfxBase, &add_region);
            return FALSE;
        }

        region_ClearRegion_abs(GfxBase, &add_region);
        region_ClearRegion_abs(GfxBase, region);
        *region = result_region;
    }

    return TRUE;
}

static VOID _graphics_FreeCprList ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct cprlist * cprList __asm("a0"))
{
    DPRINTF(LOG_DEBUG, "_graphics: FreeCprList(cprList=0x%08lx)\n", (ULONG)cprList);
    graphics_free_placeholder_cprlist(cprList);
}

static struct ColorMap * _graphics_GetColorMap ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register LONG entries __asm("d0"))
{
    /* graphics.doc GetColorMap(): a V39 ColorMap with 'entries' colours;
     * field values and default palette as on AmigaOS 3.1 (reference probe
     * graphics/colormap).
     */
    struct ColorMap *cm;
    UWORD *colorTable, *lowColorBits;

    entries = (LONG)(WORD)entries;   /* sign-extend: GCC m68k move.w workaround */
    
    DPRINTF (LOG_DEBUG, "_graphics: GetColorMap(entries=%ld)\n", entries);
    
    if (entries <= 0)
        return NULL;
    
    /* Allocate the ColorMap structure */
    cm = AllocMem(sizeof(struct ColorMap), MEMF_PUBLIC | MEMF_CLEAR);
    if (!cm)
        return NULL;
    
    /* Allocate the ColorTable */
    colorTable = AllocMem(entries * sizeof(UWORD), MEMF_PUBLIC | MEMF_CLEAR);
    if (!colorTable) {
        FreeMem(cm, sizeof(struct ColorMap));
        return NULL;
    }
    
    /* Allocate LowColorBits */
    lowColorBits = AllocMem(entries * sizeof(UWORD), MEMF_PUBLIC | MEMF_CLEAR);
    if (!lowColorBits) {
        FreeMem(colorTable, entries * sizeof(UWORD));
        FreeMem(cm, sizeof(struct ColorMap));
        return NULL;
    }
    
    /* Initialize the ColorMap */
    cm->Type = COLORMAP_TYPE_V39;
    cm->Count = entries;
    cm->ColorTable = colorTable;
    cm->LowColorBits = lowColorBits;
    cm->SpriteResolution = SPRITERESN_DEFAULT;
    cm->SpriteResDefault = SPRITERESN_ECS;
    cm->VPModeID = (ULONG)-1;
    cm->SpriteBase_Even = 0x0010;       /* AmigaOS 3.1 (reference) */
    cm->SpriteBase_Odd = 0x0010;
    cm->Bp_1_base = 0x0008;
    
    /* The default palette of a fresh ColorMap (AmigaOS 3.1 reference,
     * tests/probes/graphics/colormap): the classic 16 colours followed by
     * a grey ramp.  All values are 4-bit exact (LowColorBits = ColorTable).
     * Intuition puts the preferences colours into a screen's ColorMap. */
    {
        static const UWORD default_colors[32] = {
            0x000, 0xf00, 0x0f0, 0xff0, 0x00f, 0xf0f, 0x0ff, 0xfff,
            0x620, 0xe50, 0x9f1, 0xeb0, 0x55f, 0x92f, 0x0f8, 0xccc,
            0x000, 0x111, 0x222, 0x333, 0x444, 0x555, 0x666, 0x777,
            0x888, 0x999, 0xaaa, 0xbbb, 0xccc, 0xddd, 0xeee, 0xfff
        };
        /* pens 32-255 of a 256 colour map (AmigaOS 3.1 reference, probe
         * rtg/colormap: GetColorMap(256) and every 8 bit screen) */
        static const UWORD default_colors_hi[224] = {
            0xfff, 0x888, 0xfff, 0xccc, 0x444, 0xfff, 0xfff, 0x8ff,
            0x488, 0xcff, 0x6cc, 0x244, 0xaff, 0xeff, 0xcff, 0x688,
            0xfff, 0x9cc, 0x344, 0xfff, 0xfff, 0x4ff, 0x288, 0x6ff,
            0x3cc, 0x144, 0x5ff, 0x7ff, 0xf8f, 0x848, 0xfcf, 0xc6c,
            0x424, 0xfaf, 0xfef, 0x88f, 0x448, 0xccf, 0x66c, 0x224,
            0xaaf, 0xeef, 0xc8f, 0x648, 0xfcf, 0x96c, 0x324, 0xfaf,
            0xfef, 0x48f, 0x248, 0x6cf, 0x36c, 0x124, 0x5af, 0x7ef,
            0xfcf, 0x868, 0xfff, 0xc9c, 0x434, 0xfff, 0xfff, 0x8cf,
            0x468, 0xcff, 0x69c, 0x234, 0xaff, 0xeff, 0xccf, 0x668,
            0xfff, 0x99c, 0x334, 0xfff, 0xfff, 0x4cf, 0x268, 0x6ff,
            0x39c, 0x134, 0x5ff, 0x7ff, 0xf4f, 0x828, 0xf6f, 0xc3c,
            0x414, 0xf5f, 0xf7f, 0x84f, 0x428, 0xc6f, 0x63c, 0x214,
            0xa5f, 0xe7f, 0xc4f, 0x628, 0xf6f, 0x93c, 0x314, 0xf5f,
            0xf7f, 0x44f, 0x228, 0x66f, 0x33c, 0x114, 0x55f, 0x77f,
            0xff8, 0x884, 0xffc, 0xcc6, 0x442, 0xffa, 0xffe, 0x8f8,
            0x484, 0xcfc, 0x6c6, 0x242, 0xafa, 0xefe, 0xcf8, 0x684,
            0xffc, 0x9c6, 0x342, 0xffa, 0xffe, 0x4f8, 0x284, 0x6fc,
            0x3c6, 0x142, 0x5fa, 0x7fe, 0xf88, 0x844, 0xfcc, 0xc66,
            0x422, 0xfaa, 0xfee, 0x888, 0x444, 0xccc, 0x666, 0x222,
            0xaaa, 0xeee, 0xc88, 0x644, 0xfcc, 0x966, 0x322, 0xfaa,
            0xfee, 0x488, 0x244, 0x6cc, 0x366, 0x122, 0x5aa, 0x7ee,
            0xfc8, 0x864, 0xffc, 0xc96, 0x432, 0xffa, 0xffe, 0x8c8,
            0x464, 0xcfc, 0x696, 0x232, 0xafa, 0xefe, 0xcc8, 0x664,
            0xffc, 0x996, 0x332, 0xffa, 0xffe, 0x4c8, 0x264, 0x6fc,
            0x396, 0x132, 0x5fa, 0x7fe, 0xf48, 0x824, 0xf6c, 0xc36,
            0x412, 0xf5a, 0xf7e, 0x848, 0x424, 0xc6c, 0x636, 0x212,
            0xa5a, 0xe7e, 0xc48, 0x624, 0xf6c, 0x936, 0x312, 0xf5a,
            0xf7e, 0x448, 0x224, 0x66c, 0x336, 0x112, 0x55a, 0x77e
        };
        LONG i;

        for (i = 0; i < entries && i < 256; i++)
        {
            UWORD c = i < 32 ? default_colors[i] : default_colors_hi[i - 32];

            colorTable[i] = c;
            lowColorBits[i] = c;
        }
    }

    return cm;
}

static VOID _graphics_FreeColorMap ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ColorMap * colorMap __asm("a0"))
{
    /* graphics.doc FreeColorMap(): the colour tables, an attached
     * PaletteExtra and the ColorMap itself.
     */
    DPRINTF (LOG_DEBUG, "_graphics: FreeColorMap(cm=%p)\n", colorMap);
    
    if (!colorMap)
        return;
    
    /* Free the ColorTable */
    if (colorMap->ColorTable)
        FreeMem(colorMap->ColorTable, colorMap->Count * sizeof(UWORD));
    
    /* Free the LowColorBits */
    if (colorMap->LowColorBits)
        FreeMem(colorMap->LowColorBits, colorMap->Count * sizeof(UWORD));

    /* and the PalExtra of AttachPalExtra() (autodoc) */
    if (colorMap->PalExtra)
    {
        struct PaletteExtra *pe = colorMap->PalExtra;

        if (pe->pe_RefCnt)
            FreeMem(pe->pe_RefCnt, colorMap->Count * sizeof(UWORD));
        if (pe->pe_AllocList)
            FreeMem(pe->pe_AllocList, colorMap->Count);
        FreeMem(pe, sizeof(struct PaletteExtra));
        colorMap->PalExtra = NULL;
    }
    
    /* Free the ColorMap structure itself */
    FreeMem(colorMap, sizeof(struct ColorMap));
}

static ULONG _graphics_GetRGB4 ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ColorMap * colorMap __asm("a0"),
                                                        register LONG entry __asm("d0"))
{
    /* graphics.doc GetRGB4(): the 12-bit RGB value (4 bits per gun) of
     * a ColorMap entry, -1 for an invalid entry.
     */
    UWORD *ct;

    /* GCC m68k inline stubs may use move.w for the entry d-register arg,
     * leaving upper 16 bits with garbage.  Sign-extend from WORD to LONG. */
    entry = (LONG)(WORD)entry;
    
    /* Validate parameters */
    if (!colorMap || entry < 0 || entry >= colorMap->Count)
        return (ULONG)-1;
    
    ct = colorMap->ColorTable;
    if (!ct)
        return (ULONG)-1;
    
    return ct[entry];
}

static VOID _graphics_ScrollVPort ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ViewPort * vp __asm("a0"))
{
    (void)GfxBase;

    if (!vp)
        return;

    graphics_viewport_set_origin(vp);
}

static struct CopList * _graphics_UCopperListInit ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct UCopList * uCopList __asm("a0"),
                                                        register LONG n __asm("d0"))
{
    struct CopList *copList;

    (void)GfxBase;

    n = (LONG)(WORD)n;  /* sign-extend: GCC m68k move.w workaround */

    if (!uCopList)
        return NULL;

    /* Called again (AmigaOS 3.1, probe graphics/coplist): the first block stays, and
     * so do the ones behind it.  Its buffer and MaxCount stay, too, unless more
     * instructions are asked for than it has room for: then the old buffer is freed
     * and a new one allocated.  Without memory for that the block is returned all the
     * same, without a buffer and with MaxCount 0, and the next call can give it one. */
    copList = uCopList->FirstCopList;
    if (!copList)
    {
        copList = uCopList->FirstCopList = graphics_new_coplist(n);
        if (!copList)
            return NULL;
    }
    else if (n > copList->MaxCount)
        graphics_set_copins(copList, n);

    copList->Count = 0;
    copList->CopPtr = copList->CopIns;
    uCopList->CopList = copList;
    return copList;
}

static VOID _graphics_FreeGBuffers ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct AnimOb * anOb __asm("a0"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register LONG flag __asm("d0"))
{
    struct AnimComp *current_comp;
    BOOL double_buffer;

    flag = (LONG)(WORD)flag;    /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_graphics: FreeGBuffers() anOb=0x%08lx rp=0x%08lx flag=%ld\n",
             (ULONG)anOb, (ULONG)rp, flag);

    if (!anOb)
        return;

    double_buffer = (flag != 0) ? TRUE : FALSE;
    current_comp = anOb->HeadComp;

    while (current_comp)
    {
        struct AnimComp *sequence_comp = current_comp;

        do
        {
            struct Bob *bob = sequence_comp->AnimBob;
            struct VSprite *vSprite = bob ? bob->BobVSprite : NULL;
            ULONG shadow_size;
            ULONG savebuffer_size;
            ULONG borderline_size;

            if (!bob || !vSprite)
            {
                sequence_comp = sequence_comp ? sequence_comp->NextSeq : NULL;
                continue;
            }

            shadow_size = graphics_vsprite_shadow_size(vSprite);
            savebuffer_size = graphics_vsprite_savebuffer_size(vSprite, rp);
            borderline_size = (ULONG)graphics_vsprite_words_per_line(vSprite) * sizeof(WORD);

            /* AmigaOS 3.1 frees the buffers but leaves the pointers in the
             * Bob and VSprite unchanged (reference) */
            if (bob->ImageShadow && shadow_size > 0)
                FreeMem(bob->ImageShadow, shadow_size);

            if (vSprite->CollMask && vSprite->CollMask != bob->ImageShadow && shadow_size > 0)
                FreeMem(vSprite->CollMask, shadow_size);

            if (bob->SaveBuffer && savebuffer_size > 0)
                FreeMem(bob->SaveBuffer, savebuffer_size);

            if (vSprite->BorderLine && borderline_size > 0)
                FreeMem(vSprite->BorderLine, borderline_size);

            if (double_buffer && bob->DBuffer)
            {
                if (bob->DBuffer->BufBuffer && savebuffer_size > 0)
                    FreeMem(bob->DBuffer->BufBuffer, savebuffer_size);

                FreeMem(bob->DBuffer, sizeof(struct DBufPacket));
            }

            sequence_comp = sequence_comp->NextSeq;
        }
        while (sequence_comp && sequence_comp != current_comp);

        current_comp = current_comp->NextComp;
    }

    (void)GfxBase;
    (void)rp;
}

static VOID __attribute__((noinline)) gfx_bltbitmaprastport ( struct GfxBase * GfxBase,
        CONST struct BitMap * srcBitMap,
        LONG xSrc,
        LONG ySrc,
        struct RastPort * destRP,
        LONG xDest,
        LONG yDest,
        LONG xSize,
        LONG ySize,
        ULONG minterm,
        UBYTE mask)
{
    /* GCC m68k inline stubs may use move.w for d-register args, leaving
     * upper 16 bits with garbage.  Sign-extend from WORD to LONG. */
    xSrc  = (LONG)(WORD)xSrc;
    ySrc  = (LONG)(WORD)ySrc;
    xDest = (LONG)(WORD)xDest;
    yDest = (LONG)(WORD)yDest;
    xSize = (LONG)(WORD)xSize;
    ySize = (LONG)(WORD)ySize;

    DPRINTF (LOG_DEBUG, "_graphics: BltBitMapRastPort() src=0x%08lx (%ld,%ld) destRP=0x%08lx (%ld,%ld) size=%ldx%ld minterm=0x%02lx\n",
             (ULONG)srcBitMap, xSrc, ySrc, (ULONG)destRP, xDest, yDest, xSize, ySize, minterm);
    DPRINTF(LOG_DEBUG, "_graphics: BltBitMapRastPort() src=0x%08lx (%ld,%ld) destRP=(%ld,%ld) size=%ldx%ld minterm=0x%02lx\n",
             (ULONG)srcBitMap, xSrc, ySrc, xDest, yDest, xSize, ySize, minterm);

    if (!srcBitMap || !destRP || !destRP->BitMap)
    {
        LPRINTF (LOG_ERROR, "_graphics: BltBitMapRastPort() NULL pointer\n");
        return;
    }

    /* If RastPort has a Layer, clip to visible ClipRects */
    if (destRP->Layer)
    {
        struct Layer *layer = destRP->Layer;
        struct ClipRect *cr;
        WORD absXMin = xDest + LAYER_ORIGIN_X(layer);
        WORD absYMin = yDest + LAYER_ORIGIN_Y(layer);
        WORD absXMax = absXMin + xSize - 1;
        WORD absYMax = absYMin + ySize - 1;

        for (cr = layer->ClipRect; cr != NULL; cr = cr->Next)
        {
            WORD clipXMin;
            WORD clipYMin;
            WORD clipXMax;
            WORD clipYMax;

            if (cr->obscured && !cr->BitMap)
                continue;

            if (ClipIntersectRects(absXMin, absYMin, absXMax, absYMax,
                                   cr->bounds.MinX, cr->bounds.MinY,
                                   cr->bounds.MaxX, cr->bounds.MaxY,
                                   &clipXMin, &clipYMin, &clipXMax, &clipYMax))
            {
                if (cr->obscured && cr->BitMap)
                {
                    /* SMART_REFRESH: blit into backing store */
                    BltBitMapCore(srcBitMap,
                                  (WORD)(xSrc + (clipXMin - absXMin)),
                                  (WORD)(ySrc + (clipYMin - absYMin)),
                                  cr->BitMap,
                                  (WORD)(clipXMin - cr->bounds.MinX),
                                  (WORD)(clipYMin - cr->bounds.MinY),
                                  (WORD)(clipXMax - clipXMin + 1),
                                  (WORD)(clipYMax - clipYMin + 1),
                                  (UBYTE)minterm,
                                  mask,
                                  NULL,
                                  0);
                }
                else
                {
                    /* Visible: blit directly to screen */
                    BltBitMapCore(srcBitMap,
                                  (WORD)(xSrc + (clipXMin - absXMin)),
                                  (WORD)(ySrc + (clipYMin - absYMin)),
                                  destRP->BitMap,
                                  clipXMin,
                                  clipYMin,
                                  (WORD)(clipXMax - clipXMin + 1),
                                  (WORD)(clipYMax - clipYMin + 1),
                                  (UBYTE)minterm,
                                  mask,
                                  NULL,
                                  0);
                }
            }
        }
        return;
    }

    BltBitMapCore(srcBitMap,
                  (WORD)xSrc,
                  (WORD)ySrc,
                  destRP->BitMap,
                  (WORD)xDest,
                  (WORD)yDest,
                  (WORD)xSize,
                  (WORD)ySize,
                  (UBYTE)minterm,
                  mask,
                  NULL,
                  0);
}

static VOID _graphics_BltBitMapRastPort ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register CONST struct BitMap * srcBitMap __asm("a0"),
                                                        register LONG xSrc __asm("d0"),
                                                        register LONG ySrc __asm("d1"),
                                                        register struct RastPort * destRP __asm("a1"),
                                                        register LONG xDest __asm("d2"),
                                                        register LONG yDest __asm("d3"),
                                                        register LONG xSize __asm("d4"),
                                                        register LONG ySize __asm("d5"),
                                                        register ULONG minterm __asm("d6"))
{
    struct Layer *layer = destRP ? destRP->Layer : NULL;

    gfx_app_charge(590, xSize, ySize, destRP, __builtin_return_address(0));
    if (layer)
        ObtainSemaphore(&layer->Lock);
    gfx_bltbitmaprastport(GfxBase, srcBitMap, xSrc, ySrc, destRP, xDest, yDest, xSize, ySize, minterm, 0xff);
    if (layer)
        ReleaseSemaphore(&layer->Lock);
}

/*
 * OrRegionRegion - OR two regions together (offset -612)
 *
 * Adds all rectangles from srcRegion to destRegion.
 * Returns TRUE on success, FALSE on failure.
 */
static BOOL region_OrRegionRegion_abs ( register struct GfxBase * GfxBase __asm("a6"),
                                       register CONST struct Region * srcRegion __asm("a0"),
                                       register struct Region * destRegion __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_graphics: OrRegionRegion() src=0x%08lx dest=0x%08lx\n",
            (ULONG)srcRegion, (ULONG)destRegion);

    if (!destRegion)
        return FALSE;

    if (!srcRegion || !srcRegion->RegionRectangle)
        return TRUE;  /* Nothing to add */

    /* Add each rectangle from src to dest */
    struct RegionRectangle *rr = srcRegion->RegionRectangle;
    while (rr)
    {
        if (!region_OrRectRegion_abs(GfxBase, destRegion, &rr->bounds))
            return FALSE;
        rr = rr->Next;
    }

    return TRUE;
}

/*
 * XorRegionRegion - XOR two regions together (offset -618)
 *
 * Returns TRUE on success, FALSE on failure.
 */
static BOOL region_XorRegionRegion_abs ( register struct GfxBase * GfxBase __asm("a6"),
                                        register CONST struct Region * srcRegion __asm("a0"),
                                        register struct Region * destRegion __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_graphics: XorRegionRegion() src=0x%08lx dest=0x%08lx\n",
            (ULONG)srcRegion, (ULONG)destRegion);

    if (!destRegion)
        return FALSE;

    if (!srcRegion || !srcRegion->RegionRectangle)
        return TRUE;  /* Nothing to XOR */

    /* Simplified: XOR each rectangle from src to dest */
    struct RegionRectangle *rr = srcRegion->RegionRectangle;
    while (rr)
    {
        if (!region_XorRectRegion_abs(GfxBase, destRegion, &rr->bounds))
            return FALSE;
        rr = rr->Next;
    }

    return TRUE;
}

/*
 * AndRegionRegion - AND two regions together (offset -624)
 *
 * Keeps only the intersection of the two regions in destRegion.
 * Returns TRUE on success, FALSE on failure.
 */
static BOOL region_AndRegionRegion_abs ( register struct GfxBase * GfxBase __asm("a6"),
                                        register CONST struct Region * srcRegion __asm("a0"),
                                        register struct Region * destRegion __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_graphics: AndRegionRegion() src=0x%08lx dest=0x%08lx\n",
            (ULONG)srcRegion, (ULONG)destRegion);

    if (!destRegion)
        return FALSE;

    if (!srcRegion || !srcRegion->RegionRectangle)
    {
        /* AND with empty = empty */
        region_ClearRegion_abs(GfxBase, destRegion);
        return TRUE;
    }

    if (!destRegion->RegionRectangle)
        return TRUE;

    {
        struct Region temp_region;
        struct RegionRectangle *dest_rr;

        temp_region.bounds.MinX = 0;
        temp_region.bounds.MinY = 0;
        temp_region.bounds.MaxX = 0;
        temp_region.bounds.MaxY = 0;
        temp_region.RegionRectangle = NULL;

        for (dest_rr = destRegion->RegionRectangle; dest_rr; dest_rr = dest_rr->Next)
        {
            struct RegionRectangle *src_rr;

            for (src_rr = srcRegion->RegionRectangle; src_rr; src_rr = src_rr->Next)
            {
                struct Rectangle intersection;

                if (RectangleIntersection(&dest_rr->bounds, &src_rr->bounds, &intersection))
                {
                    if (!AppendRegionRectangle(&temp_region, &intersection))
                    {
                        region_ClearRegion_abs(GfxBase, &temp_region);
                        return FALSE;
                    }
                }
            }
        }

        region_ClearRegion_abs(GfxBase, destRegion);
        *destRegion = temp_region;
    }

    return TRUE;
}

static BOOL region_private0_abs ( register struct GfxBase * GfxBase __asm("a6"),
                                 register struct Region * region __asm("a0"),
                                 register struct Rectangle * rectangle __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_graphics: RectInRegion(region=0x%08lx, rect=0x%08lx)\n",
            (ULONG)region, (ULONG)rectangle);

    if (!region || !rectangle || !RectangleIsValid(rectangle) || !region->RegionRectangle)
        return FALSE;

    if (RectangleContains(&region->bounds, rectangle))
    {
        struct Region probe_region;
        struct RegionRectangle *rr;

        probe_region.bounds.MinX = 0;
        probe_region.bounds.MinY = 0;
        probe_region.bounds.MaxX = 0;
        probe_region.bounds.MaxY = 0;
        probe_region.RegionRectangle = NULL;

        if (!AppendRegionRectangle(&probe_region, rectangle))
            return FALSE;

        for (rr = region->RegionRectangle; rr; rr = rr->Next)
        {
            if (!region_ClearRectRegion_abs(GfxBase, &probe_region, &rr->bounds))
            {
                region_ClearRegion_abs(GfxBase, &probe_region);
                return FALSE;
            }

            if (probe_region.RegionRectangle == NULL)
            {
                region_ClearRegion_abs(GfxBase, &probe_region);
                return TRUE;
            }
        }

        region_ClearRegion_abs(GfxBase, &probe_region);
    }

    return FALSE;
}

static BOOL region_private1_abs ( register struct GfxBase * GfxBase __asm("a6"),
                                 register struct Region * region __asm("a0"),
                                 register WORD x __asm("d0"),
                                 register WORD y __asm("d1"))
{
    struct RegionRectangle *rr;

    DPRINTF(LOG_DEBUG, "_graphics: PointInRegion(region=0x%08lx, x=%d, y=%d)\n",
            (ULONG)region, x, y);

    if (!region || !region->RegionRectangle)
        return FALSE;

    if ((x < region->bounds.MinX) || (x > region->bounds.MaxX) ||
        (y < region->bounds.MinY) || (y > region->bounds.MaxY))
    {
        return FALSE;
    }

    for (rr = region->RegionRectangle; rr; rr = rr->Next)
    {
        if ((x >= rr->bounds.MinX) && (x <= rr->bounds.MaxX) &&
            (y >= rr->bounds.MinY) && (y <= rr->bounds.MaxY))
        {
            return TRUE;
        }
    }

    return FALSE;
}


/*
 * Public region entry points.  The RegionRectangles of a Region are stored
 * relative to region->bounds.MinX/MinY (graphics/regions.h; verified on
 * the reference machine).  The region_*_abs() workers above operate on
 * absolute rectangles, so the public functions convert on entry and exit.
 */
static void region_to_abs(struct Region *region)
{
    struct RegionRectangle *rr;

    if (!region)
        return;

    for (rr = region->RegionRectangle; rr; rr = rr->Next)
    {
        rr->bounds.MinX += region->bounds.MinX;
        rr->bounds.MaxX += region->bounds.MinX;
        rr->bounds.MinY += region->bounds.MinY;
        rr->bounds.MaxY += region->bounds.MinY;
    }
}

static void region_to_rel(struct Region *region)
{
    struct RegionRectangle *rr;

    if (!region)
        return;

    if (!region->RegionRectangle)
    {
        region->bounds.MinX = 0;
        region->bounds.MinY = 0;
        region->bounds.MaxX = 0;
        region->bounds.MaxY = 0;
        return;
    }

    for (rr = region->RegionRectangle; rr; rr = rr->Next)
    {
        rr->bounds.MinX -= region->bounds.MinX;
        rr->bounds.MaxX -= region->bounds.MinX;
        rr->bounds.MinY -= region->bounds.MinY;
        rr->bounds.MaxY -= region->bounds.MinY;
    }
}

static __attribute__((used)) struct Region * _graphics_NewRegion ( register struct GfxBase * GfxBase __asm("a6"))
{
    return region_NewRegion_abs(GfxBase);
}

/* (GFA-BASIC branches on Z after it: probe graphics/resultcc) */
RESULT_IN_FLAGS(_graphics_NewRegion);

static VOID _graphics_ClearRegion ( register struct GfxBase * GfxBase __asm("a6"),
                                    register struct Region * region __asm("a0"))
{
    region_ClearRegion_abs(GfxBase, region);
}

static VOID _graphics_DisposeRegion ( register struct GfxBase * GfxBase __asm("a6"),
                                      register struct Region * region __asm("a0"))
{
    region_DisposeRegion_abs(GfxBase, region);
}

static BOOL _graphics_OrRectRegion ( register struct GfxBase * GfxBase __asm("a6"),
                                     register struct Region * region __asm("a0"),
                                     register CONST struct Rectangle * rectangle __asm("a1"))
{
    BOOL result;

    region_to_abs(region);
    result = region_OrRectRegion_abs(GfxBase, region, rectangle);
    region_to_rel(region);
    return result;
}

static VOID _graphics_AndRectRegion ( register struct GfxBase * GfxBase __asm("a6"),
                                      register struct Region * region __asm("a0"),
                                      register CONST struct Rectangle * rectangle __asm("a1"))
{
    region_to_abs(region);
    region_AndRectRegion_abs(GfxBase, region, rectangle);
    region_to_rel(region);
}

static BOOL _graphics_ClearRectRegion ( register struct GfxBase * GfxBase __asm("a6"),
                                        register struct Region * region __asm("a0"),
                                        register CONST struct Rectangle * rectangle __asm("a1"))
{
    BOOL result;

    region_to_abs(region);
    result = region_ClearRectRegion_abs(GfxBase, region, rectangle);
    region_to_rel(region);
    return result;
}

static BOOL _graphics_XorRectRegion ( register struct GfxBase * GfxBase __asm("a6"),
                                      register struct Region * region __asm("a0"),
                                      register CONST struct Rectangle * rectangle __asm("a1"))
{
    BOOL result;

    region_to_abs(region);
    result = region_XorRectRegion_abs(GfxBase, region, rectangle);
    region_to_rel(region);
    return result;
}

#define REGION_REGION_WRAPPER(name)                                                         \
static BOOL _graphics_##name ( register struct GfxBase * GfxBase __asm("a6"),               \
                               register CONST struct Region * srcRegion __asm("a0"),        \
                               register struct Region * destRegion __asm("a1"))             \
{                                                                                           \
    BOOL result;                                                                            \
    struct Region *src = (struct Region *)srcRegion;                                        \
                                                                                            \
    region_to_abs(destRegion);                                                              \
    if (src != destRegion)                                                                  \
        region_to_abs(src);                                                                 \
    result = region_##name##_abs(GfxBase, srcRegion, destRegion);                           \
    if (src != destRegion)                                                                  \
        region_to_rel(src);                                                                 \
    region_to_rel(destRegion);                                                              \
    return result;                                                                          \
}

REGION_REGION_WRAPPER(OrRegionRegion)
REGION_REGION_WRAPPER(XorRegionRegion)
REGION_REGION_WRAPPER(AndRegionRegion)

/* RectInRegion() / PointInRegion(): lxa extensions in private slots (not in 3.1) */
static BOOL _graphics_private0 ( register struct GfxBase * GfxBase __asm("a6"),
                                 register struct Region * region __asm("a0"),
                                 register struct Rectangle * rectangle __asm("a1"))
{
    BOOL result;

    region_to_abs(region);
    result = region_private0_abs(GfxBase, region, rectangle);
    region_to_rel(region);
    return result;
}

static BOOL _graphics_private1 ( register struct GfxBase * GfxBase __asm("a6"),
                                 register struct Region * region __asm("a0"),
                                 register WORD x __asm("d0"),
                                 register WORD y __asm("d1"))
{
    BOOL result;

    region_to_abs(region);
    result = region_private1_abs(GfxBase, region, x, y);
    region_to_rel(region);
    return result;
}

static VOID _graphics_SetRGB4CM ( register struct GfxBase * GfxBase __asm("a6"),
                                  register struct ColorMap * colorMap __asm("a0"),
                                  register LONG index __asm("d0"),
                                  register ULONG red __asm("d1"),
                                  register ULONG green __asm("d2"),
                                  register ULONG blue __asm("d3"))
{
    /* Set a color value in the ColorMap.
     * Each color is stored as 12-bit RGB (4 bits per gun).
     */
    UWORD *ct;

    /* GCC m68k inline stubs may use move.w for the index d-register arg,
     * leaving upper 16 bits with garbage.  Sign-extend from WORD to LONG. */
    index = (LONG)(WORD)index;
    
    DPRINTF(LOG_DEBUG, "_graphics: SetRGB4CM(cm=0x%08lx, index=%ld, r=%ld, g=%ld, b=%ld)\n",
            (ULONG)colorMap, index, red, green, blue);
    
    /* Validate parameters */
    if (!colorMap || index < 0 || index >= colorMap->Count)
        return;
    
    ct = colorMap->ColorTable;
    if (!ct)
        return;
    
    /* Pack RGB into 12-bit format: 0x0RGB, preserving the top nibble.  A gun
     * of more than 4 bits runs into the next (probe graphics/rgb4wide). */
    red = (red << 8 | green << 4 | blue) & 0xFFF;
    ct[index] = (ct[index] & 0xF000) | red;

    /* AmigaOS 3.1 replicates the 4-bit value into the low bits, so a
     * 4-bit gun n reads back as n * 0x11 (verified on the reference) */
    if ((colorMap->Type > COLORMAP_TYPE_V1_2) && colorMap->LowColorBits)
    {
        ((UWORD *)colorMap->LowColorBits)[index] = red;
    }
}

static VOID __attribute__((noinline)) gfx_bltmaskbitmaprastport ( struct GfxBase * GfxBase,
        CONST struct BitMap * srcBitMap,
        LONG xSrc,
        LONG ySrc,
        struct RastPort * destRP,
        LONG xDest,
        LONG yDest,
        LONG xSize,
        LONG ySize,
        ULONG minterm,
        CONST PLANEPTR bltMask)
{
    /* GCC m68k inline stubs may use move.w for d-register args, leaving
     * upper 16 bits with garbage.  Sign-extend from WORD to LONG. */
    xSrc  = (LONG)(WORD)xSrc;
    ySrc  = (LONG)(WORD)ySrc;
    xDest = (LONG)(WORD)xDest;
    yDest = (LONG)(WORD)yDest;
    xSize = (LONG)(WORD)xSize;
    ySize = (LONG)(WORD)ySize;

    DPRINTF (LOG_DEBUG, "_graphics: BltMaskBitMapRastPort() src=0x%08lx (%ld,%ld) destRP=0x%08lx (%ld,%ld) size=%ldx%ld mt=0x%02lx mask=0x%08lx\n",
             (ULONG)srcBitMap, xSrc, ySrc, (ULONG)destRP, xDest, yDest, xSize, ySize, minterm, (ULONG)bltMask);

    if (!srcBitMap || !destRP || !destRP->BitMap)
    {
        LPRINTF (LOG_ERROR, "_graphics: BltMaskBitMapRastPort() NULL pointer\n");
        return;
    }

    /* Adjust destination coordinates for layer offset if present and clip to ClipRects */
    if (destRP->Layer)
    {
        struct Layer *layer = destRP->Layer;
        struct ClipRect *cr;
        WORD absXMin = xDest + LAYER_ORIGIN_X(layer);
        WORD absYMin = yDest + LAYER_ORIGIN_Y(layer);
        WORD absXMax = absXMin + xSize - 1;
        WORD absYMax = absYMin + ySize - 1;

        for (cr = layer->ClipRect; cr != NULL; cr = cr->Next)
        {
            WORD clipXMin;
            WORD clipYMin;
            WORD clipXMax;
            WORD clipYMax;

            if (cr->obscured && !cr->BitMap)
                continue;

            if (ClipIntersectRects(absXMin, absYMin, absXMax, absYMax,
                                   cr->bounds.MinX, cr->bounds.MinY,
                                   cr->bounds.MaxX, cr->bounds.MaxY,
                                   &clipXMin, &clipYMin, &clipXMax, &clipYMax))
            {
                if (cr->obscured && cr->BitMap)
                {
                    /* SMART_REFRESH: blit into backing store */
                    BltBitMapCoreMode(srcBitMap,
                                  (WORD)(xSrc + (clipXMin - absXMin)),
                                  (WORD)(ySrc + (clipYMin - absYMin)),
                                  cr->BitMap,
                                  (WORD)(clipXMin - cr->bounds.MinX),
                                  (WORD)(clipYMin - cr->bounds.MinY),
                                  (WORD)(clipXMax - clipXMin + 1),
                                  (WORD)(clipYMax - clipYMin + 1),
                                  (UBYTE)minterm,
                                  0xFF,
                                  bltMask,
                                  srcBitMap->BytesPerRow, 1, 0);
                }
                else
                {
                    /* Visible: blit directly to screen */
                    BltBitMapCoreMode(srcBitMap,
                                  (WORD)(xSrc + (clipXMin - absXMin)),
                                  (WORD)(ySrc + (clipYMin - absYMin)),
                                  destRP->BitMap,
                                  clipXMin,
                                  clipYMin,
                                  (WORD)(clipXMax - clipXMin + 1),
                                  (WORD)(clipYMax - clipYMin + 1),
                                  (UBYTE)minterm,
                                  0xFF,
                                  bltMask,
                                  srcBitMap->BytesPerRow, 1, 0);
                }
            }
        }
        return;
    }

    BltBitMapCoreMode(srcBitMap,
                  (WORD)xSrc,
                  (WORD)ySrc,
                  destRP->BitMap,
                  (WORD)xDest,
                  (WORD)yDest,
                  (WORD)xSize,
                  (WORD)ySize,
                  (UBYTE)minterm,
                  0xFF,
                  bltMask,
                  srcBitMap->BytesPerRow, 1, 0);
}

static VOID _graphics_BltMaskBitMapRastPort ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register CONST struct BitMap * srcBitMap __asm("a0"),
                                                        register LONG xSrc __asm("d0"),
                                                        register LONG ySrc __asm("d1"),
                                                        register struct RastPort * destRP __asm("a1"),
                                                        register LONG xDest __asm("d2"),
                                                        register LONG yDest __asm("d3"),
                                                        register LONG xSize __asm("d4"),
                                                        register LONG ySize __asm("d5"),
                                                        register ULONG minterm __asm("d6"),
                                                        register CONST PLANEPTR bltMask __asm("a2"))
{
    struct Layer *layer = destRP ? destRP->Layer : NULL;

    gfx_app_charge(1300, xSize, ySize, destRP, __builtin_return_address(0));
    if (layer)
        ObtainSemaphore(&layer->Lock);
    gfx_bltmaskbitmaprastport(GfxBase, srcBitMap, xSrc, ySrc, destRP, xDest, yDest, xSize, ySize, minterm, bltMask);
    if (layer)
        ReleaseSemaphore(&layer->Lock);
}

static APTR _graphics_GfxNew ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register ULONG gfxNodeType __asm("d0"))
{
    struct ExtendedNode *node;
    ULONG size;

    DPRINTF (LOG_DEBUG, "_graphics: GfxNew(type=%lu)\n", gfxNodeType);

    size = graphics_gfx_node_size(gfxNodeType);
    if (size == 0)
        return NULL;

    node = (struct ExtendedNode *)AllocMem(size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!node)
        return NULL;

    node->xln_Type = NT_GRAPHICS;
    node->xln_Subsystem = SS_GRAPHICS;
    node->xln_Subtype = (UBYTE)gfxNodeType;
    node->xln_Library = GfxBase;
    node->xln_Init = graphics_dummy_init;

    if (gfxNodeType == VIEW_EXTRA_TYPE)
    {
        ((struct ViewExtra *)node)->Monitor = GfxBase ? GfxBase->natural_monitor : NULL;
        ((struct ViewExtra *)node)->TopLine = 0;
    }

    return node;
}

static VOID _graphics_GfxFree ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register APTR gfxNodePtr __asm("a0"))
{
    struct ExtendedNode *node = (struct ExtendedNode *)gfxNodePtr;
    ULONG size;

    DPRINTF (LOG_DEBUG, "_graphics: GfxFree(node=0x%08lx)\n", (ULONG)gfxNodePtr);

    if (!node)
        return;

    size = graphics_gfx_node_size(node->xln_Subtype);
    if (size == 0 || node->xln_Subsystem != SS_GRAPHICS || node->xln_Type != NT_GRAPHICS)
        return;

    if (node->xln_Pred)
    {
        if (node->xln_Succ)
            ((struct ExtendedNode *)node->xln_Succ)->xln_Pred = node->xln_Pred;

        ((struct ExtendedNode *)node->xln_Pred)->xln_Succ = node->xln_Succ;
    }

    FreeMem(node, size);
}

static VOID _graphics_GfxAssociate ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register CONST APTR associateNode __asm("a0"),
                                                        register APTR gfxNodePtr __asm("a1"))
{
    struct ExtendedNode *node = (struct ExtendedNode *)gfxNodePtr;
    APTR *bucket;

    DPRINTF (LOG_DEBUG, "_graphics: GfxAssociate(ptr=0x%08lx, node=0x%08lx)\n",
             (ULONG)associateNode, (ULONG)gfxNodePtr);

    if (!associateNode || !node)
        return;

    bucket = graphics_hash_bucket_ptr(GfxBase, associateNode);
    if (!bucket)
        return;

    if (node->xln_Pred)
    {
        if (node->xln_Succ)
            ((struct ExtendedNode *)node->xln_Succ)->xln_Pred = node->xln_Pred;
        ((struct ExtendedNode *)node->xln_Pred)->xln_Succ = node->xln_Succ;
    }

    ((struct ViewExtra *)node)->View = (struct View *)associateNode;
    node->xln_Succ = (struct Node *)*bucket;
    node->xln_Pred = (struct Node *)bucket;
    if (*bucket)
        ((struct ExtendedNode *)*bucket)->xln_Pred = (struct Node *)node;
    *bucket = gfxNodePtr;
}

/* number of destination pixels BitMapScale() produces from n source pixels:
 * every i with (i * sf + off) / df < n (observed on AmigaOS 3.1) */
static UWORD gfx_scale_count(UWORD n, UWORD sf, UWORD df)
{
    ULONG off;
    if (!n)
        return 0;
    if (!sf) sf = 1;
    if (!df) df = 1;
    off = (sf > df) ? (df >> 1) : ((ULONG)(sf - 1) >> 1);
    return (UWORD)(((ULONG)n * df - 1 - off) / sf + 1);
}

static VOID _graphics_BitMapScale ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct BitScaleArgs * bsa __asm("a0"))
{
    UWORD *linePattern;
    UWORD destWidth, destHeight;
    UWORD srcX, srcY, destX, destY;
    UWORD srcWidth, srcHeight;
    struct BitMap *srcBM, *destBM;
    UWORD y, x, plane;
    
    DPRINTF (LOG_DEBUG, "_graphics: BitMapScale() bsa=0x%08lx\n", (ULONG)bsa);
    
    if (!bsa || !bsa->bsa_SrcBitMap || !bsa->bsa_DestBitMap)
        return;
    
    srcBM = bsa->bsa_SrcBitMap;
    destBM = bsa->bsa_DestBitMap;
    srcX = bsa->bsa_SrcX;
    srcY = bsa->bsa_SrcY;
    srcWidth = bsa->bsa_SrcWidth;
    srcHeight = bsa->bsa_SrcHeight;
    destX = bsa->bsa_DestX;
    destY = bsa->bsa_DestY;
    
    /* Calculate destination dimensions using scale factors */
    destWidth = gfx_scale_count(srcWidth, bsa->bsa_XSrcFactor, bsa->bsa_XDestFactor);
    destHeight = gfx_scale_count(srcHeight, bsa->bsa_YSrcFactor, bsa->bsa_YDestFactor);
    
    /* Store calculated results back in structure; AmigaOS 3.1 also notes
     * in bsa_Flags which axes shrink (bit 0 X, bit 1 Y; reference) */
    bsa->bsa_DestWidth = destWidth;
    bsa->bsa_DestHeight = destHeight;
    bsa->bsa_Flags = ((bsa->bsa_XSrcFactor > bsa->bsa_XDestFactor) ? 1 : 0) |
                     ((bsa->bsa_YSrcFactor > bsa->bsa_YDestFactor) ? 2 : 0);
    
    if (destWidth == 0 || destHeight == 0)
        return;
    
    /* Allocate line pattern buffer to precalculate Y mapping */
    linePattern = (UWORD *)AllocMem(sizeof(UWORD) * destHeight, 0);
    if (!linePattern)
        return;
    
    /*
     * Pixel mapping observed on AmigaOS 3.1: destination pixel i takes
     * source pixel (i * SrcFactor + off) / DestFactor, with
     * off = DestFactor / 2 when shrinking and (SrcFactor - 1) / 2 when
     * enlarging (or copying), independently for x and y.
     */
    {
        ULONG count = 0;
        UWORD ys = srcY;
        UWORD sf = bsa->bsa_YSrcFactor ? bsa->bsa_YSrcFactor : 1;
        UWORD df = bsa->bsa_YDestFactor ? bsa->bsa_YDestFactor : 1;
        ULONG acc = (sf > df) ? (df >> 1) : ((sf - 1) >> 1);

        while (count < destHeight) {
            linePattern[count] = ys;
            acc += sf;
            while (acc >= df) {
                acc -= df;
                ys++;
            }
            count++;
        }
    }

    /* Now perform the actual scaling, pixel by pixel */
    {
        UWORD minDepth = (srcBM->Depth < destBM->Depth) ? srcBM->Depth : destBM->Depth;
        BOOL rtg = lxa_rtg_is(srcBM) || lxa_rtg_is(destBM);
        UWORD sf = bsa->bsa_XSrcFactor ? bsa->bsa_XSrcFactor : 1;
        UWORD df = bsa->bsa_XDestFactor ? bsa->bsa_XDestFactor : 1;
        ULONG acc0 = (sf > df) ? (df >> 1) : ((sf - 1) >> 1);

        for (y = 0; y < destHeight; y++) {
            UWORD sourceY = linePattern[y];
            UWORD xs = srcX;
            ULONG acc = acc0;

            for (x = 0; x < destWidth; x++) {
                if (x)
                {
                    acc += sf;
                    while (acc >= df) {
                        acc -= df;
                        xs++;
                    }
                }
                /* RTG source or destination: the blitter path converts */
                if (rtg)
                {
                    _graphics_BltBitMap(GfxBase, srcBM, xs, sourceY, destBM, (WORD)(destX + x),
                                        (WORD)(destY + y), 1, 1, 0xc0, 0xff, NULL);
                    continue;
                }
                /* Copy pixel from source to destination for each plane */
                for (plane = 0; plane < minDepth; plane++) {
                    UBYTE *srcPlane = srcBM->Planes[plane];
                    UBYTE *destPlane = destBM->Planes[plane];
                    ULONG srcByteIdx, destByteIdx;
                    UBYTE srcBit, destBit;
                    
                    if (!srcPlane || !destPlane)
                        continue;
                    
                    /* Calculate source byte and bit */
                    srcByteIdx = sourceY * srcBM->BytesPerRow + (xs >> 3);
                    srcBit = 0x80 >> (xs & 7);
                    
                    /* Calculate destination byte and bit */
                    destByteIdx = (destY + y) * destBM->BytesPerRow + ((destX + x) >> 3);
                    destBit = 0x80 >> ((destX + x) & 7);
                    
                    /* Copy the pixel value */
                    if (srcPlane[srcByteIdx] & srcBit)
                        destPlane[destByteIdx] |= destBit;
                    else
                        destPlane[destByteIdx] &= ~destBit;
                }
            }
        }
    }
    
    FreeMem(linePattern, sizeof(UWORD) * destHeight);
}

static UWORD _graphics_ScalerDiv ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register ULONG factor __asm("d0"),
                                                        register ULONG numerator __asm("d1"),
                                                        register ULONG denominator __asm("d2"))
{
    ULONG res;
    
    DPRINTF (LOG_DEBUG, "_graphics: ScalerDiv() factor=%lu, num=%lu, denom=%lu\n",
             factor, numerator, denominator);
    
    /* Handle edge cases */
    if (factor == 0 || numerator == 0 || denominator == 0)
        return 0;
    
    /* Calculate scaled result: (factor * numerator) / denominator */
    res = (factor * numerator) / denominator;
    
    /* Minimum result is 1 if inputs were non-zero */
    if (res == 0)
        return 1;
    
    /* Round up if remainder >= half denominator */
    if (((factor * numerator) % denominator) >= ((denominator + 1) >> 1))
        res++;
    
    return (UWORD)res;
}

/*
 * Text metrics as AmigaOS 3.1 computes them (observed on the reference):
 *  - the unstyled extent of a string runs from the leftmost to the
 *    rightmost pixel any character can cover (kerning, glyph width, a
 *    fixed font's XSize cell, TxSpacing);
 *  - bold adds tf_BoldSmear on the right; italic adds Baseline / 2 on the
 *    right and (YSize - 1 - Baseline) / 2 + 1 on the left;
 *  - an empty string has a null extent (height 0, MaxX/MaxY -1).
 */
static void gfx_text_style_extra(struct RastPort *rp, struct TextFont *tf,
                                 WORD *left, WORD *right)
{
    *left = 0;
    *right = 0;
    if (rp->AlgoStyle & FSF_BOLD)
        *right += tf->tf_BoldSmear;
    if (rp->AlgoStyle & FSF_ITALIC)
    {
        *right += tf->tf_Baseline / 2;
        *left += (tf->tf_YSize - 1 - tf->tf_Baseline) / 2 + 1;
    }
}

/* unstyled extent of count characters: returns the advance width */
static WORD gfx_text_plain_extent(struct RastPort *rp, struct TextFont *tf,
                                  CONST_STRPTR string, LONG count, WORD *minx, WORD *maxx)
{
    WORD x = 0;

    *minx = 0;
    *maxx = -1;
    while (count-- > 0)
    {
        WORD idx = graphics_text_char_index(tf, *string++);
        WORD gx = x, gw;

        if ((tf->tf_Flags & FPF_PROPORTIONAL) || tf->tf_CharKern || tf->tf_CharSpace)
        {
            if (tf->tf_CharKern)
                gx += ((WORD *)tf->tf_CharKern)[idx];
            gw = tf->tf_CharLoc ? (WORD)(((ULONG *)tf->tf_CharLoc)[idx] & 0xFFFF) : tf->tf_XSize;
            x = gx + (tf->tf_CharSpace ? ((WORD *)tf->tf_CharSpace)[idx] : tf->tf_XSize);
        }
        else
        {
            gw = tf->tf_XSize;
            x += tf->tf_XSize;
        }
        x += rp->TxSpacing;

        if (gx < *minx)
            *minx = gx;
        if (gx + gw - 1 > *maxx)
            *maxx = gx + gw - 1;
        if (x < *minx)
            *minx = x;
        if (x - 1 > *maxx)
            *maxx = x - 1;
    }
    return x;
}

WORD _graphics_TextExtent ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register CONST_STRPTR string __asm("a0"),
                                                        register LONG count __asm("d0"),
                                                        register struct TextExtent * textExtent __asm("a2"))
{
    struct TextFont *tf;
    WORD width, minx, maxx, left, right;

    count = (LONG)(WORD)count;  /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_graphics: TextExtent() rp=0x%08lx, count=%ld\n", (ULONG)rp, count);

    if (!rp || !textExtent)
        return 0;

    tf = rp->Font ? rp->Font : get_default_font();

    if (count <= 0 || !string)
    {
        textExtent->te_Width = 0;
        textExtent->te_Height = 0;
        textExtent->te_Extent.MinX = 0;
        textExtent->te_Extent.MinY = 0;
        textExtent->te_Extent.MaxX = -1;
        textExtent->te_Extent.MaxY = -1;
        return 0;
    }

    width = gfx_text_plain_extent(rp, tf, string, count, &minx, &maxx);
    gfx_text_style_extra(rp, tf, &left, &right);

    textExtent->te_Width = width;
    textExtent->te_Height = tf->tf_YSize;
    textExtent->te_Extent.MinX = minx - left;
    textExtent->te_Extent.MinY = -tf->tf_Baseline;
    textExtent->te_Extent.MaxX = maxx + right;
    textExtent->te_Extent.MaxY = tf->tf_YSize - 1 - tf->tf_Baseline;

    return width;
}

ULONG _graphics_TextFit ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register CONST_STRPTR string __asm("a0"),
                                                        register ULONG strLen __asm("d0"),
                                                        register struct TextExtent * textExtent __asm("a2"),
                                                        register CONST struct TextExtent * constrainingExtent __asm("a3"),
                                                        register LONG strDirection __asm("d1"),
                                                        register ULONG constrainingBitWidth __asm("d2"),
                                                        register ULONG constrainingBitHeight __asm("d3"))
{
    /*
     * The style overhang is taken from the width first; on 3.1 that is an
     * unsigned subtraction, so a width smaller than the overhang lets the
     * whole string fit (observed).  Characters are added while the
     * unstyled extent fits the rest and the styled one the constraining
     * extent.
     */
    struct TextFont *tf;
    ULONG n = 0, i;
    WORD width = 0, minx = 0, maxx = -1, left, right;
    ULONG avail;

    strDirection = (LONG)(WORD)strDirection; /* sign-extend: GCC m68k move.w workaround */
    constrainingBitWidth &= 0xFFFF;
    constrainingBitHeight &= 0xFFFF;

    DPRINTF (LOG_DEBUG, "_graphics: TextFit() rp=0x%08lx, strLen=%lu, dir=%ld, w=%lu, h=%lu\n",
             (ULONG)rp, strLen, strDirection, constrainingBitWidth, constrainingBitHeight);

    if (!rp || !textExtent)
        return 0;

    tf = rp->Font ? rp->Font : get_default_font();
    gfx_text_style_extra(rp, tf, &left, &right);

    if (!strLen || !string || constrainingBitHeight < tf->tf_YSize ||
        (constrainingExtent &&
         (constrainingExtent->te_Extent.MinY > -tf->tf_Baseline ||
          constrainingExtent->te_Extent.MaxY < tf->tf_YSize - 1 - tf->tf_Baseline ||
          constrainingExtent->te_Height < tf->tf_YSize)))
    {
        textExtent->te_Width = 0;
        textExtent->te_Height = 0;
        textExtent->te_Extent.MinX = 0;
        textExtent->te_Extent.MinY = 0;
        textExtent->te_Extent.MaxX = 0;
        textExtent->te_Extent.MaxY = 0;
        return 0;
    }

    avail = (ULONG)((LONG)constrainingBitWidth - left - right);

    for (i = 1; i <= strLen; i++)
    {
        WORD w, mn, mx;
        CONST_STRPTR s = (strDirection < 0) ? string - (i - 1) : string;

        w = gfx_text_plain_extent(rp, tf, s, (LONG)i, &mn, &mx);
        if ((ULONG)(LONG)(mx - mn + 1) > avail)
            break;
        if (constrainingExtent &&
            (constrainingExtent->te_Extent.MinX > mn - left ||
             constrainingExtent->te_Extent.MaxX < mx + right ||
             constrainingExtent->te_Width < w))
            break;
        n = i;
        width = w;
        minx = mn;
        maxx = mx;
    }

    textExtent->te_Width = width;
    textExtent->te_Height = tf->tf_YSize;
    textExtent->te_Extent.MinX = minx - left;
    textExtent->te_Extent.MinY = -tf->tf_Baseline;
    textExtent->te_Extent.MaxX = maxx + right;
    textExtent->te_Extent.MaxY = tf->tf_YSize - 1 - tf->tf_Baseline;

    DPRINTF (LOG_DEBUG, "_graphics: TextFit() -> %lu chars fit\n", n);

    return n;
}

static APTR _graphics_GfxLookUp ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register CONST APTR associateNode __asm("a0"))
{
    struct ExtendedNode *node;
    APTR *bucket;

    DPRINTF (LOG_DEBUG, "_graphics: GfxLookUp(ptr=0x%08lx)\n", (ULONG)associateNode);

    bucket = graphics_hash_bucket_ptr(GfxBase, associateNode);
    if (!bucket)
        return NULL;

    node = (struct ExtendedNode *)*bucket;
    while (node)
    {
        if (((struct ViewExtra *)node)->View == associateNode)
            return node;

        node = (struct ExtendedNode *)node->xln_Succ;
    }

    return NULL;
}

static BOOL _graphics_VideoControl ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ColorMap * colorMap __asm("a0"),
                                                        register struct TagItem * tagarray __asm("a1"))
{
    struct TagItem *tag;
    LONG *immediate = NULL;
    ULONG result = 0;

    DPRINTF (LOG_DEBUG, "_graphics: VideoControl() cm=0x%08lx tags=0x%08lx\n",
             (ULONG)colorMap, (ULONG)tagarray);

    if (!colorMap || !tagarray)
        return 1;

    for (tag = tagarray; tag->ti_Tag != TAG_DONE; tag++)
    {
        switch (tag->ti_Tag)
        {
            case VTAG_ATTACH_CM_SET:
                /* links both ways (AmigaOS 3.1, reference) */
                colorMap->cm_vp = (struct ViewPort *)tag->ti_Data;
                if (colorMap->cm_vp)
                    colorMap->cm_vp->ColorMap = colorMap;
                break;
            case VTAG_ATTACH_CM_GET: tag->ti_Tag = VTAG_ATTACH_CM_SET; tag->ti_Data = (ULONG)colorMap->cm_vp; break;
            case VTAG_VIEWPORTEXTRA_SET: colorMap->cm_vpe = (struct ViewPortExtra *)tag->ti_Data; break;
            case VTAG_VIEWPORTEXTRA_GET: tag->ti_Tag = VTAG_VIEWPORTEXTRA_SET; tag->ti_Data = (ULONG)colorMap->cm_vpe; break;
            case VTAG_NORMAL_DISP_SET: colorMap->NormalDisplayInfo = (APTR)tag->ti_Data; break;
            case VTAG_NORMAL_DISP_GET: tag->ti_Tag = VTAG_NORMAL_DISP_SET; tag->ti_Data = (ULONG)colorMap->NormalDisplayInfo; break;
            case VTAG_COERCE_DISP_SET: colorMap->CoerceDisplayInfo = (APTR)tag->ti_Data; break;
            case VTAG_COERCE_DISP_GET: tag->ti_Tag = VTAG_COERCE_DISP_SET; tag->ti_Data = (ULONG)colorMap->CoerceDisplayInfo; break;
            /* playfield 1 is Bp_1_base, playfield 2 Bp_0_base (AmigaOS 3.1,
             * reference) */
            case VTAG_PF1_BASE_SET: colorMap->Bp_1_base = (UWORD)tag->ti_Data; break;
            case VTAG_PF1_BASE_GET: tag->ti_Tag = VTAG_PF1_BASE_SET; tag->ti_Data = colorMap->Bp_1_base; break;
            case VTAG_PF2_BASE_SET: colorMap->Bp_0_base = (UWORD)tag->ti_Data; break;
            case VTAG_PF2_BASE_GET: tag->ti_Tag = VTAG_PF2_BASE_SET; tag->ti_Data = colorMap->Bp_0_base; break;
            case VTAG_SPEVEN_BASE_SET: colorMap->SpriteBase_Even = (UWORD)tag->ti_Data; break;
            case VTAG_SPEVEN_BASE_GET: tag->ti_Tag = VTAG_SPEVEN_BASE_SET; tag->ti_Data = colorMap->SpriteBase_Even; break;
            case VTAG_SPODD_BASE_SET: colorMap->SpriteBase_Odd = (UWORD)tag->ti_Data; break;
            case VTAG_SPODD_BASE_GET: tag->ti_Tag = VTAG_SPODD_BASE_SET; tag->ti_Data = colorMap->SpriteBase_Odd; break;
            case VTAG_BORDERSPRITE_SET: colorMap->Flags |= BORDERSPRITES; break;
            case VTAG_BORDERSPRITE_CLR: colorMap->Flags &= ~BORDERSPRITES; break;
            case VTAG_BORDERSPRITE_GET:
                /* the state is reported in the tag only (reference) */
                tag->ti_Tag = (colorMap->Flags & BORDERSPRITES) ? VTAG_BORDERSPRITE_SET : VTAG_BORDERSPRITE_CLR;
                break;
            case VTAG_SPRITERESN_SET: colorMap->SpriteResolution = (UBYTE)tag->ti_Data; break;
            case VTAG_SPRITERESN_GET: tag->ti_Tag = VTAG_SPRITERESN_SET; tag->ti_Data = colorMap->SpriteResolution; break;
            case VTAG_DEFSPRITERESN_SET: colorMap->SpriteResDefault = (UBYTE)tag->ti_Data; break;
            case VTAG_DEFSPRITERESN_GET: tag->ti_Tag = VTAG_DEFSPRITERESN_SET; tag->ti_Data = colorMap->SpriteResDefault; break;
            case VTAG_BORDERBLANK_SET: colorMap->Flags |= BORDER_BLANKING; break;
            case VTAG_BORDERBLANK_CLR: colorMap->Flags &= ~BORDER_BLANKING; break;
            case VTAG_BORDERBLANK_GET:
                /* the state is reported in the tag only (reference) */
                tag->ti_Tag = (colorMap->Flags & BORDER_BLANKING) ? VTAG_BORDERBLANK_SET : VTAG_BORDERBLANK_CLR;
                break;
            case VTAG_BORDERNOTRANS_SET: colorMap->Flags |= BORDER_NOTRANSPARENCY; break;
            case VTAG_BORDERNOTRANS_CLR: colorMap->Flags &= ~BORDER_NOTRANSPARENCY; break;
            case VTAG_BORDERNOTRANS_GET:
                /* the state is reported in the tag only (reference) */
                tag->ti_Tag = (colorMap->Flags & BORDER_NOTRANSPARENCY) ? VTAG_BORDERNOTRANS_SET : VTAG_BORDERNOTRANS_CLR;
                break;
            case VTAG_IMMEDIATE: immediate = (LONG *)tag->ti_Data; break;
            case VTAG_FULLPALETTE_SET: colorMap->AuxFlags |= CMAF_FULLPALETTE; break;
            case VTAG_FULLPALETTE_CLR: colorMap->AuxFlags &= ~CMAF_FULLPALETTE; break;
            case VTAG_FULLPALETTE_GET:
                /* VTAG_FULLPALETTE_SET with the state as a boolean (reference) */
                tag->ti_Tag = VTAG_FULLPALETTE_SET;
                tag->ti_Data = (colorMap->AuxFlags & CMAF_FULLPALETTE) ? (ULONG)-1 : 0;
                break;
            case VC_IntermediateCLUpdate:
                if (tag->ti_Data) colorMap->AuxFlags &= ~CMAF_NO_INTERMED_UPDATE;
                else colorMap->AuxFlags |= CMAF_NO_INTERMED_UPDATE;
                break;
            case VC_IntermediateCLUpdate_Query: *((ULONG *)tag->ti_Data) = (colorMap->AuxFlags & CMAF_NO_INTERMED_UPDATE) ? 0 : (ULONG)-1; break;
            case VC_NoColorPaletteLoad:
                if (tag->ti_Data) colorMap->AuxFlags |= CMAF_NO_COLOR_LOAD;
                else colorMap->AuxFlags &= ~CMAF_NO_COLOR_LOAD;
                break;
            case VC_NoColorPaletteLoad_Query: *((ULONG *)tag->ti_Data) = (colorMap->AuxFlags & CMAF_NO_COLOR_LOAD) ? (ULONG)-1 : 0; break;
            case VC_DUALPF_Disable:
                if (tag->ti_Data) colorMap->AuxFlags |= CMAF_DUALPF_DISABLE;
                else colorMap->AuxFlags &= ~CMAF_DUALPF_DISABLE;
                break;
            case VC_DUALPF_Disable_Query: *((ULONG *)tag->ti_Data) = (colorMap->AuxFlags & CMAF_DUALPF_DISABLE) ? (ULONG)-1 : 0; break;
            case VTAG_USERCLIP_SET: colorMap->Flags |= USER_COPPER_CLIP; break;
            case VTAG_USERCLIP_CLR: colorMap->Flags &= ~USER_COPPER_CLIP; break;
            case VTAG_USERCLIP_GET:
                /* the state is reported in the tag only (reference) */
                tag->ti_Tag = (colorMap->Flags & USER_COPPER_CLIP) ? VTAG_USERCLIP_SET : VTAG_USERCLIP_CLR;
                break;
            case VTAG_BATCH_CM_SET: colorMap->Flags |= VIDEOCONTROL_BATCH; break;
            case VTAG_BATCH_CM_CLR: colorMap->Flags &= ~VIDEOCONTROL_BATCH; break;
            case VTAG_BATCH_CM_GET:
                /* the state is reported in the tag only (reference) */
                tag->ti_Tag = (colorMap->Flags & VIDEOCONTROL_BATCH) ? VTAG_BATCH_CM_SET : VTAG_BATCH_CM_CLR;
                break;
            case VTAG_BATCH_ITEMS_SET: colorMap->cm_batch_items = (struct TagItem *)tag->ti_Data; break;
            case VTAG_BATCH_ITEMS_ADD: break;
            case VTAG_BATCH_ITEMS_GET: tag->ti_Tag = VTAG_BATCH_ITEMS_SET; tag->ti_Data = (ULONG)colorMap->cm_batch_items; break;
            case VTAG_VPMODEID_SET: colorMap->VPModeID = tag->ti_Data; break;
            case VTAG_VPMODEID_CLR: colorMap->VPModeID = INVALID_ID; break;
            case VTAG_VPMODEID_GET:
                /* always VTAG_VPMODEID_SET, INVALID_ID when cleared (reference) */
                tag->ti_Tag = VTAG_VPMODEID_SET;
                tag->ti_Data = colorMap->VPModeID;
                break;
            default:
                /* unknown tags are ignored (AmigaOS 3.1, reference) */
                break;
        }
    }

    /* the changes take effect at once only for a ColorMap attached to a
     * ViewPort; otherwise the flag tells the caller to remake the display
     * (AmigaOS 3.1, reference) */
    if (immediate)
        *immediate = colorMap->cm_vp ? 0 : 1;

    return result;
}

/*
 * graphics_init_monitor_list() — populate GfxBase->MonitorList at coldstart.
 *
 * lxa emulates a PAL machine without DEVS:Monitors.  On such a system
 * AmigaOS 3.1 (verified on the reference machine) lists exactly one
 * MonitorSpec, the native "pal.monitor" (NT_GRAPHICS, ratioh/ratiov =
 * RATIO_UNITY, ms_OpenCount 1 held by the system), which is also
 * GfxBase->natural_monitor and GfxBase->default_monitor.  "default.monitor"
 * is resolved to the default monitor by OpenMonitor(); further monitors
 * (ntsc.monitor, ...) only appear when their DEVS:Monitors driver runs.
 *
 * The MonitorSpec function vectors (ms_transform, ms_translate, ms_scale,
 * ms_MrgCop, ms_LoadView, ms_KillView) are NULL: they are internal helpers
 * that applications never call.
 */
static const char _g_pal_monitor_name[]     = PAL_MONITOR_NAME;

static void _init_monitor_spec(struct MonitorSpec *ms, const char *name,
                               UWORD flags, UWORD totalRows, UWORD beamCon0)
{
    /* Zero the whole struct first — many fields are intentionally NULL/0. */
    {
        UBYTE *p = (UBYTE *)ms;
        UBYTE *e = p + sizeof(struct MonitorSpec);
        while (p < e) *p++ = 0;
    }
    ms->ms_Node.xln_Type      = NT_GRAPHICS;
    ms->ms_Node.xln_Name      = (char *)name;
    ms->ms_Node.xln_Subsystem = SS_GRAPHICS;
    ms->ms_Node.xln_Subtype   = MONITOR_SPEC_TYPE;
    ms->ms_Flags              = flags;
    ms->ratioh                = RATIO_UNITY;
    ms->ratiov                = RATIO_UNITY;
    ms->total_rows            = totalRows;
    ms->total_colorclocks     = STANDARD_COLORCLOCKS;
    ms->DeniseMaxDisplayColumn= STANDARD_DENISE_MAX;
    ms->DeniseMinDisplayColumn= STANDARD_DENISE_MIN;
    ms->BeamCon0              = beamCon0;
    ms->min_row               = (totalRows == STANDARD_PAL_ROWS) ? MIN_PAL_ROW : MIN_NTSC_ROW;
    ms->ms_OpenCount          = 1;                  /* held by the system */
    /* Initialize the per-monitor DisplayInfoDataBase as an empty list so
     * code that walks it doesn't crash.  Real AmigaOS populates it lazily. */
    NEWLIST(&ms->DisplayInfoDataBase);
}

void graphics_init_monitor_list(struct GfxBase *gfxBase)
{
    struct MonitorSpec *ms_pal;

    if (gfxBase == NULL)
    {
        DPRINTF(LOG_ERROR, "graphics_init_monitor_list: NULL GfxBase\n");
        return;
    }

    NEWLIST(&gfxBase->MonitorList);

    ms_pal = (struct MonitorSpec *)AllocMem(sizeof(struct MonitorSpec), MEMF_PUBLIC | MEMF_CLEAR);
    if (!ms_pal)
    {
        DPRINTF(LOG_ERROR, "graphics_init_monitor_list: AllocMem failed\n");
        return;
    }

    _init_monitor_spec(ms_pal, _g_pal_monitor_name,
                       MSF_REQUEST_PAL,
                       STANDARD_PAL_ROWS,
                       STANDARD_PAL_BEAMCON);
    AddTail(&gfxBase->MonitorList, (struct Node *)ms_pal);

    gfxBase->natural_monitor = (struct MonitorSpec *)ms_pal;
    gfxBase->default_monitor = (struct MonitorSpec *)ms_pal;

    /* RTG: Picasso96 adds one MonitorSpec per board resolution in front of
     * pal.monitor ("P96-0:UAE: 800x 600", ..., flags 0x0004; reference
     * `rtg` profile, tests/probes/rtg/modes) */
    if (graphics_rtg_call(RTG_OP_ENABLED, 0, 0, 0, 0))
    {
        ULONG i;

        for (i = 0; ; i++)
        {
            struct MonitorSpec *ms;
            char *name;
            ULONG rc;

            ms = (struct MonitorSpec *)AllocMem(sizeof(struct MonitorSpec) + 32, MEMF_PUBLIC | MEMF_CLEAR);
            if (!ms)
                break;
            name = (char *)(ms + 1);
            rc = graphics_rtg_call(RTG_OP_MONITOR, i, (ULONG)name, 0, 0);
            if (!rc)
            {
                FreeMem(ms, sizeof(struct MonitorSpec) + 32);
                break;
            }
            _init_monitor_spec(ms, name, 0x0004, (UWORD)(rc >> 16), 0);
            ms->total_colorclocks = (UWORD)rc;
            ms->min_row = 0;
            ms->DeniseMaxDisplayColumn = 0;
            ms->DeniseMinDisplayColumn = 0;
            AddHead(&gfxBase->MonitorList, (struct Node *)ms);
            graphics_rtg_call(RTG_OP_SET_MONITOR, i, (ULONG)ms, 0, 0);
        }
    }

    DPRINTF(LOG_INFO, "graphics_init_monitor_list: pal.monitor registered\n");
}

static struct MonitorSpec *graphics_find_monitor_by_name(struct GfxBase *GfxBase, CONST_STRPTR name)
{
    struct Node *n;

    if (strcmp((char *)name, DEFAULT_MONITOR_NAME) == 0)
        return (struct MonitorSpec *)GfxBase->default_monitor;

    for (n = GfxBase->MonitorList.lh_Head; n && n->ln_Succ; n = n->ln_Succ)
    {
        if (n->ln_Name && strcmp((char *)n->ln_Name, (char *)name) == 0)
            return (struct MonitorSpec *)n;
    }

    return NULL;
}

static struct MonitorSpec * _graphics_OpenMonitor ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register CONST_STRPTR monitorName __asm("a1"),
                                                        register ULONG displayID __asm("d0"))
{
    /*
     * OpenMonitor() returns the MonitorSpec for a monitor name or a display
     * mode ID and bumps its open count (AmigaOS 3.1 behaviour, verified on
     * the reference machine):
     *   - a name is looked up in MonitorList; "default.monitor" is the
     *     default monitor;
     *   - OpenMonitor(NULL, 0) and IDs of the default monitor return the
     *     default monitor;
     *   - other IDs must be valid modes of a monitor in MonitorList
     *     (e.g. NTSC IDs fail without ntsc.monitor, PAL|1 is no mode).
     */
    struct MonitorSpec *result = NULL;

    if (GfxBase == NULL)
        return NULL;

    if (monitorName != NULL)
    {
        result = graphics_find_monitor_by_name(GfxBase, monitorName);
    }
    else if (displayID == 0 ||
             (displayID != INVALID_ID && (displayID & MONITOR_ID_MASK) == DEFAULT_MONITOR_ID &&
              graphics_display_id_is_known(displayID)))
    {
        result = (struct MonitorSpec *)GfxBase->default_monitor;
    }
    else if (displayID != INVALID_ID && graphics_display_id_is_known(displayID))
    {
        if (!graphics_is_native_monitor(displayID))
            result = (struct MonitorSpec *)graphics_rtg_call(RTG_OP_MONITOR_OF, displayID, 0, 0, 0);
        else if ((displayID & MONITOR_ID_MASK) == PAL_MONITOR_ID)
            result = graphics_find_monitor_by_name(GfxBase, (CONST_STRPTR)PAL_MONITOR_NAME);
        else if ((displayID & MONITOR_ID_MASK) == NTSC_MONITOR_ID)
            result = graphics_find_monitor_by_name(GfxBase, (CONST_STRPTR)NTSC_MONITOR_NAME);
    }

    if (result)
        result->ms_OpenCount++;

    DPRINTF(LOG_DEBUG, "_graphics: OpenMonitor(name='%s', id=0x%08lx) = 0x%08lx\n",
            monitorName ? (char *)monitorName : "(null)", displayID, (ULONG)result);
    return result;
}

static BOOL _graphics_CloseMonitor ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct MonitorSpec * monitorSpec __asm("a0"))
{
    /*
     * CloseMonitor() drops the open count of a MonitorSpec.  AmigaOS 3.1
     * returns FALSE (no error) for a MonitorSpec and TRUE for NULL; the
     * system monitors stay in MonitorList (verified on the reference).
     */
    if (!monitorSpec)
        return TRUE;

    if (monitorSpec->ms_OpenCount > 0)
        monitorSpec->ms_OpenCount--;

    DPRINTF (LOG_DEBUG, "_graphics: CloseMonitor() monitorSpec=0x%08lx newCount=%d\n",
             (ULONG)monitorSpec, monitorSpec->ms_OpenCount);
    return FALSE;
}

static DisplayInfoHandle _graphics_FindDisplayInfo ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register ULONG displayID __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_graphics: FindDisplayInfo() displayID=0x%08lx\n", displayID);

    /* INVALID_ID is never a valid display ID — always reject explicitly. */
    if (displayID == INVALID_ID || !graphics_display_id_exists(displayID))
        return (DisplayInfoHandle)0;

    if (!graphics_display_id_is_known(displayID))
    {
        /* Phase 129: Virtualize unknown IDs to a known physical mode handle */
        ULONG virt = graphics_virtualize_display_id(displayID);
        DPRINTF(LOG_DEBUG, "_graphics: FindDisplayInfo() unknown ID -> virtualized to 0x%08lx\n", virt);
        return (DisplayInfoHandle)(virt + 1);
    }

    return (DisplayInfoHandle)(displayID + 1);
}

/* NextDisplayInfo() order of AmigaOS 3.1 on the reference A4000 (PAL,
 * no DEVS:Monitors): the default monitor's modes, then pal.monitor's;
 * NTSC modes are not listed (no ntsc.monitor).  Captured from the
 * reference by a relay trace of reqtools' screen-mode requester (ASM-One)
 * and locked by tests/probes/intuition/screenmodes. */
static const ULONG g_next_display_ids[] = {
    0x00000, 0x08000, 0x08020, 0x00800, 0x00080, 0x00004, 0x08004, 0x08024,
    0x00804, 0x00084, 0x00400, 0x08400, 0x08420, 0x00404, 0x08404, 0x08424,
    0x00440, 0x08440, 0x08460, 0x00444, 0x08444, 0x08464, 0x08800, 0x08820,
    0x08804, 0x08824, 0x08080, 0x080a0, 0x08084, 0x080a4, 0x00008, 0x00808,
    0x00088, 0x08808, 0x21000, 0x29000, 0x29020, 0x21800, 0x21080, 0x21004,
    0x29004, 0x29024, 0x21804, 0x21084, 0x21400, 0x29400, 0x29420, 0x21404,
    0x29404, 0x29424, 0x21440, 0x29440, 0x29460, 0x21444, 0x29444, 0x29464,
    0x29800, 0x29820, 0x29804, 0x29824, 0x29080, 0x290a0, 0x29084, 0x290a4,
    0x21008, 0x21808, 0x21088, 0x29808,
};

static ULONG _graphics_NextDisplayInfo ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register ULONG displayID __asm("d0"))
{
    ULONG i;

    DPRINTF (LOG_DEBUG, "_graphics: NextDisplayInfo() displayID=0x%08lx\n", displayID);

    if (displayID == INVALID_ID)
        return g_next_display_ids[0];

    /* the RTG modes follow the native ones (reference `rtg` profile) */
    if (!graphics_is_native_monitor(displayID))
        return graphics_rtg_call(RTG_OP_NEXT_ID, displayID, 0, 0, 0);

    for (i = 0; i < (sizeof(g_next_display_ids) / sizeof(g_next_display_ids[0])); i++)
    {
        if (g_next_display_ids[i] == displayID)
        {
            if (i + 1 < (sizeof(g_next_display_ids) / sizeof(g_next_display_ids[0])))
                return g_next_display_ids[i + 1];
            return graphics_rtg_call(RTG_OP_NEXT_ID, INVALID_ID, 0, 0, 0);
        }
    }

    return INVALID_ID;
}

static VOID _graphics_private2 ( register struct GfxBase * GfxBase __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_graphics", "private2");
}

static VOID _graphics_private3 ( register struct GfxBase * GfxBase __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_graphics", "private3");
}

static ULONG _graphics_GetDisplayInfoData ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register CONST DisplayInfoHandle handle __asm("a0"),
                                                        register APTR buf __asm("a1"),
                                                        register ULONG size __asm("d0"),
                                                        register ULONG tagID __asm("d1"),
                                                        register ULONG displayID __asm("d2"));

static VOID graphics_clip_rect(struct Rectangle *r, const struct Rectangle *max)
{
    if (r->MinX < max->MinX) r->MinX = max->MinX;
    if (r->MinY < max->MinY) r->MinY = max->MinY;
    if (r->MaxX > max->MaxX) r->MaxX = max->MaxX;
    if (r->MaxY > max->MaxY) r->MaxY = max->MaxY;
}

/* SetDisplayInfoData() (-750, system private in AmigaOS 3.1): writes data
 * back to the display database.  lxa keeps the text and standard overscan
 * of DTAG_DIMS (Phase 236: overscan preferences, applied by IPrefs through
 * intuition); both are clipped to the mode's maximum overscan, as on the
 * reference.  Returns the size used, 0 for data it does not keep. */
static ULONG _graphics_SetDisplayInfoData ( register struct GfxBase * GfxBase __asm("a6"),
                                            register CONST DisplayInfoHandle handle __asm("a0"),
                                            register APTR buf __asm("a1"),
                                            register ULONG size __asm("d0"),
                                            register ULONG tagID __asm("d1"),
                                            register ULONG displayID __asm("d2"))
{
    const struct DimensionInfo *in = (const struct DimensionInfo *)buf;
    struct DimensionInfo cur;
    struct GfxOscanPrefs *op;
    struct Rectangle txt, std;
    ULONG id;
    WORD xscale;
    BOOL lace;

    if (displayID == INVALID_ID)
        displayID = handle ? ((ULONG)handle) - 1 : INVALID_ID;
    if (!buf || tagID != DTAG_DIMS || displayID == INVALID_ID ||
        size < (ULONG)((UBYTE *)&in->VideoOScan - (UBYTE *)in))
        return 0;
    if (!_graphics_GetDisplayInfoData(GfxBase, NULL, (APTR)&cur, sizeof(cur), DTAG_DIMS, displayID))
        return 0;
    if (!g_oscan_prefs)
    {
        g_oscan_prefs = AllocMem(sizeof(struct GfxOscanPrefs) * GFX_OSCAN_MONITORS, MEMF_PUBLIC | MEMF_CLEAR);
        if (!g_oscan_prefs)
            return 0;
    }

    txt = in->TxtOScan;
    std = in->StdOScan;
    graphics_clip_rect(&txt, &cur.MaxOScan);
    graphics_clip_rect(&std, &cur.MaxOScan);
    if (txt.MaxX <= txt.MinX || txt.MaxY <= txt.MinY || std.MaxX <= std.MinX || std.MaxY <= std.MinY)
        return 0;

    id = cur.Header.DisplayID;
    xscale = graphics_display_xscale(id);
    lace = (id & LACE) ? TRUE : FALSE;
    op = &g_oscan_prefs[graphics_oscan_slot(id)];
    graphics_oscan_rect(&op->txt, &txt, xscale, lace, FALSE);
    graphics_oscan_rect(&op->std, &std, xscale, lace, FALSE);
    op->valid = TRUE;
    return size;
}

static ULONG _graphics_GetDisplayInfoData ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register CONST DisplayInfoHandle handle __asm("a0"),
                                                        register APTR buf __asm("a1"),
                                                        register ULONG size __asm("d0"),
                                                        register ULONG tagID __asm("d1"),
                                                        register ULONG displayID __asm("d2"))
{
    ULONG actualDisplayID;
    UWORD width;
    UWORD height;
    
    DPRINTF (LOG_DEBUG, "_graphics: GetDisplayInfoData() handle=0x%08lx buf=0x%08lx size=%lu tagID=0x%08lx displayID=0x%08lx\n",
             (ULONG)handle, (ULONG)buf, size, tagID, displayID);
    
    if (!buf || size == 0)
        return 0;
    
    /* the ID is used only without a handle (graphics.doc; Final Writer
     * passes its handles with ID 0) */
    if (handle)
    {
        actualDisplayID = ((ULONG)handle) - 1;
    }
    else if (displayID != INVALID_ID)
    {
        actualDisplayID = displayID;
    }
    else
    {
        return 0;
    }

    if (!graphics_display_id_exists(actualDisplayID))
        return 0;
    if (!graphics_is_native_monitor(actualDisplayID))
        return graphics_rtg_call(RTG_OP_INFO, actualDisplayID, tagID, (ULONG)buf, size);

    if (!graphics_display_id_is_known(actualDisplayID))
    {
        /* Phase 129: Virtualize unknown mode IDs — map to the closest
         * known physical mode so that apps probing exotic mode IDs still
         * get plausible DimensionInfo / DisplayInfo rather than a hard 0. */
        actualDisplayID = graphics_virtualize_display_id(actualDisplayID);
        DPRINTF(LOG_DEBUG, "_graphics: GetDisplayInfoData() unknown ID → virtualized to 0x%08lx\n",
                actualDisplayID);
    }

    /* Mode IDs of the default monitor describe the native monitor: lxa
     * emulates a PAL machine (AmigaOS 3.1 reports e.g. PAL|LORES for
     * LORES_KEY, verified on the reference machine). */
    if ((actualDisplayID & MONITOR_ID_MASK) == DEFAULT_MONITOR_ID)
        actualDisplayID |= PAL_MONITOR_ID;

    lxa_memset(buf, 0, size);
    width = graphics_display_nominal_width(actualDisplayID);
    height = graphics_display_nominal_height(actualDisplayID);

    /*
     * The values below follow AmigaOS 3.1 on the reference machine.  The
     * structures are filled only up to the V39 sizes the reference reports
     * (DisplayInfo 48, DimensionInfo 66, MonitorInfo 88 bytes).
     */
    switch (tagID)
    {
        case DTAG_DISP:
        {
            struct DisplayInfo di;
            BOOL is_ntsc = ((actualDisplayID & MONITOR_ID_MASK) == NTSC_MONITOR_ID);
            WORD xscale = graphics_display_xscale(actualDisplayID);

            lxa_memset(&di, 0, sizeof(di));
            di.Header.StructID = DTAG_DISP;
            di.Header.DisplayID = actualDisplayID;
            di.Header.SkipID = TAG_SKIP;
            di.Header.Length = graphics_query_header_length(sizeof(di));
            di.NotAvailable = graphics_display_id_not_available(actualDisplayID);
            /* PAL, sprites, genlock, WB, draggable, beamsync, attached /
             * resolution / border / base / priority sprite features, dbuffer */
            di.PropertyFlags = 0x001cebe0UL;
            if (is_ntsc)
                di.PropertyFlags &= ~DIPF_IS_PAL;
            if (xscale == 4)
                di.PropertyFlags |= DIPF_IS_ECS;
            if (actualDisplayID & LACE)
                di.PropertyFlags |= DIPF_IS_LACE;
            if (actualDisplayID & HAM)
            {
                di.PropertyFlags = (di.PropertyFlags & ~(DIPF_IS_WB | DIPF_IS_ECS)) | DIPF_IS_HAM;
                if (xscale > 1)
                    di.PropertyFlags |= DIPF_IS_AA;
            }
            if ((actualDisplayID & EXTRAHALFBRITE_KEY) == EXTRAHALFBRITE_KEY)
            {
                di.PropertyFlags = (di.PropertyFlags & ~(DIPF_IS_WB | DIPF_IS_ECS)) | DIPF_IS_EXTRAHALFBRITE;
                if (xscale > 1)
                    di.PropertyFlags |= DIPF_IS_AA;
            }
            /* dual playfield (0x400) and playfield 2 priority (0x40)
             * modes are not Workbench modes (tests/probes/graphics/modedb) */
            if (actualDisplayID & DUALPF)
            {
                di.PropertyFlags = (di.PropertyFlags & ~DIPF_IS_WB) | DIPF_IS_DUALPF;
                if (actualDisplayID & 0x40)       /* PF2PRI */
                    di.PropertyFlags |= DIPF_IS_PF2PRI;
            }
            /* scan-doubled modes (0x8: 128 lines) need AA */
            if (actualDisplayID & 0x8)
                di.PropertyFlags = (di.PropertyFlags & ~DIPF_IS_WB) | DIPF_IS_AA | DIPF_IS_SCANDBL;
            di.Resolution.x = (WORD)(44 / xscale);
            di.Resolution.y = is_ntsc ? 52 : 44;
            if (actualDisplayID & LACE)
                di.Resolution.y /= 2;
            if (actualDisplayID & 0x8)
                di.Resolution.y *= 2;
            di.PixelSpeed = (UWORD)(280 / (xscale * 2));
            di.NumStdSprites = 8;
            /* AGA: every mode has the 24-bit palette (probe graphics/modedb:
             * PaletteRange 65535, 8 bits per gun; DPaint shows "256 of
             * 16777216") */
            di.PaletteRange = 65535;
            di.SpriteResolution.x = (xscale == 4) ? 22 : 44;   /* SHIRES sprites are hires */
            di.SpriteResolution.y = is_ntsc ? 52 : 44;
            di.RedBits = 8;
            di.GreenBits = 8;
            di.BlueBits = 8;

            return graphics_copy_query(buf, size, &di, 48);
        }

        case DTAG_DIMS:
        {
            struct DimensionInfo dims;
            WORD xscale = graphics_display_xscale(actualDisplayID);
            WORD yscale = (actualDisplayID & LACE) ? 2 : 1;

            lxa_memset(&dims, 0, sizeof(dims));
            dims.Header.StructID = DTAG_DIMS;
            dims.Header.DisplayID = actualDisplayID;
            dims.Header.SkipID = TAG_SKIP;
            dims.Header.Length = graphics_query_header_length(sizeof(dims));
            dims.MaxDepth = ((actualDisplayID & EXTRAHALFBRITE_KEY) == EXTRAHALFBRITE_KEY) ? 6 : 8;
            dims.MinRasterWidth  = (UWORD)(16 * xscale);
            dims.MinRasterHeight = 1;
            dims.MaxRasterWidth  = 16368;
            dims.MaxRasterHeight = 16384;
            dims.Nominal.MinX = 0;
            dims.Nominal.MinY = 0;
            dims.Nominal.MaxX = width - 1;
            dims.Nominal.MaxY = height - 1;
            dims.TxtOScan = dims.Nominal;
            dims.StdOScan = dims.Nominal;
            dims.MaxOScan.MinX = (WORD)(-36 * xscale);
            /* AmigaOS 3.1 reference (tests/probes/graphics/colormap):
             * PAL -15..+12 lines, NTSC -23..+18 lines */
            {
                BOOL ntsc = ((actualDisplayID & MONITOR_ID_MASK) == NTSC_MONITOR_ID);
                WORD yden = (actualDisplayID & 0x8) ? 2 : 1;     /* scan-doubled */
                dims.MaxOScan.MinY = (WORD)((ntsc ? -23 : -15) * yscale / yden);
                dims.MaxOScan.MaxY = (WORD)(height - 1 + (ntsc ? 18 : 12) * yscale / yden);
            }
            dims.MaxOScan.MaxX = (WORD)(width - 1 + 6 * xscale);
            dims.VideoOScan = dims.MaxOScan;
            dims.VideoOScan.MaxX = (WORD)(width - 1 + 12 * xscale);
            if (g_oscan_prefs && g_oscan_prefs[graphics_oscan_slot(actualDisplayID)].valid)
            {
                const struct GfxOscanPrefs *op = &g_oscan_prefs[graphics_oscan_slot(actualDisplayID)];
                BOOL lace = (actualDisplayID & LACE) ? TRUE : FALSE;

                graphics_oscan_rect(&dims.TxtOScan, &op->txt, xscale, lace, TRUE);
                graphics_oscan_rect(&dims.StdOScan, &op->std, xscale, lace, TRUE);
            }

            return graphics_copy_query(buf, size, &dims, 66);
        }

        case DTAG_MNTR:
        {
            struct MonitorInfo mon;
            BOOL is_ntsc = ((actualDisplayID & MONITOR_ID_MASK) == NTSC_MONITOR_ID);

            lxa_memset(&mon, 0, sizeof(mon));
            mon.Header.StructID = DTAG_MNTR;
            mon.Header.DisplayID = actualDisplayID;
            mon.Header.SkipID = TAG_SKIP;
            mon.Header.Length = graphics_query_header_length(sizeof(mon));
            mon.Mspc = is_ntsc ? NULL : (struct MonitorSpec *)GfxBase->natural_monitor;
            /* The monitor's view, the same for every mode of a monitor
             * (AmigaOS 3.1 on the reference, probes graphics/mntrdb and
             * exec/machine): view origin 129,44 in colour clocks/lines,
             * movable over 93..136 horizontally and, below the vertical
             * blank (MinRow), over 29..57 (PAL) or 21..63 (NTSC); mouse
             * ticks are half the view resolution horizontally. */
            mon.ViewPosition.x = 129;
            mon.ViewPosition.y = 44;
            mon.ViewResolution.x = 44;
            mon.ViewResolution.y = is_ntsc ? 52 : 44;
            mon.MinRow = is_ntsc ? 21 : 29;
            mon.ViewPositionRange.MinX = 93;
            mon.ViewPositionRange.MinY = mon.MinRow;
            mon.ViewPositionRange.MaxX = 136;
            mon.ViewPositionRange.MaxY = is_ntsc ? 63 : 57;
            mon.TotalRows = graphics_display_total_rows(actualDisplayID);
            mon.TotalColorClocks = STANDARD_COLORCLOCKS;
            mon.Compatibility = MCOMPAT_MIXED;
            mon.MouseTicks.x = 22;
            mon.MouseTicks.y = is_ntsc ? 26 : 22;
            mon.DefaultViewPosition = mon.ViewPosition;
            mon.PreferredModeID = (actualDisplayID & MONITOR_ID_MASK) | HIRES_KEY;

            return graphics_copy_query(buf, size, &mon, 88);
        }

        case DTAG_NAME:
            /* AmigaOS 3.1 without DEVS:Monitors: the ROM display database
             * has no NameInfo (reference: tests/probes/intuition/
             * screenmodes; reqtools' screen-mode requester builds its own
             * names then - with names it lays out differently) */
            return 0;

        default:
            DPRINTF (LOG_DEBUG, "_graphics: GetDisplayInfoData() unknown tagID=0x%08lx\n", tagID);
            return 0;
    }
}

static VOID _graphics_FontExtent ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register CONST struct TextFont * font __asm("a0"),
                                                        register struct TextExtent * fontExtent __asm("a1"))
{
    /* graphics.doc FontExtent(): the box every glyph of the font fits in,
     * relative to the text origin, and the widest advance (the narrowest
     * one for a FPF_REVPATH font, which writes right to left).  Glyph g
     * starts at its kerning offset (tf_CharKern, else 0), its image is the
     * low word of tf_CharLoc[g] pixels wide, and it advances the cursor by
     * kern + tf_CharSpace[g] (proportional fonts) or kern + tf_XSize. */
    const WORD  *kerning;
    const WORD  *spacing;
    const ULONG *location;
    LONG glyphs, g;
    WORD leftEdge = 0, rightEdge = 0, advance = 0;
    BOOL haveGlyph = FALSE, haveImage = FALSE;

    DPRINTF (LOG_DEBUG, "_graphics: FontExtent(font=%p, fontExtent=%p)\n", font, fontExtent);

    if (!font || !fontExtent)
        return;

    kerning  = (const WORD *)font->tf_CharKern;
    spacing  = (const WORD *)font->tf_CharSpace;
    location = (const ULONG *)font->tf_CharLoc;
    glyphs   = (LONG)font->tf_HiChar - (LONG)font->tf_LoChar + 1;

    for (g = 0; g < glyphs; g++)
    {
        WORD kern = kerning ? kerning[g] : 0;
        WORD step = (WORD)(kern + (spacing ? spacing[g] : (WORD)font->tf_XSize));

        if (!haveGlyph || kern < leftEdge)
            leftEdge = kern;
        haveGlyph = TRUE;

        if (location)
        {
            WORD imageEnd = (WORD)(kern + (WORD)(location[g] & 0xFFFF));

            if (!haveImage || imageEnd > rightEdge)
                rightEdge = imageEnd;
            haveImage = TRUE;
        }

        if ((font->tf_Flags & FPF_REVPATH) ? step < advance : step > advance)
            advance = step;
    }

    /* without glyph images the box is one cell wide */
    if (!haveImage)
        rightEdge = font->tf_XSize;

    fontExtent->te_Width       = advance;
    fontExtent->te_Height      = font->tf_YSize;
    fontExtent->te_Extent.MinX = leftEdge;
    fontExtent->te_Extent.MaxX = rightEdge - 1;
    fontExtent->te_Extent.MinY = -font->tf_Baseline;
    fontExtent->te_Extent.MaxY = font->tf_YSize - font->tf_Baseline - 1;
}

/*
 * Chunky pixel helpers shared by the PixelLine8 and PixelArray8 functions.
 *
 * AmigaOS 3.1 behaviour (verified on the reference machine):
 *   - the chunky array uses a row stride of ((width + 15) >> 4) << 4 bytes;
 *   - the write functions copy the pens (JAM2-like), independent of the
 *     RastPort's DrawMode;
 *   - the read functions fill the whole padded row.
 */
static UWORD gfx_chunky_stride(UWORD width)
{
    return (UWORD)(((width + 15) >> 4) << 4);
}

/* Eight pens (first pixel in the top byte of v[0]) <-> eight plane bytes
 * (plane 7 in the top byte of v[0]): the 8x8 bit matrix, transposed. */
static void gfx_transpose8(ULONG *v)
{
    ULONG a = v[0], b = v[1], t;

    t = (a ^ (a >> 7)) & 0x00aa00aaUL;
    a ^= t ^ (t << 7);
    t = (b ^ (b >> 7)) & 0x00aa00aaUL;
    b ^= t ^ (t << 7);
    t = (a ^ (a >> 14)) & 0x0000ccccUL;
    a ^= t ^ (t << 14);
    t = (b ^ (b >> 14)) & 0x0000ccccUL;
    b ^= t ^ (t << 14);
    v[0] = (a & 0xf0f0f0f0UL) | ((b >> 4) & 0x0f0f0f0fUL);
    v[1] = ((a << 4) & 0xf0f0f0f0UL) | (b & 0x0f0f0f0fUL);
}

static void gfx_plain_row_write(struct BitMap *bm, UBYTE mask, WORD x, WORD y,
                                const UBYTE *src, UWORD count)
{
    ULONG offset = (ULONG)y * bm->BytesPerRow + (x >> 3);
    UWORD skip = x & 7;

    while (count)
    {
        ULONG v[2];
        UBYTE *b = (UBYTE *)v;
        UWORD i, n = 8 - skip;
        UBYTE bits;
        UBYTE plane;

        if (n > count)
            n = count;
        bits = (UBYTE)((0xff >> skip) & (0xff << (8 - skip - n)));
        if (n < 8)
            v[0] = v[1] = 0;
        for (i = 0; i < n; i++)
            b[skip + i] = *src++;
        gfx_transpose8(v);
        for (plane = 0; plane < bm->Depth && plane < 8; plane++)
        {
            UBYTE *p = bm->Planes[plane];

            if (p && p != (UBYTE *)-1 && (mask & (1 << plane)))
                p[offset] = (UBYTE)((p[offset] & ~bits) | b[7 - plane]);
        }
        offset++;
        count -= n;
        skip = 0;
    }
}

static void gfx_plain_row_read(struct BitMap *bm, WORD x, WORD y, UBYTE *dst, UWORD count)
{
    ULONG offset = (ULONG)y * bm->BytesPerRow + (x >> 3);
    UWORD skip = x & 7;

    while (count)
    {
        ULONG v[2];
        UBYTE *b = (UBYTE *)v;
        UWORD i, n = 8 - skip;
        UBYTE plane;

        if (n > count)
            n = count;
        v[0] = v[1] = 0;
        for (plane = 0; plane < bm->Depth && plane < 8; plane++)
        {
            const UBYTE *p = bm->Planes[plane];

            if (p == (UBYTE *)-1)       /* a plane of ones (probe graphics/chunkyrows) */
                b[7 - plane] = 0xff;
            else if (p)
                b[7 - plane] = p[offset];
        }
        gfx_transpose8(v);
        for (i = 0; i < n; i++)
            *dst++ = b[skip + i];
        offset++;
        count -= n;
        skip = 0;
    }
}

/* The part of a row from x0 to x1 that the bitmap has; the row's first pixel
 * is at x. */
static void gfx_row_piece(struct BitMap *bm, UBYTE mask, WORD x, WORD y, WORD x0, WORD x1,
                          UBYTE *row, BOOL write)
{
    if (x0 < 0)
        x0 = 0;
    if (x1 >= gfx_bm_width(bm))
        x1 = (WORD)(gfx_bm_width(bm) - 1);
    if (y < 0 || y >= (WORD)bm->Rows || x0 > x1)
        return;
    row += x0 - x;
    if (lxa_rtg_is(bm))
        graphics_rtg_render(write ? RTG_R_WRITE8 : RTG_R_READ8, bm, x0, y, (UWORD)(x1 - x0 + 1), 1, 0, 0,
                            RTGM_ARRAYMASK, row, (UWORD)(x1 - x0 + 1), 0, 0);
    else if (write)
        gfx_plain_row_write(bm, mask, x0, y, row, (UWORD)(x1 - x0 + 1));
    else
        gfx_plain_row_read(bm, x0, y, row, (UWORD)(x1 - x0 + 1));
}

/* A row of pens to or from the RastPort: through the layer's ClipRects, where it
 * is covered to or from the backing store. */
static void gfx_row_copy(struct RastPort *rp, WORD x, WORD y, UBYTE *row, UWORD count, BOOL write)
{
    struct ClipRect *cr;
    LONG end = (LONG)x + count - 1;
    WORD last = (WORD)(end > 32767 ? 32767 : end);

    if (!count)
        return;
    if (!rp->Layer)
    {
        gfx_row_piece(rp->BitMap, rp->Mask, x, y, x, last, row, write);
        return;
    }
    x += LAYER_ORIGIN_X(rp->Layer);
    y += LAYER_ORIGIN_Y(rp->Layer);
    end = (LONG)x + count - 1;
    last = (WORD)(end > 32767 ? 32767 : end);
    for (cr = rp->Layer->ClipRect; cr; cr = cr->Next)
    {
        WORD x0 = x > cr->bounds.MinX ? x : cr->bounds.MinX;
        WORD x1 = last < cr->bounds.MaxX ? last : cr->bounds.MaxX;

        if (x0 > x1 || y < cr->bounds.MinY || y > cr->bounds.MaxY)
            continue;
        if (!cr->obscured)
            gfx_row_piece(rp->BitMap, rp->Mask, x, y, x0, x1, row, write);
        else if (cr->BitMap)
            gfx_row_piece(cr->BitMap, rp->Mask, (WORD)(x - cr->bounds.MinX), (WORD)(y - cr->bounds.MinY),
                          (WORD)(x0 - cr->bounds.MinX), (WORD)(x1 - cr->bounds.MinX), row, write);
    }
}

/* The pens are copied whatever the draw mode is (AmigaOS 3.1, probe
 * graphics/chunkyrows). */
static void gfx_chunky_write(struct GfxBase *GfxBase, struct RastPort *rp, WORD x, WORD y,
                             const UBYTE *src, UWORD width)
{
    BYTE savedPen = rp->FgPen;
    UBYTE savedMode = rp->DrawMode;
    UWORD i;

    if (!lxa_rtg_is(rp->BitMap) || rp->Mask == 0xff)
    {
        gfx_row_copy(rp, x, y, (UBYTE *)src, width, TRUE);
        return;
    }
    rp->DrawMode = JAM2;
    for (i = 0; i < width; i++)
    {
        rp->FgPen = (BYTE)src[i];
        _graphics_WritePixel(GfxBase, rp, (WORD)(x + i), y);
    }
    rp->FgPen = savedPen;
    rp->DrawMode = savedMode;
}

static void gfx_chunky_read(struct GfxBase *GfxBase, struct RastPort *rp, WORD x, WORD y,
                            UBYTE *dst, UWORD count)
{
    lxa_memset(dst, 0, count);      /* what cannot be read */
    gfx_row_copy(rp, x, y, dst, count, FALSE);
}

/*
 * AmigaOS 3.1 goes through the caller's temporary RastPort (reference):
 * a written row is converted into line 0 of temprp->BitMap for the whole
 * padded width, and a read row is copied there (width pixels) and
 * converted back for the whole padded width - so the padding of a read
 * row holds what the line held before.
 */
static BOOL gfx_temprp_usable(struct RastPort *temprp, UWORD stride)
{
    return temprp && temprp->BitMap && temprp->BitMap->Planes[0] &&
           (ULONG)gfx_bm_width(temprp->BitMap) >= stride;
}

static void gfx_temprp_store(struct GfxBase *GfxBase, struct RastPort *temprp,
                             const UBYTE *src, UWORD stride)
{
    struct RastPort t = *temprp;

    t.Layer = NULL;
    gfx_chunky_write(GfxBase, &t, 0, 0, src, stride);
}

static void gfx_temprp_read_row(struct GfxBase *GfxBase, struct RastPort *rp,
                                struct RastPort *temprp, WORD x, WORD y,
                                UBYTE *dst, UWORD width, UWORD stride)
{
    struct RastPort t = *temprp;

    t.Layer = NULL;
    gfx_chunky_read(GfxBase, rp, x, y, dst, width);
    gfx_chunky_write(GfxBase, &t, 0, 0, dst, width);
    /* a line as deep as the source gives the same pens back: only the
     * padding is new */
    if (t.BitMap->Depth < rp->BitMap->Depth || t.Mask != 0xff)
        width = 0;
    gfx_chunky_read(GfxBase, &t, (WORD)width, 0, dst + width, (UWORD)(stride - width));
}

/*
 * The PixelLine8/PixelArray8 functions on an RTG bitmap (Picasso96, reference
 * `rtg` profile): drawn directly, without the temporary RastPort; a read
 * of a CLUT bitmap masks the pens with its depth, a truecolor bitmap gives
 * the first pen with the pixel's colour (0: none).  Layered RastPorts take
 * the pixel path for clipping.
 */
static BOOL gfx_rtg_pixarray(struct RastPort *rp, ULONG op, WORD x, WORD y, UWORD w, UWORD h,
                             UBYTE *array, UWORD stride)
{
    if (!lxa_rtg_is(rp->BitMap) || rp->Layer)
        return FALSE;
    graphics_rtg_render(op, rp->BitMap, x, y, w, h, 0, 0, RTGM_ARRAYMASK, array, stride, 0, 0);
    return TRUE;
}

/*
 * ReadPixelLine8 - Read a horizontal line of chunky pen values (offset -768)
 */
static GFX_ENTRY LONG _graphics_ReadPixelLine8 ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"),
                                                        register UWORD xstart __asm("d0"),
                                                        register UWORD ystart __asm("d1"),
                                                        register UWORD width __asm("d2"),
                                                        register UBYTE * array __asm("a2"),
                                                        register struct RastPort * tempRP __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_graphics: ReadPixelLine8() rp=0x%08lx x=%u y=%u w=%u\n",
            (ULONG)rp, (unsigned)xstart, (unsigned)ystart, (unsigned)width);

    if (!rp || !rp->BitMap || !array || !width)
        return 0;

    if (gfx_rtg_pixarray(rp, RTG_R_READ8, (WORD)xstart, (WORD)ystart, width, 1, array, width))
        return (LONG)width;
    if (gfx_temprp_usable(tempRP, gfx_chunky_stride(width)))
        gfx_temprp_read_row(GfxBase, rp, tempRP, (WORD)xstart, (WORD)ystart, array, width,
                            gfx_chunky_stride(width));
    else
        gfx_chunky_read(GfxBase, rp, (WORD)xstart, (WORD)ystart, array, gfx_chunky_stride(width));
    return (LONG)width;
}

/*
 * ReadPixelArray8 - Read a rectangular area of chunky pen values (offset -780)
 */
static GFX_ENTRY LONG _graphics_ReadPixelArray8 ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"),
                                                        register UWORD xstart __asm("d0"),
                                                        register UWORD ystart __asm("d1"),
                                                        register UWORD xstop __asm("d2"),
                                                        register UWORD ystop __asm("d3"),
                                                        register UBYTE * array __asm("a2"),
                                                        register struct RastPort * temprp __asm("a1"))
{
    UWORD y, width, stride;

    DPRINTF(LOG_DEBUG, "_graphics: ReadPixelArray8() rp=0x%08lx (%u,%u)-(%u,%u)\n",
            (ULONG)rp, (unsigned)xstart, (unsigned)ystart, (unsigned)xstop, (unsigned)ystop);

    if (!rp || !rp->BitMap || !array)
        return 0;

    if (xstop < xstart || ystop < ystart)
        return 0;

    width = (UWORD)(xstop - xstart + 1);
    stride = gfx_chunky_stride(width);
    if (gfx_rtg_pixarray(rp, RTG_R_READ8, (WORD)xstart, (WORD)ystart, width,
                         (UWORD)(ystop - ystart + 1), array, stride))
        return (LONG)width * (LONG)(ystop - ystart + 1);
    for (y = ystart; y <= ystop; y++)
    {
        UBYTE *row = array + (ULONG)(y - ystart) * stride;

        if (gfx_temprp_usable(temprp, stride))
            gfx_temprp_read_row(GfxBase, rp, temprp, (WORD)xstart, (WORD)y, row, width, stride);
        else
            gfx_chunky_read(GfxBase, rp, (WORD)xstart, (WORD)y, row, stride);
    }

    return (LONG)width * (LONG)(ystop - ystart + 1);
}

/*
 * WritePixelArray8 - Write a rectangular area of chunky pen values (offset -786)
 */
static GFX_ENTRY LONG _graphics_WritePixelArray8 ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"),
                                                        register UWORD xstart __asm("d0"),
                                                        register UWORD ystart __asm("d1"),
                                                        register UWORD xstop __asm("d2"),
                                                        register UWORD ystop __asm("d3"),
                                                        register UBYTE * array __asm("a2"),
                                                        register struct RastPort * temprp __asm("a1"))
{
    UWORD y, width, stride;

    DPRINTF(LOG_DEBUG, "_graphics: WritePixelArray8() rp=0x%08lx (%u,%u)-(%u,%u)\n",
            (ULONG)rp, (unsigned)xstart, (unsigned)ystart, (unsigned)xstop, (unsigned)ystop);

    if (!rp || !rp->BitMap || !array)
        return 0;

    if (xstop < xstart || ystop < ystart)
        return 0;

    width = (UWORD)(xstop - xstart + 1);
    stride = gfx_chunky_stride(width);
    if (gfx_rtg_pixarray(rp, RTG_R_WRITE8, (WORD)xstart, (WORD)ystart, width,
                         (UWORD)(ystop - ystart + 1), array, stride))
        return (LONG)width * (LONG)(ystop - ystart + 1);
    for (y = ystart; y <= ystop; y++)
    {
        UBYTE *row = array + (ULONG)(y - ystart) * stride;

        if (gfx_temprp_usable(temprp, stride))
            gfx_temprp_store(GfxBase, temprp, row, stride);
        gfx_chunky_write(GfxBase, rp, (WORD)xstart, (WORD)y, row, width);
        /* AmigaOS 3.1 converts in place and leaves the array cleared,
         * padding included (reference) */
        lxa_memset(row, 0, stride);
    }

    return (LONG)width * (LONG)(ystop - ystart + 1);
}

/*
 * WritePixelLine8 - Write a horizontal line of chunky pen values (offset -774)
 */
static GFX_ENTRY LONG _graphics_WritePixelLine8 ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"),
                                                        register UWORD xstart __asm("d0"),
                                                        register UWORD ystart __asm("d1"),
                                                        register UWORD width __asm("d2"),
                                                        register UBYTE * array __asm("a2"),
                                                        register struct RastPort * tempRP __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_graphics: WritePixelLine8() rp=0x%08lx x=%u y=%u w=%u\n",
            (ULONG)rp, (unsigned)xstart, (unsigned)ystart, (unsigned)width);

    if (!rp || !rp->BitMap || !array)
        return 0;

    if (gfx_rtg_pixarray(rp, RTG_R_WRITE8, (WORD)xstart, (WORD)ystart, width, 1, array, width))
        return (LONG)width;
    if (gfx_temprp_usable(tempRP, gfx_chunky_stride(width)))
        gfx_temprp_store(GfxBase, tempRP, array, gfx_chunky_stride(width));
    gfx_chunky_write(GfxBase, rp, (WORD)xstart, (WORD)ystart, array, width);
    /* the array is left cleared, as by WritePixelArray8() (reference) */
    lxa_memset(array, 0, gfx_chunky_stride(width));
    return (LONG)width;
}

static LONG _graphics_GetVPModeID ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register CONST struct ViewPort * vp __asm("a0"))
{
    ULONG modeID = 0x00000000;  /* Default to LORES_KEY */
    
    if (!vp)
        return INVALID_ID;

    DPRINTF (LOG_DEBUG, "_graphics: GetVPModeID() vp=0x%08lx\n", (ULONG)vp);

    if (vp->ColorMap && vp->ColorMap->VPModeID != INVALID_ID) {
        return (LONG)vp->ColorMap->VPModeID;
    }
    
    /* Build mode ID from viewport modes */
    if (vp->Modes & HIRES)
        modeID |= 0x00008000;  /* HIRES_KEY */
    if (vp->Modes & LACE)
        modeID |= 0x00000004;  /* LACE bit */
    if (vp->Modes & HAM)
        modeID |= 0x00000800;  /* HAM bit */
    if (vp->Modes & DUALPF)
        modeID |= 0x00000400;  /* DUALPF bit */
    
    DPRINTF (LOG_DEBUG, "_graphics: GetVPModeID() -> 0x%08lx\n", modeID);
    return modeID;
}

static LONG _graphics_ModeNotAvailable ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register ULONG modeID __asm("d0"))
{
    /* AmigaOS 3.1 reference (tests/probes/intuition/screenmodes): ~0 for
     * IDs that do not exist, DI_AVAIL_NOMONITOR for NTSC modes without
     * ntsc.monitor.  The emulated machine has the AGA chipset (Phase 240),
     * so no mode of the database lacks its chips (DI_AVAIL_NOCHIPS never
     * applies; probe graphics/modedb: na=0 for every mode). */
    if (!graphics_display_id_exists(modeID))
        return (LONG)0xffffffffUL;
    return (LONG)graphics_display_id_not_available(modeID);
}

static VOID _graphics_private5 ( register struct GfxBase * GfxBase __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_graphics", "private5");
}

static GFX_ENTRY VOID _graphics_EraseRect ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register LONG xMin __asm("d0"),
                                                        register LONG yMin __asm("d1"),
                                                        register LONG xMax __asm("d2"),
                                                        register LONG yMax __asm("d3"))
{
    UBYTE oldDrawMode;

    /* GCC m68k inline stubs may use move.w for d-register args, leaving
     * upper 16 bits with garbage.  Sign-extend from WORD to LONG. */
    xMin = (LONG)(WORD)xMin;
    yMin = (LONG)(WORD)yMin;
    xMax = (LONG)(WORD)xMax;
    yMax = (LONG)(WORD)yMax;

    DPRINTF (LOG_DEBUG, "_graphics: EraseRect() rp=0x%08lx, (%ld,%ld)-(%ld,%ld)\n",
             (ULONG)rp, xMin, yMin, xMax, yMax);

    if (!rp || !rp->BitMap)
        return;

    (void)oldDrawMode;
    if (xMin > xMax || yMin > yMax)
        return;

    /* With a layer, AmigaOS 3.1 calls the layer's backfill hook for the
     * rectangle (observed: tests/probes/layers/refresh.c), through
     * DoHookClipRects(); LAYERS_BACKFILL clears to pen 0. */
    if (rp->Layer)
    {
        struct Library *LayersBase = OpenLibrary((STRPTR)"layers.library", 0);
        if (LayersBase)
        {
            struct Rectangle r;
            r.MinX = (WORD)xMin;
            r.MinY = (WORD)yMin;
            r.MaxX = (WORD)xMax;
            r.MaxY = (WORD)yMax;
            DoHookClipRects(rp->Layer->BackFill, rp, &r);
            CloseLibrary(LayersBase);
            return;
        }
    }

    /* without a layer the area is cleared to pen 0 (3.1 clears an erratic
     * part of it, see tests/probes/graphics/lines.c) */
    gfx_fill_rect(rp, (WORD)xMin, (WORD)yMin, (WORD)xMax, (WORD)yMax, 0, JAM2, FALSE);
}

static ULONG _graphics_ExtendFont ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct TextFont * font __asm("a0"),
                                                        register CONST struct TagItem * fontTags __asm("a1"))
{
    struct TextFontExtension *tfe;

    DPRINTF (LOG_DEBUG, "_graphics: ExtendFont(font=0x%08lx tags=0x%08lx)\n",
             (ULONG)font, (ULONG)fontTags);

    if (!font)
        return FALSE;

    tfe = graphics_text_font_extension(font);
    if (tfe)
        return TRUE;

    tfe = (struct TextFontExtension *)AllocMem(sizeof(struct TextFontExtension), MEMF_PUBLIC | MEMF_CLEAR);
    if (!tfe)
        return FALSE;

    /* AmigaOS 3.1 (verified on the reference machine) does not keep the
     * tags in the extension and leaves tf_Style (FSF_TAGGED) unchanged. */
    (void)fontTags;
    tfe->tfe_MatchWord = GRAPHICS_TFE_MATCHWORD;
    tfe->tfe_BackPtr = font;
    tfe->tfe_OrigReplyPort = font->tf_Message.mn_ReplyPort;
    font->tf_Extension = (struct MsgPort *)tfe;

    return TRUE;
}

static VOID _graphics_StripFont ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct TextFont * font __asm("a0"))
{
    struct TextFontExtension *tfe;

    DPRINTF (LOG_DEBUG, "_graphics: StripFont(font=0x%08lx)\n", (ULONG)font);

    if (!font)
        return;

    tfe = graphics_text_font_extension(font);
    if (!tfe)
        return;

    font->tf_Extension = tfe->tfe_OrigReplyPort;

    if (tfe->tfe_Tags)
        FreeTagItems(tfe->tfe_Tags);

    FreeMem(tfe, sizeof(struct TextFontExtension));
}

static ULONG graphics_calcivg_count(CONST struct CopList *cop_list)
{
    ULONG count = 0;

    while (cop_list)
    {
        if (cop_list->CopIns && cop_list->Count > 0)
            count += (UWORD)cop_list->Count;
        cop_list = cop_list->Next;
    }

    return count;
}

static UWORD _graphics_CalcIVG ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct View * v __asm("a0"),
                                                        register struct ViewPort * vp __asm("a1"))
{
    ULONG count;
    ULONG lines;

    /*
     * Number of blank lines needed in front of a ViewPort for its copper
     * instructions.  Measured on AmigaOS 3.1 (reference, Phase 222b, 0 to
     * 300 instructions): it depends only on the Count of the DspIns
     * blocks - every instruction, MOVE or WAIT, takes 4 of the 226 colour
     * clocks of a line (56 per line, 57 need two) - and doubles for an
     * interlaced View/ViewPort; width and depth do not matter.
     */
    (void)GfxBase;

    DPRINTF (LOG_DEBUG, "_graphics: CalcIVG(view=0x%08lx, vp=0x%08lx)\n", (ULONG)v, (ULONG)vp);

    if (!v || !vp || !vp->DspIns)
        return 0;

    count = graphics_calcivg_count(vp->DspIns);
    lines = (count * 4 + 225) / 226;

    return (UWORD)(((v->Modes | vp->Modes) & LACE) ? lines * 2 : lines);
}

static LONG _graphics_AttachPalExtra ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ColorMap * cm __asm("a0"),
                                                        register struct ViewPort * vp __asm("a1"))
{
    struct PaletteExtra *pe;
    UWORD *ref_counts;
    UBYTE *alloc_list;
    ULONG colors;
    ULONG i;

    DPRINTF (LOG_DEBUG, "_graphics: AttachPalExtra() cm=0x%08lx vp=0x%08lx\n",
             (ULONG)cm, (ULONG)vp);

    if (!cm)
        return 1;

    if (cm->PalExtra)
        return 0;

    pe = AllocMem(sizeof(struct PaletteExtra), MEMF_PUBLIC | MEMF_CLEAR);
    if (!pe)
        return 1;

    ref_counts = (UWORD *)AllocMem(cm->Count * sizeof(UWORD), MEMF_PUBLIC | MEMF_CLEAR);
    alloc_list = (UBYTE *)AllocMem(cm->Count, MEMF_PUBLIC);
    if (!ref_counts || !alloc_list)
    {
        if (ref_counts)
            FreeMem(ref_counts, cm->Count * sizeof(UWORD));
        if (alloc_list)
            FreeMem(alloc_list, cm->Count);
        FreeMem(pe, sizeof(struct PaletteExtra));
        return 1;
    }

    InitSemaphore(&pe->pe_Semaphore);
    pe->pe_RefCnt = (UBYTE *)ref_counts;
    pe->pe_AllocList = alloc_list;
    pe->pe_ViewPort = vp;

    /* The colors of the ViewPort's BitMap are available; without a BitMap
     * AmigaOS 3.1 makes no pen available (reference) */
    colors = 0;
    if (vp && vp->RasInfo && vp->RasInfo->BitMap)
    {
        ULONG bmdepth = (ULONG)vp->RasInfo->BitMap->Depth;

        colors = (ULONG)cm->Count;
        if (bmdepth < 8 && (1UL << bmdepth) < colors)
            colors = 1UL << bmdepth;
    }

    /* every pen is linked to the one below it, the free list starts at
     * the highest available pen (reference) */
    for (i = 0; i < (ULONG)cm->Count; i++)
        alloc_list[i] = (i == 0) ? GRAPHICS_PEN_END : (UBYTE)(i - 1);

    pe->pe_NFree = (UWORD)colors;
    pe->pe_FirstFree = colors ? (UWORD)(colors - 1) : 0;
    pe->pe_SharableColors = colors ? (UWORD)(colors - 1) : 0;
    pe->pe_FirstShared = 0xFFFF;
    pe->pe_NShared = 0;

    cm->PalExtra = pe;
    return 0;
}

static LONG _graphics_ObtainBestPenA ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ColorMap * cm __asm("a0"),
                                                        register ULONG r __asm("d1"),
                                                        register ULONG g __asm("d2"),
                                                        register ULONG b __asm("d3"),
                                                        register CONST struct TagItem * tags __asm("a1"))
{
    struct PaletteExtra *pe;
    UBYTE *alloc_list;
    LONG retval = -1;
    ULONG best_distance = (ULONG)-1;
    LONG precision;
    ULONG fail_if_bad;
    BOOL good;
    UWORD pen;
    UWORD guard = 0;
    ULONG want[3];

    if (!cm || !cm->PalExtra)
        return -1;

    want[0] = r;
    want[1] = g;
    want[2] = b;
    precision = (LONG)GetTagData(OBP_Precision, PRECISION_IMAGE, (struct TagItem *)tags);
    fail_if_bad = GetTagData(OBP_FailIfBad, FALSE, (struct TagItem *)tags);
    pe = cm->PalExtra;
    alloc_list = graphics_palette_alloc_list(pe);
    ObtainSemaphore(&pe->pe_Semaphore);

    /* the closest shared pen; of equally close ones the last */
    pen = pe->pe_FirstShared;
    while (guard++ < pe->pe_NShared && pen < 256)
    {
        ULONG distance = graphics_color_distance(cm, pen, want, 24);

        if (distance < best_distance || (distance == best_distance && pen > retval))
        {
            best_distance = distance;
            retval = pen;
        }

        pen = alloc_list[pen];
    }

    /*
     * Is it good enough?  On AmigaOS 3.1 (probe graphics/nearpen), with
     * Q = 8 * (precision + pe_SharableColors) / pe_NFree, a pen at distance
     * D is shared when 4 * D <= Q^2; PRECISION_EXACT needs D 0.
     */
    good = FALSE;
    if (retval != -1)
    {
        if (precision == PRECISION_EXACT)
            good = best_distance == 0;
        else if (pe->pe_NFree == 0)
            good = TRUE;
        else
        {
            LONG num = 8 * (precision + (LONG)pe->pe_SharableColors);
            ULONG q = num > 0 ? (ULONG)num / pe->pe_NFree : 0;

            /* 4 * 7 * 255 < 85^2: beyond that every pen is good */
            good = (q >= 85) || (best_distance * 4 <= q * q);
        }
    }

    if (good)
    {
        graphics_palette_ref_counts(pe)[retval]++;
    }
    else
    {
        LONG tmp = _graphics_ObtainPen(GfxBase, cm, (ULONG)-1, r, g, b, 0);

        if (tmp != -1)
            retval = tmp;
        else if (fail_if_bad || retval == -1)
            retval = -1;
        else
            graphics_palette_ref_counts(pe)[retval]++;
    }

    ReleaseSemaphore(&pe->pe_Semaphore);

    return retval;
}

static VOID _graphics_private6 ( register struct GfxBase * GfxBase __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_graphics", "private6");
}

static VOID __attribute__((used)) _graphics_SetRGB32 ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ViewPort * vp __asm("a0"),
                                                        register ULONG n __asm("d0"),
                                                        register ULONG r __asm("d1"),
                                                        register ULONG g __asm("d2"),
                                                        register ULONG b __asm("d3"))
{
    /*
     * SetRGB32() sets a color register using 32-bit per gun resolution.
     * Per RKRM: r, g, b are full 32-bit values (left-justified, 0x00000000 to 0xFFFFFFFF).
     * The high 4 bits are the same as the 4-bit value for SetRGB4.
     */
    DPRINTF (LOG_DEBUG, "_graphics: SetRGB32() vp=0x%08lx n=%lu r=0x%08lx g=0x%08lx b=0x%08lx\n",
             (ULONG)vp, n, r, g, b);

    if (!vp)
        return;

    /* Update ColorMap using the full public 32-bit-to-8-bit packing. */
    if (vp->ColorMap && n < (ULONG)vp->ColorMap->Count)
    {
        graphics_cm_store_rgb32(vp->ColorMap, n, r, g, b);
    }

    /* Propagate to host display using full 8-bit precision */
    graphics_viewport_push_color(vp, n, (r >> 24) & 0xFF, (g >> 24) & 0xFF, (b >> 24) & 0xFF);
}

static ULONG _graphics_GetAPen ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_graphics: GetAPen() rp=0x%08lx\n", (ULONG)rp);

    if (rp)
        return (ULONG)(UBYTE)rp->FgPen;

    return 0;
}

static ULONG _graphics_GetBPen ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_graphics: GetBPen() rp=0x%08lx\n", (ULONG)rp);

    if (rp)
        return (ULONG)(UBYTE)rp->BgPen;

    return 0;
}

static ULONG _graphics_GetDrMd ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_graphics: GetDrMd() rp=0x%08lx\n", (ULONG)rp);

    if (rp)
        return (ULONG)(UBYTE)rp->DrawMode;

    return 0;
}

static ULONG _graphics_GetOutlinePen ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_graphics: GetOutlinePen() rp=0x%08lx\n", (ULONG)rp);

    if (rp)
        return (ULONG)(UBYTE)rp->AOlPen;

    return 0;
}

static VOID __attribute__((used)) _graphics_LoadRGB32 ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ViewPort * vp __asm("a0"),
                                                        register CONST ULONG * table __asm("a1"))
{
    /*
     * LoadRGB32 loads color palette entries from an array of 32-bit per gun colors.
     * Format: Repeating groups of:
     *   ULONG[0]: count (high word), first color index (low word)
     *   Then count * 3 ULONGs: R, G, B values (32-bit left-justified)
     * Terminated by a count word of 0.
     */
    DPRINTF (LOG_DEBUG, "_graphics: LoadRGB32() vp=0x%08lx table=0x%08lx\n",
             (ULONG)vp, (ULONG)table);

    if (!vp || !table)
        return;

    graphics_viewport_attach_colormap(vp);

    /* Parse the table structure.
     * Per RKRM/NDK, the record terminator is a zero count in the high word.
     * The low word is not part of the termination test. */
    while (((*table) >> 16) != 0)
    {
        UWORD count = (UWORD)(*table >> 16);
        UWORD first = (UWORD)(*table & 0xFFFF);
        ULONG i;
        table++;

        for (i = 0; i < count; i++)
        {
            ULONG r = *table++;
            ULONG g = *table++;
            ULONG b = *table++;

            ULONG index = first + i;

            /* Update ColorMap using the full 8-bit palette packing. */
            if (vp->ColorMap && index < (ULONG)vp->ColorMap->Count)
            {
                graphics_cm_store_rgb32(vp->ColorMap, index, r, g, b);
            }

            /* Propagate to host display using 8-bit precision */
            graphics_viewport_push_color(vp, index, (r >> 24) & 0xFF, (g >> 24) & 0xFF, (b >> 24) & 0xFF);
        }
    }
}

static UBYTE graphics_available_chiprev_bits(void)
{
    /* the A4000's AGA chips: Alice, Lisa and its MLisa bit (reference) */
    return (UBYTE)(SETCHIPREV_AA | GFXF_AA_MLISA);
}

static ULONG _graphics_SetChipRev ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register ULONG want __asm("d0"))
{
    UBYTE chiprev_bits;

    DPRINTF (LOG_DEBUG, "_graphics: SetChipRev(want=0x%08lx)\n", want);

    if (!GfxBase)
        return 0;

    /*
     * AmigaOS 3.1 behaviour (verified on the reference machine): SetChipRev()
     * only enables chip features, it never turns them off.  SETCHIPREV_BEST
     * enables everything available and returns the new ChipRevBits0; any
     * other request returns the enabled bits masked to SETCHIPREV_AA.
     */
    chiprev_bits = GfxBase->ChipRevBits0;

    if (want == SETCHIPREV_BEST)
    {
        chiprev_bits |= graphics_available_chiprev_bits();
        GfxBase->ChipRevBits0 = chiprev_bits;
        return (ULONG)chiprev_bits;
    }

    chiprev_bits |= (UBYTE)(want & graphics_available_chiprev_bits());
    GfxBase->ChipRevBits0 = chiprev_bits;

    return (ULONG)(chiprev_bits & SETCHIPREV_AA);
}

static VOID _graphics_SetABPenDrMd ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register ULONG apen __asm("d0"),
                                                        register ULONG bpen __asm("d1"),
                                                        register ULONG drawmode __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_graphics: SetABPenDrMd() rp=0x%08lx, apen=%lu, bpen=%lu, dm=%lu\n",
             (ULONG)rp, apen, bpen, drawmode);

    if (rp)
    {
        rp->FgPen = (BYTE)apen;
        rp->BgPen = (BYTE)bpen;
        rp->DrawMode = (BYTE)drawmode;
        gfx_reset_line(rp);
    }
}

static VOID _graphics_GetRGB32 ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register CONST struct ColorMap * cm __asm("a0"),
                                                        register ULONG firstcolor __asm("d0"),
                                                        register ULONG ncolors __asm("d1"),
                                                        register ULONG * table __asm("a1"))
{
    /*
     * GetRGB32 - Get 32-bit per gun color values from a ColorMap.
     *
     * This function retrieves color palette entries and stores them in the
     * provided table array. Each color uses 3 ULONGs (R, G, B) with 32 bits
     * per gun.
     *
     * The 4-bit color values (0-15) stored in ColorTable are expanded to
     * 32-bit by replicating the 4-bit value across the entire 32-bit word.
     * For example: 0xF -> 0xFFFFFFFF, 0x8 -> 0x88888888
     */
    DPRINTF (LOG_DEBUG, "_graphics: GetRGB32() cm=0x%08lx, first=%lu, n=%lu, table=0x%08lx\n",
             (ULONG)cm, firstcolor, ncolors, (ULONG)table);
    
    if (!cm || !table)
        return;
    
    if (!cm->ColorTable)
        return;

    /*
     * SysInfo relies on the common Amiga idiom of passing 0 here to mean
     * "all remaining colors starting at firstcolor".  The NDK autodoc does
     * not spell this out, but real-world software uses it and otherwise ends
     * up reading an empty palette and restoring black entries later.
     */
    if (firstcolor >= (ULONG)cm->Count)
        return;

    if (ncolors == 0)
        ncolors = (ULONG)cm->Count - firstcolor;
    
    for (ULONG i = 0; i < ncolors; i++) {
        ULONG color_index = firstcolor + i;
        ULONG r;
        ULONG g;
        ULONG b;
        
        if (color_index < cm->Count) {
            graphics_color_get(cm, color_index, &r, &g, &b);
        } else {
            r = 0;
            g = 0;
            b = 0;
        }
        
        /* Store in table: R, G, B for each color */
        table[i * 3 + 0] = r;
        table[i * 3 + 1] = g;
        table[i * 3 + 2] = b;
    }
}

static VOID _graphics_private7 ( register struct GfxBase * GfxBase __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_graphics", "private7");
}

static VOID _graphics_private8 ( register struct GfxBase * GfxBase __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_graphics", "private8");
}

/*
 * AllocBitMap() keeps all planes in one chip-RAM block, as AmigaOS 3.1 does
 * (probe graphics/bmattr): one plane after the other, or interleaved for
 * BMF_INTERLEAVED and for a friend bitmap that is interleaved with the same
 * depth.  A trailer behind the BitMap remembers the block for FreeBitMap().
 */
#define LXA_BM_TRAILER_MAGIC 0x4c58424dUL   /* 'LXBM' */

struct lxa_bm_trailer
{
    ULONG    magic;
    PLANEPTR block;
    ULONG    size;
};

/* plane pointers beyond Planes[8] (RTG systems: planar bitmaps up to 24
 * deep, reference `rtg` profile) follow the BitMap, then the trailer */
static inline ULONG gfx_bm_extra_planes(ULONG depth)
{
    return depth > 8 ? depth - 8 : 0;
}

static inline ULONG gfx_bm_struct_size(ULONG depth)
{
    return sizeof(struct BitMap) + gfx_bm_extra_planes(depth) * sizeof(PLANEPTR) +
           sizeof(struct lxa_bm_trailer);
}

static inline struct lxa_bm_trailer *gfx_bm_trailer(const struct BitMap *bm)
{
    return (struct lxa_bm_trailer *)((PLANEPTR *)(bm + 1) + gfx_bm_extra_planes(bm->Depth));
}

static struct BitMap * _graphics_AllocBitMap ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register ULONG sizex __asm("d0"),
                                                        register ULONG sizey __asm("d1"),
                                                        register ULONG depth __asm("d2"),
                                                        register ULONG flags __asm("d3"),
                                                        register const struct BitMap * friend_bitmap __asm("a0"))
{
    struct BitMap *bm;
    struct lxa_bm_trailer *tr;
    ULONG plane;
    ULONG rowbytes;
    ULONG size;
    BOOL interleaved;
    PLANEPTR block;

    DPRINTF (LOG_DEBUG, "_graphics: AllocBitMap(%lu, %lu, %lu, 0x%08lx, 0x%08lx)\n",
             sizex, sizey, depth, flags, (ULONG)friend_bitmap);

    if (BITMAPFLAGS_ARE_EXTENDED(flags))
    {
        DPRINTF (LOG_WARNING, "_graphics: AllocBitMap() extended taglists unsupported\n");
        return NULL;
    }

    /* RTG (reference `rtg` profile): a friend RTG bitmap gives one in its
     * format (a CLUT friend also for depth > 8), BMF_SPECIALFMT one in the
     * CyberGraphX PIXFMT of flags >> 24; other bitmaps stay planar, with up
     * to 24 planes */
    if (lxa_rtg_is(friend_bitmap))
    {
        ULONG fmt = LXA_RTG_EXTL(friend_bitmap, LXA_RTG_EXT_FORMAT);
        bm = lxa_rtg_alloc_bitmap(sizex, sizey, depth, fmt, LXA_RTGF_ONBOARD);
        /* pens use the friend's colours (its screen's ColorMap) */
        if (bm && !LXA_RTG_EXTL(friend_bitmap, LXA_RTG_EXT_OWNCM))
            LXA_RTG_EXTL(bm, LXA_RTG_EXT_CMAP) = LXA_RTG_EXTL(friend_bitmap, LXA_RTG_EXT_CMAP);
        return bm;
    }
    if (graphics_rtg_call(RTG_OP_ENABLED, 0, 0, 0, 0))
    {
        if (flags & BMF_HIJACKED)    /* BMF_SPECIALFMT */
        {
            /* PIXFMT_LUT8, RGB15, BGR15, RGB15PC, BGR15PC, RGB16, BGR16,
             * RGB16PC, BGR16PC, RGB24, BGR24, ARGB32, BGRA32, RGBA32 */
            static const UBYTE pixfmt[14] = {1, 11, 1, 5, 13, 10, 1, 4, 12, 2, 3, 6, 9, 8};
            ULONG pf = flags >> 24;
            return lxa_rtg_alloc_bitmap(sizex, sizey, depth, pf < 14 ? pixfmt[pf] : 1, 0);
        }
        if (depth > 24)
            depth = 24;
    }

    if (depth == 0 || (depth > 8 && !graphics_rtg_call(RTG_OP_ENABLED, 0, 0, 0, 0)))
    {
        DPRINTF (LOG_WARNING, "_graphics: AllocBitMap() depth %lu out of range (1-8), clamping\n", depth);
        if (depth == 0) depth = 1;
        if (depth > 8) depth = 8;
    }

    bm = (struct BitMap *)AllocMem(gfx_bm_struct_size(depth), MEMF_PUBLIC | MEMF_CLEAR);
    if (!bm)
    {
        DPRINTF (LOG_ERROR, "_graphics: AllocBitMap() failed to allocate BitMap structure\n");
        return NULL;
    }

    _graphics_InitBitMap(GfxBase, bm, (BYTE)depth, (WORD)sizex, (WORD)sizey);
    /* AmigaOS 3.1 leaves BitMap.Flags zero: the allocation flags are not
     * stored (verified on the reference machine) */
    rowbytes = bm->BytesPerRow;
    interleaved = depth > 1 &&
                  ((flags & BMF_INTERLEAVED) ||
                   (friend_bitmap && gfx_bm_interleaved(friend_bitmap) && friend_bitmap->Depth == depth));
    size = rowbytes * sizey * depth;

    block = size ? (PLANEPTR)AllocMem(size, MEMF_CHIP | ((flags & BMF_CLEAR) ? MEMF_CLEAR : 0)) : NULL;
    if (size && !block)
    {
        DPRINTF (LOG_ERROR, "_graphics: AllocBitMap() failed to allocate %lu bytes of planes\n", size);
        FreeMem(bm, gfx_bm_struct_size(depth));
        return NULL;
    }

    if (interleaved)
    {
        bm->BytesPerRow = (UWORD)(rowbytes * depth);
        bm->pad = LXA_BM_INTERLEAVED;
    }
    for (plane = 0; plane < depth; plane++)
        bm->Planes[plane] = block + plane * (interleaved ? rowbytes : rowbytes * sizey);

    tr = gfx_bm_trailer(bm);
    tr->magic = LXA_BM_TRAILER_MAGIC;
    tr->block = block;
    tr->size = size;

    DPRINTF (LOG_DEBUG, "_graphics: AllocBitMap() -> 0x%08lx\n", (ULONG)bm);
    return bm;
}

static VOID _graphics_FreeBitMap ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct BitMap * bm __asm("a0"))
{
    struct lxa_bm_trailer *tr;
    ULONG plane;
    ULONG width;

    DPRINTF (LOG_DEBUG, "_graphics: FreeBitMap(0x%08lx)\n", (ULONG)bm);

    if (!bm)
        return;
    if (lxa_rtg_is(bm))
    {
        lxa_rtg_free_bitmap(bm);
        return;
    }

    tr = gfx_bm_trailer(bm);
    if (tr->magic == LXA_BM_TRAILER_MAGIC)
    {
        tr->magic = 0;
        if (tr->block)
            FreeMem(tr->block, tr->size);
        FreeMem(bm, gfx_bm_struct_size(bm->Depth));
        return;
    }

    /* not one of ours: planes from AllocRaster() */
    width = gfx_bm_width(bm);
    for (plane = 0; plane < bm->Depth && plane < 8; plane++)
    {
        /* NULL = all 0's plane, -1 = all 1's plane (no allocation) */
        if (bm->Planes[plane] && bm->Planes[plane] != (PLANEPTR)-1)
            _graphics_FreeRaster(GfxBase, bm->Planes[plane], (UWORD)width, bm->Rows);
    }
    FreeMem(bm, sizeof(struct BitMap));
}

static LONG _graphics_GetExtSpriteA ( register struct GfxBase       *GfxBase __asm("a6"),
                                               register struct ExtSprite     *ss      __asm("a2"),
                                               register CONST struct TagItem *tags    __asm("a1"))
{
    CONST struct TagItem *tag;
    CONST struct TagItem *attached_tag = NULL;
    struct ExtSprite *attached_sprite = NULL;
    WORD requested_num = -1;
    UWORD primary_num;
    UWORD secondary_num;
    WORD result;

    DPRINTF (LOG_DEBUG, "_graphics: GetExtSpriteA() sprite=0x%08lx tags=0x%08lx\n",
             (ULONG)ss, (ULONG)tags);

    if (!ss || !GfxBase)
        return -1;

    if (tags)
    {
        tag = tags;
        while (tag->ti_Tag != TAG_DONE)
        {
            switch (tag->ti_Tag)
            {
                case TAG_IGNORE:
                    break;

                case TAG_MORE:
                    tag = (CONST struct TagItem *)tag->ti_Data;
                    continue;

                case TAG_SKIP:
                    tag += tag->ti_Data;
                    break;

                case GSTAG_SPRITE_NUM:
                    requested_num = (WORD)tag->ti_Data;
                    break;

                case GSTAG_ATTACHED:
                    attached_tag = tag;
                    attached_sprite = (struct ExtSprite *)tag->ti_Data;
                    break;

                default:
                    break;
            }

            tag++;
        }
    }

    /* AmigaOS 3.1 (verified on the reference machine) rejects every
     * GSTAG_ATTACHED request and leaves the sprites' num fields unchanged
     * when the allocation fails. */
    (void)attached_sprite;
    if (attached_tag)
        return -1;

    result = graphics_reserve_sprite_slots(GfxBase,
                                           requested_num,
                                           FALSE,
                                           &primary_num,
                                           &secondary_num);

    if (result >= 0)
        ss->es_SimpleSprite.num = primary_num;

    return result;
}

static ULONG _graphics_CoerceMode ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ViewPort * vp __asm("a0"),
                                                        register ULONG monitorid __asm("d0"),
                                                        register ULONG flags __asm("d1"))
{
    ULONG base_monitor;
    ULONG mode;

    (void)GfxBase;
    (void)flags;

    if (!vp)
        return INVALID_ID;

    base_monitor = monitorid & MONITOR_ID_MASK;
    if (base_monitor == 0)
        base_monitor = PAL_MONITOR_ID;

    mode = (vp->Modes & HIRES) ? HIRES_KEY : LORES_KEY;
    return base_monitor | mode;
}

static VOID _graphics_ChangeVPBitMap ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ViewPort * vp __asm("a0"),
                                                        register struct BitMap * bm __asm("a1"),
                                                        register struct DBufInfo * db __asm("a2"))
{
    if (!vp || !vp->RasInfo || !bm)
        return;

    graphics_viewport_set_bitmap(vp, bm);

    if (db)
    {
        ReplyMsg(&db->dbi_SafeMessage);
        ReplyMsg(&db->dbi_DispMessage);
    }
}

static VOID _graphics_ReleasePen ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ColorMap * cm __asm("a0"),
                                                        register ULONG n __asm("d0"))
{
    struct PaletteExtra *pe;
    UWORD *ref_counts;
    UWORD pen;

    DPRINTF (LOG_DEBUG, "_graphics: ReleasePen() cm=0x%08lx n=%lu\n", (ULONG)cm, n);

    if (!cm || !cm->PalExtra || n >= (ULONG)cm->Count)
        return;

    pe = cm->PalExtra;
    ref_counts = graphics_palette_ref_counts(pe);
    pen = (UWORD)n;

    /* AmigaOS 3.1 (reference): the count is decremented unconditionally
     * (a pen that was not obtained wraps to 0xFFFF); at zero the pen
     * leaves the shared list and goes to the head of the free list */
    ObtainSemaphore(&pe->pe_Semaphore);

    if (--ref_counts[pen] == 0)
    {
        if (graphics_palette_remove_pen(pe, &pe->pe_FirstShared, pen, pe->pe_NShared) && pe->pe_NShared > 0)
            pe->pe_NShared--;
        graphics_palette_push_pen(pe, &pe->pe_FirstFree, pen);
        pe->pe_NFree++;
    }

    ReleaseSemaphore(&pe->pe_Semaphore);
}

static ULONG _graphics_ObtainPen ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ColorMap * cm __asm("a0"),
                                                        register ULONG n __asm("d0"),
                                                        register ULONG r __asm("d1"),
                                                        register ULONG g __asm("d2"),
                                                        register ULONG b __asm("d3"),
                                                        register LONG f __asm("d4"))
{
    struct PaletteExtra *pe;
    UWORD pen;

    f = (LONG)(WORD)f;  /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_graphics: ObtainPen() cm=0x%08lx n=%lu r=0x%08lx g=0x%08lx b=0x%08lx flags=0x%08lx\n",
             (ULONG)cm, n, r, g, b, (ULONG)f);

    if (!cm || !cm->PalExtra)
        return (ULONG)-1;

    pe = cm->PalExtra;

    if ((n != (ULONG)-1) && (n > (ULONG)pe->pe_SharableColors))
        return (ULONG)-1;

    ObtainSemaphore(&pe->pe_Semaphore);

    /*
     * AmigaOS 3.1 (reference): a pen comes from the free list - its head
     * for n = -1, else pen n if it is free (an allocated pen cannot be
     * obtained by number, even with a matching colour).  A shared pen goes
     * to the head of the shared list; every obtained pen gets its count
     * incremented.
     */
    if (n == (ULONG)-1)
    {
        if (pe->pe_NFree == 0 || pe->pe_FirstFree >= 256)
        {
            ReleaseSemaphore(&pe->pe_Semaphore);
            return (ULONG)-1;
        }
        pen = pe->pe_FirstFree;
        pe->pe_FirstFree = graphics_palette_alloc_list(pe)[pen];
    }
    else
    {
        pen = (UWORD)n;
        if (!graphics_palette_remove_pen(pe, &pe->pe_FirstFree, pen, pe->pe_NFree))
        {
            ReleaseSemaphore(&pe->pe_Semaphore);
            return (ULONG)-1;
        }
    }

    if (pe->pe_NFree > 0)
        pe->pe_NFree--;

    if (!(f & PENF_EXCLUSIVE))
    {
        graphics_palette_push_pen(pe, &pe->pe_FirstShared, pen);
        pe->pe_NShared++;
    }
    graphics_palette_ref_counts(pe)[pen]++;

    if (!(f & PENF_NO_SETCOLOR))
    {
        if (pe->pe_ViewPort)
            _graphics_SetRGB32(GfxBase, pe->pe_ViewPort, pen, r, g, b);
        else
            graphics_cm_store_rgb32(cm, pen, r, g, b);
    }

    ReleaseSemaphore(&pe->pe_Semaphore);
    return pen;
}

static ULONG _graphics_GetBitMapAttr ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register CONST struct BitMap * bm __asm("a0"),
                                                        register ULONG attrnum __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_graphics: GetBitMapAttr() bm=0x%08lx attr=%ld\n", (ULONG)bm, attrnum);
    
    if (!bm)
        return 0;
    
    if (lxa_rtg_is(bm))
    {
        switch (attrnum) {
            case 4:  /* BMA_DEPTH */
                return LXA_RTG_EXTL(bm, LXA_RTG_EXT_DEPTH);
            case 8:  /* BMA_WIDTH */
                return LXA_RTG_EXTL(bm, LXA_RTG_EXT_WIDTH);
            case 12: /* BMA_FLAGS: none for a Picasso96 bitmap (reference) */
                return 0;
            default:
                break;
        }
    }
    switch (attrnum) {
        case 0:  /* BMA_HEIGHT */
            return bm->Rows;
        case 4:  /* BMA_DEPTH */
            return bm->Depth;
        case 8:  /* BMA_WIDTH */
            return gfx_bm_width(bm);
        case 12: /* BMA_FLAGS */
        {
            /* AmigaOS 3.1 (probe graphics/bmattr): every planar bitmap is
             * BMF_STANDARD, displayable when a plane row is a multiple of 64
             * bits (AGA fetch), interleaved when graphics made it so. */
            ULONG f = BMF_STANDARD;
            if ((gfx_bm_rowbytes(bm) & 7) == 0)
                f |= BMF_DISPLAYABLE;
            if (gfx_bm_interleaved(bm))
                f |= BMF_INTERLEAVED;
            return f;
        }
        default:
            DPRINTF (LOG_ERROR, "_graphics: GetBitMapAttr() unknown attr %ld\n", attrnum);
            return 0;
    }
}

static struct DBufInfo * _graphics_AllocDBufInfo ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ViewPort * vp __asm("a0"))
{
    (void)GfxBase;
    (void)vp;
    return (struct DBufInfo *)AllocMem(sizeof(struct DBufInfo), MEMF_PUBLIC | MEMF_CLEAR);
}

static VOID _graphics_FreeDBufInfo ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct DBufInfo * dbi __asm("a1"))
{
    (void)GfxBase;
    if (dbi)
        FreeMem(dbi, sizeof(struct DBufInfo));
}

static ULONG _graphics_SetOutlinePen ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"),
                                                        register ULONG pen __asm("d0"))
{
    ULONG oldPen;

    DPRINTF (LOG_DEBUG, "_graphics: SetOutlinePen(rp=0x%08lx, pen=%lu)\n",
             (ULONG)rp, pen);

    if (!rp)
        return 0;

    oldPen = (ULONG)(UBYTE)rp->AOlPen;
    rp->AOlPen = (UBYTE)pen;
    rp->Flags |= AREAOUTLINE;       /* as on 3.1, also for pen 0 */
    return oldPen;
}

static ULONG _graphics_SetWriteMask ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"),
                                                        register ULONG msk __asm("d0"))
{
    ULONG oldMask;

    /*
     * SetWriteMask() - Set the bit plane write mask for a RastPort
     * 
     * This controls which bitplanes can be written to during drawing operations.
     */
    DPRINTF (LOG_DEBUG, "_graphics: SetWriteMask(rp=0x%08lx, msk=0x%08lx)\n", 
             (ULONG)rp, msk);

    if (!rp)
        return 0;

    oldMask = (ULONG)rp->Mask;
    rp->Mask = (UBYTE)msk;
    return oldMask;
}

static VOID _graphics_SetMaxPen ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"),
                                                        register ULONG maxpen __asm("d0"))
{
    UBYTE mask;

    (void)GfxBase;

    if (!rp || maxpen == 0)
        return;

    mask = 0;
    while ((UBYTE)maxpen != 0)
    {
        maxpen >>= 1;
        mask = (mask << 1) | 0x01;
    }

    rp->Mask = mask;
}

/* Store a 32-bit-per-gun colour in a ColorMap (top 8 bits of each gun). */
static VOID graphics_cm_store_rgb32(struct ColorMap *cm, ULONG n, ULONG r, ULONG g, ULONG b)
{
    if (!cm || n >= (ULONG)cm->Count)
        return;

    ((UWORD *)cm->ColorTable)[n] = (((UWORD *)cm->ColorTable)[n] & 0xF000) |
                                   ((r >> 20) & 0x0f00) |
                                   ((g >> 24) & 0x00f0) |
                                   ((b >> 28) & 0x000f);

    if ((cm->Type > COLORMAP_TYPE_V1_2) && cm->LowColorBits)
    {
        ((UWORD *)cm->LowColorBits)[n] = ((r >> 16) & 0x0f00) |
                                         ((g >> 20) & 0x00f0) |
                                         ((b >> 24) & 0x000f);
    }
}

static VOID _graphics_SetRGB32CM ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ColorMap * cm __asm("a0"),
                                                        register ULONG n __asm("d0"),
                                                        register ULONG r __asm("d1"),
                                                        register ULONG g __asm("d2"),
                                                        register ULONG b __asm("d3"))
{
    /*
     * SetRGB32CM() stores a 32-bit color value in the ColorMap.
     * The values are left-justified 32-bit (0x00000000 to 0xFFFFFFFF).
     * We store them as 4-bit values in the existing ColorTable format.
     */
    DPRINTF (LOG_DEBUG, "_graphics: SetRGB32CM() cm=0x%08lx n=%lu r=0x%08lx g=0x%08lx b=0x%08lx\n",
             (ULONG)cm, n, r, g, b);

    if (!cm || n >= (ULONG)cm->Count)
        return;

    /* AmigaOS 3.1 quirk (verified on the reference machine): SetRGB32CM()
     * takes the low nibble of blue from bits 16-19 instead of 24-27, e.g.
     * blue 0xFEDCBA98 reads back as 0xFCFCFCFC.  SetRGB32(), LoadRGB32()
     * and ObtainPen() store the correct value. */
    graphics_cm_store_rgb32(cm, n, r, g, (b & 0xF0000000UL) | ((b << 8) & 0x0F000000UL));
}

static VOID _graphics_ScrollRasterBF ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a1"),
                                                        register LONG dx __asm("d0"),
                                                        register LONG dy __asm("d1"),
                                                        register LONG xMin __asm("d2"),
                                                        register LONG yMin __asm("d3"),
                                                        register LONG xMax __asm("d4"),
                                                        register LONG yMax __asm("d5"))
{
    /* GCC m68k inline stubs may use move.w for d-register args, leaving
     * upper 16 bits with garbage.  Sign-extend from WORD to LONG. */
    dx   = (LONG)(WORD)dx;
    dy   = (LONG)(WORD)dy;
    xMin = (LONG)(WORD)xMin;
    yMin = (LONG)(WORD)yMin;
    xMax = (LONG)(WORD)xMax;
    yMax = (LONG)(WORD)yMax;
    
    DPRINTF (LOG_DEBUG, "_graphics: ScrollRasterBF() rp=0x%08lx dx=%ld dy=%ld rect=(%ld,%ld)-(%ld,%ld)\n",
             (ULONG)rp, dx, dy, xMin, yMin, xMax, yMax);
    
    if (!rp || !rp->BitMap) {
        DPRINTF(LOG_DEBUG, "_graphics: ScrollRasterBF() NULL rp or bitmap\n");
        return;
    }

    gfx_scroll_raster(GfxBase, rp, dx, dy, xMin, yMin, xMax, yMax, TRUE);
}

static LONG _graphics_FindColor ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ColorMap * cm __asm("a3"),
                                                        register ULONG r __asm("d1"),
                                                        register ULONG g __asm("d2"),
                                                        register ULONG b __asm("d3"),
                                                        register LONG maxcolor __asm("d4"))
{
    ULONG best_pen = 0;
    ULONG best_distance = (ULONG)-1;
    ULONG limit;
    ULONG i;
    ULONG want[3];

    /* GCC m68k inline stubs may use move.w for the maxcolor d-register arg,
     * leaving upper 16 bits with garbage.  Sign-extend from WORD to LONG.
     * Note: r/g/b are full 32-bit color values and must NOT be sign-extended. */
    maxcolor = (LONG)(WORD)maxcolor;

    DPRINTF (LOG_DEBUG, "_graphics: FindColor() cm=0x%08lx r=0x%08lx g=0x%08lx b=0x%08lx maxcolor=%ld\n",
             (ULONG)cm, r, g, b, maxcolor);

    if (!cm || cm->Count == 0)
        return 0;

    if (maxcolor < 0)
    {
        if (cm->PalExtra && (cm->PalExtra->pe_SharableColors != 0xFFFF))
            limit = cm->PalExtra->pe_SharableColors;
        else
            limit = (ULONG)cm->Count - 1;
    }
    else
    {
        limit = (ULONG)maxcolor;
        if (limit >= (ULONG)cm->Count)
            limit = (ULONG)cm->Count - 1;
    }

    /* of equally close pens the last */
    want[0] = r;
    want[1] = g;
    want[2] = b;
    for (i = 0; i <= limit; i++)
    {
        ULONG distance = graphics_color_distance(cm, i, want, 4);

        if (distance <= best_distance)
        {
            best_distance = distance;
            best_pen = i;
        }
    }

    return (LONG)best_pen;
}

static VOID _graphics_private9 ( register struct GfxBase * GfxBase __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_graphics", "private9");
}

static struct ExtSprite * _graphics_AllocSpriteDataA ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register CONST struct BitMap * bm __asm("a2"),
                                                        register CONST struct TagItem * tags __asm("a1"))
{
    CONST struct TagItem *tag;
    ULONG width = 16;
    ULONG output_height = 0;
    LONG xrep = 0;
    LONG yrep = 0;
    BOOL have_output_height = FALSE;
    BOOL attached = FALSE;
    BOOL old_data_format = FALSE;
    ULONG source_width;
    ULONG source_height;
    ULONG scaled_width;
    ULONG scaled_height;
    ULONG dest_height;
    ULONG plane_count;
    ULONG source_plane_base;
    ULONG extra_planes;
    ULONG bitmap_size;
    ULONG sprite_words;
    ULONG sprite_bytes;
    ULONG y;
    ULONG plane;
    struct BitMap *dest_bm = NULL;
    struct LxaExtSpriteData *sprite_data_block = NULL;
    struct ExtSprite *sprite;
    UWORD *sprite_data;

    DPRINTF (LOG_DEBUG, "_graphics: AllocSpriteDataA() bm=0x%08lx tags=0x%08lx\n",
             (ULONG)bm, (ULONG)tags);

    if (!GfxBase || !bm)
        return NULL;

    if (tags)
    {
        tag = tags;
        while (tag->ti_Tag != TAG_DONE)
        {
            switch (tag->ti_Tag)
            {
                case TAG_IGNORE:
                    break;

                case TAG_MORE:
                    tag = (CONST struct TagItem *)tag->ti_Data;
                    continue;

                case TAG_SKIP:
                    tag += tag->ti_Data;
                    break;

                case SPRITEA_Width:
                    width = tag->ti_Data;
                    break;

                case SPRITEA_XReplication:
                    xrep = (LONG)tag->ti_Data;
                    break;

                case SPRITEA_YReplication:
                    yrep = (LONG)tag->ti_Data;
                    break;

                case SPRITEA_OutputHeight:
                    output_height = tag->ti_Data;
                    have_output_height = TRUE;
                    break;

                case SPRITEA_Attached:
                    attached = (tag->ti_Data != 0);
                    break;

                case SPRITEA_OldDataFormat:
                    old_data_format = (tag->ti_Data != 0);
                    break;

                default:
                    break;
            }

            tag++;
        }
    }

    /* The sprite width is rounded up to 16, 32 or 64 pixels; 0 means 16
     * (AmigaOS 3.1, verified on the reference machine). */
    if (width > 64)
        return NULL;
    width = (width <= 16) ? 16 : (width <= 32) ? 32 : 64;

    if (xrep < -2 || xrep > 2 || yrep < -2 || yrep > 2)
        return NULL;

    if (old_data_format)
    {
        if (attached)
            return NULL;

        if (!have_output_height)
            return NULL;

        source_width = width;
        source_height = output_height;
    }
    else
    {
        source_width = _graphics_GetBitMapAttr(GfxBase, bm, BMA_WIDTH);
        source_height = _graphics_GetBitMapAttr(GfxBase, bm, BMA_HEIGHT);
    }

    if (source_width == 0)
        return NULL;

    scaled_width = _graphics_ScalerDiv(GfxBase, source_width,
                                       (xrep >= 0) ? (16UL << xrep) : (16UL >> (-xrep)),
                                       16);
    scaled_height = _graphics_ScalerDiv(GfxBase, source_height,
                                        (yrep >= 0) ? (16UL << yrep) : (16UL >> (-yrep)),
                                        16);

    if (scaled_width > width)
        return NULL;

    if (have_output_height)
    {
        if (output_height == 0)
            return NULL;
        if (scaled_height > output_height)
            return NULL;
        dest_height = output_height;
    }
    else
    {
        dest_height = scaled_height;
    }

    if (dest_height == 0)
        dest_height = 1;

    plane_count = 2;
    source_plane_base = attached ? 2 : 0;
    extra_planes = (plane_count > 8) ? (plane_count - 8) : 0;
    bitmap_size = sizeof(struct BitMap) + (extra_planes * sizeof(PLANEPTR));

    sprite_data_block = (struct LxaExtSpriteData *)AllocMem(sizeof(struct LxaExtSpriteData), MEMF_PUBLIC | MEMF_CLEAR);
    if (!sprite_data_block)
        return NULL;

    sprite = &sprite_data_block->sprite;

    dest_bm = (struct BitMap *)AllocMem(bitmap_size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!dest_bm)
    {
        FreeMem(sprite_data_block, sizeof(struct LxaExtSpriteData));
        return NULL;
    }

    _graphics_InitBitMap(GfxBase, dest_bm, (BYTE)plane_count, (WORD)width, (WORD)dest_height);

    for (plane = 0; plane < plane_count; plane++)
    {
        dest_bm->Planes[plane] = _graphics_AllocRaster(GfxBase, (UWORD)width, (UWORD)dest_height);
        if (!dest_bm->Planes[plane])
        {
            ULONG free_plane;

            for (free_plane = 0; free_plane < plane; free_plane++)
            {
                if (dest_bm->Planes[free_plane])
                    _graphics_FreeRaster(GfxBase, dest_bm->Planes[free_plane], (UWORD)width, (UWORD)dest_height);
            }

            FreeMem(dest_bm, bitmap_size);
            FreeMem(sprite_data_block, sizeof(struct LxaExtSpriteData));
            return NULL;
        }

        lxa_memset(dest_bm->Planes[plane], 0, RASSIZE(width, dest_height));
    }

    for (y = 0; y < scaled_height; y++)
    {
        LONG source_y = graphics_sprite_source_coord((UWORD)y, yrep);
        ULONG x;

        for (x = 0; x < scaled_width; x++)
        {
            LONG source_x = graphics_sprite_source_coord((UWORD)x, xrep);

            for (plane = 0; plane < plane_count; plane++)
            {
                UBYTE bit;

                if (old_data_format)
                    bit = graphics_old_sprite_plane_bit((CONST UWORD *)bm, (UWORD)source_height, (UWORD)plane, source_x, source_y);
                else
                    bit = graphics_bitmap_plane_bit(bm, (UWORD)(source_plane_base + plane), source_x, source_y);

                if (bit)
                    SetPlaneBit(dest_bm->Planes[plane], dest_bm->BytesPerRow, (WORD)x, (WORD)y, 1);
            }
        }
    }

    sprite_words = graphics_sprite_data_word_count((UWORD)(width >> 4), (UWORD)dest_height);
    sprite_bytes = sprite_words * sizeof(UWORD);
    sprite_data = (UWORD *)AllocMem(sprite_bytes, MEMF_CHIP | MEMF_CLEAR);
    if (!sprite_data)
    {
        _graphics_FreeBitMap(GfxBase, dest_bm);
        FreeMem(sprite_data_block, sizeof(struct LxaExtSpriteData));
        return NULL;
    }

    sprite->es_SimpleSprite.posctldata = sprite_data;
    sprite->es_SimpleSprite.height = (UWORD)dest_height;
    sprite->es_SimpleSprite.x = 0;
    sprite->es_SimpleSprite.y = 0;
    sprite->es_SimpleSprite.num = 0;
    sprite->es_wordwidth = (UWORD)(width >> 4);
    sprite->es_flags = 0;

    for (y = 0; y < dest_height; y++)
    {
        ULONG chunk;

        for (chunk = 0; chunk < (ULONG)sprite->es_wordwidth; chunk++)
        {
            UWORD word0 = 0;
            UWORD word1 = 0;
            ULONG bit_index;

            for (bit_index = 0; bit_index < 16; bit_index++)
            {
                WORD pixel_x = (WORD)((chunk * 16UL) + bit_index);

                if (GetPlaneBit(dest_bm->Planes[0], dest_bm->BytesPerRow, pixel_x, (WORD)y))
                    word0 |= (UWORD)(0x8000U >> bit_index);
                if (GetPlaneBit(dest_bm->Planes[1], dest_bm->BytesPerRow, pixel_x, (WORD)y))
                    word1 |= (UWORD)(0x8000U >> bit_index);
            }

            sprite_data[2 + (y * (ULONG)sprite->es_wordwidth * 2UL) + (chunk * 2UL)] = word0;
            sprite_data[2 + (y * (ULONG)sprite->es_wordwidth * 2UL) + (chunk * 2UL) + 1] = word1;
        }
    }

    if (attached)
        sprite_data[1] |= SPRITE_ATTACHED;

    sprite_data_block->bitmap = dest_bm;

    DPRINTF (LOG_DEBUG,
             "_graphics: AllocSpriteDataA() -> sprite=0x%08lx bitmap=0x%08lx height=%lu width=%lu data[2]=0x%04x data[3]=0x%04x\n",
             (ULONG)sprite,
             (ULONG)dest_bm,
             dest_height,
             width,
             sprite_data[2],
             sprite_data[3]);

    return sprite;
}

static LONG _graphics_ChangeExtSpriteA ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ViewPort * vp __asm("a0"),
                                                        register struct ExtSprite * oldsprite __asm("a1"),
                                                        register struct ExtSprite * newsprite __asm("a2"),
                                                        register CONST struct TagItem * tags __asm("a3"))
{
    (void)tags;

    DPRINTF (LOG_DEBUG, "_graphics: ChangeExtSpriteA() vp=0x%08lx old=0x%08lx new=0x%08lx tags=0x%08lx\n",
             (ULONG)vp, (ULONG)oldsprite, (ULONG)newsprite, (ULONG)tags);

    if (!GfxBase || !oldsprite || !newsprite)
        return 0;

    /* AmigaOS 3.1 (verified on the reference machine) hands the hardware
     * sprite and position of the old sprite to the new one without
     * further checks and returns -1. */
    newsprite->es_SimpleSprite.num = oldsprite->es_SimpleSprite.num;
    newsprite->es_SimpleSprite.x = oldsprite->es_SimpleSprite.x;
    newsprite->es_SimpleSprite.y = oldsprite->es_SimpleSprite.y;
    graphics_sprite_write_posctl(vp, &newsprite->es_SimpleSprite);

    return -1;
}

static VOID _graphics_FreeSpriteData ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct ExtSprite * sp __asm("a2"))
{
    struct LxaExtSpriteData *private_data;

    DPRINTF (LOG_DEBUG, "_graphics: FreeSpriteData() sp=0x%08lx\n", (ULONG)sp);

    if (!sp)
        return;

    private_data = graphics_extsprite_private(sp);
    if (private_data && private_data->bitmap)
        _graphics_FreeBitMap(GfxBase, private_data->bitmap);

    if (sp->es_SimpleSprite.posctldata)
    {
        ULONG sprite_words = graphics_sprite_data_word_count(sp->es_wordwidth, sp->es_SimpleSprite.height);
        FreeMem(sp->es_SimpleSprite.posctldata, sprite_words * sizeof(UWORD));
    }

    FreeMem(sp, sizeof(struct LxaExtSpriteData));
}

static VOID _graphics_SetRPAttrsA ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"),
                                                        register CONST struct TagItem * tags __asm("a1"))
{
    CONST struct TagItem *tag;

    DPRINTF (LOG_DEBUG, "_graphics: SetRPAttrsA() rp=0x%08lx, tags=0x%08lx\n",
             (ULONG)rp, (ULONG)tags);

    if (!rp || !tags)
        return;

    /* Iterate through tags */
    tag = tags;
    while (tag->ti_Tag != TAG_DONE)
    {
        switch (tag->ti_Tag)
        {
            case TAG_IGNORE:
                break;

            case TAG_MORE:
                tag = (CONST struct TagItem *)tag->ti_Data;
                continue;

            case TAG_SKIP:
                tag += tag->ti_Data + 1;
                continue;

            case 0x80000000: /* RPTAG_Font */
                _graphics_SetFont(GfxBase, rp, (struct TextFont *)tag->ti_Data);
                break;

            case 0x80000002: /* RPTAG_APen */
                _graphics_SetAPen(GfxBase, rp, (UBYTE)tag->ti_Data);
                break;

            case 0x80000003: /* RPTAG_BPen */
                _graphics_SetBPen(GfxBase, rp, (UBYTE)tag->ti_Data);
                break;

            case 0x80000004: /* RPTAG_DrMd */
                _graphics_SetDrMd(GfxBase, rp, (UBYTE)tag->ti_Data);
                break;

            case 0x80000005: /* RPTAG_OutlinePen */
                _graphics_SetOutlinePen(GfxBase, rp, (UBYTE)tag->ti_Data);
                break;

            case 0x80000006: /* RPTAG_WriteMask */
                _graphics_SetWriteMask(GfxBase, rp, (ULONG)tag->ti_Data);
                break;

            case 0x80000007: /* RPTAG_MaxPen */
                /* Read-only, ignore */
                break;

            case 0x80000008: /* RPTAG_DrawBounds */
                /* Not implemented yet */
                break;

            default:
                DPRINTF (LOG_DEBUG, "_graphics: SetRPAttrsA() unknown tag 0x%08lx\n",
                         tag->ti_Tag);
                break;
        }
        tag++;
    }
}

static VOID _graphics_GetRPAttrsA ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register CONST struct RastPort * rp __asm("a0"),
                                                        register CONST struct TagItem * tags __asm("a1"))
{
    CONST struct TagItem *tag;
    ULONG MaxPen, z;

    DPRINTF (LOG_DEBUG, "_graphics: GetRPAttrsA() rp=0x%08lx, tags=0x%08lx\n",
             (ULONG)rp, (ULONG)tags);

    if (!rp || !tags)
        return;

    /* Iterate through tags */
    tag = tags;
    while (tag->ti_Tag != TAG_DONE)
    {
        switch (tag->ti_Tag)
        {
            case TAG_IGNORE:
                break;

            case TAG_MORE:
                tag = (CONST struct TagItem *)tag->ti_Data;
                continue;

            case TAG_SKIP:
                tag += tag->ti_Data + 1;
                continue;

            case 0x80000000: /* RPTAG_Font */
                *((ULONG *)tag->ti_Data) = (ULONG)rp->Font;
                break;

            case 0x80000002: /* RPTAG_APen */
                *((ULONG *)tag->ti_Data) = (ULONG)_graphics_GetAPen(GfxBase, (struct RastPort *)rp);
                break;

            case 0x80000003: /* RPTAG_BPen */
                *((ULONG *)tag->ti_Data) = (ULONG)_graphics_GetBPen(GfxBase, (struct RastPort *)rp);
                break;

            case 0x80000004: /* RPTAG_DrMd */
                *((ULONG *)tag->ti_Data) = (ULONG)_graphics_GetDrMd(GfxBase, (struct RastPort *)rp);
                break;

            case 0x80000005: /* RPTAG_OutlinePen */
                *((ULONG *)tag->ti_Data) = (ULONG)_graphics_GetOutlinePen(GfxBase, (struct RastPort *)rp);
                break;

            case 0x80000006: /* RPTAG_WriteMask */
                *((ULONG *)tag->ti_Data) = (ULONG)rp->Mask;
                break;

            case 0x80000007: /* RPTAG_MaxPen */
                /* Calculate MaxPen from write mask */
                MaxPen = 0x01;
                z = (LONG)rp->Mask;
                if (z == 0)
                    MaxPen = 0x100;
                else
                    while (z != 0)
                    {
                        z >>= 1;
                        MaxPen <<= 1;
                    }
                *((ULONG *)tag->ti_Data) = MaxPen;
                break;

            case 0x80000008: /* RPTAG_DrawBounds */
            {
                /* AmigaOS 3.1 (verified on the reference machine) reports
                 * the drawable area in RastPort coordinates: the layer's
                 * size for a layered RastPort, else the whole BitMap
                 * (BytesPerRow * 8 wide), independent of what was drawn. */
                struct Rectangle *rect = (struct Rectangle *)tag->ti_Data;

                rect->MinX = 0;
                rect->MinY = 0;
                if (rp->Layer)
                {
                    rect->MaxX = rp->Layer->bounds.MaxX - rp->Layer->bounds.MinX;
                    rect->MaxY = rp->Layer->bounds.MaxY - rp->Layer->bounds.MinY;
                }
                else if (rp->BitMap)
                {
                    rect->MaxX = (WORD)(gfx_bm_width(rp->BitMap) - 1);
                    rect->MaxY = (WORD)(rp->BitMap->Rows - 1);
                }
                else
                {
                    rect->MaxX = -1;
                    rect->MaxY = -1;
                }
                break;
            }

            default:
                DPRINTF (LOG_DEBUG, "_graphics: GetRPAttrsA() unknown tag 0x%08lx\n",
                         tag->ti_Tag);
                break;
        }
        tag++;
    }
}

static ULONG _graphics_BestModeIDA ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register CONST struct TagItem * tags __asm("a0"))
{
    /*
     * BestModeIDA() finds the best display mode matching the given criteria.
     * Returns the ModeID or INVALID_ID (0xFFFFFFFF) if no suitable mode found.
     *
     * Phase 129: Improved implementation:
     *  - Respects BIDTAG_DIPFMustHave / BIDTAG_DIPFMustNotHave flags
     *  - Returns a fully-qualified PAL monitor ID so FindDisplayInfo succeeds
     *  - Falls back gracefully when no matching mode can satisfy the constraints
     */
    ULONG desiredWidth   = 640;
    ULONG desiredHeight  = 200;
    ULONG depth          = 4;
    ULONG mustHave       = 0;
    ULONG mustNotHave    = 0;
    ULONG sourceID       = INVALID_ID;
    ULONG monitorID      = INVALID_ID;
    const struct TagItem *tag;

    DPRINTF (LOG_DEBUG, "_graphics: BestModeIDA() tags=0x%08lx\n", (ULONG)tags);

    /* RTG: the host chooses among the board modes, or hands back to the
     * native selection below */
    {
        ULONG rtg = graphics_rtg_call(RTG_OP_BESTMODE, (ULONG)tags, 0, 0, 0);
        if (rtg != RTG_BEST_CLASSIC)
            return rtg;
    }

    /* Parse tags */
    if (tags) {
        for (tag = tags; tag->ti_Tag != TAG_DONE && tag->ti_Tag != 0; tag++) {
            switch (tag->ti_Tag) {
                case 0x80000004: /* BIDTAG_NominalWidth */
                case 0x80000006: /* BIDTAG_DesiredWidth */
                    desiredWidth = tag->ti_Data;
                    break;
                case 0x80000005: /* BIDTAG_NominalHeight */
                case 0x80000007: /* BIDTAG_DesiredHeight */
                    desiredHeight = tag->ti_Data;
                    break;
                case 0x80000008: /* BIDTAG_Depth */
                    depth = tag->ti_Data;
                    break;
                case 0x80000001: /* BIDTAG_DIPFMustHave */
                    mustHave = tag->ti_Data;
                    DPRINTF(LOG_DEBUG, "_graphics: BestModeIDA() BIDTAG_DIPFMustHave=0x%08lx\n", mustHave);
                    break;
                case 0x80000002: /* BIDTAG_DIPFMustNotHave */
                    mustNotHave = tag->ti_Data;
                    DPRINTF(LOG_DEBUG, "_graphics: BestModeIDA() BIDTAG_DIPFMustNotHave=0x%08lx\n", mustNotHave);
                    break;
                case 0x80000009: /* BIDTAG_MonitorID */
                    monitorID = tag->ti_Data;
                    break;
                case 0x8000000a: /* BIDTAG_SourceID */
                    sourceID = tag->ti_Data;
                    break;
                default:
                    break;
            }

            if (tag->ti_Tag == TAG_SKIP)
                tag += tag->ti_Data;
        }
    }

    (void)desiredHeight;
    (void)depth;

    /* Determine base geometry: HIRES for wide requests */
    ULONG baseKey = (desiredWidth > 400) ? HIRES_KEY : LORES_KEY;

    /* Choose monitor: prefer explicit monitor, otherwise PAL */
    ULONG chosenMonitor;
    if (monitorID != INVALID_ID && (monitorID == PAL_MONITOR_ID || monitorID == NTSC_MONITOR_ID))
        chosenMonitor = monitorID;
    else if (sourceID != INVALID_ID && (sourceID & MONITOR_ID_MASK) != 0)
        chosenMonitor = sourceID & MONITOR_ID_MASK;
    else
        chosenMonitor = PAL_MONITOR_ID;   /* Default to PAL */

    ULONG candidate = chosenMonitor | baseKey;

    /* Phase 129: honour DIPF MustHave / MustNotHave constraints.
     *
     * We build the DIPF flags that 'candidate' would have and check them
     * against the constraints.  If a constraint cannot be satisfied we return
     * INVALID_ID rather than a wrong mode, which is the correct Amiga behaviour
     * (the caller is expected to handle INVALID_ID gracefully).
     *
     * Constraints we can satisfy from our mode set:
     *   DIPF_IS_WB        — always true for our modes (we always set WB)
     *   DIPF_IS_PAL       — true for PAL_MONITOR_ID
     *   DIPF_IS_LACE      — we have LACE variants
     *   DIPF_IS_HAM       — we have HAM variants (not really rendered, but accepted)
     *   DIPF_IS_EHB       — we have EHB variants
     *   DIPF_IS_SPRITES   — always true for our modes
     *   DIPF_IS_DRAGGABLE — always true for our modes
     */

    /* Compute the DIPF flags our candidate mode would report */
    ULONG candidateDIPF = DIPF_IS_SPRITES | DIPF_IS_WB | DIPF_IS_DRAGGABLE | DIPF_IS_ECS;
    if (chosenMonitor == PAL_MONITOR_ID) candidateDIPF |= DIPF_IS_PAL;
    if (candidate & LACE)                candidateDIPF |= DIPF_IS_LACE;
    if (candidate & HAM)                 candidateDIPF |= DIPF_IS_HAM;

    /* Check MustNotHave: if candidate has a forbidden flag, we cannot satisfy */
    if (mustNotHave & candidateDIPF)
    {
        /* Try to remove conflicting optional bits from the candidate.
         * Most apps use MustNotHave to exclude LACE or foreign modes. */
        ULONG conflicting = mustNotHave & candidateDIPF;

        /* If only LACE is conflicting, try the non-interlaced variant */
        if (conflicting == DIPF_IS_LACE)
        {
            candidate &= ~LACE;
            candidateDIPF &= ~DIPF_IS_LACE;
        }
        else
        {
            /* Cannot resolve conflict — return INVALID_ID would be strict, but
             * Phase 129 philosophy: accept and virtualize rather than reject.
             * Many apps pass MustNotHave = DIPF_IS_FOREIGN | DIPF_IS_AA to
             * exclude AGA modes; we are already ECS-only so just accept. */
            DPRINTF(LOG_DEBUG, "_graphics: BestModeIDA() MustNotHave conflict 0x%08lx ignored (virtualized)\n", conflicting);
        }
    }

    /* Check MustHave: we must have all required flags */
    if (mustHave)
    {
        ULONG missing = mustHave & ~candidateDIPF;
        if (missing)
        {
            /* Try to satisfy: add LACE if required */
            if ((missing & DIPF_IS_LACE) && !(candidate & LACE))
            {
                candidate |= LACE;
                candidateDIPF |= DIPF_IS_LACE;
                missing &= ~DIPF_IS_LACE;
            }
            if ((missing & DIPF_IS_HAM) && !(candidate & HAM))
            {
                candidate |= HAM;
                candidateDIPF |= DIPF_IS_HAM;
                missing &= ~DIPF_IS_HAM;
            }
            /* If still missing required flags that we cannot supply at all: */
            if (missing & ~(DIPF_IS_SPRITES | DIPF_IS_WB | DIPF_IS_DRAGGABLE | DIPF_IS_ECS | DIPF_IS_PAL | DIPF_IS_LACE | DIPF_IS_HAM))
            {
                DPRINTF(LOG_DEBUG, "_graphics: BestModeIDA() cannot satisfy MustHave=0x%08lx missing=0x%08lx, using best-effort\n", mustHave, missing);
                /* Return the best effort rather than INVALID_ID so apps still get a usable mode */
            }
        }
    }

    /* Validate the final candidate is in our known-mode list; if not, round down */
    if (!graphics_display_id_is_known(candidate))
    {
        /* Strip exotic bits and try again */
        candidate = chosenMonitor | baseKey;
        if (!graphics_display_id_is_known(candidate))
            candidate = PAL_MONITOR_ID | HIRES_KEY;  /* guaranteed fallback */
    }

    DPRINTF(LOG_DEBUG, "_graphics: BestModeIDA() -> 0x%08lx (desiredWidth=%lu mustHave=0x%08lx mustNotHave=0x%08lx)\n",
            candidate, desiredWidth, mustHave, mustNotHave);

    return candidate;
}

static GFX_ENTRY VOID _graphics_WriteChunkyPixels ( register struct GfxBase * GfxBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"),
                                                        register ULONG xstart __asm("d0"),
                                                        register ULONG ystart __asm("d1"),
                                                        register ULONG xstop __asm("d2"),
                                                        register ULONG ystop __asm("d3"),
                                                        register CONST UBYTE * array __asm("a2"),
                                                        register LONG bytesperrow __asm("d4"))
{
    ULONG y;

    /* GCC m68k inline stubs may use move.w for d-register args, leaving
     * upper 16 bits with garbage.  Mask coordinates to 16 bits and
     * sign-extend bytesperrow. */
    xstart      = (ULONG)(UWORD)xstart;
    ystart      = (ULONG)(UWORD)ystart;
    xstop       = (ULONG)(UWORD)xstop;
    ystop       = (ULONG)(UWORD)ystop;
    bytesperrow = (LONG)(WORD)bytesperrow;

    DPRINTF (LOG_DEBUG, "_graphics: WriteChunkyPixels() rp=0x%08lx, (%ld,%ld)-(%ld,%ld), bpr=%ld\n",
             (ULONG)rp, xstart, ystart, xstop, ystop, bytesperrow);

    if (!rp || !rp->BitMap || !array)
        return;

    /* Validate coordinates */
    if (xstart > xstop || ystart > ystop)
        return;

    if (gfx_rtg_pixarray(rp, RTG_R_WRITE8, (WORD)xstart, (WORD)ystart,
                                       (UWORD)(xstop - xstart + 1), (UWORD)(ystop - ystart + 1),
                                       (UBYTE *)array, (UWORD)bytesperrow))
        return;

    for (y = ystart; y <= ystop; y++, array += bytesperrow)
        gfx_chunky_write(GfxBase, rp, (WORD)xstart, (WORD)y, array, (UWORD)(xstop - xstart + 1));
}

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

extern APTR              __g_lxa_graphics_FuncTab [];
extern struct MyDataInit __g_lxa_graphics_DataTab;
extern struct InitTable  __g_lxa_graphics_InitTab;
extern APTR              __g_lxa_graphics_EndResident;

static struct Resident __aligned ROMTag =
{                                 //                               offset
    RTC_MATCHWORD,                // UWORD rt_MatchWord;                0
    &ROMTag,                      // struct Resident *rt_MatchTag;      2
    &__g_lxa_graphics_EndResident, // APTR  rt_EndSkip;                  6
    RTF_AUTOINIT,                 // UBYTE rt_Flags;                    7
    VERSION,                      // UBYTE rt_Version;                  8
    NT_LIBRARY,                   // UBYTE rt_Type;                     9
    0,                            // BYTE  rt_Pri;                     10
    &_g_graphics_ExLibName[0],     // char  *rt_Name;                   14
    &_g_graphics_ExLibID[0],       // char  *rt_IdString;               18
    &__g_lxa_graphics_InitTab      // APTR  rt_Init;                    22
};

APTR __g_lxa_graphics_EndResident;
struct Resident *__lxa_graphics_ROMTag = &ROMTag;

struct InitTable __g_lxa_graphics_InitTab =
{
    (ULONG)               sizeof(struct GfxBase),        // LibBaseSize
    (APTR              *) &__g_lxa_graphics_FuncTab[0],  // FunctionTable
    (APTR)                &__g_lxa_graphics_DataTab,     // DataTable
    (APTR)                __g_lxa_graphics_InitLib       // InitLibFn
};

/*
 * A0 survives the text measuring functions (Phase 237c, probe
 * graphics/textregs): on AmigaOS 3.1 TextLength(), TextExtent() and
 * TextFit() return with A0 still pointing to the string.  Fish
 * CopperPrefs takes the length of the string at A0 after TextFit().
 */
#define GFX_KEEP_A0(fn)                                        \
    extern void fn##_A0(void);                                 \
    asm(".text\n\t.even\n"                                     \
        "_" #fn "_A0:\n\t"                                      \
        "move.l a0,-(sp)\n\t"                                   \
        "jsr _" #fn "\n\t"                                      \
        "move.l (sp)+,a0\n\t"                                   \
        "rts\n");
GFX_KEEP_A0(_graphics_TextLength)
GFX_KEEP_A0(_graphics_TextExtent)
GFX_KEEP_A0(_graphics_TextFit)

CLEARS_D1(_graphics_LoadRGB4);
CLEARS_D1(_graphics_SetRGB4);
CLEARS_D1(_graphics_SetRGB32);
CLEARS_D1(_graphics_LoadRGB32);

APTR __g_lxa_graphics_FuncTab [] =
{
    __g_lxa_graphics_OpenLib,
    __g_lxa_graphics_CloseLib,
    __g_lxa_graphics_ExpungeLib,
    __g_lxa_graphics_ExtFuncLib,
    _graphics_BltBitMap, // offset = -30
    _graphics_BltTemplate_Locked, // offset = -36
    _graphics_ClearEOL_Locked, // offset = -42
    _graphics_ClearScreen_Locked, // offset = -48
    _graphics_TextLength_A0, // offset = -54
    _graphics_Text_Locked, // offset = -60
    _graphics_SetFont, // offset = -66
    _graphics_OpenFont, // offset = -72
    _graphics_CloseFont, // offset = -78
    _graphics_AskSoftStyle, // offset = -84
    _graphics_SetSoftStyle, // offset = -90
    _graphics_AddBob, // offset = -96
    _graphics_AddVSprite, // offset = -102
    _graphics_DoCollision, // offset = -108
    _graphics_DrawGList, // offset = -114
    _graphics_InitGels, // offset = -120
    _graphics_InitMasks, // offset = -126
    _graphics_RemIBob, // offset = -132
    _graphics_RemVSprite, // offset = -138
    _graphics_SetCollision, // offset = -144
    _graphics_SortGList, // offset = -150
    _graphics_AddAnimOb, // offset = -156
    _graphics_Animate, // offset = -162
    _graphics_GetGBuffers, // offset = -168
    _graphics_InitGMasks, // offset = -174
    _graphics_DrawEllipse_Locked, // offset = -180
    _graphics_AreaEllipse, // offset = -186
    _graphics_LoadRGB4_D1, // offset = -192
    _graphics_InitRastPort, // offset = -198
    _graphics_InitVPort, // offset = -204
    _graphics_MrgCop, // offset = -210
    _graphics_MakeVPort, // offset = -216
    _graphics_LoadView, // offset = -222
    _graphics_WaitBlit_regs, // offset = -228
    _graphics_SetRast_Locked, // offset = -234
    _graphics_Move, // offset = -240
    _graphics_Draw_Locked, // offset = -246
    _graphics_AreaMove, // offset = -252
    _graphics_AreaDraw, // offset = -258
    _graphics_AreaEnd_Locked, // offset = -264
    _graphics_WaitTOF, // offset = -270
    _graphics_QBlit, // offset = -276
    _graphics_InitArea, // offset = -282
    _graphics_SetRGB4_D1, // offset = -288
    _graphics_QBSBlit, // offset = -294
    _graphics_BltClear_Regs, // offset = -300
    _graphics_RectFill_Locked, // offset = -306
    _graphics_BltPattern_Locked, // offset = -312
    _graphics_ReadPixel_Brief, // offset = -318
    _graphics_WritePixel_Brief, // offset = -324
    _graphics_Flood_Locked, // offset = -330
    _graphics_PolyDraw_Locked, // offset = -336
    _graphics_SetAPen, // offset = -342
    _graphics_SetBPen, // offset = -348
    _graphics_SetDrMd, // offset = -354
    _graphics_InitView, // offset = -360
    _graphics_CBump, // offset = -366
    _graphics_CMove, // offset = -372
    _graphics_CWait, // offset = -378
    _graphics_VBeamPos, // offset = -384
    _graphics_InitBitMap, // offset = -390
    _graphics_ScrollRaster, // offset = -396
    _graphics_WaitBOVP, // offset = -402
    _graphics_GetSprite, // offset = -408
    _graphics_FreeSprite, // offset = -414
    _graphics_ChangeSprite, // offset = -420
    _graphics_MoveSprite, // offset = -426
    _graphics_LockLayerRom, // offset = -432
    _graphics_UnlockLayerRom, // offset = -438
    _graphics_SyncSBitMap, // offset = -444
    _graphics_CopySBitMap, // offset = -450
    _graphics_OwnBlitter_regs, // offset = -456
    _graphics_DisownBlitter_regs, // offset = -462
    _graphics_InitTmpRas, // offset = -468
    _graphics_AskFont, // offset = -474
    _graphics_AddFont, // offset = -480
    _graphics_RemFont, // offset = -486
    _graphics_AllocRaster, // offset = -492
    _graphics_FreeRaster, // offset = -498
    _graphics_AndRectRegion, // offset = -504
    _graphics_OrRectRegion, // offset = -510
    _graphics_NewRegion_CC, // offset = -516
    _graphics_ClearRectRegion, // offset = -522
    _graphics_ClearRegion, // offset = -528
    _graphics_DisposeRegion, // offset = -534
    _graphics_FreeVPortCopLists, // offset = -540
    _graphics_FreeCopList, // offset = -546
    _graphics_ClipBlit, // offset = -552
    _graphics_XorRectRegion, // offset = -558
    _graphics_FreeCprList, // offset = -564
    _graphics_GetColorMap, // offset = -570
    _graphics_FreeColorMap, // offset = -576
    _graphics_GetRGB4, // offset = -582
    _graphics_ScrollVPort, // offset = -588
    _graphics_UCopperListInit, // offset = -594
    _graphics_FreeGBuffers, // offset = -600
    _graphics_BltBitMapRastPort, // offset = -606
    _graphics_OrRegionRegion, // offset = -612
    _graphics_XorRegionRegion, // offset = -618
    _graphics_AndRegionRegion, // offset = -624
    _graphics_SetRGB4CM, // offset = -630
    _graphics_BltMaskBitMapRastPort, // offset = -636
    _graphics_private0, // offset = -642
    _graphics_private1, // offset = -648
    _graphics_AttemptLockLayerRom, // offset = -654
    _graphics_GfxNew, // offset = -660
    _graphics_GfxFree, // offset = -666
    _graphics_GfxAssociate, // offset = -672
    _graphics_BitMapScale, // offset = -678
    _graphics_ScalerDiv, // offset = -684
    _graphics_TextExtent_A0, // offset = -690
    _graphics_TextFit_A0, // offset = -696
    _graphics_GfxLookUp, // offset = -702
    _graphics_VideoControl, // offset = -708
    _graphics_OpenMonitor, // offset = -714
    _graphics_CloseMonitor, // offset = -720
    _graphics_FindDisplayInfo, // offset = -726
    _graphics_NextDisplayInfo, // offset = -732
    _graphics_private2, // offset = -738
    _graphics_private3, // offset = -744
    _graphics_SetDisplayInfoData, // offset = -750
    _graphics_GetDisplayInfoData, // offset = -756
    _graphics_FontExtent, // offset = -762
    _graphics_ReadPixelLine8_Locked, // offset = -768
    _graphics_WritePixelLine8_Locked, // offset = -774
    _graphics_ReadPixelArray8_Locked, // offset = -780
    _graphics_WritePixelArray8_Locked, // offset = -786
    _graphics_GetVPModeID, // offset = -792
    _graphics_ModeNotAvailable, // offset = -798
    _graphics_private5, // offset = -804
    _graphics_EraseRect_Locked, // offset = -810
    _graphics_ExtendFont, // offset = -816
    _graphics_StripFont, // offset = -822
    _graphics_CalcIVG, // offset = -828
    _graphics_AttachPalExtra, // offset = -834
    _graphics_ObtainBestPenA, // offset = -840
    _graphics_private6, // offset = -846
    _graphics_SetRGB32_D1, // offset = -852
    _graphics_GetAPen, // offset = -858
    _graphics_GetBPen, // offset = -864
    _graphics_GetDrMd, // offset = -870
    _graphics_GetOutlinePen, // offset = -876
    _graphics_LoadRGB32_D1, // offset = -882
    _graphics_SetChipRev, // offset = -888
    _graphics_SetABPenDrMd, // offset = -894
    _graphics_GetRGB32, // offset = -900
    _graphics_private7, // offset = -906
    _graphics_private8, // offset = -912
    _graphics_AllocBitMap, // offset = -918
    _graphics_FreeBitMap, // offset = -924
    _graphics_GetExtSpriteA, // offset = -930
    _graphics_CoerceMode, // offset = -936
    _graphics_ChangeVPBitMap, // offset = -942
    _graphics_ReleasePen, // offset = -948
    _graphics_ObtainPen, // offset = -954
    _graphics_GetBitMapAttr, // offset = -960
    _graphics_AllocDBufInfo, // offset = -966
    _graphics_FreeDBufInfo, // offset = -972
    _graphics_SetOutlinePen, // offset = -978
    _graphics_SetWriteMask, // offset = -984
    _graphics_SetMaxPen, // offset = -990
    _graphics_SetRGB32CM, // offset = -996
    _graphics_ScrollRasterBF, // offset = -1002
    _graphics_FindColor, // offset = -1008
    _graphics_private9, // offset = -1014
    _graphics_AllocSpriteDataA, // offset = -1020
    _graphics_ChangeExtSpriteA, // offset = -1026
    _graphics_FreeSpriteData, // offset = -1032
    _graphics_SetRPAttrsA, // offset = -1038
    _graphics_GetRPAttrsA, // offset = -1044
    _graphics_BestModeIDA, // offset = -1050
    _graphics_WriteChunkyPixels_Locked, // offset = -1056
    (APTR) ((LONG)-1)
};

struct MyDataInit __g_lxa_graphics_DataTab =
{
    /* ln_Type      */ INITBYTE(OFFSET(Node,         ln_Type),      NT_LIBRARY),
    /* ln_Name      */ 0x80, (UBYTE) (ULONG) OFFSET(Node,    ln_Name), (ULONG) &_g_graphics_ExLibName[0],
    /* lib_Flags    */ INITBYTE(OFFSET(Library,      lib_Flags),    LIBF_SUMUSED|LIBF_CHANGED),
    /* lib_Version  */ INITWORD(OFFSET(Library,      lib_Version),  VERSION),
    /* lib_Revision */ INITWORD(OFFSET(Library,      lib_Revision), REVISION),
    /* lib_IdString */ 0x80, (UBYTE) (ULONG) OFFSET(Library, lib_IdString), (ULONG) &_g_graphics_ExLibID[0],
    (ULONG) 0
};
