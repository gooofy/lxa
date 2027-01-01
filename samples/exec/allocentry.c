/*
 * AllocEntry: several pieces of memory with one call, and with another one back.
 *
 * Returns 10 if a piece is not what was asked for, or if FreeEntry() leaves something.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <exec/memory.h>

#include <clib/exec_protos.h>

#include "../check.h"

#define PIECES 4

/* struct MemList with room for more than one entry */
static struct
{
    struct Node node;
    UWORD count;
    struct MemEntry piece[PIECES];
} g_wish =
{
    .piece =
    {
        { { MEMF_CHIP }, 4096 },
        { { MEMF_CLEAR }, 600 },
        { { MEMF_CHIP | MEMF_CLEAR }, 10 },
        { { MEMF_PUBLIC | MEMF_CLEAR }, 2500 },
    }
};

/* Memory that is free should not happen to be zero. */
static void make_dirty(ULONG kind, ULONG size)
{
    APTR memory = AllocMem(size, kind & ~MEMF_CLEAR);

    if (memory)
    {
        memset(memory, 0xa5, size);
        FreeMem(memory, size);
    }
}

static BOOL is_zero(const UBYTE *memory, ULONG size)
{
    while (size && !*memory)
        memory++, size--;
    return !size;
}

static void check_piece(const struct MemEntry *wanted, const struct MemEntry *got)
{
    ULONG kind = wanted->me_Reqs & (MEMF_PUBLIC | MEMF_CHIP);
    ULONG size = wanted->me_Length;

    check("piece of", got->me_Length, size);
    check("  of the kind", TypeOfMem(got->me_Addr) & kind, kind);
    if (wanted->me_Reqs & MEMF_CLEAR)
        check_true("  all zero", is_zero(got->me_Addr, size));
    memset(got->me_Addr, 0xff, size);
}

static void allocate(int pieces)
{
    struct MemList *got;
    LONG before, between, after;
    int i;

    printf("-- %d\n", pieces);
    g_wish.count = pieces;
    for (i = 0; i < pieces; i++)
        make_dirty(g_wish.piece[i].me_Reqs, g_wish.piece[i].me_Length);
    got = AllocEntry((struct MemList *)&g_wish);
    if ((ULONG)got & 0x80000000)
    {
        printf("no memory of the kind %lx\n", (unsigned long)got & 0x7fffffff);
        g_rc = 20;
        return;
    }
    check("entries", got->ml_NumEntries, pieces);
    for (i = 0; i < pieces; i++)
        check_piece(&g_wish.piece[i], &got->ml_ME[i]);
    FreeEntry(got);

    Forbid();                   /* nobody else may allocate something now */
    before = AvailMem(MEMF_ANY);
    got = AllocEntry((struct MemList *)&g_wish);
    between = AvailMem(MEMF_ANY);
    if (!((ULONG)got & 0x80000000))
        FreeEntry(got);
    after = AvailMem(MEMF_ANY);
    Permit();
    check_true("AllocEntry takes memory", between < before);
    check("FreeEntry leaves", before - after, 0);
}

int main(void)
{
    allocate(PIECES);
    allocate(1);
    return g_rc;
}
