/*
 * update_rearrange - the task that updates a layer changes the arrangement
 * between BeginUpdate() and EndUpdate().
 *
 * AmigaOS 3.1 then draws in all of the layer from there on, as checked here,
 * but hangs when the layers are deleted (no reference output is possible);
 * lxa has to survive it.
 */
#include <exec/types.h>
#include <graphics/clip.h>
#include <graphics/gfx.h>
#include <graphics/layers.h>
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/layers_protos.h>
#include <inline/dos.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include <inline/layers.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
extern struct GfxBase *GfxBase;
extern struct Library *LayersBase;

static int errors;

static void check(BOOL ok, const char *what)
{
    Printf((STRPTR)"%s: %s\n", (ULONG)(ok ? "OK" : "FAIL"), (ULONG)what);
    if (!ok)
        errors++;
}

/* pixels through which drawing reaches the layer */
static LONG area(struct Layer *l)
{
    struct ClipRect *cr;
    LONG n = 0;

    for (cr = l->ClipRect; cr; cr = cr->Next)
        if (!cr->obscured)
            n += (LONG)(cr->bounds.MaxX - cr->bounds.MinX + 1) * (cr->bounds.MaxY - cr->bounds.MinY + 1);
    return n;
}

int main(void)
{
    struct Layer_Info *li;
    struct BitMap *bm;
    struct Layer *l, *cover;
    int i;

    li = NewLayerInfo();
    bm = AllocBitMap(200, 100, 1, BMF_CLEAR, NULL);
    if (!li || !bm)
        return 20;

    for (i = 0; i < 2; i++) {
        l = CreateUpfrontLayer(li, bm, 0, 0, 99, 49, LAYERSIMPLE, NULL);
        cover = CreateUpfrontLayer(li, bm, 0, 0, 9, 9, LAYERSIMPLE, NULL);
        DeleteLayer(0, cover);
        BeginUpdate(l);
        check(area(l) == 100, "an update draws in the damage");
        if (i == 0)
            cover = CreateUpfrontLayer(li, bm, 90, 0, 109, 49, LAYERSIMPLE, NULL);
        else
            MoveLayer(0, l, 100, 0);
        check(area(l) == (i == 0 ? 90 * 50 : 100 * 50), "after the change it draws in all of the layer");
        EndUpdate(l, TRUE);
        check(area(l) == (i == 0 ? 90 * 50 : 100 * 50), "and so it does after the update");
        check(!(l->Flags & LAYERUPDATING) && l->Lock.ss_NestCount == 0, "which has ended");
        if (i == 0)
            DeleteLayer(0, cover);
        DeleteLayer(0, l);
    }
    check(li->top_layer == NULL && li->Lock.ss_NestCount == 0, "no layer and no lock left");

    FreeBitMap(bm);
    DisposeLayerInfo(li);
    Printf((STRPTR)(errors ? "FAILED\n" : "PASS\n"));
    return errors ? 20 : 0;
}
