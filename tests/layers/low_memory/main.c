/*
 * low_memory - layers are made, moved, sized, clipped and deleted with little or
 * no memory left; afterwards all of it is back.  Any of these may fail then,
 * nothing may be lost.  (AmigaOS 3.1 hangs in this test.)
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/clip.h>
#include <graphics/gfx.h>
#include <graphics/layers.h>
#include <graphics/regions.h>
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

#define RUNS   80
#define LAYERS 4
#define HOGS   4000

/* lxa's supervisor stack is in memory that is free for everybody (Phase 292):
 * taken here before the rest, so that nobody else gets it */
#define STACK_TOP  0x08000000
#define STACK_SIZE 8192

static ULONG seed;
static APTR hogs[HOGS];
static LONG sizes[HOGS], used;
static LONG failed;

static LONG rnd(LONG n)
{
    seed = seed * 1103515245UL + 12345;
    return ((seed >> 16) & 0x7fff) % n;
}

/* takes all memory but this much */
static void hog(LONG leave)
{
    APTR keep = leave ? AllocMem(leave, MEMF_ANY) : NULL;
    LONG size;

    used = 0;
    for (size = 1 << 20; size >= 8; size >>= 1)
        while (used < HOGS && (hogs[used] = AllocMem(size, MEMF_ANY)))
            sizes[used++] = size;
    if (keep)
        FreeMem(keep, leave);
}

static void unhog(void)
{
    while (used) {
        used--;
        FreeMem(hogs[used], sizes[used]);
    }
}

static struct Layer *make(struct Layer_Info *li, struct BitMap *bm)
{
    LONG x = rnd(90), y = rnd(50), x1 = x + 20 + rnd(45), y1 = y + 15 + rnd(30);

    return CreateUpfrontLayer(li, bm, x, y, x1, y1, rnd(3) ? LAYERSMART : LAYERSIMPLE, NULL);
}

static void run(struct BitMap *bm)
{
    struct Layer_Info *li = NewLayerInfo();
    struct Layer *l[LAYERS], *extra;
    struct Region *reg[LAYERS];
    LONG i, k;

    for (i = 0; i < LAYERS; i++) {
        struct Rectangle r;

        l[i] = make(li, bm);
        reg[i] = NULL;
        if (rnd(2)) {
            r.MinX = rnd(10);
            r.MinY = rnd(8);
            r.MaxX = 12 + rnd(20);
            r.MaxY = 9 + rnd(20);
            reg[i] = NewRegion();
            OrRectRegion(reg[i], &r);
            InstallClipRegion(l[i], reg[i]);
        }
    }
    hog(rnd(6) * 100);
    for (k = 0; k < 6; k++) {
        i = rnd(LAYERS);
        if (!l[i])
            continue;
        switch (rnd(7)) {
        case 0: MoveLayer(0, l[i], rnd(5) - 2, rnd(5) - 2); break;
        case 1: SizeLayer(0, l[i], rnd(5) - 2, rnd(5) - 2); break;
        case 2: UpfrontLayer(0, l[i]); break;
        case 3: BehindLayer(0, l[i]); break;
        case 4: InstallClipRegion(l[i], l[i]->ClipRegion ? NULL : reg[i]); break;
        case 5: if (DeleteLayer(0, l[i])) l[i] = NULL; break;
        case 6:
            if ((extra = make(li, bm)))
                DeleteLayer(0, extra);
            else
                failed++;
            break;
        }
    }
    unhog();
    for (i = 0; i < LAYERS; i++) {
        if (l[i]) {
            InstallClipRegion(l[i], NULL);
            DeleteLayer(0, l[i]);
        }
        if (reg[i])
            DisposeRegion(reg[i]);
    }
    DisposeLayerInfo(li);
}

int main(void)
{
    struct BitMap *bm = AllocBitMap(160, 100, 2, BMF_CLEAR, NULL);
    ULONG before = 0, after;
    LONG i, lost = 0;

    APTR stack = AllocAbs(STACK_SIZE, (APTR)(STACK_TOP - STACK_SIZE));

    if (!bm || !stack)
        return 20;
    /* the first runs also expunge what nobody uses, and fill caches */
    for (i = -4; i < RUNS; i++) {
        seed = 1004 + i;
        before = AvailMem(MEMF_ANY);
        run(bm);
        after = AvailMem(MEMF_ANY);
        if (i >= 0 && after != before) {
            Printf((STRPTR)"FAIL: run %ld lost %ld bytes\n", i, before - after);
            lost++;
        }
    }
    WaitBlit();
    FreeBitMap(bm);
    FreeMem(stack, STACK_SIZE);
    Printf((STRPTR)"%s: a layer could not be made in some runs\n", (ULONG)(failed ? "OK" : "FAIL"));
    Printf((STRPTR)"%s: no memory lost\n", (ULONG)(lost ? "FAIL" : "OK"));
    if (lost || !failed)
        return 20;
    Printf((STRPTR)"Done.\n");
    return 0;
}
