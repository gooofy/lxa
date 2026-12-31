/*
 * Probe (Phase 281): what a program draws between BeginUpdate() and
 * EndUpdate() into a layer that is partly covered.  The covered part of the
 * damage of a smart refresh or super bitmap layer has a backing store like the
 * rest of it.  Printed: the layer's parts inside the update, pixels read
 * there, and hashes of the screen while the layer is covered and after it is
 * uncovered.  3.1 hangs when the arrangement changes in the middle of an
 * update of such a layer: not in here.  An argument selects sections whose pictures are dumped.
 * rdd: original look (prints hashes of a layer with text)
 * rdd: the look is in p[01] 0x[0-9a-f]+
 */
#include "layerprobe.h"

#define W 160
#define H 100
#define SW 160
#define SH 100

static struct gp_bm g, sb;
static struct Layer_Info *li;
static struct Layer *low, *top, *top2;

static void screen(const char *label)
{
    gp_hash(label, &g);
}

static void lower(LONG flags)
{
    struct RastPort *rp;
    WORD i;

    gp_clear(&g);
    gp_clear(&sb);
    li = NewLayerInfo();
    low = CreateUpfrontLayer(li, &g.bm, 10, 10, 89, 59, flags, (flags & LAYERSUPER) ? &sb.bm : NULL);
    rp = low->rp;
    SetDrMd(rp, JAM2);
    SetAPen(rp, 1);
    RectFill(rp, 0, 0, 79, 49);
    SetAPen(rp, 2);
    for (i = 0; i < 80; i += 10) {
        Move(rp, i, 0);
        Draw(rp, i, 49);
    }
    lp_layers[0] = low;
    lp_layers[1] = lp_layers[2] = NULL;
    top = top2 = NULL;
}

static struct Layer *cover(WORD n, WORD x0, WORD y0, WORD x1, WORD y1)
{
    struct Layer *l = CreateUpfrontLayer(li, &g.bm, x0, y0, x1, y1, LAYERSMART, NULL);

    SetAPen(l->rp, 3);
    SetDrMd(l->rp, JAM2);
    RectFill(l->rp, 0, 0, x1 - x0, y1 - y0);
    lp_layers[n] = l;
    return l;
}

static void damage(WORD x0, WORD y0, WORD x1, WORD y1)
{
    struct Rectangle r;

    r.MinX = x0;
    r.MinY = y0;
    r.MaxX = x1;
    r.MaxY = y1;
    OrRectRegion(low->DamageList, &r);
}

static void pixel(const char *label, WORD x, WORD y)
{
    probe_s("  "); probe_s(label); probe_s(": ");
    probe_dec((LONG)ReadPixel(low->rp, x, y));
    probe_ch('\n');
}

static void pixels(BOOL sized)
{
    pixel("damaged, visible", sized ? 21 : 32, sized ? 55 : 12);
    pixel("damaged, covered", 62, sized ? 55 : 37);    /* below the text */
    pixel("not damaged, visible", 2, 2);
    pixel("not damaged, covered", 78, 48);
}

static void draw(UBYTE pen)
{
    struct RastPort *rp = low->rp;

    SetDrMd(rp, JAM2);
    SetAPen(rp, pen);
    SetBPen(rp, 0);
    RectFill(rp, 4, 4, 200, 200);
    SetAPen(rp, (UBYTE)(pen ^ 3));
    Move(rp, 0, 0);
    Draw(rp, 120, 75);
    Move(rp, 20, 34);
    Text(rp, (STRPTR)"Covered text", 12);
    WritePixel(rp, 60, 30);
}

/* the cover goes, one way or the other; then everything does */
static void uncover(WORD how)
{
    if (top2)
        DeleteLayer(0, top2);
    if (top) {
        if (how == 1)
            MoveLayer(0, top, 20, 10);
        else if (how == 2)
            BehindLayer(0, top);
        else
            DeleteLayer(0, top);
        if (how) {
            screen("  uncovered");
            DeleteLayer(0, top);
        }
    }
    lp_layers[1] = lp_layers[2] = NULL;
    screen("  alone");
    DeleteLayer(0, low);
    DisposeLayerInfo(li);
}

static void begin(const char *type, const char *what)
{
    static char name[80];
    char *d = name;

    while (*type)
        *d++ = *type++;
    *d++ = ',';
    *d++ = ' ';
    while (*what)
        *d++ = *what++;
    *d = 0;
    gp_section(name);
}

static void run(const char *type, LONG flags)
{
    struct Region *clip;
    struct Rectangle r;
    WORD how;

    /* the layer grows below its cover */
    for (how = 0; how < 3; how++) {
        begin(type, how == 0 ? "sized, cover deleted" : how == 1 ? "sized, cover moved" : "sized, cover to the back");
        lower(flags);
        top = cover(1, 60, 30, 139, 89);
        SizeLayer(0, low, 25, 20);
        lp_dump("  before", low);
        BeginUpdate(low);
        lp_dump("  update", low);
        pixels(TRUE);
        draw(2);
        pixels(TRUE);
        EndUpdate(low, TRUE);
        screen("  covered");
        uncover(how);
    }

    begin(type, "nothing drawn");
    lower(flags);
    top = cover(1, 60, 30, 139, 89);
    damage(30, 10, 70, 40);
    BeginUpdate(low);
    EndUpdate(low, FALSE);
    screen("  covered");
    uncover(0);

    begin(type, "two updates of one damage, two covers");
    lower(flags);
    top = cover(1, 60, 30, 139, 89);
    top2 = cover(2, 20, 40, 75, 95);
    damage(30, 10, 70, 40);
    BeginUpdate(low);
    lp_dump("  update", low);
    draw(2);
    EndUpdate(low, FALSE);
    screen("  covered");
    BeginUpdate(low);
    pixels(FALSE);
    SetDrMd(low->rp, COMPLEMENT);
    RectFill(low->rp, 25, 25, 65, 60);
    EndUpdate(low, TRUE);
    BeginUpdate(low);
    draw(0);
    EndUpdate(low, TRUE);
    screen("  covered");
    uncover(0);

    begin(type, "drawn before and after");
    lower(flags);
    top = cover(1, 60, 30, 139, 89);
    damage(30, 10, 60, 30);
    draw(0);
    BeginUpdate(low);
    SetAPen(low->rp, 2);
    RectFill(low->rp, 20, 20, 79, 45);
    EndUpdate(low, TRUE);
    SetDrMd(low->rp, COMPLEMENT);
    RectFill(low->rp, 40, 25, 75, 40);
    screen("  covered");
    uncover(0);

    begin(type, "all of the damage covered");
    lower(flags);
    top = cover(1, 60, 30, 139, 89);
    damage(55, 25, 70, 40);
    BeginUpdate(low);
    lp_dump("  update", low);
    draw(2);
    EndUpdate(low, TRUE);
    screen("  covered");
    uncover(0);

    begin(type, "a clip region");
    lower(flags);
    top = cover(1, 60, 30, 139, 89);
    clip = NewRegion();
    r.MinX = 40;
    r.MinY = 15;
    r.MaxX = 65;
    r.MaxY = 45;
    OrRectRegion(clip, &r);
    damage(30, 10, 70, 40);
    InstallClipRegion(low, clip);
    BeginUpdate(low);
    lp_dump("  update", low);
    draw(2);
    EndUpdate(low, TRUE);
    InstallClipRegion(low, NULL);
    DisposeRegion(clip);
    screen("  covered");
    uncover(0);

    if (flags & LAYERSUPER)     /* from here on 3.1 copies from the SuperBitMap itself */
        return;

    begin(type, "scrolled in the update");
    lower(flags);
    top = cover(1, 60, 30, 139, 89);
    damage(30, 10, 70, 40);
    BeginUpdate(low);
    SetBPen(low->rp, 3);
    ScrollRaster(low->rp, 5, 4, 20, 5, 75, 44);
    EndUpdate(low, TRUE);
    screen("  covered");
    uncover(0);

    begin(type, "copied in the update");
    lower(flags);
    top = cover(1, 60, 30, 139, 89);
    damage(30, 10, 70, 40);
    BeginUpdate(low);
    ClipBlit(low->rp, 0, 0, low->rp, 35, 15, 30, 25, 0xc0);
    ClipBlit(low->rp, 52, 22, low->rp, 33, 12, 15, 8, 0x30);
    EndUpdate(low, TRUE);
    screen("  covered");
    uncover(0);
}

int main(int argc, char **argv)
{
    gp_args(argc, argv);
    LayersBase = OpenLibrary((STRPTR)"layers.library", 39);
    if (!LayersBase || !gp_alloc(&g, W, H, 2) || !gp_alloc(&sb, SW, SH, 2))
        return 20;
    run("smart", LAYERSMART);
    run("simple", LAYERSIMPLE);
    run("super", LAYERSUPER | LAYERSMART);
    gp_free(&sb);
    gp_free(&g);
    CloseLibrary(LayersBase);
    return 0;
}
