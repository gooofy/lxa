/*
 * Probe (Phase 292): memory is handed out in blocks of 8 bytes.  AllocAbs() takes
 * every block that the range touches and returns the first one's address; AddMemList()
 * puts the MemHeader at its base, wherever that is, and makes a region of the whole
 * blocks behind it.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static void line(const char *what, const LONG *v, int n)
{
    int i;

    probe_s(what);
    for (i = 0; i < n; i++) {
        probe_s(" ");
        probe_dec(v[i]);
    }
    probe_ch('\n');
}

/* a region of `size` bytes at `offset`; nobody allocates in it, and it goes at once */
static void region(UBYTE *base, ULONG offset, ULONG size)
{
    static const char name[] = "probe";
    struct MemHeader *mh;
    ULONG total;
    LONG v[8];

    Forbid();
    total = AvailMem(MEMF_TOTAL);
    AddMemList(size, MEMF_FAST | MEMF_PUBLIC, -20, base + offset, (STRPTR)name);
    for (mh = (struct MemHeader *)SysBase->MemList.lh_Head; mh->mh_Node.ln_Succ && mh->mh_Node.ln_Name != name;)
        mh = (struct MemHeader *)mh->mh_Node.ln_Succ;
    v[0] = offset;
    v[1] = size;
    v[2] = -1;                          /* none */
    if (mh->mh_Node.ln_Succ) {
        v[2] = (UBYTE *)mh - base;
        v[3] = (UBYTE *)mh->mh_Lower - base;
        v[4] = (UBYTE *)mh->mh_Upper - base;
        v[5] = (UBYTE *)mh->mh_First - base;
        v[6] = mh->mh_Free;
        v[7] = AvailMem(MEMF_TOTAL) - total;
        Remove((struct Node *)mh);
    }
    Permit();
    line("offset, size: header, lower, upper, first, free, total", v, v[2] < 0 ? 3 : 8);
}

/* base[256..2304) is free, what is around it is not */
static void absolute(UBYTE *base, ULONG offset, ULONG size)
{
    struct MemHeader *mh = (struct MemHeader *)SysBase->MemList.lh_Head;
    struct MemChunk *mc;
    ULONG avail, chunk[8][2];
    UBYTE *got;
    LONG v[4], n = 0, i;

    Forbid();
    FreeMem(base + 256, 2048);
    avail = AvailMem(MEMF_ANY);
    got = AllocAbs(size, base + offset);
    v[0] = offset;
    v[1] = size;
    v[2] = got ? got - base : -1;
    v[3] = avail - AvailMem(MEMF_ANY);
    for (mc = mh->mh_First; mc && n < 8; mc = mc->mc_Next)
        if ((UBYTE *)mc >= base && (UBYTE *)mc < base + 4096) {
            chunk[n][0] = (UBYTE *)mc - base;
            chunk[n++][1] = mc->mc_Bytes;
        }
    for (i = 0; i < n; i++)
        AllocAbs(chunk[i][1], base + chunk[i][0]);
    Permit();
    line("offset, size: result, taken", v, 4);
    for (i = 0; i < n; i++)
        line("  left: at, size", (LONG *)chunk[i], 2);
}

int main(void)
{
    static const UWORD regions[][2] = {
        { 0, 4096 }, { 0, 5000 }, { 0, 5003 }, { 8, 4096 }, { 16, 5000 }, { 2048, 4096 },
        { 1, 96 }, { 2, 96 }, { 4, 96 }, { 6, 96 }, { 2, 100 }, { 4, 100 }, { 6, 98 }, { 4, 92 }, { 1, 97 }, { 3, 99 },
        { 5, 1001 }, { 7, 1003 }, { 2, 4096 }, { 4, 4096 }
    };
    static const UWORD ranges[][2] = {
        { 1024, 60 }, { 1028, 60 }, { 1028, 64 }, { 1024, 68 }, { 1025, 1 }, { 1031, 2 }, { 256, 4 }, { 260, 4 },
        { 2300, 4 }, { 2300, 8 }, { 2296, 8 }, { 252, 16 }, { 256, 2048 }, { 256, 2045 }, { 257, 2047 }, { 1024, 0 }
    };
    UBYTE *p = AllocMem(16384, MEMF_ANY), *base = (UBYTE *)(((ULONG)p + 4095) & ~4095);
    ULONG i;

    P_BOOL("in the first region", TypeOfMem(p) == ((struct MemHeader *)SysBase->MemList.lh_Head)->mh_Attributes);
    P_SECTION("AddMemList()");
    for (i = 0; i < sizeof(regions) / sizeof(regions[0]); i++)
        region(base, regions[i][0], regions[i][1]);
    P_SECTION("AllocAbs()");
    for (i = 0; i < sizeof(ranges) / sizeof(ranges[0]); i++)
        absolute(base, ranges[i][0], ranges[i][1]);
    FreeMem(p, 16384);
    return 0;
}
