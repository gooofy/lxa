/*
 * Probe (Phase 281): ScrollRaster() and ScrollRasterBF() in a layer whose
 * damage has not been repaired yet, and in a layer that is partly covered:
 * the DamageList, LAYERREFRESH and the pixels afterwards.
 */
#include "layerprobe.h"

#define W 100
#define H 60

static struct gp_bm g;
static struct RastPort srp;
static struct Layer_Info *li;

enum { DAMAGED = 1, COVERED = 2, SMART = 4, SCROLLED = 8, CLIPPED = 16, UPDATING = 32, SUPER = 64,
       SCROLLED_FIRST = 128 };

static struct gp_bm sb;

static void one(const char *name, int what, WORD dx, WORD dy, WORD x0, WORD y0, WORD x1, WORD y1)
{
    static struct Rectangle cr = { 10, 5, 69, 34 };
    struct Region *clip = NULL;
    struct Layer *l, *c = NULL, *c2 = NULL;
    struct RastPort *rp;
    int bf, i;

    gp_section(name);
    for (bf = 0; bf < 2; bf++) {
        SetRast(&srp, 0);
        gp_clear(&sb);
        l = lp_layers[0] = CreateUpfrontLayer(li, &g.bm, 10, 5, 89, 54,
                                              what & SMART ? LAYERSMART : what & SUPER ? LAYERSUPER : LAYERSIMPLE,
                                              what & SUPER ? &sb.bm : NULL);
        rp = l->rp;
        if (what & SCROLLED_FIRST)
            ScrollLayer(0, l, 3, 2);
        /* a cover is taken away again: 20,10-59,29 of the layer is damaged */
        if (what & DAMAGED)
            c = CreateUpfrontLayer(li, &g.bm, 30, 15, 69, 34, LAYERSIMPLE, NULL);
        SetAPen(rp, 1);
        for (i = -50; i < 80; i += 5) {
            Move(rp, i < 0 ? 0 : i, i < 0 ? -i : 0);
            Draw(rp, i + 49 > 79 ? 79 : i + 49, i + 49 > 79 ? 79 - i : 49);
        }
        SetAPen(rp, 3);
        RectFill(rp, 3, 3, 9, 6);
        RectFill(rp, 62, 40, 70, 44);
        if (c)
            DeleteLayer(0, c);
        c = NULL;
        if (what & SCROLLED_FIRST)
            lp_dump("before", l);
        if (what & SMART)
            SizeLayer(0, l, 5, 4);
        /* and one that stays */
        if (what & COVERED)
            c2 = CreateUpfrontLayer(li, &g.bm, 60, 25, 79, 44, LAYERSIMPLE, NULL);
        if (what & SCROLLED)
            ScrollLayer(0, l, 3, 2);
        if (what & CLIPPED) {
            clip = NewRegion();
            OrRectRegion(clip, &cr);
            InstallClipRegion(l, clip);
        }
        SetBPen(rp, 2);
        if (what & UPDATING)
            P_LONG("BeginUpdate", BeginUpdate(l));
        if (bf)
            ScrollRasterBF(rp, dx, dy, x0, y0, x1, y1);
        else
            ScrollRaster(rp, dx, dy, x0, y0, x1, y1);
        if (what & UPDATING) {
            SetAPen(rp, 1);
            RectFill(rp, -5, -5, 100, 100);
            P_LONG("damaged before EndUpdate", l->DamageList && l->DamageList->RegionRectangle);
            EndUpdate(l, FALSE);
        }
        if (clip) {
            InstallClipRegion(l, NULL);
            DisposeRegion(clip);
            clip = NULL;
        }
        lp_dump(bf ? "ScrollRasterBF" : "ScrollRaster", l);
        gp_hash("  screen", &g);
        if (c2)
            DeleteLayer(0, c2);
        c2 = NULL;
        DeleteLayer(0, l);
        lp_layers[0] = NULL;
    }
}

/* no layer at all */
static void bare(const char *name, WORD dx, WORD dy)
{
    int bf, i;

    gp_section(name);
    for (bf = 0; bf < 2; bf++) {
        SetRast(&srp, 0);
        SetAPen(&srp, 1);
        for (i = 0; i < 90; i += 5)
            RectFill(&srp, i, i / 2, i + 2, i / 2 + 9);
        SetBPen(&srp, 2);
        if (bf)
            ScrollRasterBF(&srp, dx, dy, 10, 12, 60, 31);
        else
            ScrollRaster(&srp, dx, dy, 10, 12, 60, 31);
        gp_hash(bf ? "ScrollRasterBF" : "ScrollRaster", &g);
    }
}

int main(int argc, char **argv)
{
    gp_args(argc, argv);
    LayersBase = OpenLibrary((STRPTR)"layers.library", 39);
    if (!LayersBase || !gp_alloc(&g, W, H, 2) || !gp_alloc(&sb, 100, 70, 2) || !(li = NewLayerInfo()))
        return 20;
    gp_rp(&srp, &g);

    one("damaged, up 8", DAMAGED, 0, 8, 0, 0, 79, 49);
    one("damaged, down 8", DAMAGED, 0, -8, 0, 0, 79, 49);
    one("damaged, left 8", DAMAGED, 8, 0, 0, 0, 79, 49);
    one("damaged, right 8", DAMAGED, -8, 0, 0, 0, 79, 49);
    one("damaged, left 5 down 7", DAMAGED, 5, -7, 0, 0, 79, 49);
    one("damaged, up 15", DAMAGED, 0, 15, 0, 0, 79, 49);
    one("damaged, up 35", DAMAGED, 0, 35, 0, 0, 79, 49);
    one("damaged, area cuts the damage", DAMAGED, 0, 8, 0, 0, 79, 24);
    one("damaged, area cuts the damage, down", DAMAGED, 0, -8, 5, 15, 45, 45);
    one("damaged, area inside the damage", DAMAGED, 0, 4, 30, 15, 49, 24);
    one("damaged, area beside the damage", DAMAGED, 0, 4, 0, 35, 79, 49);
    one("damaged, distance of the area's height", DAMAGED, 0, 50, 0, 0, 79, 49);
    one("no damage, distance of the area's height", 0, 0, 50, 0, 0, 79, 49);
    one("no damage, more than the area's height", 0, 0, 60, 0, 0, 79, 49);
    one("no damage, down by the area's height", 0, 0, -50, 0, 0, 79, 49);
    one("no damage, distance of the area's width", 0, 80, 0, 0, 0, 79, 49);
    one("no damage, right by more than the area's width", 0, -90, 0, 0, 0, 79, 49);
    one("no damage, part of the layer by its height", 0, 0, 20, 10, 12, 60, 31);
    one("no damage, part of the layer by its width and 4 down", 0, 51, -4, 10, 12, 60, 31);
    one("damaged, more than the area's height", DAMAGED, 0, 60, 0, 0, 79, 49);
    one("damaged, down by the area's height", DAMAGED, 0, -50, 0, 0, 79, 49);
    one("damaged, distance of the area's width", DAMAGED, 80, 0, 0, 0, 79, 49);
    one("damaged, part of the layer by its height", DAMAGED, 0, 20, 10, 12, 60, 31);
    one("covered, distance of the area's height", COVERED, 0, 50, 0, 0, 79, 49);
    one("smart, distance of the area's height", SMART, 0, 54, 0, 0, 84, 53);
    one("damaged, no distance", DAMAGED, 0, 0, 0, 0, 79, 49);
    one("damaged, area larger than the layer", DAMAGED, 0, 8, -10, -10, 200, 200);
    one("no damage, area from above the layer, down 12", 0, 0, -12, 4, -2, 70, 34);
    one("no damage, area from above the layer, up 12", 0, 0, 12, 4, -2, 70, 34);
    one("no damage, area from left of the layer, right 12", 0, -12, 0, -2, 4, 70, 34);
    one("no damage, area from left of the layer, left 12", 0, 12, 0, -2, 4, 70, 34);
    one("no damage, area from above the layer, down 36 of 37", 0, 0, -36, 4, -2, 70, 34);
    one("no damage, part of the layer, down by more than its height", 0, 0, -26, 10, 12, 60, 31);
    one("no damage, part of the layer, right by more than its width", 0, -60, 0, 10, 12, 60, 31);
    one("no damage, area to below the layer, up 12", 0, 0, 12, 4, 20, 70, 90);
    one("no damage, area to below the layer, down 12", 0, 0, -12, 4, 20, 70, 90);
    one("damaged and covered, area from outside, right 6 down 9", DAMAGED | COVERED, -6, -9, -4, -3, 70, 45);
    one("smart, covered, area from outside, right 6 down 9", SMART | COVERED, -6, -9, -4, -3, 70, 45);
    one("covered, up 8", COVERED, 0, 8, 0, 0, 79, 49);
    one("covered, down 8", COVERED, 0, -8, 0, 0, 79, 49);
    one("covered, left 5 up 7", COVERED, 5, 7, 0, 0, 79, 49);
    one("covered, area cuts the cover", COVERED, 0, 8, 0, 0, 79, 32);
    one("covered, up 25", COVERED, 0, 25, 0, 0, 79, 49);
    one("damaged and covered, up 8", DAMAGED | COVERED, 0, 8, 0, 0, 79, 49);
    one("damaged and covered, right 6 down 3", DAMAGED | COVERED, -6, -3, 0, 0, 79, 49);
    one("smart with damage, up 8", SMART, 0, 8, 0, 0, 84, 53);
    one("smart with damage, covered, left 6", SMART | COVERED, 6, 0, 0, 0, 84, 53);
    one("layer scrolled, up 8", DAMAGED | SCROLLED, 0, 8, 0, 0, 79, 49);
    one("layer scrolled, covered, up 8", DAMAGED | COVERED | SCROLLED, 0, 8, 3, 2, 82, 51);
    one("layer scrolled before the damage, up 8", DAMAGED | SCROLLED_FIRST, 0, 8, 3, 2, 82, 51);
    one("clip region, up 8", DAMAGED | CLIPPED, 0, 8, 0, 0, 79, 49);
    one("clip region, covered, up 8", DAMAGED | COVERED | CLIPPED, 0, 8, 0, 0, 79, 49);
    one("between BeginUpdate and EndUpdate, up 8", DAMAGED | UPDATING, 0, 8, 0, 0, 79, 49);
    one("between BeginUpdate and EndUpdate, covered, up 8", DAMAGED | COVERED | UPDATING, 0, 8, 0, 0, 79, 49);
    one("between BeginUpdate and EndUpdate, layer scrolled", DAMAGED | SCROLLED_FIRST | UPDATING, 0, 8, 0, 0, 79, 49);
    one("no damage, up 8", 0, 0, 8, 0, 0, 79, 49);
    one("super bitmap, covered, up 8", SUPER | COVERED, 0, 8, 0, 0, 79, 49);
    bare("no layer, up 8", 0, 8);
    bare("no layer, distance of the area's height", 0, 20);
    bare("no layer, more than the area's width", -60, 0);

    DisposeLayerInfo(li);
    gp_free(&sb);
    gp_free(&g);
    CloseLibrary(LayersBase);
    return 0;
}
