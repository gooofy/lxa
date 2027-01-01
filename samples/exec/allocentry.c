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

#define PIECES 6

/* struct MemList with room for more than one entry */
static struct
{
    struct Node node;
    UWORD count;
    struct MemEntry piece[PIECES];
} g_wish =
{
    .count = PIECES,
    .piece =
    {
        { { MEMF_PUBLIC }, 7000 },
        { { MEMF_CHIP | MEMF_PUBLIC }, 48 },
        { { MEMF_CLEAR | MEMF_REVERSE }, 300 },
        { { MEMF_CHIP }, 8 },
        { { MEMF_PUBLIC | MEMF_CLEAR }, 1500 },
        { { MEMF_CHIP | MEMF_CLEAR }, 2222 },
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

int main(void)
{
    struct MemList *got;
    LONG taken, given, wanted = 0;
    int i;

    for (i = 0; i < PIECES; i++)
    {
        make_dirty(g_wish.piece[i].me_Reqs, g_wish.piece[i].me_Length);
        wanted += g_wish.piece[i].me_Length;
    }

    Forbid();                   /* nobody else may allocate something now */
    taken = AvailMem(MEMF_ANY);
    got = AllocEntry((struct MemList *)&g_wish);
    taken -= AvailMem(MEMF_ANY);
    Permit();
    if ((ULONG)got & 0x80000000)
    {
        printf("no memory of the kind %lx\n", (unsigned long)got & 0x7fffffff);
        return 20;
    }
    check("entries", got->ml_NumEntries, PIECES);
    for (i = 0; i < PIECES; i++)
        check_piece(&g_wish.piece[i], &got->ml_ME[i]);
    check_true("less memory is free", taken >= wanted);

    Forbid();
    given = -AvailMem(MEMF_ANY);
    FreeEntry(got);
    given += AvailMem(MEMF_ANY);
    Permit();
    check("bytes that FreeEntry leaves", taken - given, 0);
    return g_rc;
}
