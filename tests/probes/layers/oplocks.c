/*
 * Probe (Phase 281): which layers.library calls of one task wait while
 * another task holds a layer (LockLayer(), BeginUpdate()) or the Layer_Info.
 * Three layers: 0 is held, 1 overlaps it, 2 does not.
 */
#include <dos/dostags.h>
#include "layerprobe.h"

static struct gp_bm g;
static struct Layer_Info *li;
static volatile BOOL done;
static volatile int op;

static const char *names[] = {
    "MoveLayer overlapping", "MoveLayer elsewhere", "SizeLayer overlapping", "SizeLayer elsewhere",
    "MoveSizeLayer elsewhere", "UpfrontLayer overlapping", "BehindLayer elsewhere",
    "MoveLayerInFrontOf elsewhere", "CreateUpfrontLayer + DeleteLayer elsewhere",
    "InstallClipRegion elsewhere", "ScrollLayer elsewhere", "BeginUpdate + EndUpdate elsewhere",
    "LockLayer elsewhere", "LockLayerInfo", "LockLayers", "WhichLayer", "InstallLayerHook elsewhere",
    "RectFill elsewhere",
};

static void worker(void)
{
    struct Layer *l = lp_layers[1], *e = lp_layers[2], *n;
    struct RastPort rp;

    switch (op) {
        case 0: MoveLayer(0, l, 2, 2); break;
        case 1: MoveLayer(0, e, 2, 2); break;
        case 2: SizeLayer(0, l, 2, 2); break;
        case 3: SizeLayer(0, e, 2, 2); break;
        case 4: MoveSizeLayer(e, 1, 1, 1, 1); break;
        case 5: UpfrontLayer(0, l); break;
        case 6: BehindLayer(0, e); break;
        case 7: MoveLayerInFrontOf(e, l); break;
        case 8:
            n = CreateUpfrontLayer(li, &g.bm, 100, 60, 120, 80, LAYERSIMPLE, NULL);
            if (n)
                DeleteLayer(0, n);
            break;
        case 9: InstallClipRegion(e, NULL); break;
        case 10: ScrollLayer(0, e, 1, 1); break;
        case 11: BeginUpdate(e); EndUpdate(e, TRUE); break;
        case 12: LockLayer(0, e); UnlockLayer(e); break;
        case 13: LockLayerInfo(li); UnlockLayerInfo(li); break;
        case 14: LockLayers(li); UnlockLayers(li); break;
        case 15: WhichLayer(li, 5, 5); break;
        case 16: InstallLayerHook(e, LAYERS_BACKFILL); break;
        case 17: rp = *e->rp; RectFill(&rp, 0, 0, 5, 5); break;
    }
    Forbid();
    done = TRUE;
}

static BOOL wait_done(void)
{
    int i;

    for (i = 0; i < 50 && !done; i++)
        Delay(1);
    return done;
}

static BOOL all(const char *section, int how)
{
    P_SECTION(section);
    for (op = 0; op < (int)(sizeof(names) / sizeof(names[0])); op++) {
        BOOL in_time;

        lp_layers[0] = CreateUpfrontLayer(li, &g.bm, 0, 0, 49, 49, LAYERSIMPLE, NULL);
        lp_layers[1] = CreateUpfrontLayer(li, &g.bm, 30, 30, 69, 69, LAYERSIMPLE, NULL);
        lp_layers[2] = CreateUpfrontLayer(li, &g.bm, 90, 10, 119, 39, LAYERSIMPLE, NULL);
        if (how == 0)
            LockLayer(0, lp_layers[0]);
        else if (how == 1)
            BeginUpdate(lp_layers[0]);
        else
            LockLayerInfo(li);
        done = FALSE;
        CreateNewProcTags(NP_Entry, (ULONG)worker, NP_StackSize, 16384, TAG_END);
        Delay(6);
        in_time = done;
        if (how == 0)
            UnlockLayer(lp_layers[0]);
        else if (how == 1)
            EndUpdate(lp_layers[0], TRUE);
        else
            UnlockLayerInfo(li);
        probe_s(names[op]);
        probe_s(in_time ? ": at once\n" : wait_done() ? ": waits\n" : ": never returns\n");
        if (!done)
            return FALSE;
        Delay(1);
        DeleteLayer(0, lp_layers[2]);
        DeleteLayer(0, lp_layers[1]);
        DeleteLayer(0, lp_layers[0]);
    }
    return TRUE;
}

int main(void)
{
    LayersBase = OpenLibrary((STRPTR)"layers.library", 39);
    if (!LayersBase || !gp_alloc(&g, 160, 100, 1) || !(li = NewLayerInfo()))
        return 20;
    if (!all("LockLayer", 0) || !all("BeginUpdate", 1) || !all("LockLayerInfo", 2))
        return 20;
    DisposeLayerInfo(li);
    gp_free(&g);
    CloseLibrary(LayersBase);
    return 0;
}
