/*
 * Probe (Phase 238): the system memory list of the reference machine
 * (A4000 with 2 MB chip and Zorro III fast RAM) - the regions' attributes,
 * priorities and order, which region MEMF_ANY allocations come from, and
 * whether fast memory exists at all; since Phase 292 also where the regions lie,
 * and the supervisor stack: inside of one region, but not free.  How much is free
 * is not printed.  AmiBlitz3 refuses its online help and
 * intellisense ("The available memory is low") when AvailMem(MEMF_FAST)
 * is 0.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

extern void read_ssp(void);
static ULONG g_ssp;
asm(".globl _read_ssp\n_read_ssp: move.l sp,_g_ssp\n rte\n");

#define MAX_REGIONS 8

static void regions(void)
{
    static struct MemHeader copy[MAX_REGIONS];
    static ULONG at[MAX_REGIONS];
    ULONG lower = (ULONG)SysBase->SysStkLower, upper = (ULONG)SysBase->SysStkUpper;
    struct MemHeader *mh;
    struct MemChunk *mc;
    int n = 0, i, inside = 0, is_free = 0;

    Forbid();
    for (mh = (struct MemHeader *)SysBase->MemList.lh_Head; mh->mh_Node.ln_Succ && n < MAX_REGIONS;
         mh = (struct MemHeader *)mh->mh_Node.ln_Succ) {
        at[n] = (ULONG)mh;
        copy[n++] = *mh;
        if (lower >= (ULONG)mh->mh_Lower && upper <= (ULONG)mh->mh_Upper)
            inside = n;
        for (mc = mh->mh_First; mc; mc = mc->mc_Next)
            if ((ULONG)mc < upper && (ULONG)mc + mc->mc_Bytes > lower)
                is_free++;
    }
    Permit();
    Supervisor((APTR)read_ssp);

    P_SECTION("the regions");
    for (i = 0; i < n; i++) {
        P_STR("region", copy[i].mh_Node.ln_Name);
        P_HEX(" its header", at[i]);
        P_HEX(" attributes", copy[i].mh_Attributes);
        P_HEX(" mh_Lower", (ULONG)copy[i].mh_Lower);
        P_HEX(" mh_Upper", (ULONG)copy[i].mh_Upper);
    }
    P_SECTION("the supervisor stack");
    P_LONG("size", upper - lower);
    P_LONG("in region", inside);
    P_LONG("pieces of it on a free list", is_free);
    P_BOOL("the stack pointer is in it", g_ssp > lower && g_ssp <= upper);
}

int main(void)
{
    struct MemHeader *mh;
    APTR p;
    int n = 0;

    P_SECTION("MemList");
    {
        ULONG chip_attr = 0, first_attr = 0;
        LONG chip_pri = 999, min_fast_pri = 999, first_pri = 0;
        Forbid();
        for (mh = (struct MemHeader *)SysBase->MemList.lh_Head; mh->mh_Node.ln_Succ;
             mh = (struct MemHeader *)mh->mh_Node.ln_Succ, n++) {
            if (n == 0) {
                first_attr = mh->mh_Attributes;
                first_pri = mh->mh_Node.ln_Pri;
            }
            if (mh->mh_Attributes & MEMF_CHIP) {
                chip_attr = mh->mh_Attributes;
                chip_pri = mh->mh_Node.ln_Pri;
            } else if (mh->mh_Node.ln_Pri < min_fast_pri)
                min_fast_pri = mh->mh_Node.ln_Pri;
        }
        Permit();
        P_HEX("first region attributes", first_attr);
        P_LONG("first region pri", first_pri);
        P_HEX("chip region attributes", chip_attr);
        P_LONG("chip region pri", chip_pri);
        P_BOOL("fast regions before chip", min_fast_pri != 999 && min_fast_pri > chip_pri);
    }

    P_SECTION("where allocations come from");
    p = AllocMem(4096, MEMF_ANY);
    P_HEX("TypeOfMem(AllocMem(MEMF_ANY))", TypeOfMem(p));
    FreeMem(p, 4096);
    p = AllocMem(4096, MEMF_PUBLIC);
    P_HEX("TypeOfMem(AllocMem(MEMF_PUBLIC))", TypeOfMem(p));
    FreeMem(p, 4096);
    p = AllocMem(4096, MEMF_CHIP);
    P_HEX("TypeOfMem(AllocMem(MEMF_CHIP))", TypeOfMem(p));
    FreeMem(p, 4096);
    p = AllocMem(4096, MEMF_FAST);
    P_NULL("AllocMem(MEMF_FAST)", p);
    if (p) {
        P_HEX("TypeOfMem(AllocMem(MEMF_FAST))", TypeOfMem(p));
        FreeMem(p, 4096);
    }

    P_SECTION("AvailMem");
    P_BOOL("AvailMem(MEMF_FAST) > 1 MB", AvailMem(MEMF_FAST) > 0x100000);
    P_BOOL("AvailMem(MEMF_CHIP) < 2 MB", AvailMem(MEMF_CHIP) < 0x200000);
    P_BOOL("AvailMem(MEMF_CHIP) > 1 MB", AvailMem(MEMF_CHIP) > 0x100000);
    P_BOOL("AvailMem(MEMF_TOTAL|MEMF_CHIP) == 2 MB", AvailMem(MEMF_TOTAL | MEMF_CHIP) == 0x200000);
    P_HEX("MaxLocMem", SysBase->MaxLocMem);
    P_HEX("MaxExtMem", (ULONG)SysBase->MaxExtMem);
    P_HEX("MEMF_TOTAL", AvailMem(MEMF_TOTAL));
    P_HEX("MEMF_TOTAL|MEMF_CHIP", AvailMem(MEMF_TOTAL | MEMF_CHIP));
    P_HEX("MEMF_TOTAL|MEMF_FAST", AvailMem(MEMF_TOTAL | MEMF_FAST));
    P_HEX("MEMF_TOTAL|MEMF_LOCAL", AvailMem(MEMF_TOTAL | MEMF_LOCAL));
    P_HEX("MEMF_TOTAL|MEMF_24BITDMA", AvailMem(MEMF_TOTAL | MEMF_24BITDMA));
    P_HEX("MEMF_TOTAL|MEMF_KICK", AvailMem(MEMF_TOTAL | MEMF_KICK));
    P_BOOL("MEMF_LARGEST <= MEMF_ANY", AvailMem(MEMF_LARGEST) <= AvailMem(MEMF_ANY));
    P_HEX("TypeOfMem($1000)", TypeOfMem((APTR)0x1000));
    P_HEX("TypeOfMem($8000)", TypeOfMem((APTR)0x8000));
    P_HEX("TypeOfMem($7FFFFF8)", TypeOfMem((APTR)0x07fffff8));
    regions();
    return 0;
}
