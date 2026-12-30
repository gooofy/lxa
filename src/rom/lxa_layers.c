/*
 * lxa_layers.c - layers.library implementation for lxa
 *
 * Implements the AmigaOS layers.library for window clipping and refresh handling.
 * This library manages layers (drawing regions) that can overlap and be reordered.
 *
 * Copyright (C) 2026 by G. Bartsch. Licensed under the MIT License.
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <exec/initializers.h>
#include <exec/semaphores.h>
#include <exec/lists.h>

#include <clib/exec_protos.h>
#include <inline/exec.h>

#include <graphics/gfx.h>
#include <graphics/gfxbase.h>
#include <graphics/rastport.h>
#include <graphics/clip.h>
#include <graphics/layers.h>
#include <graphics/layersext.h>
#include <graphics/regions.h>

#include <utility/tagitem.h>

#include <clib/graphics_protos.h>
#include <clib/utility_protos.h>
#include <inline/graphics.h>
#include <inline/utility.h>

#include <clib/layers_protos.h>

//#define ENABLE_DEBUG
#include "util.h"
#include "lxa_layers.h"

#define VERSION    40
#define REVISION   1
#define EXLIBNAME  "layers"
#define EXLIBVER   " 40.1 (15.2.93)\r\n"

char __aligned _g_layers_ExLibName [] = EXLIBNAME ".library";
char __aligned _g_layers_ExLibID   [] = EXLIBNAME EXLIBVER;
char __aligned _g_layers_Copyright [] = "(C)opyright 2026 by G. Bartsch. Licensed under the MIT License.";

char __aligned _g_layers_VERSTRING [] = "\0$VER: " EXLIBNAME EXLIBVER;

/* SMART_REFRESH: LAYERSMART set, LAYERSUPER NOT set */
#define IS_SMARTREFRESH(l) (LAYERSMART == ((l)->Flags & (LAYERSMART | LAYERSUPER)))

extern struct ExecBase *SysBase;

#define LXA_RTG_M68K
#include "lxa_rtg.h"

/* backing store of an RTG screen is a chunky bitmap in the screen format */
#define LAYER_FRIEND(bm) (lxa_rtg_is(bm) ? (bm) : NULL)
extern struct GfxBase  *GfxBase;
extern struct UtilityBase *UtilityBase;

/*
 * LayersBase structure - library base for layers.library
 */
struct LayersBase
{
    struct Library lib;
    /* Add any global state here if needed */
};

static struct LayersBase *LayersBase;

static BOOL IntersectRectangles(const struct Rectangle *r1, const struct Rectangle *r2,
                                struct Rectangle *result);
static void RebuildClipRects(struct Layer *layer);
static void RebuildClipRectsFrom(struct Layer *layer);

static struct Layer *CreateLayerTagListInternal(struct LayersBase *LayersBase,
                                                struct Layer_Info *li,
                                                struct BitMap *bm,
                                                LONG x0,
                                                LONG y0,
                                                LONG x1,
                                                LONG y1,
                                                LONG flags,
                                                struct TagItem *tagList);
static void InvokeBackfillForNewLayer(struct Layer *layer);
struct LayerVisSnap
{
    struct Layer    *layer;
    struct Region   *vis;       /* visible area before, screen coordinates */
    struct Rectangle bounds;    /* bounds before */
    BOOL             joined;    /* the layer's clipped away part is in its ClipRects, */
    struct ClipRect *inside;    /* behind this one: see JoinClipped() */
};
static struct LayerVisSnap *LayerVisSnapTake(struct Layer_Info *li, struct Layer *only, WORD *count);
static void LayerVisSnapDamage(struct Layer_Info *li, struct LayerVisSnap *s, WORD n);
static void RebuildAllWithDamage(struct Layer_Info *li);
struct ArrangeCtx;
static struct ArrangeCtx *ArrangeBegin(struct Layer_Info *li, struct Layer *changed,
                                       const struct Rectangle *old_bounds, struct Layer *only);
static void ArrangeEnd(struct Layer_Info *li, struct ArrangeCtx *c, struct Layer *gone);
static void LayerHookRect(struct Layer *layer, struct Hook *hook, const struct Rectangle *r);

/* ========================================================================
 * Library management functions
 * ======================================================================== */

struct LayersBase * __g_lxa_layers_InitLib ( register struct LayersBase *layersb __asm("d0"),
                                              register BPTR               seglist __asm("a0"),
                                              register struct ExecBase   *sysb    __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_layers: InitLib() called\n");
    LayersBase = layersb;
    return layersb;
}

struct LayersBase * __g_lxa_layers_OpenLib ( register struct LayersBase *layersb __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_layers: OpenLib() called\n");
    layersb->lib.lib_OpenCnt++;
    layersb->lib.lib_Flags &= ~LIBF_DELEXP;
    return layersb;
}

BPTR __g_lxa_layers_CloseLib ( register struct LayersBase *layersb __asm("a6"))
{
    return NULL;
}

BPTR __g_lxa_layers_ExpungeLib ( register struct LayersBase *layersb __asm("a6"))
{
    return NULL;
}

ULONG __g_lxa_layers_ExtFuncLib(void)
{
    PRIVATE_FUNCTION_ERROR("_layers", "ExtFuncLib");
    return 0;
}

/* ========================================================================
 * Helper functions
 * ======================================================================== */

/*
 * A change of the layers: Layer_Info and every layer are locked, in one step
 * (lxa_locks.c).  The change waits for every layer, as on AmigaOS 3.1 (probe
 * layers/oplocks): a task that draws between BeginUpdate() and EndUpdate() keeps
 * its ClipRects.  While it waits it has none of the locks: the holder may have to
 * draw in another layer before it lets go, or open or close a window (the program
 * that refreshes one window and writes to the console in another while the user
 * drags the first).  The others wait behind it (probe intuition/arrangequeue).
 */
static void LockArrangement(struct Layer_Info *li)
{
    struct LxaAsk ask;

    ask.li = li;
    lxa_lock_all(&ask, TRUE);
}

static void UnlockArrangement(struct Layer_Info *li)
{
    struct Layer *l;

    for (l = li->top_layer; l; l = l->back)
        ReleaseSemaphore(&l->Lock);
    ReleaseSemaphore(&li->Lock);
}

/* LockLayers(), also for Intuition's menus: input.device's task must get out of
 * every wait, so it has no lock while it waits */
void lxa_lock_layers(struct Layer_Info *li)
{
    LockArrangement(li);
    li->LockLayersCount++;
}

/*
 * A semaphore whose memory is about to be freed: whoever waits for it gets it
 * first and finds nothing left to do; otherwise he would wait for ever.  The
 * caller may have it several times (CloseWindow() between BeginRefresh() and
 * EndRefresh()) and gives all of them back.
 */
void lxa_retire_lock(struct SignalSemaphore *lock)
{
    struct Task *me = FindTask(NULL);

    Forbid();
    lxa_lock_gone(lock);
    while (lock->ss_NestCount > 0 && lock->ss_Owner == me)
        ReleaseSemaphore(lock);
    ObtainSemaphore(lock);
    while (lock->ss_WaitQueue.mlh_Head->mln_Succ)
    {
        ReleaseSemaphore(lock);
        ObtainSemaphore(lock);
    }
    Permit();
}

/*
 * Intuition repairs the layers whose damage grew and tells the programs, with
 * Layer_Info locked: CloseWindow() takes the window off its layers under the same
 * lock.  When a layer is another task's, all that the repair needs is asked for
 * together, without Layer_Info meanwhile, which its holder may need to get on.
 * Each step starts from the front again: for that, and for what a gadget class
 * does while it draws.
 */
static BOOL Repair(struct Layer *l, struct LxaAsk *ask)
{
    LXA_LAYER_GREW(l) = FALSE;
    if (l->Window ? lxa_repair_window(l, ask) : lxa_repair_screen_bar(l, ask))
        return TRUE;
    LXA_LAYER_GREW(l) = TRUE;
    return FALSE;
}

static void RepairDamage(struct Layer_Info *li)
{
    struct LxaAsk ask, inner;
    struct Layer *l;
    BOOL have;

    for (;;)
    {
        for (l = li->top_layer; l && !LXA_LAYER_GREW(l); l = l->back)
            ;
        if (!l)
            return;
        if (Repair(l, &ask))
            continue;
        Forbid();                       /* it stays until this has asked for it */
        ReleaseSemaphore(&li->Lock);
        have = lxa_lock_all(&ask, TRUE);
        ObtainSemaphore(&li->Lock);
        Permit();
        if (have)
        {
            /* (another task may have done it) */
            if (LXA_LAYER_GREW(l))
                Repair(l, &inner);
            lxa_unlock_all(&ask);
        }
    }
}

/* the end of a change that may have damaged layers; `gone' has left the list */
static void FinishArrangement(struct Layer_Info *li, struct Layer *gone)
{
    struct Layer *l;

    for (l = li->top_layer; l; l = l->back)
        ReleaseSemaphore(&l->Lock);
    if (gone)
        ReleaseSemaphore(&gone->Lock);
    RepairDamage(li);
    ReleaseSemaphore(&li->Lock);
}

/*
 * All ClipRects of a layer: between BeginUpdate() and EndUpdate() the
 * ClipRect list is only the damaged part.
 */
static struct ClipRect *LayerAllClipRects(const struct Layer *l)
{
    return (l->Flags & LAYERUPDATING) && l->Undamaged ? l->Undamaged : l->ClipRect;
}

/*
 * With a clip region the ClipRects are what lies inside of it, covered or not,
 * and l->clipped is the rest, each with a backing store of its own (AmigaOS 3.1,
 * probe layers/clipcovered).  Contents and damage are those of the whole layer:
 * whoever changes the arrangement joins the two lists first, and separates them
 * at the ClipRect returned, NULL when nothing is inside.
 */
static struct ClipRect *JoinClipped(struct Layer *l)
{
    struct ClipRect **head = (l->Flags & LAYERUPDATING) && l->Undamaged ? &l->Undamaged : &l->ClipRect;
    struct ClipRect *last = *head;

    while (last && last->Next)
        last = last->Next;
    if (last)
        last->Next = l->clipped;
    else
        *head = l->clipped;
    l->clipped = NULL;
    return last;
}

/* not during an update: the ClipRects are those of the whole layer */
static void SeparateClipped(struct Layer *l, struct ClipRect *last)
{
    if (last)
    {
        l->clipped = last->Next;
        last->Next = NULL;
    }
    else
    {
        l->clipped = l->ClipRect;
        l->ClipRect = NULL;
    }
}

/*
 * The ClipRects of an update have a backing store of their own for what is
 * covered (AmigaOS 3.1, probe layers/updatecovered): this copies between it
 * and the layer's, at the start and at the end of the update.
 */
static void CopyUpdateStore(const struct ClipRect *update, const struct ClipRect *all, BOOL back)
{
    const struct ClipRect *u, *a;

    for (u = update; u; u = u->Next)
    {
        if (!u->obscured || !u->BitMap)
            continue;
        for (a = all; a; a = a->Next)
        {
            struct Rectangle r;
            WORD ux, uy, ax, ay, w, h;

            if (!a->obscured || !a->BitMap || !IntersectRectangles(&u->bounds, &a->bounds, &r))
                continue;
            ux = r.MinX - u->bounds.MinX;
            uy = r.MinY - u->bounds.MinY;
            ax = r.MinX - a->bounds.MinX;
            ay = r.MinY - a->bounds.MinY;
            w = r.MaxX - r.MinX + 1;
            h = r.MaxY - r.MinY + 1;
            if (back)
                BltBitMap(u->BitMap, ux, uy, a->BitMap, ax, ay, w, h, 0xC0, 0xFF, NULL);
            else
                BltBitMap(a->BitMap, ax, ay, u->BitMap, ux, uy, w, h, 0xC0, 0xFF, NULL);
        }
    }
}

/* what the update has drawn so far where the layer is covered joins the rest */
static void KeepUpdateStore(struct Layer *layer)
{
    if ((layer->Flags & LAYERUPDATING) && layer->Undamaged && layer->ClipRect != layer->Undamaged)
        CopyUpdateStore(layer->ClipRect, layer->Undamaged, TRUE);
}

/*
 * Allocate a ClipRect from the Layer_Info pool or fresh memory
 */
static struct ClipRect *AllocClipRect(struct Layer_Info *li)
{
    struct ClipRect *cr;

    /* Try to reuse from FreeClipRects pool.  BeginUpdate() gets here with only
     * its own layer locked, so two tasks may. */
    if (li)
    {
        Forbid();
        cr = li->FreeClipRects;
        if (cr)
            li->FreeClipRects = cr->Next;
        Permit();
        if (cr)
        {
            memset(cr, 0, sizeof(struct ClipRect));
            cr->home = li;
            return cr;
        }
    }

    /* Allocate fresh */
    cr = AllocMem(sizeof(struct ClipRect), MEMF_PUBLIC | MEMF_CLEAR);
    if (cr)
    {
        cr->home = li;
    }
    return cr;
}

static BOOL IsBackdropLayer(const struct Layer *layer)
{
    return layer && ((layer->Flags & LAYERBACKDROP) != 0);
}

static struct Layer *FindBackmostLayer(struct Layer_Info *li)
{
    struct Layer *layer;

    if (!li)
        return NULL;

    layer = li->top_layer;
    while (layer && layer->back)
        layer = layer->back;

    return layer;
}

static struct Layer *FindFrontmostBackdrop(struct Layer_Info *li)
{
    struct Layer *layer;

    if (!li)
        return NULL;

    layer = li->top_layer;
    while (layer)
    {
        if (IsBackdropLayer(layer))
            return layer;
        layer = layer->back;
    }

    return NULL;
}

/* The list of layers changes under Forbid(): Intuition walks it so, without a lock,
 * to find the window that was clicked on. */
static void UnlinkLayerFromInfo(struct Layer_Info *li, struct Layer *layer)
{
    if (!li || !layer)
        return;

    Forbid();
    if (layer->front)
        layer->front->back = layer->back;
    else
        li->top_layer = layer->back;

    if (layer->back)
        layer->back->front = layer->front;

    layer->front = NULL;
    layer->back = NULL;
    Permit();
}

static void InsertLayerAtFront(struct Layer_Info *li, struct Layer *layer)
{
    if (!li || !layer)
        return;

    Forbid();
    layer->front = NULL;
    layer->back = li->top_layer;
    if (li->top_layer)
        li->top_layer->front = layer;
    li->top_layer = layer;
    Permit();
}

static void InsertLayerInFrontOf(struct Layer_Info *li, struct Layer *layer, struct Layer *other)
{
    if (!li || !layer)
        return;

    Forbid();
    layer->front = other ? other->front : FindBackmostLayer(li);
    layer->back = other;
    if (layer->front)
        layer->front->back = layer;
    else
        li->top_layer = layer;
    if (other)
        other->front = layer;
    Permit();
}

/* it goes in front of `other` (NULL: behind all), and is never missing in between */
static void MoveLayerInList(struct Layer_Info *li, struct Layer *layer, struct Layer *other)
{
    Forbid();
    UnlinkLayerFromInfo(li, layer);
    InsertLayerInFrontOf(li, layer, other);
    Permit();
}

/*
 * Return a ClipRect to the Layer_Info pool
 */
static void FreeClipRect(struct Layer_Info *li, struct ClipRect *cr)
{
    if (!cr)
        return;

    /* Free any backing store bitmap (SMART_REFRESH) */
    if (cr->BitMap)
    {
        FreeBitMap(cr->BitMap);
        cr->BitMap = NULL;
    }

    cr->obscured = 0;

    if (li)
    {
        /* Return to pool */
        Forbid();
        cr->Next = li->FreeClipRects;
        li->FreeClipRects = cr;
        Permit();
    }
    else
    {
        FreeMem(cr, sizeof(struct ClipRect));
    }
}

/*
 * Free all ClipRects in a list
 */
static void FreeClipRectList(struct Layer_Info *li, struct ClipRect *cr)
{
    while (cr)
    {
        struct ClipRect *next = cr->Next;
        FreeClipRect(li, cr);
        cr = next;
    }
}

/*
 * Create a simple ClipRect covering the entire layer bounds
 * For a single layer with no overlapping, this is all we need.
 */
static struct ClipRect *CreateSimpleClipRect(struct Layer_Info *li, struct Layer *layer)
{
    struct Rectangle bounds;
    struct Rectangle clipped;
    struct ClipRect *cr = AllocClipRect(li);
    if (!cr)
        return NULL;

    bounds = layer->bounds;
    /* empty Layer_Info bounds (the default) mean "no clipping" */
    if (li && (li->bounds.MaxX > li->bounds.MinX || li->bounds.MaxY > li->bounds.MinY))
    {
        if (!IntersectRectangles(&bounds, &li->bounds, &clipped))
        {
            FreeClipRect(li, cr);
            return NULL;
        }

        bounds = clipped;
    }

    cr->bounds = bounds;
    cr->obscured = 0;  /* Visible */
    cr->BitMap = NULL; /* Draw directly to screen */
    cr->Next = NULL;

    return cr;
}

/*
 * Check if rectangle A completely contains rectangle B
 */
static BOOL RectContainsRect(const struct Rectangle *outer, const struct Rectangle *inner)
{
    return (inner->MinX >= outer->MinX && inner->MaxX <= outer->MaxX &&
            inner->MinY >= outer->MinY && inner->MaxY <= outer->MaxY);
}

/*
 * Split a rectangle around an obscuring rectangle.
 * This creates up to 4 new rectangles: top, bottom, left, right portions
 * that are not covered by the obscuring rectangle.
 * Returns a linked list of ClipRects.
 */
static struct ClipRect *SplitRectAroundObscurer(struct Layer_Info *li,
                                                  struct Rectangle *rect,
                                                  struct Rectangle *obscurer)
{
    struct ClipRect *head = NULL;
    struct ClipRect *tail = NULL;
    struct ClipRect *cr;

    /* Calculate the intersection */
    WORD isect_minx = (rect->MinX > obscurer->MinX) ? rect->MinX : obscurer->MinX;
    WORD isect_miny = (rect->MinY > obscurer->MinY) ? rect->MinY : obscurer->MinY;
    WORD isect_maxx = (rect->MaxX < obscurer->MaxX) ? rect->MaxX : obscurer->MaxX;
    WORD isect_maxy = (rect->MaxY < obscurer->MaxY) ? rect->MaxY : obscurer->MaxY;

    /* No intersection? Return NULL */
    if (isect_minx > isect_maxx || isect_miny > isect_maxy)
        return NULL;

    /* Top strip: from rect top to obscurer top */
    if (rect->MinY < isect_miny)
    {
        cr = AllocClipRect(li);
        if (cr)
        {
            cr->bounds.MinX = rect->MinX;
            cr->bounds.MinY = rect->MinY;
            cr->bounds.MaxX = rect->MaxX;
            cr->bounds.MaxY = isect_miny - 1;
            cr->obscured = 0;
            if (tail)
            {
                tail->Next = cr;
                tail = cr;
            }
            else
            {
                head = tail = cr;
            }
        }
    }

    /* Bottom strip: from obscurer bottom to rect bottom */
    if (rect->MaxY > isect_maxy)
    {
        cr = AllocClipRect(li);
        if (cr)
        {
            cr->bounds.MinX = rect->MinX;
            cr->bounds.MinY = isect_maxy + 1;
            cr->bounds.MaxX = rect->MaxX;
            cr->bounds.MaxY = rect->MaxY;
            cr->obscured = 0;
            if (tail)
            {
                tail->Next = cr;
                tail = cr;
            }
            else
            {
                head = tail = cr;
            }
        }
    }

    /* Left strip: from rect left to obscurer left (only in intersection Y range) */
    if (rect->MinX < isect_minx)
    {
        cr = AllocClipRect(li);
        if (cr)
        {
            cr->bounds.MinX = rect->MinX;
            cr->bounds.MinY = isect_miny;
            cr->bounds.MaxX = isect_minx - 1;
            cr->bounds.MaxY = isect_maxy;
            cr->obscured = 0;
            if (tail)
            {
                tail->Next = cr;
                tail = cr;
            }
            else
            {
                head = tail = cr;
            }
        }
    }

    /* Right strip: from obscurer right to rect right (only in intersection Y range) */
    if (rect->MaxX > isect_maxx)
    {
        cr = AllocClipRect(li);
        if (cr)
        {
            cr->bounds.MinX = isect_maxx + 1;
            cr->bounds.MinY = isect_miny;
            cr->bounds.MaxX = rect->MaxX;
            cr->bounds.MaxY = isect_maxy;
            cr->obscured = 0;
            if (tail)
            {
                tail->Next = cr;
                tail = cr;
            }
            else
            {
                head = tail = cr;
            }
        }
    }

    return head;
}

static void RebuildAllClipRects(struct Layer_Info *li)
{
    if (!li)
        return;

    RebuildClipRectsFrom(li->top_layer);
}

/*
 * Check if two rectangles overlap
 */
static BOOL RectsOverlap(const struct Rectangle *r1, const struct Rectangle *r2)
{
    return (r1->MinX <= r2->MaxX && r1->MaxX >= r2->MinX &&
            r1->MinY <= r2->MaxY && r1->MaxY >= r2->MinY);
}

static BOOL IntersectLayerBounds(const struct Layer *layer,
                                 const struct Rectangle *rect,
                                 struct Rectangle *result)
{
    if (!layer || !rect || !result)
        return FALSE;

    return IntersectRectangles(&layer->bounds, rect, result);
}

static struct ClipRect *AppendClipRectIntersection(struct Layer_Info *li,
                                                   struct ClipRect **head,
                                                   struct ClipRect **tail,
                                                   const struct ClipRect *source,
                                                   const struct Rectangle *bounds)
{
    struct ClipRect *copy;

    if (!head || !tail || !source || !bounds)
        return NULL;

    copy = AllocClipRect(li);
    if (!copy)
        return NULL;

    copy->bounds = *bounds;
    copy->obscured = source->obscured;
    copy->BitMap = NULL;        /* that one stays the original's */
    copy->Next = NULL;

    if (*tail)
        (*tail)->Next = copy;
    else
        *head = copy;

    *tail = copy;
    return copy;
}

static struct ClipRect *ClipClipRectListToRegion(struct Layer_Info *li,
                                                 const struct ClipRect *source_list,
                                                 const struct Region *region,
                                                 WORD dx, WORD dy, BOOL *failed)
{
    struct ClipRect *head = NULL;
    struct ClipRect *tail = NULL;
    struct RegionRectangle *rr;
    const struct ClipRect *source;

    *failed = FALSE;            /* NULL without this: nothing in common */
    if (!source_list || !region || !region->RegionRectangle)
        return NULL;

    for (rr = region->RegionRectangle; rr != NULL; rr = rr->Next)
    {
        /* RegionRectangles are relative to region->bounds.MinX/MinY */
        struct Rectangle rect;

        /* dx/dy: screen position of the region's coordinate origin (the
         * layer origin for layer-relative clip/damage regions) */
        rect.MinX = rr->bounds.MinX + region->bounds.MinX + dx;
        rect.MinY = rr->bounds.MinY + region->bounds.MinY + dy;
        rect.MaxX = rr->bounds.MaxX + region->bounds.MinX + dx;
        rect.MaxY = rr->bounds.MaxY + region->bounds.MinY + dy;

        for (source = source_list; source != NULL; source = source->Next)
        {
            struct Rectangle intersection;

            if (!IntersectRectangles(&source->bounds, &rect, &intersection))
                continue;

            if (!AppendClipRectIntersection(li, &head, &tail, source, &intersection))
            {
                FreeClipRectList(li, head);
                *failed = TRUE;
                return NULL;
            }
        }
    }

    return head;
}

/* sets the layer's ClipRects: those of `all` inside its clip region, and the
 * rest as l->clipped.  Without memory for that nothing is inside: then nothing
 * is drawn, and nothing lost. */
static void SetClipRects(struct Layer *layer, struct ClipRect *all)
{
    /* a SuperBitMap layer's drawing coordinates do not follow its scroll offset
     * (probe graphics/setrast) */
    BOOL super = (layer->Flags & LAYERSUPER) != 0;
    /* the clip region is in layer coordinates (AmigaOS 3.1, Phase 220) */
    WORD dx = layer->bounds.MinX - (super ? 0 : layer->Scroll_X);
    WORD dy = layer->bounds.MinY - (super ? 0 : layer->Scroll_Y);
    struct ClipRect *inside, *outside = NULL;
    struct RegionRectangle *rr;
    struct Region *rest;
    BOOL failed;

    layer->ClipRect = all;
    layer->clipped = NULL;
    if (!layer->ClipRegion || !all)
        return;

    inside = ClipClipRectListToRegion(layer->LayerInfo, all, layer->ClipRegion, dx, dy, &failed);
    rest = failed ? NULL : NewRegion();
    failed = !rest || !OrRectRegion(rest, &layer->bounds);
    for (rr = layer->ClipRegion->RegionRectangle; rr && !failed; rr = rr->Next)
    {
        struct Rectangle r;

        r.MinX = rr->bounds.MinX + layer->ClipRegion->bounds.MinX + dx;
        r.MinY = rr->bounds.MinY + layer->ClipRegion->bounds.MinY + dy;
        r.MaxX = rr->bounds.MaxX + layer->ClipRegion->bounds.MinX + dx;
        r.MaxY = rr->bounds.MaxY + layer->ClipRegion->bounds.MinY + dy;
        failed = !ClearRectRegion(rest, &r);
    }
    if (!failed)
        outside = ClipClipRectListToRegion(layer->LayerInfo, all, rest, 0, 0, &failed);
    if (rest)
        DisposeRegion(rest);
    if (failed)
    {
        FreeClipRectList(layer->LayerInfo, inside);
        inside = NULL;
        outside = all;
    }
    else
        FreeClipRectList(layer->LayerInfo, all);
    layer->ClipRect = inside;
    layer->clipped = outside;
}

/* gives every covered ClipRect its backing store; one that gets none for lack
 * of memory is taken out of the list, and the result is FALSE */
static BOOL AllocStores(struct Layer_Info *li, struct ClipRect **list, struct BitMap *screen_bm)
{
    struct ClipRect *cr;
    BOOL ok = TRUE;

    while ((cr = *list))
    {
        if (cr->obscured)
        {
            cr->BitMap = AllocBitMap(cr->bounds.MaxX - cr->bounds.MinX + 1, cr->bounds.MaxY - cr->bounds.MinY + 1,
                                     screen_bm->Depth, BMF_CLEAR, LAYER_FRIEND(screen_bm));
            if (!cr->BitMap)
            {
                *list = cr->Next;
                FreeClipRect(li, cr);
                ok = FALSE;
                continue;
            }
        }
        list = &cr->Next;
    }
    return ok;
}

static void RebuildClipRectsFrom(struct Layer *layer)
{
    while (layer)
    {
        RebuildClipRects(layer);
        layer = layer->back;
    }
}

static void RefreshLayerGeometry(struct Layer *layer,
                                 const struct Rectangle *old_bounds,
                                 const struct Rectangle *new_bounds)
{
    struct Layer_Info *li;

    if (!layer)
        return;

    li = layer->LayerInfo;
    (void)new_bounds;
    if (li)
    {
        /* the ClipRects still describe the old position */
        ArrangeEnd(li, ArrangeBegin(li, layer, old_bounds, NULL), NULL);
        return;
    }

    RebuildClipRectsFrom(layer);
}

/*
 * Create an obscured ClipRect.  As on AmigaOS 3.1 those stay in the list, also
 * for SIMPLE_REFRESH layers, and point to the layer that obscures them.  Its
 * backing store comes with AllocStores().
 */
static struct ClipRect *CreateObscuredClipRect(struct Layer_Info *li,
                                                const struct Rectangle *bounds,
                                                struct Layer *obscurer)
{
    struct ClipRect *cr = AllocClipRect(li);

    if (!cr)
        return NULL;
    cr->bounds = *bounds;
    cr->obscured = (LONG)obscurer;
    cr->BitMap = NULL;
    cr->Next = NULL;
    return cr;
}

/*
 * Rebuild ClipRects for a layer based on overlapping layers.
 * This creates ClipRects for visible portions of the layer,
 * split around any layers that are in front of this one.
 *
 * For SMART_REFRESH layers, obscured areas get ClipRects with
 * allocated backing store bitmaps.  Screen content is saved into
 * backing store when an area becomes obscured, and restored from
 * backing store when an area becomes visible again.
 */
static void RebuildClipRects(struct Layer *layer)
{
    struct Layer_Info *li;
    struct ClipRect *old_list;
    BOOL is_smart;
    struct BitMap *store_bm;

    if (!layer)
        return;
    if (LXA_LAYER_UNCLIP(layer))
        LXA_LAYER_UNCLIP(layer)->rebuilt = TRUE;

    li = layer->LayerInfo;
    is_smart = IS_SMARTREFRESH(layer);
    store_bm = ((is_smart || (layer->Flags & LAYERSUPER)) && layer->rp) ? layer->rp->BitMap : NULL;

    /* The task that updates the layer changes the arrangement itself: from
     * here on it draws in all of the layer (as on 3.1), and EndUpdate() has
     * nothing to restore. */
    if ((layer->Flags & LAYERUPDATING) && layer->Undamaged)
    {
        /* ArrangeBegin() has kept what was drawn */
        if (layer->ClipRect != layer->Undamaged)
            FreeClipRectList(li, layer->ClipRect);
        layer->ClipRect = layer->Undamaged;
        layer->Undamaged = NULL;
    }

    if (layer->clipped)
        JoinClipped(layer);
    old_list = layer->ClipRect;
    layer->ClipRect = NULL;

    DPRINTF(LOG_DEBUG, "_layers: RebuildClipRects() layer bounds [%d,%d]-[%d,%d] smart=%d\n",
            layer->bounds.MinX, layer->bounds.MinY,
            layer->bounds.MaxX, layer->bounds.MaxY, is_smart);

    if (layer->Flags & LAYERHIDDEN)
    {
        FreeClipRectList(li, old_list);
        return;
    }

    /* Layer contents are carried over by ArrangeBegin()/ArrangeEnd() */
    /* Free old ClipRects (this also frees their backing store bitmaps) */
    FreeClipRectList(li, old_list);
    old_list = NULL;

    /* Start with a single ClipRect covering the whole layer */
    struct ClipRect *initial = CreateSimpleClipRect(li, layer);
    if (!initial)
        return;

    /* Build visible and obscured ClipRect lists by splitting around obscuring layers. */
    struct ClipRect *visible = initial;
    struct ClipRect *obscured_head = NULL;
    struct ClipRect *obscured_tail = NULL;

    /* Check each layer in front of this one */
    struct Layer *front_layer = layer->front;
    while (front_layer)
    {
        /* Skip hidden layers */
        if (front_layer->Flags & LAYERHIDDEN)
        {
            front_layer = front_layer->front;
            continue;
        }

        /* For each visible cliprect, check if it overlaps with this front layer */
        struct ClipRect *cr = visible;
        struct ClipRect *new_visible = NULL;
        struct ClipRect *new_tail = NULL;

        while (cr)
        {
            struct ClipRect *next = cr->Next;

            if (RectsOverlap(&cr->bounds, &front_layer->bounds))
            {
                /* This cliprect is partially or fully obscured */

                if (RectContainsRect(&front_layer->bounds, &cr->bounds))
                {
                    /* Fully obscured */
                    /* SMART_REFRESH: with backing store; SIMPLE: without */
                    {
                        /* Create an obscured CR with backing store */
                        struct ClipRect *obs = CreateObscuredClipRect(li, &cr->bounds, front_layer);
                        if (obs)
                        {
                            if (obscured_tail)
                                obscured_tail->Next = obs;
                            else
                                obscured_head = obs;
                            obscured_tail = obs;
                        }
                    }
                    /* Free the original visible cliprect */
                    FreeClipRect(li, cr);
                }
                else
                {
                    /* Partially obscured - split around the obscurer */
                    struct ClipRect *split = SplitRectAroundObscurer(li, &cr->bounds, &front_layer->bounds);

                    /* Create obscured CR for the intersection area */
                    /* SMART_REFRESH: with backing store; SIMPLE: without */
                    {
                        struct Rectangle isect;
                        if (IntersectRectangles(&cr->bounds, &front_layer->bounds, &isect))
                        {
                            struct ClipRect *obs = CreateObscuredClipRect(li, &isect, front_layer);
                            if (obs)
                            {
                                if (obscured_tail)
                                    obscured_tail->Next = obs;
                                else
                                    obscured_head = obs;
                                obscured_tail = obs;
                            }
                        }
                    }

                    /* Free the original cliprect */
                    FreeClipRect(li, cr);

                    /* Add split pieces to new_visible */
                    if (split)
                    {
                        if (new_tail)
                        {
                            new_tail->Next = split;
                        }
                        else
                        {
                            new_visible = split;
                        }
                        /* Find end of split list */
                        while (split->Next)
                            split = split->Next;
                        new_tail = split;
                    }
                }
            }
            else
            {
                /* Not obscured by this layer - keep it */
                if (new_tail)
                {
                    new_tail->Next = cr;
                }
                else
                {
                    new_visible = cr;
                }
                cr->Next = NULL;
                new_tail = cr;
            }

            cr = next;
        }

        visible = new_visible;

        front_layer = front_layer->front;
    }

    /* with a clip region 3.1 lists nothing covered that has no backing store */
    if (layer->ClipRegion && !store_bm)
    {
        FreeClipRectList(li, obscured_head);
        obscured_head = NULL;
    }

    /* Build final ClipRect list: visible first, then obscured */
    if (visible)
    {
        struct ClipRect *last = visible;
        while (last->Next)
            last = last->Next;
        last->Next = obscured_head;
    }
    else
        visible = obscured_head;
    SetClipRects(layer, visible);
    if (store_bm)
    {
        AllocStores(li, &layer->ClipRect, store_bm);
        AllocStores(li, &layer->clipped, store_bm);
    }

    DPRINTF(LOG_DEBUG, "_layers: RebuildClipRects() done, ClipRect=0x%08lx\n", (ULONG)layer->ClipRect);
}

/*
 * Add a rectangle to a layer's damage list.
 * This marks the area as needing to be refreshed.
 * For SIMPLE_REFRESH layers, this will trigger an IDCMP_REFRESHWINDOW message.
 */
static void AddDamageToLayer(struct Layer *layer, struct Rectangle *rect)
{
    struct Rectangle clipped;

    DPRINTF(LOG_DEBUG, "_layers: AddDamageToLayer() layer=0x%08lx rect=[%d,%d]-[%d,%d]\n",
            (ULONG)layer, rect->MinX, rect->MinY, rect->MaxX, rect->MaxY);

    if (!layer || !rect)
        return;

    if (!IntersectLayerBounds(layer, rect, &clipped))
        return;

    /* Create damage list if it doesn't exist */
    if (!layer->DamageList)
    {
        layer->DamageList = NewRegion();
        if (!layer->DamageList)
            return;
    }

    /* The DamageList is relative to the layer's corner; ScrollLayer() does
     * not move it (AmigaOS 3.1, probe layers/scrolldamage) */
    clipped.MinX -= layer->bounds.MinX;
    clipped.MaxX -= layer->bounds.MinX;
    clipped.MinY -= layer->bounds.MinY;
    clipped.MaxY -= layer->bounds.MinY;
    OrRectRegion(layer->DamageList, &clipped);

    /* Set the LAYERREFRESH flag to indicate this layer needs refresh */
    layer->Flags |= LAYERREFRESH;
}

/*
 * Calculate the intersection of two rectangles.
 * Returns TRUE if they intersect, FALSE otherwise.
 * The intersection is stored in 'result'.
 */
static BOOL IntersectRectangles(const struct Rectangle *r1, const struct Rectangle *r2,
                                struct Rectangle *result)
{
    if (r1->MinX > r2->MaxX || r1->MaxX < r2->MinX ||
        r1->MinY > r2->MaxY || r1->MaxY < r2->MinY)
    {
        return FALSE;  /* No intersection */
    }

    /* Calculate intersection */
    result->MinX = (r1->MinX > r2->MinX) ? r1->MinX : r2->MinX;
    result->MinY = (r1->MinY > r2->MinY) ? r1->MinY : r2->MinY;
    result->MaxX = (r1->MaxX < r2->MaxX) ? r1->MaxX : r2->MaxX;
    result->MaxY = (r1->MaxY < r2->MaxY) ? r1->MaxY : r2->MaxY;

    return TRUE;
}

/*
 * Damage after an arrangement change, as AmigaOS 3.1 computes it
 * (observed with tests/probes/layers/cliprects.c):
 *  - a SIMPLE_REFRESH layer that stays in place is damaged where it became
 *    visible;
 *  - a SIMPLE_REFRESH layer that moved or was sized keeps only what was
 *    visible before (it is copied along); everything else of it is damaged,
 *    visible or not;
 *  - SMART_REFRESH and SUPER_BITMAP layers keep their contents (backing
 *    store); only area they did not have before (a size increase) is
 *    damaged.
 * Damaged layers get LAYERREFRESH.  The visible regions are taken before
 * the change (LayerVisSnapTake) and compared afterwards (LayerVisSnapDamage).
 */
static struct LayerVisSnap *LayerVisSnapTake(struct Layer_Info *li, struct Layer *only, WORD *count)
{
    struct Layer *l;
    struct LayerVisSnap *s;
    WORD n = 0, i = 0;

    *count = 0;
    if (!li)
        return NULL;
    for (l = only ? only : li->top_layer; l; l = only ? NULL : l->back)
        n++;
    if (!n)
        return NULL;
    s = (struct LayerVisSnap *)AllocVec(sizeof(struct LayerVisSnap) * n, MEMF_CLEAR);
    if (!s)
        return NULL;
    for (l = only ? only : li->top_layer; l && i < n; l = l->back, i++)
    {
        struct ClipRect *cr;
        s[i].layer = l;
        s[i].bounds = l->bounds;
        s[i].vis = NewRegion();
        if (!s[i].vis || (l->Flags & LAYERHIDDEN))
            continue;
        for (cr = LayerAllClipRects(l); cr; cr = cr->Next)
            if (!cr->obscured)
                OrRectRegion(s[i].vis, &cr->bounds);
    }
    *count = n;
    return s;
}

static void LayerVisSnapFree(struct LayerVisSnap *s, WORD n)
{
    WORD i;

    if (!s)
        return;
    for (i = 0; i < n; i++)
    {
        if (s[i].joined)
            SeparateClipped(s[i].layer, s[i].inside);
        if (s[i].vis)
            DisposeRegion(s[i].vis);
    }
    FreeVec(s);
}

static void LayerVisSnapDamage(struct Layer_Info *li, struct LayerVisSnap *s, WORD n)
{
    struct Layer *l;
    WORD i;

    if (!li || !s)
        return;

    for (l = li->top_layer; l; l = l->back)
    {
        struct LayerVisSnap *e = NULL;
        struct Region *dmg;
        struct RegionRectangle *rr;
        BOOL simple = !(l->Flags & (LAYERSMART | LAYERSUPER));
        WORD dx, dy;

        for (i = 0; i < n; i++)
            if (s[i].layer == l)
                e = &s[i];
        if (!e || !e->vis || (l->Flags & LAYERHIDDEN))
            continue;

        dx = l->bounds.MinX - e->bounds.MinX;
        dy = l->bounds.MinY - e->bounds.MinY;
        dmg = NewRegion();
        if (!dmg)
            continue;

        if (simple && !dx && !dy && l->bounds.MaxX == e->bounds.MaxX && l->bounds.MaxY == e->bounds.MaxY)
        {
            struct ClipRect *cr;
            for (cr = l->ClipRect; cr; cr = cr->Next)
                if (!cr->obscured)
                    OrRectRegion(dmg, &cr->bounds);
            for (rr = e->vis->RegionRectangle; rr; rr = rr->Next)
            {
                struct Rectangle r = rr->bounds;
                r.MinX += e->vis->bounds.MinX;
                r.MaxX += e->vis->bounds.MinX;
                r.MinY += e->vis->bounds.MinY;
                r.MaxY += e->vis->bounds.MinY;
                ClearRectRegion(dmg, &r);
            }
        }
        else if (simple)
        {
            OrRectRegion(dmg, &l->bounds);
            for (rr = e->vis->RegionRectangle; rr; rr = rr->Next)
            {
                struct Rectangle r = rr->bounds;
                r.MinX += e->vis->bounds.MinX + dx;
                r.MaxX += e->vis->bounds.MinX + dx;
                r.MinY += e->vis->bounds.MinY + dy;
                r.MaxY += e->vis->bounds.MinY + dy;
                ClearRectRegion(dmg, &r);
            }
        }
        else
        {
            struct Rectangle old = e->bounds;
            old.MinX += dx;
            old.MaxX += dx;
            old.MinY += dy;
            old.MaxY += dy;
            OrRectRegion(dmg, &l->bounds);
            ClearRectRegion(dmg, &old);
        }

        /* a smart refresh layer got its pixels back: nothing to draw */
        if (dmg->RegionRectangle && !IS_SMARTREFRESH(l))
            LXA_LAYER_GREW(l) = TRUE;
        for (rr = dmg->RegionRectangle; rr; rr = rr->Next)
        {
            struct Rectangle r = rr->bounds;
            r.MinX += dmg->bounds.MinX;
            r.MaxX += dmg->bounds.MinX;
            r.MinY += dmg->bounds.MinY;
            r.MaxY += dmg->bounds.MinY;
            AddDamageToLayer(l, &r);
            LayerHookRect(l, l->BackFill, &r);
        }
        DisposeRegion(dmg);
    }

    LayerVisSnapFree(s, n);
}

/*
 * Backfill: call a layer (or Layer_Info) hook for a screen rectangle the
 * way AmigaOS 3.1 does: once per part of the rectangle in each of the
 * layer's ClipRects - visible parts on the screen bitmap, obscured parts
 * of SMART_REFRESH layers in their backing store - with Bounds in the
 * target bitmap and OffsetX/OffsetY the layer coordinates of the part.
 * LAYERS_BACKFILL (or NULL) clears to pen 0, LAYERS_NOBACKFILL does nothing.
 */
struct LayerHookMsg
{
    struct Layer    *Layer;
    struct Rectangle Bounds;
    LONG             OffsetX;
    LONG             OffsetY;
};

static void LayerCallHook(struct Hook *hook, struct Layer *layer, struct RastPort *proto,
                          struct BitMap *bm, const struct Rectangle *b, LONG ox, LONG oy)
{
    struct RastPort rp;
    struct LayerHookMsg msg;

    if (hook == LAYERS_NOBACKFILL || !bm)
        return;
    if ((hook == LAYERS_BACKFILL || !hook) && lxa_rtg_is(bm))
    {
        /* RTG (reference): pen 0 in the colour of the screen's ColorMap,
         * not raw zero bytes */
        InitRastPort(&rp);
        rp.BitMap = bm;
        SetAPen(&rp, 0);
        RectFill(&rp, b->MinX, b->MinY, b->MaxX, b->MaxY);
        return;
    }
    if (hook == LAYERS_BACKFILL || !hook)
    {
        BltBitMap(bm, b->MinX, b->MinY, bm, b->MinX, b->MinY,
                  b->MaxX - b->MinX + 1, b->MaxY - b->MinY + 1, 0x00, 0xFF, NULL);
        return;
    }
    if (proto)
        rp = *proto;
    else
        InitRastPort(&rp);
    rp.BitMap = bm;
    msg.Layer = layer;
    msg.Bounds = *b;
    msg.OffsetX = ox;
    msg.OffsetY = oy;
    CallHookPkt(hook, &rp, &msg);
}

static void LayerHookRect(struct Layer *layer, struct Hook *hook, const struct Rectangle *r)
{
    struct ClipRect *cr;

    if (!layer || !layer->rp || hook == LAYERS_NOBACKFILL)
        return;
    for (cr = layer->ClipRect; cr; cr = cr->Next)
    {
        struct Rectangle is;
        LONG ox, oy;

        if (!IntersectRectangles(r, &cr->bounds, &is))
            continue;
        ox = is.MinX - layer->bounds.MinX + layer->Scroll_X;
        oy = is.MinY - layer->bounds.MinY + layer->Scroll_Y;
        if (!cr->obscured)
            LayerCallHook(hook, layer, layer->rp, layer->rp->BitMap, &is, ox, oy);
        else if (cr->BitMap)
        {
            struct Rectangle b;
            b.MinX = is.MinX - cr->bounds.MinX;
            b.MinY = is.MinY - cr->bounds.MinY;
            b.MaxX = is.MaxX - cr->bounds.MinX;
            b.MaxY = is.MaxY - cr->bounds.MinY;
            LayerCallHook(hook, layer, layer->rp, cr->BitMap, &b, ox, oy);
        }
    }
}

/*
 * Arrangement changes (create, delete, move, size, depth, hide/show,
 * clip region) keep every layer's contents, as on AmigaOS 3.1:
 * ArrangeBegin() saves each layer's image (visible parts from the screen,
 * obscured parts from the backing store; SUPER_BITMAP layers are synced
 * into their SuperBitMap), ArrangeEnd() rebuilds all ClipRects and writes
 * the images back through the new ClipRects - a SIMPLE_REFRESH layer only
 * where it was visible before - then damages and backfills what is new
 * (see LayerVisSnapDamage) and backfills uncovered background with the
 * Layer_Info hook.  A clip region concerns only its own layer, the one the
 * caller has locked.
 */
struct ArrangeCtx
{
    struct LayerVisSnap *snap;
    WORD                 n;
    struct BitMap      **img;
    struct BitMap       *screen;
    BOOL                 nodamage;
    struct Layer        *only;          /* the other layers stay as they are */
};

static void ArrangeSyncSuper(struct Layer *l, const struct Rectangle *bounds, BOOL to_super, BOOL visible)
{
    struct ClipRect *cr;
    if (!l->SuperBitMap || !l->rp || !l->rp->BitMap)
        return;
    for (cr = LayerAllClipRects(l); cr; cr = cr->Next)
    {
        WORD sx, sy, w, h, bx, by;
        struct BitMap *bm;
        if (!cr->obscured && !visible)
            continue;
        if (!cr->obscured)
        {
            bm = l->rp->BitMap;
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
        sx = cr->bounds.MinX - bounds->MinX + l->Scroll_X;
        sy = cr->bounds.MinY - bounds->MinY + l->Scroll_Y;
        w = cr->bounds.MaxX - cr->bounds.MinX + 1;
        h = cr->bounds.MaxY - cr->bounds.MinY + 1;
        if (to_super)
            BltBitMap(bm, bx, by, l->SuperBitMap, sx, sy, w, h, 0xC0, 0xFF, NULL);
        else
            BltBitMap(l->SuperBitMap, sx, sy, bm, bx, by, w, h, 0xC0, 0xFF, NULL);
    }
}

static struct ArrangeCtx *ArrangeBegin(struct Layer_Info *li, struct Layer *changed,
                                       const struct Rectangle *old_bounds, struct Layer *only)
{
    struct ArrangeCtx *c;
    struct Layer *l;
    WORD i;

    c = (struct ArrangeCtx *)AllocVec(sizeof(struct ArrangeCtx), MEMF_CLEAR);
    if (!c)
        return NULL;
    c->only = only;
    for (l = only ? only : li->top_layer; l; l = only ? NULL : l->back)
        if (l->clipped)
            JoinClipped(l);
    c->snap = LayerVisSnapTake(li, only, &c->n);
    if (c->n)
        c->img = (struct BitMap **)AllocVec(sizeof(struct BitMap *) * c->n, MEMF_CLEAR);

    for (i = 0; c->snap && i < c->n; i++)
    {
        struct ClipRect *cr;
        WORD w, h;

        l = c->snap[i].layer;
        KeepUpdateStore(l);
        if (l == changed && old_bounds)
            c->snap[i].bounds = *old_bounds;
        if (!l->rp || !l->rp->BitMap || (l->Flags & LAYERHIDDEN))
            continue;
        if (!c->screen)
            c->screen = l->rp->BitMap;
        if (l->Flags & LAYERSUPER)
        {
            ArrangeSyncSuper(l, &c->snap[i].bounds, TRUE, !only);
            continue;
        }
        if (!c->img)
            continue;
        if (only)
        {
            /* the screen stays as it is: only a backing store is needed */
            for (cr = LayerAllClipRects(l); cr && !cr->BitMap; cr = cr->Next)
                ;
            if (!cr)
                continue;
        }
        w = c->snap[i].bounds.MaxX - c->snap[i].bounds.MinX + 1;
        h = c->snap[i].bounds.MaxY - c->snap[i].bounds.MinY + 1;
        c->img[i] = AllocBitMap(w, h, l->rp->BitMap->Depth, 0, LAYER_FRIEND(l->rp->BitMap));
        if (!c->img[i])
            continue;
        for (cr = LayerAllClipRects(l); cr; cr = cr->Next)
        {
            WORD x = cr->bounds.MinX - c->snap[i].bounds.MinX;
            WORD y = cr->bounds.MinY - c->snap[i].bounds.MinY;
            WORD cw = cr->bounds.MaxX - cr->bounds.MinX + 1;
            WORD ch = cr->bounds.MaxY - cr->bounds.MinY + 1;
            if (!cr->obscured && only)
                continue;
            if (!cr->obscured)
                BltBitMap(l->rp->BitMap, cr->bounds.MinX, cr->bounds.MinY, c->img[i], x, y, cw, ch, 0xC0, 0xFF, NULL);
            else if (cr->BitMap)
                BltBitMap(cr->BitMap, 0, 0, c->img[i], x, y, cw, ch, 0xC0, 0xFF, NULL);
        }
    }
    return c;
}

static void ArrangeEnd(struct Layer_Info *li, struct ArrangeCtx *c, struct Layer *gone)
{
    struct Layer *l;
    WORD i;

    if (c && c->only)
        RebuildClipRects(c->only);
    else
        RebuildAllClipRects(li);
    if (!c)
        return;
    for (i = 0; c->snap && i < c->n; i++)
        if (c->snap[i].layer != gone && c->snap[i].layer->clipped)
        {
            c->snap[i].inside = JoinClipped(c->snap[i].layer);
            c->snap[i].joined = TRUE;
        }

    for (l = c->only ? c->only : li->top_layer; l; l = c->only ? NULL : l->back)
    {
        struct LayerVisSnap *e = NULL;
        struct ClipRect *cr;
        WORD dx, dy, ow, oh;

        for (i = 0; i < c->n; i++)
            if (c->snap[i].layer == l)
                e = &c->snap[i];
        if (!e || !l->rp || !l->rp->BitMap || (l->Flags & LAYERHIDDEN))
            continue;
        if (l->Flags & LAYERSUPER)
        {
            ArrangeSyncSuper(l, &l->bounds, FALSE, !c->nodamage);
            continue;
        }
        if (!c->img || !c->img[e - c->snap])
            continue;
        dx = l->bounds.MinX - e->bounds.MinX;
        dy = l->bounds.MinY - e->bounds.MinY;
        ow = e->bounds.MaxX - e->bounds.MinX + 1;
        oh = e->bounds.MaxY - e->bounds.MinY + 1;
        for (cr = l->ClipRect; cr; cr = cr->Next)
        {
            struct BitMap *dst;
            WORD bx, by;

            /* clip region change: the screen is untouched, only the
             * backing store is carried over */
            if (c->nodamage && !cr->obscured)
                continue;
            if (!cr->obscured)
            {
                dst = l->rp->BitMap;
                bx = 0;
                by = 0;
            }
            else if (cr->BitMap)
            {
                dst = cr->BitMap;
                bx = cr->bounds.MinX;
                by = cr->bounds.MinY;
            }
            else
                continue;

            if (l->Flags & LAYERSMART)
            {
                struct Rectangle r = cr->bounds, lim;
                lim.MinX = l->bounds.MinX;
                lim.MinY = l->bounds.MinY;
                lim.MaxX = l->bounds.MinX + ow - 1;
                lim.MaxY = l->bounds.MinY + oh - 1;
                if (IntersectRectangles(&r, &lim, &r))
                    BltBitMap(c->img[e - c->snap], r.MinX - l->bounds.MinX, r.MinY - l->bounds.MinY,
                              dst, r.MinX - bx, r.MinY - by,
                              r.MaxX - r.MinX + 1, r.MaxY - r.MinY + 1, 0xC0, 0xFF, NULL);
            }
            else if (!cr->obscured && e->vis)
            {
                struct RegionRectangle *rr;
                for (rr = e->vis->RegionRectangle; rr; rr = rr->Next)
                {
                    struct Rectangle v, r;
                    v.MinX = rr->bounds.MinX + e->vis->bounds.MinX + dx;
                    v.MaxX = rr->bounds.MaxX + e->vis->bounds.MinX + dx;
                    v.MinY = rr->bounds.MinY + e->vis->bounds.MinY + dy;
                    v.MaxY = rr->bounds.MaxY + e->vis->bounds.MinY + dy;
                    if (IntersectRectangles(&v, &cr->bounds, &r))
                        BltBitMap(c->img[e - c->snap], r.MinX - l->bounds.MinX, r.MinY - l->bounds.MinY,
                                  dst, r.MinX, r.MinY,
                                  r.MaxX - r.MinX + 1, r.MaxY - r.MinY + 1, 0xC0, 0xFF, NULL);
                }
            }
        }
    }

    /* background uncovered by the change: Layer_Info backfill hook */
    if (c->screen && c->snap && !c->nodamage)
    {
        struct Region *bg = NewRegion();
        if (bg)
        {
            struct RegionRectangle *rr;
            for (i = 0; i < c->n; i++)
                if (c->snap[i].vis)
                    OrRegionRegion(c->snap[i].vis, bg);
            for (l = li->top_layer; l; l = l->back)
            {
                struct ClipRect *cr;
                if (l->Flags & LAYERHIDDEN)
                    continue;
                for (cr = l->ClipRect; cr; cr = cr->Next)
                    ClearRectRegion(bg, &cr->bounds);
            }
            for (rr = bg->RegionRectangle; rr; rr = rr->Next)
            {
                struct Rectangle r = rr->bounds;
                r.MinX += bg->bounds.MinX;
                r.MaxX += bg->bounds.MinX;
                r.MinY += bg->bounds.MinY;
                r.MaxY += bg->bounds.MinY;
                LayerCallHook(li->BlankHook, gone, NULL, c->screen, &r, r.MinX, r.MinY);
            }
            DisposeRegion(bg);
        }
    }

    for (i = 0; c->img && i < c->n; i++)
        if (c->img[i])
            FreeBitMap(c->img[i]);
    if (c->img)
        FreeVec(c->img);
    if (c->nodamage)
    {
        LayerVisSnapFree(c->snap, c->n);
    }
    else
        LayerVisSnapDamage(li, c->snap, c->n);
    FreeVec(c);
}

/* rebuild every layer's ClipRects and damage what the change exposed */
static void RebuildAllWithDamage(struct Layer_Info *li)
{
    ArrangeEnd(li, ArrangeBegin(li, NULL, NULL, NULL), NULL);
}

/* ========================================================================
 * Layer_Info management (-0x1e to -0x96)
 * ======================================================================== */

/*
 * InitLayers - Initialize a Layer_Info structure (offset -0x1e)
 *
 * Initializes a pre-allocated Layer_Info structure.
 * Called by NewLayerInfo() after allocation.
 */
static VOID _layers_InitLayers ( register struct LayersBase *LayersBase __asm("a6"),
                                 register struct Layer_Info *li         __asm("a0"))
{
    DPRINTF(LOG_DEBUG, "_layers: InitLayers() called li=0x%08lx\n", (ULONG)li);

    if (!li)
        return;

    memset(li, 0, sizeof(struct Layer_Info));

    li->top_layer = NULL;
    li->FreeClipRects = NULL;

    /* AmigaOS 3.1 leaves the bounds empty (all 0): no clipping until
     * bounds are installed (verified, Phase 220) */

    /* Initialize the semaphore */
    InitSemaphore(&li->Lock);

    /* Initialize the semaphore list (MinList) */
    li->gs_Head.mlh_Head = (struct MinNode *)&li->gs_Head.mlh_Tail;
    li->gs_Head.mlh_Tail = NULL;
    li->gs_Head.mlh_TailPred = (struct MinNode *)&li->gs_Head.mlh_Head;

    /* only NewLayerInfo() sets NEWLAYERINFO_CALLED (AmigaOS 3.1) */
    li->Flags = 0;
    li->LockLayersCount = 0;
    li->BlankHook = LAYERS_BACKFILL;
}

/*
 * NewLayerInfo - Allocate and initialize a new Layer_Info (offset -0x90)
 *
 * Creates a new Layer_Info structure that can hold layers.
 * This is typically called when creating a new Screen.
 */
static struct Layer_Info * _layers_NewLayerInfo ( register struct LayersBase *LayersBase __asm("a6"))
{
    DPRINTF(LOG_DEBUG, "_layers: NewLayerInfo() called\n");

    struct Layer_Info *li = AllocMem(sizeof(struct Layer_Info), MEMF_PUBLIC | MEMF_CLEAR);
    if (!li)
        return NULL;

    _layers_InitLayers(LayersBase, li);
    li->Flags = NEWLAYERINFO_CALLED;

    return li;
}

static VOID _layers_ThinLayerInfo ( register struct LayersBase *LayersBase __asm("a6"),
                                    register struct Layer_Info *li         __asm("a0"));

/*
 * DisposeLayerInfo - Free a Layer_Info structure (offset -0x96)
 *
 * Frees the Layer_Info and all associated resources.
 * All layers should be deleted before calling this.
 */
static VOID _layers_DisposeLayerInfo ( register struct LayersBase *LayersBase __asm("a6"),
                                       register struct Layer_Info *li         __asm("a0"))
{
    DPRINTF(LOG_DEBUG, "_layers: DisposeLayerInfo() called li=0x%08lx\n", (ULONG)li);

    if (!li)
        return;

    _layers_ThinLayerInfo(LayersBase, li);
    FreeMem(li, sizeof(struct Layer_Info));
}

/* ========================================================================
 * Layer creation and deletion (-0x24 to -0x5a)
 * ======================================================================== */

/*
 * InvokeBackfillForNewLayer - Apply the layer's BackFill hook to all visible
 * ClipRects immediately after the layer is created and ClipRects are built.
 *
 * layers.doc CreateUpfrontHookLayer(): the backfill hook is called for every
 * newly-exposed region so that the fresh layer starts with a clean background
 * (pen 0) rather than inheriting whatever pixels were previously on screen.
 * Without this, dismissing one window and opening another at the same
 * coordinates leaves the first window's pixels visible until the new app
 * redraws (which some apps — like DPaint's listview panels — do lazily or
 * not at all for areas they consider already clean).
 *
 * For LAYERSIMPLE layers we skip obscured ClipRects (no backing store).
 * For LAYERSMART / LAYERSUPER we fill all ClipRects (including obscured
 * ones so the backing store is initialised to pen 0).
 */
static void InvokeBackfillForNewLayer(struct Layer *layer)
{
    if (!layer || !layer->rp || !layer->rp->BitMap)
        return;
    LayerHookRect(layer, layer->BackFill, &layer->bounds);
}

/*
 * Internal: Create a layer with specified position in z-order
 */
static struct Layer * CreateLayerInternal ( struct LayersBase  *LayersBase,
                                            struct Layer_Info  *li,
                                            struct BitMap      *bm,
                                            LONG                x0,
                                            LONG                y0,
                                            LONG                x1,
                                            LONG                y1,
                                            LONG                flags,
                                            struct Hook        *hook,
                                            struct BitMap      *bm2,
                                            BOOL                in_front)
{
    struct Layer *first_backdrop;
    struct ArrangeCtx *actx;

    DPRINTF(LOG_DEBUG, "_layers: CreateLayerInternal() [%ld,%ld]-[%ld,%ld] flags=0x%lx front=%d\n",
            x0, y0, x1, y1, flags, in_front);

    if (!li || !bm)
        return NULL;

    /* Allocate the layer structure */
    struct Layer *layer = AllocMem(sizeof(struct Layer), MEMF_PUBLIC | MEMF_CLEAR);
    if (!layer)
        return NULL;

    /* Initialize bounds */
    layer->bounds.MinX = x0;
    layer->bounds.MinY = y0;
    layer->bounds.MaxX = x1;
    layer->bounds.MaxY = y1;
    layer->Width = x1 - x0 + 1;
    layer->Height = y1 - y0 + 1;

    /* Set flags */
    layer->Flags = flags & (LAYERSIMPLE | LAYERSMART | LAYERSUPER | LAYERBACKDROP);

    /* Link to Layer_Info */
    layer->LayerInfo = li;

    /* Initialize semaphore */
    InitSemaphore(&layer->Lock);

    /* every layer has a (layer-relative) DamageList region, as on 3.1;
     * apps may OrRectRegion() into it directly */
    layer->DamageList = NewRegion();

    /* Set up RastPort for this layer */
    layer->rp = AllocMem(sizeof(struct RastPort), MEMF_PUBLIC | MEMF_CLEAR);
    if (!layer->rp || !layer->DamageList)
    {
        if (layer->rp)
            FreeMem(layer->rp, sizeof(struct RastPort));
        if (layer->DamageList)
            DisposeRegion(layer->DamageList);
        FreeMem(layer, sizeof(struct Layer));
        return NULL;
    }

    /* Initialize the RastPort */
    InitRastPort(layer->rp);
    layer->rp->BitMap = bm;
    layer->rp->Layer = layer;

    /* SuperBitMap support */
    if (flags & LAYERSUPER)
    {
        layer->SuperBitMap = bm2;
    }

    /* BackFill hook */
    layer->BackFill = hook;

    /* Insert into layer list */
    ObtainSemaphore(&layer->Lock);
    LockArrangement(li);

    actx = ArrangeBegin(li, NULL, NULL, NULL);
    first_backdrop = FindFrontmostBackdrop(li);
    if (!li->top_layer)
    {
        li->top_layer = layer;
        layer->front = NULL;
        layer->back = NULL;
    }
    else if (in_front)
    {
        if (IsBackdropLayer(layer))
        {
            if (first_backdrop)
                InsertLayerInFrontOf(li, layer, first_backdrop);
            else
                InsertLayerInFrontOf(li, layer, NULL);
        }
        else
        {
            InsertLayerAtFront(li, layer);
        }
    }
    else
    {
        if (IsBackdropLayer(layer))
            InsertLayerInFrontOf(li, layer, NULL);
        else if (first_backdrop)
            InsertLayerInFrontOf(li, layer, first_backdrop);
        else
            InsertLayerInFrontOf(li, layer, NULL);
    }

    /* ClipRects of all layers; the layers behind keep their contents */
    ArrangeEnd(li, actx, NULL);

    /* the new layer is backfilled (visible parts and backing store), but a
     * SuperBitMap shows what it holds (AmigaOS 3.1, probe graphics/setrast) */
    if ((layer->Flags & LAYERSUPER) && layer->SuperBitMap)
        ArrangeSyncSuper(layer, &layer->bounds, FALSE, TRUE);
    else
        InvokeBackfillForNewLayer(layer);

    /* Add layer's semaphore to the gs_Head list */
    AddTail((struct List *)&li->gs_Head, (struct Node *)&layer->Lock);

    UnlockArrangement(li);

    DPRINTF(LOG_DEBUG, "_layers: CreateLayerInternal() returning layer=0x%08lx\n", (ULONG)layer);

    return layer;
}

/*
 * CreateUpfrontLayer - Create a layer in front of all others (offset -0x24)
 */
static struct Layer * __attribute__((optimize("O0"))) _layers_CreateUpfrontLayer ( register struct LayersBase *LayersBase __asm("a6"),
                                                   register struct Layer_Info *li         __asm("a0"),
                                                   register struct BitMap     *bm         __asm("a1"),
                                                   register LONG               x0         __asm("d0"),
                                                   register LONG               y0         __asm("d1"),
                                                   register LONG               x1         __asm("d2"),
                                                   register LONG               y1         __asm("d3"),
                                                   register LONG               flags      __asm("d4"),
                                                   register struct BitMap     *bm2        __asm("a2"))
{
    /* GCC m68k inline stubs may use move.w for d-register args, leaving
     * upper 16 bits with garbage.  Sign-extend coordinates from WORD to LONG. */
    x0 = (LONG)(WORD)x0;
    y0 = (LONG)(WORD)y0;
    x1 = (LONG)(WORD)x1;
    y1 = (LONG)(WORD)y1;

    DPRINTF(LOG_DEBUG, "_layers: CreateUpfrontLayer() called\n");
    return CreateLayerInternal(LayersBase, li, bm, x0, y0, x1, y1, flags, NULL, bm2, TRUE);
}

/*
 * CreateBehindLayer - Create a layer behind all others (offset -0x2a)
 */
static struct Layer * __attribute__((optimize("O0"))) _layers_CreateBehindLayer ( register struct LayersBase *LayersBase __asm("a6"),
                                                  register struct Layer_Info *li         __asm("a0"),
                                                  register struct BitMap     *bm         __asm("a1"),
                                                  register LONG               x0         __asm("d0"),
                                                  register LONG               y0         __asm("d1"),
                                                  register LONG               x1         __asm("d2"),
                                                  register LONG               y1         __asm("d3"),
                                                  register LONG               flags      __asm("d4"),
                                                  register struct BitMap     *bm2        __asm("a2"))
{
    /* GCC m68k inline stubs may use move.w for d-register args, leaving
     * upper 16 bits with garbage.  Sign-extend coordinates from WORD to LONG. */
    x0 = (LONG)(WORD)x0;
    y0 = (LONG)(WORD)y0;
    x1 = (LONG)(WORD)x1;
    y1 = (LONG)(WORD)y1;

    DPRINTF(LOG_DEBUG, "_layers: CreateBehindLayer() called\n");
    return CreateLayerInternal(LayersBase, li, bm, x0, y0, x1, y1, flags, NULL, bm2, FALSE);
}

/*
 * DeleteLayer - Delete a layer (offset -0x5a)
 *
 * Returns TRUE on success, FALSE on failure.
 */
static LONG _layers_DeleteLayer ( register struct LayersBase *LayersBase __asm("a6"),
                                  register LONG               dummy      __asm("a0"),
                                  register struct Layer      *layer      __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_layers: DeleteLayer() called layer=0x%08lx\n", (ULONG)layer);

    if (!layer)
        return FALSE;

    struct Layer_Info *li = layer->LayerInfo;
    if (!li)
        return FALSE;

    LockArrangement(li);

    {
        struct ArrangeCtx *actx = ArrangeBegin(li, NULL, NULL, NULL);

        /* Remove from layer list */
        UnlinkLayerFromInfo(li, layer);

        /* Remove from semaphore list */
        Remove((struct Node *)&layer->Lock);

        ArrangeEnd(li, actx, layer);
    }
    lxa_lock_gone(&layer->Lock);

    FinishArrangement(li, layer);

    lxa_retire_lock(&layer->Lock);

    /* Free DamageList if any */
    if (layer->DamageList)
    {
        DisposeRegion(layer->DamageList);
        layer->DamageList = NULL;
    }

    /* Free ClipRects */
    FreeClipRectList(li, layer->ClipRect);
    FreeClipRectList(li, layer->clipped);

    /* Free the layer's RastPort if we allocated it */
    if (layer->rp)
    {
        FreeMem(layer->rp, sizeof(struct RastPort));
    }

    /* Free the layer */
    FreeMem(layer, sizeof(struct Layer));

    return TRUE;
}

/* ========================================================================
 * Layer manipulation (-0x30 to -0x48)
 * ======================================================================== */

/*
 * UpfrontLayer - Move layer to front (offset -0x30)
 */
static LONG _layers_UpfrontLayer ( register struct LayersBase *LayersBase __asm("a6"),
                                   register LONG               dummy      __asm("a0"),
                                   register struct Layer      *layer      __asm("a1"))
{
    struct Layer *target;

    DPRINTF(LOG_DEBUG, "_layers: UpfrontLayer() called layer=0x%08lx\n", (ULONG)layer);

    if (!layer || !layer->LayerInfo)
        return FALSE;

    struct Layer_Info *li = layer->LayerInfo;

    LockArrangement(li);

    target = FindFrontmostBackdrop(li);

    if (!IsBackdropLayer(layer))
    {
        if (layer->front == NULL)
        {
            UnlockArrangement(li);
            return TRUE;
        }

        MoveLayerInList(li, layer, li->top_layer);
    }
    else
    {
        if (target == layer)
        {
            UnlockArrangement(li);
            return TRUE;
        }

        MoveLayerInList(li, layer, target);
    }

    /* Rebuild ClipRects for all layers (z-order changed) */
    RebuildAllWithDamage(li);

    FinishArrangement(li, NULL);

    return TRUE;
}

/*
 * BehindLayer - Move layer to back (offset -0x36)
 */
static LONG _layers_BehindLayer ( register struct LayersBase *LayersBase __asm("a6"),
                                  register LONG               dummy      __asm("a0"),
                                  register struct Layer      *layer      __asm("a1"))
{
    struct Layer *target;

    DPRINTF(LOG_DEBUG, "_layers: BehindLayer() called layer=0x%08lx\n", (ULONG)layer);

    if (!layer || !layer->LayerInfo)
        return FALSE;

    struct Layer_Info *li = layer->LayerInfo;

    LockArrangement(li);

    /* in front of the next backdrop layer behind it: MoveLayerInFrontOf() may
     * have put one in front of others (AmigaOS 3.1, probe layers/backdroporder) */
    target = NULL;
    if (!IsBackdropLayer(layer))
        for (target = layer->back; target && !IsBackdropLayer(target); target = target->back)
            ;

    if ((target && layer->back == target) ||
        (!target && FindBackmostLayer(li) == layer))
    {
        UnlockArrangement(li);
        return TRUE;
    }

    MoveLayerInList(li, layer, target);

    /* Rebuild ClipRects for all layers (z-order changed) */
    RebuildAllWithDamage(li);

    FinishArrangement(li, NULL);

    return TRUE;
}

/*
 * MoveLayer - Move a layer by dx, dy (offset -0x3c)
 */
static LONG _layers_MoveLayer ( register struct LayersBase *LayersBase __asm("a6"),
                                register LONG               dummy      __asm("a0"),
                                register struct Layer      *layer      __asm("a1"),
                                register LONG               dx         __asm("d0"),
                                register LONG               dy         __asm("d1"))
{
    /* GCC m68k inline stubs may use move.w for d-register args, leaving
     * upper 16 bits with garbage.  Sign-extend from WORD to LONG. */
    dx = (LONG)(WORD)dx;
    dy = (LONG)(WORD)dy;

    DPRINTF(LOG_DEBUG, "_layers: MoveLayer() layer=0x%08lx dx=%ld dy=%ld\n", (ULONG)layer, dx, dy);

    if (!layer)
        return FALSE;

    /* backdrop layers can be moved and sized (AmigaOS 3.1, Phase 220) */
    struct Layer_Info *li = layer->LayerInfo;

    if (li)
        LockArrangement(li);

    /* Save old bounds for damage tracking */
    struct Rectangle old_bounds = layer->bounds;

    /* Update bounds */
    layer->bounds.MinX += dx;
    layer->bounds.MinY += dy;
    layer->bounds.MaxX += dx;
    layer->bounds.MaxY += dy;

    RefreshLayerGeometry(layer, li ? &old_bounds : NULL, li ? &layer->bounds : NULL);

    if (li)
    {
        FinishArrangement(li, NULL);
    }

    return TRUE;
}

/*
 * SizeLayer - Resize a layer (offset -0x42)
 */
static LONG _layers_SizeLayer ( register struct LayersBase *LayersBase __asm("a6"),
                                register LONG               dummy      __asm("a0"),
                                register struct Layer      *layer      __asm("a1"),
                                register LONG               dx         __asm("d0"),
                                register LONG               dy         __asm("d1"))
{
    /* GCC m68k inline stubs may use move.w for d-register args, leaving
     * upper 16 bits with garbage.  Sign-extend from WORD to LONG. */
    dx = (LONG)(WORD)dx;
    dy = (LONG)(WORD)dy;

    DPRINTF(LOG_DEBUG, "_layers: SizeLayer() layer=0x%08lx dx=%ld dy=%ld\n", (ULONG)layer, dx, dy);

    if (!layer)
        return FALSE;

    /* backdrop layers can be moved and sized (AmigaOS 3.1, Phase 220) */
    struct Layer_Info *li = layer->LayerInfo;

    if (li)
        LockArrangement(li);

    /* Save old bounds for damage tracking */
    struct Rectangle old_bounds = layer->bounds;

    /* Update bounds */
    layer->bounds.MaxX += dx;
    layer->bounds.MaxY += dy;
    layer->Width = layer->bounds.MaxX - layer->bounds.MinX + 1;
    layer->Height = layer->bounds.MaxY - layer->bounds.MinY + 1;

    RefreshLayerGeometry(layer,
                         li ? &old_bounds : NULL,
                          li ? &layer->bounds : NULL);

    if (li)
    {
        FinishArrangement(li, NULL);
    }

    return TRUE;
}

/*
 * ScrollLayer - Scroll layer contents (offset -0x48)
 *
 * For non-SuperBitMap layers the scroll offsets are accumulated and only
 * shift the layer's coordinate origin, as on AmigaOS 3.1.  For SuperBitMap
 * layers the view into the SuperBitMap moves (SyncSBitMap/CopySBitMap).
 */
static VOID _layers_ScrollLayer ( register struct LayersBase *LayersBase __asm("a6"),
                                  register LONG               dummy      __asm("a0"),
                                  register struct Layer      *layer      __asm("a1"),
                                  register LONG               dx         __asm("d0"),
                                  register LONG               dy         __asm("d1"))
{
    /* GCC m68k inline stubs may use move.w for d-register args, leaving
     * upper 16 bits with garbage.  Sign-extend from WORD to LONG. */
    dx = (LONG)(WORD)dx;
    dy = (LONG)(WORD)dy;

    DPRINTF(LOG_DEBUG, "_layers: ScrollLayer() layer=0x%08lx dx=%ld dy=%ld\n", (ULONG)layer, dx, dy);

    if (!layer)
        return;

    if (dx == 0 && dy == 0)
        return;

    ObtainSemaphore(&layer->Lock);

    if (layer->Flags & LAYERSUPER)
    {
        /* SuperBitMap layer: save the visible part, move the view into the
         * SuperBitMap (super = x_layer + Scroll, as Sync/CopySBitMap use
         * it on AmigaOS 3.1) and show the new part */
        SyncSBitMap(layer);
        layer->Scroll_X += dx;
        layer->Scroll_Y += dy;
        CopySBitMap(layer);
    }
    else
    {
        /* Simple/Smart refresh layer: AmigaOS 3.1 only moves the layer's
         * coordinate origin (rendering uses x + MinX - Scroll_X); the
         * pixels already on screen stay where they are (Phase 220). */
        layer->Scroll_X += dx;
        layer->Scroll_Y += dy;
    }

    ReleaseSemaphore(&layer->Lock);
}

/* ========================================================================
 * Refresh handling (-0x4e to -0x54)
 * ======================================================================== */

/*
 * The ClipRects of an update: the damaged part of the layer.  As on AmigaOS 3.1
 * (probe layers/updatecovered) what is covered has a backing store with what
 * the layer has there; the parts without one are left out.
 */
static struct ClipRect *DamagedClipRects(struct Layer *layer, BOOL *failed)
{
    struct Layer_Info *li = layer->LayerInfo;
    struct ClipRect *head, *cr, **link;

    /* these are inside the clip region already */
    head = ClipClipRectListToRegion(li, layer->ClipRect, layer->DamageList,
                                    layer->bounds.MinX, layer->bounds.MinY, failed);

    for (link = &head; (cr = *link); )
    {
        if (!cr->obscured)
        {
            link = &cr->Next;
            continue;
        }
        if (!(layer->Flags & (LAYERSMART | LAYERSUPER)) || !layer->rp || !layer->rp->BitMap)
        {
            *link = cr->Next;
            FreeClipRect(li, cr);
            continue;
        }
        link = &cr->Next;
    }
    if (layer->rp && layer->rp->BitMap && !AllocStores(li, &head, layer->rp->BitMap))
    {
        FreeClipRectList(li, head);
        *failed = TRUE;
        return NULL;
    }
    CopyUpdateStore(head, layer->ClipRect, FALSE);
    return head;
}

/* The damaged part takes the place of the layer's ClipRects.  FALSE: not enough
 * memory, they are unchanged. */
static BOOL StartUpdate(struct Layer *layer)
{
    struct ClipRect *damaged = NULL;
    BOOL failed = FALSE;

    /* NULL when there is no damage, or none of it is left inside the layer: then
     * drawing reaches nothing, but this is an update like any other (AmigaOS
     * 3.1, probes intuition/refreshlocks, openrefresh) */
    layer->Undamaged = layer->ClipRect;
    if (layer->DamageList && layer->DamageList->RegionRectangle)
        damaged = DamagedClipRects(layer, &failed);
    if (!failed)
        layer->ClipRect = damaged;
    return !failed;
}

/*
 * BeginUpdate - Begin rendering to damage regions (offset -0x4e)
 *
 * Sets up ClipRects for rendering only to damaged areas.
 * Returns FALSE only when there is not enough memory for that.
 *
 * layers.doc BeginUpdate(): saves the current ClipRect list and replaces it with
 * ClipRects clipped to the damaged region. The application then draws
 * normally, but rendering is automatically clipped to damaged areas.
 */
static LONG _layers_BeginUpdate ( register struct LayersBase *LayersBase __asm("a6"),
                                  register struct Layer      *layer      __asm("a0"))
{
    DPRINTF(LOG_DEBUG, "_layers: BeginUpdate() called layer=0x%08lx\n", (ULONG)layer);

    if (!layer)
        return FALSE;

    ObtainSemaphore(&layer->Lock);

    layer->Flags |= LAYERUPDATING;

    return StartUpdate(layer);
}

/*
 * EndUpdate - End rendering, restore ClipRects (offset -0x54)
 *
 * layers.doc EndUpdate(): restores the original ClipRect list saved by BeginUpdate,
 * frees the damage-specific ClipRects, and optionally clears the DamageList.
 */
static VOID _layers_EndUpdate ( register struct LayersBase *LayersBase __asm("a6"),
                                register struct Layer      *layer      __asm("a0"),
                                register UWORD              flag       __asm("d0"))
{
    DPRINTF(LOG_DEBUG, "_layers: EndUpdate() called layer=0x%08lx flag=%u\n", (ULONG)layer, flag);

    if (!layer)
        return;

    KeepUpdateStore(layer);
    layer->Flags &= ~LAYERUPDATING;

    /* Free damage ClipRects created by BeginUpdate and restore originals */
    if (layer->Undamaged)
    {
        /* Free the damage-specific ClipRects (if different from the saved ones) */
        if (layer->ClipRect != layer->Undamaged)
        {
            FreeClipRectList(layer->LayerInfo, layer->ClipRect);
        }

        layer->ClipRect = layer->Undamaged;
        layer->Undamaged = NULL;
    }

    /* Clear damage if requested */
    if (flag)
    {
        /* AmigaOS 3.1 keeps the (now empty) DamageList region */
        if (layer->DamageList)
        {
            ClearRegion(layer->DamageList);
        }
        /* LAYERREFRESH stays set (3.1): Intuition's EndRefresh() clears it */
    }

    ReleaseSemaphore(&layer->Lock);
}

/* ========================================================================
 * Locking functions (-0x60 to -0x8a)
 * ======================================================================== */

/*
 * LockLayer - Lock a layer for exclusive access (offset -0x60)
 */
static VOID _layers_LockLayer ( register struct LayersBase *LayersBase __asm("a6"),
                                register LONG               dummy      __asm("a0"),
                                register struct Layer      *layer      __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_layers: LockLayer() called layer=0x%08lx\n", (ULONG)layer);

    if (layer)
    {
        ObtainSemaphore(&layer->Lock);
    }
}

/*
 * UnlockLayer - Unlock a layer (offset -0x66)
 */
static VOID _layers_UnlockLayer ( register struct LayersBase *LayersBase __asm("a6"),
                                  register struct Layer      *layer      __asm("a0"))
{
    DPRINTF(LOG_DEBUG, "_layers: UnlockLayer() called layer=0x%08lx\n", (ULONG)layer);

    if (layer)
    {
        ReleaseSemaphore(&layer->Lock);
    }
}

/*
 * LockLayers - Lock all layers in a Layer_Info (offset -0x6c)
 */
static VOID _layers_LockLayers ( register struct LayersBase *LayersBase __asm("a6"),
                                 register struct Layer_Info *li         __asm("a0"))
{
    DPRINTF(LOG_DEBUG, "_layers: LockLayers() called li=0x%08lx\n", (ULONG)li);

    if (!li)
        return;

    lxa_lock_layers(li);
}

/*
 * UnlockLayers - Unlock all layers in a Layer_Info (offset -0x72)
 */
static VOID _layers_UnlockLayers ( register struct LayersBase *LayersBase __asm("a6"),
                                   register struct Layer_Info *li         __asm("a0"))
{
    DPRINTF(LOG_DEBUG, "_layers: UnlockLayers() called li=0x%08lx\n", (ULONG)li);

    if (!li)
        return;

    /* Unlock all layers from back to front */
    struct Layer *layer = li->top_layer;
    if (layer)
    {
        /* Find backmost */
        while (layer->back)
            layer = layer->back;

        /* Unlock from back to front, but not a layer that this task has made
         * meanwhile and never locked */
        while (layer)
        {
            if (layer->Lock.ss_NestCount > 0 && layer->Lock.ss_Owner == FindTask(NULL))
                ReleaseSemaphore(&layer->Lock);
            layer = layer->front;
        }
    }

    li->LockLayersCount--;
    ReleaseSemaphore(&li->Lock);
}

/*
 * LockLayerInfo - Lock the Layer_Info structure (offset -0x78)
 */
static VOID _layers_LockLayerInfo ( register struct LayersBase *LayersBase __asm("a6"),
                                    register struct Layer_Info *li         __asm("a0"))
{
    DPRINTF(LOG_DEBUG, "_layers: LockLayerInfo() called li=0x%08lx\n", (ULONG)li);

    if (li)
    {
        ObtainSemaphore(&li->Lock);
    }
}

/*
 * UnlockLayerInfo - Unlock the Layer_Info structure (offset -0x8a)
 */
static VOID _layers_UnlockLayerInfo ( register struct LayersBase *LayersBase __asm("a6"),
                                      register struct Layer_Info *li         __asm("a0"))
{
    DPRINTF(LOG_DEBUG, "_layers: UnlockLayerInfo() called li=0x%08lx\n", (ULONG)li);

    if (li)
    {
        ReleaseSemaphore(&li->Lock);
    }
}

/* ========================================================================
 * Support functions (-0x7e to -0x84)
 * ======================================================================== */

/*
 * SwapBitsRastPortClipRect - Swap backing store with visible (offset -0x7e)
 *
 * layers.doc SwapBitsRastPortClipRect(): swaps the bitmap contents between
 * the screen (rp->BitMap at cr->bounds position) and the ClipRect's
 * off-screen backing store (cr->BitMap). This is used during layer
 * operations to save/restore obscured content.
 *
 * For our implementation without full backing store support, this is
 * a no-op for layers without cr->BitMap. When cr->BitMap exists,
 * we swap the contents using BltBitMap.
 */
static VOID _layers_SwapBitsRastPortClipRect ( register struct LayersBase *LayersBase __asm("a6"),
                                               register struct RastPort   *rp         __asm("a0"),
                                               register struct ClipRect   *cr         __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_layers: SwapBitsRastPortClipRect() rp=0x%08lx cr=0x%08lx\n",
            (ULONG)rp, (ULONG)cr);

    if (!rp || !cr || !rp->BitMap)
        return;

    /* Only meaningful if ClipRect has a backing store bitmap */
    if (!cr->BitMap)
        return;

    /* Swap: screen -> temp, backing -> screen, temp -> backing
     * We do this with two BltBitMaps through a temporary allocation */
    {
        WORD width = cr->bounds.MaxX - cr->bounds.MinX + 1;
        WORD height = cr->bounds.MaxY - cr->bounds.MinY + 1;
        struct BitMap *temp;

        temp = AllocBitMap(width, height, rp->BitMap->Depth, 0, LAYER_FRIEND(rp->BitMap));
        if (!temp)
            return;

        /* Step 1: screen -> temp */
        BltBitMap(rp->BitMap, cr->bounds.MinX, cr->bounds.MinY,
                  temp, 0, 0, width, height, 0xC0, 0xFF, NULL);

        /* Step 2: backing -> screen */
        BltBitMap(cr->BitMap, 0, 0,
                  rp->BitMap, cr->bounds.MinX, cr->bounds.MinY,
                  width, height, 0xC0, 0xFF, NULL);

        /* Step 3: temp -> backing */
        BltBitMap(temp, 0, 0,
                  cr->BitMap, 0, 0, width, height, 0xC0, 0xFF, NULL);

        WaitBlit();
        FreeBitMap(temp);
    }
}

/*
 * WhichLayer - Find the layer at coordinates (x, y) (offset -0x84)
 */
static struct Layer * _layers_WhichLayer ( register struct LayersBase *LayersBase __asm("a6"),
                                           register struct Layer_Info *li         __asm("a0"),
                                           register WORD               x          __asm("d0"),
                                           register WORD               y          __asm("d1"))
{
    struct Layer *layer;

    DPRINTF(LOG_DEBUG, "_layers: WhichLayer() x=%d y=%d\n", x, y);

    if (!li)
        return NULL;

    /* Search from front (top) to back (bottom) */
    layer = li->top_layer;
    while (layer)
    {
        /* the frontmost (not hidden) layer whose bounds contain the point;
         * a layer's clip region does not matter (AmigaOS 3.1, Phase 220) */
        if (!(layer->Flags & LAYERHIDDEN) &&
            x >= layer->bounds.MinX && x <= layer->bounds.MaxX &&
            y >= layer->bounds.MinY && y <= layer->bounds.MaxY)
        {
            /* V45 SetLayerInfoBounds() limits */
            if ((li->bounds.MaxX > li->bounds.MinX || li->bounds.MaxY > li->bounds.MinY) &&
                (x < li->bounds.MinX || x > li->bounds.MaxX ||
                 y < li->bounds.MinY || y > li->bounds.MaxY))
            {
                return NULL;
            }
            return layer;
        }
        layer = layer->back;
    }

    return NULL;
}

/* ========================================================================
 * Obsolete functions for compatibility (-0x9c to -0xa2)
 * ======================================================================== */

/*
 * FattenLayerInfo - Obsolete, for compatibility (offset -0x9c)
 */
static LONG _layers_FattenLayerInfo ( register struct LayersBase *LayersBase __asm("a6"),
                                      register struct Layer_Info *li         __asm("a0"))
{
    DPRINTF(LOG_DEBUG, "_layers: FattenLayerInfo() called li=0x%08lx\n", (ULONG)li);

    if (!li)
        return FALSE;

    li->Flags |= NEWLAYERINFO_CALLED;
    return TRUE;
}

/*
 * ThinLayerInfo - Frees the memory that a Layer_Info keeps (offset -0xa2):
 * for one that is not from NewLayerInfo(), such as a screen's.  All its layers
 * must be deleted.
 */
static VOID _layers_ThinLayerInfo ( register struct LayersBase *LayersBase __asm("a6"),
                                    register struct Layer_Info *li         __asm("a0"))
{
    struct ClipRect *cr;

    DPRINTF(LOG_DEBUG, "_layers: ThinLayerInfo() called li=0x%08lx\n", (ULONG)li);

    if (!li)
        return;

    cr = li->FreeClipRects;
    li->FreeClipRects = NULL;
    while (cr)
    {
        struct ClipRect *next = cr->Next;

        FreeMem(cr, sizeof(struct ClipRect));
        cr = next;
    }
    li->Flags &= ~NEWLAYERINFO_CALLED;
}

/* ========================================================================
 * Advanced functions (-0xa8 to -0xf0)
 * ======================================================================== */

/*
 * MoveLayerInFrontOf - Move layer in front of another (offset -0xa8)
 *
 * Per RKRM: Moves layer_to_move so it appears directly in front of other_layer
 * in the z-ordering. Both layers must belong to the same Layer_Info.
 */
static LONG _layers_MoveLayerInFrontOf ( register struct LayersBase *LayersBase    __asm("a6"),
                                         register struct Layer      *layer_to_move __asm("a0"),
                                         register struct Layer      *other_layer   __asm("a1"))
{
    struct Layer_Info *li;
    struct Layer *target;

    DPRINTF(LOG_DEBUG, "_layers: MoveLayerInFrontOf() layer=0x%08lx other=0x%08lx\n",
            (ULONG)layer_to_move, (ULONG)other_layer);

    if (!layer_to_move || !other_layer)
        return FALSE;

    if (layer_to_move == other_layer)
        return TRUE;

    li = layer_to_move->LayerInfo;
    if (!li || li != other_layer->LayerInfo)
        return FALSE;

    LockArrangement(li);

    /* another task's window may have been closed while this waited */
    for (target = li->top_layer; target && target != other_layer; target = target->back)
        ;
    if (!target)
    {
        UnlockArrangement(li);
        return FALSE;
    }

    /* Already in the right position? */
    if (layer_to_move->back == target)
    {
        UnlockArrangement(li);
        return TRUE;
    }

    MoveLayerInList(li, layer_to_move, target);

    /* Rebuild ClipRects for all layers (z-order changed) */
    RebuildAllWithDamage(li);

    FinishArrangement(li, NULL);

    return TRUE;
}

/*
 * InstallClipRegion - Install user clipping region (offset -0xae)
 *
 * Per RKRM: Installs a user-defined clipping region on a layer.
 * Returns the previously installed region (or NULL).
 * The region further restricts drawing to only the areas within it.
 * After installation, ClipRects are rebuilt to reflect the new clipping.
 */
static struct Region * _layers_InstallClipRegion ( register struct LayersBase *LayersBase __asm("a6"),
                                                   register struct Layer      *layer      __asm("a0"),
                                                   register struct Region     *region     __asm("a1"))
{
    struct Region *old;

    DPRINTF(LOG_DEBUG, "_layers: InstallClipRegion() called layer=0x%08lx region=0x%08lx\n",
            (ULONG)layer, (ULONG)region);

    if (!layer)
        return NULL;

    ObtainSemaphore(&layer->Lock);

    old = layer->ClipRegion;
    layer->ClipRegion = region;

    /* Rebuild ClipRects to incorporate the new region (contents kept, no
     * damage: only the user clipping changes) */
    {
        struct ArrangeCtx *actx = layer->LayerInfo ? ArrangeBegin(layer->LayerInfo, NULL, NULL, layer) : NULL;

        if (actx)
        {
            actx->nodamage = TRUE;
            ArrangeEnd(layer->LayerInfo, actx, NULL);
        }
        else
            RebuildClipRects(layer);
    }
    /* During an update the program stays limited to the damage, unless it takes
     * the region out (AmigaOS 3.1, probe intuition/cliprefresh) */
    if (region && (layer->Flags & LAYERUPDATING))
        StartUpdate(layer);

    ReleaseSemaphore(&layer->Lock);

    return old;
}

/* see lxa_layers.h.  During an update Intuition draws in all of the layer (AmigaOS
 * 3.1, probe intuition/cliprefresh). */
void lxa_clip_off(struct Layer *layer, struct LxaUnclip *u)
{
    u->region = NULL;
    if (!layer || !layer->ClipRegion)
        return;
    ObtainSemaphore(&layer->Lock);
    u->region = layer->ClipRegion;
    if (!u->region)                 /* its program took it out just now */
    {
        ReleaseSemaphore(&layer->Lock);
        return;
    }
    layer->ClipRegion = NULL;
    u->rebuilt = FALSE;
    u->outer = LXA_LAYER_UNCLIP(layer);
    layer->reserved1 = (ULONG)u;
    /* (after a BeginUpdate() that failed they are the same) */
    u->updating = (layer->Flags & LAYERUPDATING) && layer->Undamaged && layer->Undamaged != layer->ClipRect;
    if (u->updating)
    {
        KeepUpdateStore(layer);
        u->update = layer->ClipRect;
        layer->ClipRect = layer->Undamaged;
        layer->Undamaged = NULL;
    }
    u->inside = JoinClipped(layer);
}

/* The program's code may have run since, in a gadget class: it may have changed
 * the arrangement or the region, ended the update, or begun one.  A region that it
 * left there is not kept (AmigaOS 3.1, probe intuition/cliprender). */
void lxa_clip_on(struct Layer *layer, struct LxaUnclip *u)
{
    struct Region *region = u->region;
    BOOL begun;

    if (!region)
        return;
    u->region = NULL;
    layer->reserved1 = (ULONG)u->outer;
    begun = (layer->Flags & LAYERUPDATING) && layer->Undamaged;
    if (u->updating && (u->rebuilt || begun || !(layer->Flags & LAYERUPDATING)))
    {
        FreeClipRectList(layer->LayerInfo, u->update);
        u->updating = FALSE;
    }
    if (u->rebuilt)
        _layers_InstallClipRegion(LayersBase, layer, region);
    else
    {
        layer->ClipRegion = region;
        if (begun)
        {
            KeepUpdateStore(layer);
            if (layer->ClipRect != layer->Undamaged)
                FreeClipRectList(layer->LayerInfo, layer->ClipRect);
            layer->ClipRect = layer->Undamaged;
        }
        SeparateClipped(layer, u->inside);
        if (begun)
            StartUpdate(layer);
        else if (u->updating)
        {
            CopyUpdateStore(u->update, layer->ClipRect, FALSE);
            layer->Undamaged = layer->ClipRect;
            layer->ClipRect = u->update;
        }
    }
    ReleaseSemaphore(&layer->Lock);
}

/*
 * MoveSizeLayer - Combined move and size (offset -0xb4)
 */
static LONG _layers_MoveSizeLayer ( register struct LayersBase *LayersBase __asm("a6"),
                                    register struct Layer      *layer      __asm("a0"),
                                    register LONG               dx         __asm("d0"),
                                    register LONG               dy         __asm("d1"),
                                    register LONG               dw         __asm("d2"),
                                    register LONG               dh         __asm("d3"))
{
    /* GCC m68k inline stubs may use move.w for d-register args, leaving
     * upper 16 bits with garbage.  Sign-extend from WORD to LONG. */
    dx = (LONG)(WORD)dx;
    dy = (LONG)(WORD)dy;
    dw = (LONG)(WORD)dw;
    dh = (LONG)(WORD)dh;

    DPRINTF(LOG_DEBUG, "_layers: MoveSizeLayer() layer=0x%08lx dx=%ld dy=%ld dw=%ld dh=%ld\n",
            (ULONG)layer, dx, dy, dw, dh);

    if (!layer)
        return FALSE;

    /* backdrop layers can be moved and sized (AmigaOS 3.1, Phase 220) */
    struct Layer_Info *li = layer->LayerInfo;

    if (li)
        LockArrangement(li);

    /* Save old bounds for damage tracking */
    struct Rectangle old_bounds = layer->bounds;

    /* Update bounds */
    layer->bounds.MinX += dx;
    layer->bounds.MinY += dy;
    layer->bounds.MaxX += dx + dw;
    layer->bounds.MaxY += dy + dh;
    layer->Width = layer->bounds.MaxX - layer->bounds.MinX + 1;
    layer->Height = layer->bounds.MaxY - layer->bounds.MinY + 1;

    RefreshLayerGeometry(layer, li ? &old_bounds : NULL, li ? &layer->bounds : NULL);

    if (li)
    {
        FinishArrangement(li, NULL);
    }

    return TRUE;
}

/*
 * CreateUpfrontHookLayer - Create layer with backfill hook (offset -0xba)
 */
static struct Layer * __attribute__((optimize("O0"))) _layers_CreateUpfrontHookLayer ( register struct LayersBase *LayersBase __asm("a6"),
                                                       register struct Layer_Info *li         __asm("a0"),
                                                       register struct BitMap     *bm         __asm("a1"),
                                                       register LONG               x0         __asm("d0"),
                                                       register LONG               y0         __asm("d1"),
                                                       register LONG               x1         __asm("d2"),
                                                       register LONG               y1         __asm("d3"),
                                                       register LONG               flags      __asm("d4"),
                                                       register struct Hook        *hook      __asm("a3"),
                                                       register struct BitMap     *bm2        __asm("a2"))
{
    /* GCC m68k inline stubs may use move.w for d-register args, leaving
     * upper 16 bits with garbage.  Sign-extend coordinates from WORD to LONG. */
    x0 = (LONG)(WORD)x0;
    y0 = (LONG)(WORD)y0;
    x1 = (LONG)(WORD)x1;
    y1 = (LONG)(WORD)y1;

    DPRINTF(LOG_DEBUG, "_layers: CreateUpfrontHookLayer() called\n");
    return CreateLayerInternal(LayersBase, li, bm, x0, y0, x1, y1, flags, hook, bm2, TRUE);
}

/*
 * CreateBehindHookLayer - Create behind layer with backfill hook (offset -0xc0)
 */
static struct Layer * __attribute__((optimize("O0"))) _layers_CreateBehindHookLayer ( register struct LayersBase *LayersBase __asm("a6"),
                                                      register struct Layer_Info *li         __asm("a0"),
                                                      register struct BitMap     *bm         __asm("a1"),
                                                      register LONG               x0         __asm("d0"),
                                                      register LONG               y0         __asm("d1"),
                                                      register LONG               x1         __asm("d2"),
                                                      register LONG               y1         __asm("d3"),
                                                      register LONG               flags      __asm("d4"),
                                                      register struct Hook        *hook      __asm("a3"),
                                                      register struct BitMap     *bm2        __asm("a2"))
{
    /* GCC m68k inline stubs may use move.w for d-register args, leaving
     * upper 16 bits with garbage.  Sign-extend coordinates from WORD to LONG. */
    x0 = (LONG)(WORD)x0;
    y0 = (LONG)(WORD)y0;
    x1 = (LONG)(WORD)x1;
    y1 = (LONG)(WORD)y1;

    DPRINTF(LOG_DEBUG, "_layers: CreateBehindHookLayer() called\n");
    return CreateLayerInternal(LayersBase, li, bm, x0, y0, x1, y1, flags, hook, bm2, FALSE);
}

/*
 * InstallLayerHook - Install backfill hook on layer (offset -0xc6)
 */
static struct Hook * _layers_InstallLayerHook ( register struct LayersBase *LayersBase __asm("a6"),
                                                register struct Layer      *layer      __asm("a0"),
                                                register struct Hook       *hook       __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_layers: InstallLayerHook() called\n");

    if (!layer)
        return NULL;

    struct Hook *old = layer->BackFill;
    layer->BackFill = hook;
    return old;
}

/*
 * InstallLayerInfoHook - Install global backfill hook (offset -0xcc)
 */
static struct Hook * _layers_InstallLayerInfoHook ( register struct LayersBase *LayersBase __asm("a6"),
                                                    register struct Layer_Info *li         __asm("a0"),
                                                    register struct Hook       *hook       __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_layers: InstallLayerInfoHook() called\n");

    if (!li)
        return NULL;

    struct Hook *old = li->BlankHook;
    li->BlankHook = hook;
    return old;
}

/*
 * SortLayerCR - Sort ClipRects for scrolling (offset -0xd2)
 *
 * layers.doc SortLayerCR(): sorts the layer's ClipRect list for the scroll direction
 * (dx, dy) so that blits happen in the correct order (back-to-front relative
 * to scroll direction) to prevent overwriting source data.
 *
 * Uses insertion sort on the singly-linked list.
 */
static VOID _layers_SortLayerCR ( register struct LayersBase *LayersBase __asm("a6"),
                                  register struct Layer      *layer      __asm("a0"),
                                  register WORD               dx         __asm("d0"),
                                  register WORD               dy         __asm("d1"))
{
    struct ClipRect *sorted_head;
    struct ClipRect *cur;

    DPRINTF(LOG_DEBUG, "_layers: SortLayerCR() layer=0x%08lx dx=%d dy=%d\n",
            (ULONG)layer, dx, dy);

    if (!layer || !layer->ClipRect || !layer->ClipRect->Next)
        return;  /* 0 or 1 element — already sorted */
    if (LXA_LAYER_UNCLIP(layer))
        LXA_LAYER_UNCLIP(layer)->rebuilt = TRUE;

    /* Insertion sort */
    sorted_head = NULL;
    cur = layer->ClipRect;

    while (cur)
    {
        struct ClipRect *next = cur->Next;
        struct ClipRect *prev = NULL;
        struct ClipRect *scan = sorted_head;
        BOOL insert_before;

        /* Find insertion point */
        while (scan)
        {
            insert_before = FALSE;

            if (dy > 0)
            {
                /* Scrolling down: process top ClipRects first (ascending MinY) */
                if (cur->bounds.MinY < scan->bounds.MinY)
                    insert_before = TRUE;
                else if (cur->bounds.MinY == scan->bounds.MinY && dx > 0 &&
                         cur->bounds.MinX < scan->bounds.MinX)
                    insert_before = TRUE;
                else if (cur->bounds.MinY == scan->bounds.MinY && dx < 0 &&
                         cur->bounds.MaxX > scan->bounds.MaxX)
                    insert_before = TRUE;
            }
            else if (dy < 0)
            {
                /* Scrolling up: process bottom ClipRects first (descending MaxY) */
                if (cur->bounds.MaxY > scan->bounds.MaxY)
                    insert_before = TRUE;
                else if (cur->bounds.MaxY == scan->bounds.MaxY && dx > 0 &&
                         cur->bounds.MinX < scan->bounds.MinX)
                    insert_before = TRUE;
                else if (cur->bounds.MaxY == scan->bounds.MaxY && dx < 0 &&
                         cur->bounds.MaxX > scan->bounds.MaxX)
                    insert_before = TRUE;
            }
            else
            {
                /* dy == 0: horizontal only */
                if (dx > 0 && cur->bounds.MinX < scan->bounds.MinX)
                    insert_before = TRUE;
                else if (dx < 0 && cur->bounds.MaxX > scan->bounds.MaxX)
                    insert_before = TRUE;
            }

            if (insert_before)
                break;

            prev = scan;
            scan = scan->Next;
        }

        /* Insert cur before scan (after prev) */
        if (prev)
        {
            cur->Next = prev->Next;
            prev->Next = cur;
        }
        else
        {
            cur->Next = sorted_head;
            sorted_head = cur;
        }

        cur = next;
    }

    layer->ClipRect = sorted_head;
}

/*
 * DoHookClipRects - Call hook for each ClipRect (offset -0xd8)
 *
 * layers.doc DoHookClipRects(): iterates over every ClipRect in the layer, clips the
 * requested rectangle to each ClipRect's bounds, and calls the hook
 * for each non-empty intersection.
 *
 * The hook receives a layerhookmsg structure containing:
 *   - l_Layer: the layer pointer
 *   - l_bounds: the clipped rectangle (in screen coordinates)
 *   - l_OffsetX/l_OffsetY: logical coordinates for the hook
 *
 * Special hooks:
 *   - LAYERS_NOBACKFILL: do nothing
 *   - LAYERS_BACKFILL: clear the area with BltBitMap (minterm 0 = clear)
 */
static VOID _layers_DoHookClipRects ( register struct LayersBase    *LayersBase __asm("a6"),
                                      register struct Hook          *hook       __asm("a0"),
                                      register struct RastPort      *rp         __asm("a1"),
                                      register const struct Rectangle *rect     __asm("a2"))
{
    struct Layer *layer;
    struct Rectangle boundrect;

    DPRINTF(LOG_DEBUG, "_layers: DoHookClipRects() hook=0x%08lx rp=0x%08lx\n",
            (ULONG)hook, (ULONG)rp);

    if (!rp || !rect || hook == LAYERS_NOBACKFILL)
        return;

    layer = rp->Layer;
    if (!layer)
    {
        /* no layer: the hook gets the rectangle itself */
        if (rp->BitMap && rect->MinX <= rect->MaxX && rect->MinY <= rect->MaxY)
            LayerCallHook(hook, NULL, rp, rp->BitMap, rect, rect->MinX, rect->MinY);
        return;
    }

    ObtainSemaphore(&layer->Lock);

    /* the rectangle is relative to the layer's (scrolled) origin: move it
     * to screen coordinates and clip it to the layer */
    {
        WORD originX = layer->bounds.MinX - layer->Scroll_X;
        WORD originY = layer->bounds.MinY - layer->Scroll_Y;

        boundrect = *rect;
        boundrect.MinX += originX;
        boundrect.MaxX += originX;
        boundrect.MinY += originY;
        boundrect.MaxY += originY;
    }
    if (IntersectRectangles(&boundrect, &layer->bounds, &boundrect))
        LayerHookRect(layer, hook, &boundrect);

    ReleaseSemaphore(&layer->Lock);
}

/* ========================================================================
 * V45+ functions (-0xde to -0xf0)
 * ======================================================================== */

/*
 * LayerOccluded - Check if layer is completely hidden (offset -0xde)
 */
static BOOL _layers_LayerOccluded ( register struct LayersBase *LayersBase __asm("a6"),
                                    register struct Layer      *layer      __asm("a0"))
{
    DPRINTF(LOG_DEBUG, "_layers: LayerOccluded() called\n");

    if (!layer)
        return TRUE;

    /* Check if layer is hidden */
    if (layer->Flags & LAYERHIDDEN)
        return TRUE;

    /* Check if all ClipRects are obscured */
    struct ClipRect *cr = layer->ClipRect;
    while (cr)
    {
        if (!cr->obscured)
            return FALSE;  /* At least one visible cliprect */
        cr = cr->Next;
    }

    return TRUE;  /* All obscured or no cliprects */
}

/*
 * HideLayer - Make layer invisible (offset -0xe4)
 */
static LONG _layers_HideLayer ( register struct LayersBase *LayersBase __asm("a6"),
                                register struct Layer      *layer      __asm("a0"))
{
    struct Layer_Info *li;

    DPRINTF(LOG_DEBUG, "_layers: HideLayer() called\n");

    if (!layer)
        return FALSE;

    li = layer->LayerInfo;
    if (li)
        LockArrangement(li);
    layer->Flags |= LAYERHIDDEN;
    if (li)
    {
        RebuildAllWithDamage(li);
        FinishArrangement(li, NULL);
    }

    return TRUE;
}

/*
 * ShowLayer - Make layer visible (offset -0xea)
 *
 * Per RKRM: Makes a hidden layer visible. If in_front_of is not NULL,
 * the layer is repositioned directly in front of that layer.
 */
static LONG _layers_ShowLayer ( register struct LayersBase *LayersBase __asm("a6"),
                                register struct Layer      *layer      __asm("a0"),
                                register struct Layer      *in_front_of __asm("a1"))
{
    struct Layer_Info *li;
    LONG result = TRUE;

    DPRINTF(LOG_DEBUG, "_layers: ShowLayer() called layer=0x%08lx in_front_of=0x%08lx\n",
            (ULONG)layer, (ULONG)in_front_of);

    if (!layer)
        return FALSE;

    li = layer->LayerInfo;
    if (li)
        LockArrangement(li);
    layer->Flags &= ~LAYERHIDDEN;

    /* If in_front_of is specified, reposition the layer */
    if (in_front_of == LAYER_FRONTMOST)
    {
        result = _layers_UpfrontLayer(LayersBase, 0, layer);
    }
    else if (in_front_of == LAYER_BACKMOST)
    {
        result = _layers_BehindLayer(LayersBase, 0, layer);
    }
    else if (in_front_of && li)
    {
        _layers_MoveLayerInFrontOf(LayersBase, layer, in_front_of);
    }
    else if (li)
    {
        /* Just rebuild ClipRects since visibility changed */
        RebuildAllWithDamage(li);
    }

    if (li)
    {
        FinishArrangement(li, NULL);
    }
    return result;
}

/*
 * SetLayerInfoBounds - Set clipping bounds of Layer_Info (offset -0xf0)
 */
static BOOL _layers_SetLayerInfoBounds ( register struct LayersBase     *LayersBase __asm("a6"),
                                         register struct Layer_Info     *li         __asm("a0"),
                                         register const struct Rectangle *bounds    __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_layers: SetLayerInfoBounds() called\n");

    if (!li || !bounds)
        return FALSE;

    LockArrangement(li);
    li->bounds = *bounds;
    RebuildAllClipRects(li);
    UnlockArrangement(li);

    return TRUE;
}

static struct Layer *CreateLayerTagListInternal(struct LayersBase *LayersBase,
                                                struct Layer_Info *li,
                                                struct BitMap *bm,
                                                LONG x0,
                                                LONG y0,
                                                LONG x1,
                                                LONG y1,
                                                LONG flags,
                                                struct TagItem *tagList)
{
    struct Hook *hook;
    struct BitMap *super_bitmap = NULL;
    struct Layer *in_front_of = NULL;
    struct Layer *behind = NULL;
    struct Layer *layer;
    struct TagItem *tag;
    struct TagItem *state = tagList;
    APTR window = NULL;
    BOOL hidden = FALSE;

    if (!li || !bm)
        return NULL;

    hook = (struct Hook *)li->resPtr1;
    if (!hook)
        hook = LAYERS_BACKFILL;

    while ((tag = NextTagItem(&state)))
    {
        switch (tag->ti_Tag)
        {
            case LA_BackfillHook:
                hook = (struct Hook *)tag->ti_Data;
                break;

            case LA_SuperBitMap:
                super_bitmap = (struct BitMap *)tag->ti_Data;
                break;

            case LA_WindowPtr:
                window = (APTR)tag->ti_Data;
                break;

            case LA_Hidden:
                hidden = (BOOL)tag->ti_Data;
                break;

            case LA_InFrontOf:
                in_front_of = (struct Layer *)tag->ti_Data;
                break;

            case LA_Behind:
                behind = (struct Layer *)tag->ti_Data;
                break;

            case LA_ChildOf:
            case LA_ShapeRegion:
            case LA_ShapeHook:
                if (tag->ti_Data)
                    return NULL;
                break;

            default:
                break;
        }
    }

    if (in_front_of && behind)
        return NULL;

    if ((flags & LAYERSUPER) && !super_bitmap)
        return NULL;

    layer = CreateLayerInternal(LayersBase, li, bm, x0, y0, x1, y1, flags,
                                hook, super_bitmap, TRUE);
    if (!layer)
        return NULL;

    layer->Window = window;

    if (in_front_of)
    {
        if (!_layers_MoveLayerInFrontOf(LayersBase, layer, in_front_of))
            goto failed;
    }
    else if (behind)
    {
        if (behind->back)
        {
            if (!_layers_MoveLayerInFrontOf(LayersBase, layer, behind->back))
                goto failed;
        }
        else if (!_layers_BehindLayer(LayersBase, 0, layer))
        {
            goto failed;
        }
    }

    if (hidden && !_layers_HideLayer(LayersBase, layer))
        goto failed;

    return layer;

failed:
    _layers_DeleteLayer(LayersBase, 0, layer);
    return NULL;
}

static struct Layer * _layers_CreateLayerTagList ( register struct LayersBase *LayersBase __asm("a6"),
                                                   register struct Layer_Info *li         __asm("a0"),
                                                   register struct BitMap     *bm         __asm("a1"),
                                                   register LONG               x0         __asm("d0"),
                                                   register LONG               y0         __asm("d1"),
                                                   register LONG               x1         __asm("d2"),
                                                   register LONG               y1         __asm("d3"),
                                                   register LONG               flags      __asm("d4"),
                                                   register struct TagItem    *tagList    __asm("a2"))
{
    /* GCC m68k inline stubs may use move.w for d-register args, leaving
     * upper 16 bits with garbage.  Sign-extend coordinates from WORD to LONG. */
    x0 = (LONG)(WORD)x0;
    y0 = (LONG)(WORD)y0;
    x1 = (LONG)(WORD)x1;
    y1 = (LONG)(WORD)y1;

    DPRINTF(LOG_DEBUG, "_layers: CreateLayerTagList() called\n");
    return CreateLayerTagListInternal(LayersBase, li, bm, x0, y0, x1, y1, flags, tagList);
}

static LONG _layers_AddLayerInfoTag ( register struct LayersBase *LayersBase __asm("a6"),
                                      register struct Layer_Info *li         __asm("a0"),
                                      register Tag                tag        __asm("d0"),
                                      register ULONG              data       __asm("d1"))
{
    DPRINTF(LOG_DEBUG, "_layers: AddLayerInfoTag() called tag=0x%08lx\n", (ULONG)tag);

    if (!li)
        return FALSE;

    switch (tag)
    {
        case TAG_DONE:
        case TAG_IGNORE:
            return TRUE;

        case LA_BackfillHook:
            li->resPtr1 = (APTR)data;
            return TRUE;

        default:
            return FALSE;
    }
}

/* ========================================================================
 * Library data structures
 * ======================================================================== */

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

extern APTR              __g_lxa_layers_FuncTab [];
extern struct MyDataInit __g_lxa_layers_DataTab;
extern struct InitTable  __g_lxa_layers_InitTab;
extern APTR              __g_lxa_layers_EndResident;

static struct Resident __aligned ROMTag =
{
    RTC_MATCHWORD,                // UWORD rt_MatchWord
    &ROMTag,                      // struct Resident *rt_MatchTag
    &__g_lxa_layers_EndResident,  // APTR  rt_EndSkip
    RTF_AUTOINIT,                 // UBYTE rt_Flags
    VERSION,                      // UBYTE rt_Version
    NT_LIBRARY,                   // UBYTE rt_Type
    0,                            // BYTE  rt_Pri
    &_g_layers_ExLibName[0],      // char  *rt_Name
    &_g_layers_ExLibID[0],        // char  *rt_IdString
    &__g_lxa_layers_InitTab       // APTR  rt_Init
};

APTR __g_lxa_layers_EndResident;
struct Resident *__lxa_layers_ROMTag = &ROMTag;

struct InitTable __g_lxa_layers_InitTab =
{
    (ULONG)               sizeof(struct LayersBase),    // LibBaseSize
    (APTR              *) &__g_lxa_layers_FuncTab[0],   // FunctionTable
    (APTR)                &__g_lxa_layers_DataTab,      // DataTable
    (APTR)                __g_lxa_layers_InitLib        // InitLibFn
};

/*
 * Function table - offsets from base
 *
 * Standard library functions:
 *   -6   Open
 *   -12  Close
 *   -18  Expunge
 *   -24  Reserved
 *
 * Layers functions start at -30 (0x1e):
 */
APTR __g_lxa_layers_FuncTab [] =
{
    __g_lxa_layers_OpenLib,           // -6
    __g_lxa_layers_CloseLib,          // -12
    __g_lxa_layers_ExpungeLib,        // -18
    __g_lxa_layers_ExtFuncLib,        // -24

    _layers_InitLayers,               // -30  (0x1e)
    _layers_CreateUpfrontLayer,       // -36  (0x24)
    _layers_CreateBehindLayer,        // -42  (0x2a)
    _layers_UpfrontLayer,             // -48  (0x30)
    _layers_BehindLayer,              // -54  (0x36)
    _layers_MoveLayer,                // -60  (0x3c)
    _layers_SizeLayer,                // -66  (0x42)
    _layers_ScrollLayer,              // -72  (0x48)
    _layers_BeginUpdate,              // -78  (0x4e)
    _layers_EndUpdate,                // -84  (0x54)
    _layers_DeleteLayer,              // -90  (0x5a)
    _layers_LockLayer,                // -96  (0x60)
    _layers_UnlockLayer,              // -102 (0x66)
    _layers_LockLayers,               // -108 (0x6c)
    _layers_UnlockLayers,             // -114 (0x72)
    _layers_LockLayerInfo,            // -120 (0x78)
    _layers_SwapBitsRastPortClipRect, // -126 (0x7e)
    _layers_WhichLayer,               // -132 (0x84)
    _layers_UnlockLayerInfo,          // -138 (0x8a)
    _layers_NewLayerInfo,             // -144 (0x90)
    _layers_DisposeLayerInfo,         // -150 (0x96)
    _layers_FattenLayerInfo,          // -156 (0x9c)
    _layers_ThinLayerInfo,            // -162 (0xa2)
    _layers_MoveLayerInFrontOf,       // -168 (0xa8)
    _layers_InstallClipRegion,        // -174 (0xae)
    _layers_MoveSizeLayer,            // -180 (0xb4)
    _layers_CreateUpfrontHookLayer,   // -186 (0xba)
    _layers_CreateBehindHookLayer,    // -192 (0xc0)
    _layers_InstallLayerHook,         // -198 (0xc6)
    _layers_InstallLayerInfoHook,     // -204 (0xcc)
    _layers_SortLayerCR,              // -210 (0xd2)
    _layers_DoHookClipRects,          // -216 (0xd8)
    _layers_LayerOccluded,            // -222 (0xde)
    _layers_HideLayer,                // -228 (0xe4)
    _layers_ShowLayer,                // -234 (0xea)
    _layers_SetLayerInfoBounds,       // -240 (0xf0)
    _layers_CreateLayerTagList,       // -246 (0xf6)
    _layers_AddLayerInfoTag,          // -252 (0xfc)

    (APTR) ((LONG)-1)
};

struct MyDataInit __g_lxa_layers_DataTab =
{
    /* ln_Type      */ INITBYTE(OFFSET(Node,         ln_Type),      NT_LIBRARY),
    /* ln_Name      */ 0x80, (UBYTE) (ULONG) OFFSET(Node,    ln_Name), (ULONG) &_g_layers_ExLibName[0],
    /* lib_Flags    */ INITBYTE(OFFSET(Library,      lib_Flags),    LIBF_SUMUSED|LIBF_CHANGED),
    /* lib_Version  */ INITWORD(OFFSET(Library,      lib_Version),  VERSION),
    /* lib_Revision */ INITWORD(OFFSET(Library,      lib_Revision), REVISION),
    /* lib_IdString */ 0x80, (UBYTE) (ULONG) OFFSET(Library, lib_IdString), (ULONG) &_g_layers_ExLibID[0],
    (ULONG) 0
};
