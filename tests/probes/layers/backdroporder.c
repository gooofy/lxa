/*
 * Probe (Task S12b): where layers go that are moved in depth when backdrop
 * layers (x, y) are among them, also after MoveLayerInFrontOf() has put a
 * backdrop layer in front of others.
 */
#include <exec/types.h>
#include <graphics/gfx.h>
#include <graphics/layers.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/layers_protos.h>
#include "../probe.h"

struct GfxBase *GfxBase;
struct Library *LayersBase;

static struct Layer_Info *li;
static struct Layer *l[5];
static const char id[] = "abcxy";

static void show(const char *label, LONG rc)
{
    struct Layer *p;
    WORD i;

    probe_s(label);
    probe_s(rc ? " 1:" : " 0:");
    for (p = li->top_layer; p; p = p->back)
        for (i = 0; i < 5; i++)
            if (l[i] == p) {
                probe_ch(' ');
                probe_ch(id[i]);
            }
    probe_ch('\n');
}

static WORD ix(char c)
{
    WORD i;

    for (i = 0; id[i] != c; i++)
        ;
    return i;
}

/* "ax": a in front of x, "a<": to the front, "a>": to the back */
static void run(const char *s)
{
    char t[3];

    for (; s[0]; s += 2) {
        struct Layer *a = l[ix(s[0])];

        t[0] = s[0], t[1] = s[1], t[2] = 0;
        show(t, s[1] == '<' ? UpfrontLayer(0, a) : s[1] == '>' ? BehindLayer(0, a) :
                MoveLayerInFrontOf(a, l[ix(s[1])]));
    }
}

int main(void)
{
    static const char *seq[] = {
        "a>b>c>x>y>x<y<a<b<",
        "xay>x>x<",
        "xaa>",
        "xab>c>a>",
        "xax<",
        "xay<x>",
        "xaya",
        "xayaa>b>c>x>",
        "ayaxbycy",
        "xcc>b>a>x<",
        "yaxbcxay",
        0
    };
    struct BitMap *bm;
    WORD i, n;

    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    LayersBase = OpenLibrary("layers.library", 39);
    bm = AllocBitMap(64, 64, 1, BMF_CLEAR, 0);
    for (n = 0; seq[n]; n++) {
        li = NewLayerInfo();
        for (i = 4; i >= 0; i--)
            l[i] = CreateUpfrontLayer(li, bm, i * 4, i * 4, i * 4 + 30, i * 4 + 30,
                                      LAYERSIMPLE | (i >= 3 ? LAYERBACKDROP : 0), 0);
        show("start", 1);
        run(seq[n]);
        for (i = 0; i < 5; i++)
            DeleteLayer(0, l[i]);
        DisposeLayerInfo(li);
    }
    FreeBitMap(bm);
    CloseLibrary(LayersBase);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
