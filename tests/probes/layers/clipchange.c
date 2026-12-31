/*
 * Probe (Task S20): the clip region of a layer that is partly covered changes
 * during an update (BeginUpdate(), EndUpdate()): it stays limited to the damage.
 * Not in here, because 3.1 loses ClipRects then: a region where there was none, and
 * none at the end of the update.
 * rdd: original look (prints hashes of a layer with text)
 * rdd: the look is in p[01] 0x[0-9a-f]+
 */
#include "layerprobe.h"

#define W 160
#define H 100

static struct gp_bm g, sb;
static struct Layer_Info *li;
static struct Layer *low, *top;
static struct Region *clip;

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
    lp_layers[1] = NULL;
    top = NULL;
}

static void cover(WORD x0, WORD y0, WORD x1, WORD y1)
{
    top = CreateUpfrontLayer(li, &g.bm, x0, y0, x1, y1, LAYERSMART, NULL);
    SetDrMd(top->rp, JAM2);
    SetAPen(top->rp, 3);
    RectFill(top->rp, 0, 0, x1 - x0, y1 - y0);
    lp_layers[1] = top;
}

static void install(WORD x0, WORD y0, WORD x1, WORD y1)
{
    struct Rectangle r;

    r.MinX = x0;
    r.MinY = y0;
    r.MaxX = x1;
    r.MaxY = y1;
    clip = NewRegion();
    if (x1 >= x0)
        OrRectRegion(clip, &r);
    InstallClipRegion(low, clip);
}

static void draw(void)
{
    struct RastPort *rp = low->rp;

    SetDrMd(rp, JAM2);
    SetAPen(rp, 0);
    SetBPen(rp, 3);
    RectFill(rp, 4, 4, 77, 47);
    SetAPen(rp, 2);
    Move(rp, 20, 34);
    Text(rp, (STRPTR)"Covered text", 12);
    Move(rp, 0, 0);
    Draw(rp, 79, 49);
    WritePixel(rp, 60, 30);
}

static void shot(const char *label)
{
    gp_hash(label, &g);
}

static void uninstall(void)
{
    InstallClipRegion(low, NULL);
    DisposeRegion(clip);
}

static void end(void)
{
    if (top)
        DeleteLayer(0, top);
    lp_layers[1] = NULL;
    lp_dump("  alone", low);
    shot("  alone");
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

static void damage(WORD x0, WORD y0, WORD x1, WORD y1)
{
    struct Rectangle r;

    r.MinX = x0;
    r.MinY = y0;
    r.MaxX = x1;
    r.MaxY = y1;
    OrRectRegion(low->DamageList, &r);
}

static void drop(void)
{
    DeleteLayer(0, top);
    top = NULL;
    lp_layers[1] = NULL;
}

static void run(const char *type, LONG flags)
{
    static const char *names[] = {"out and in again", "another region"};
    WORD i;

    for (i = 0; i < 2; i++) {
        begin(type, names[i]);
        lower(flags);
        cover(60, 30, 139, 89);
        install(40, 15, 65, 45);
        damage(30, 25, 60, 40);
        BeginUpdate(low);
        draw();
        if (i) {
            uninstall();
            install(20, 20, 55, 35);
        } else {
            InstallClipRegion(low, NULL);
            InstallClipRegion(low, clip);
        }
        lp_dump("  in the update", low);
        SetDrMd(low->rp, COMPLEMENT);
        RectFill(low->rp, 0, 0, 79, 49);
        shot("  covered");
        EndUpdate(low, TRUE);
        lp_dump("  after it", low);
        uninstall();
        end();
    }
}

int main(int argc, char **argv)
{
    gp_args(argc, argv);
    LayersBase = OpenLibrary((STRPTR)"layers.library", 39);
    if (!LayersBase || !gp_alloc(&g, W, H, 2) || !gp_alloc(&sb, W, H, 2))
        return 20;
    run("smart", LAYERSMART);
    run("simple", LAYERSIMPLE);
    gp_free(&sb);
    gp_free(&g);
    CloseLibrary(LayersBase);
    return 0;
}
