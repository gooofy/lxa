/*
 * Probe: amiga.lib LibCreatePool(), LibDeletePool(), LibAllocPooled() and
 * LibFreePooled(), with exec's pools (V39) and with their own, which they use on
 * an older exec: for these exec says for a while that it is V37.
 */
#include "alibprobe.h"

static UWORD version;       /* what exec says while one of the functions runs */

static UWORD other_version(UWORD v)
{
    UWORD old = SysBase->LibNode.lib_Version;

    SysBase->LibNode.lib_Version = v;
    return old;
}

/* (all under Forbid(), see all_from_here()) */
static APTR create(ULONG flags, ULONG puddle, ULONG threshold)
{
    UWORD old = other_version(version);
    APTR pool = LibCreatePool(flags, puddle, threshold);

    other_version(old);
    return pool;
}

static void delete(APTR pool)
{
    UWORD old = other_version(version);

    LibDeletePool(pool);
    other_version(old);
}

static APTR alloc(APTR pool, ULONG size)
{
    UWORD old = other_version(version);
    APTR p = LibAllocPooled(pool, size);

    other_version(old);
    return p;
}

static void release(APTR pool, APTR p, ULONG size)
{
    UWORD old = other_version(version);

    LibFreePooled(pool, p, size);
    other_version(old);
}

static void fill(UBYTE *p, ULONG size, UBYTE with)
{
    while (size--)
        *p++ = with;
}

static BOOL has(UBYTE *p, ULONG size, UBYTE what)
{
    while (size--)
        if (*p++ != what)
            return FALSE;
    return TRUE;
}

static void test(void)
{
    static UBYTE *p[60];
    ULONG used, i, all;
    APTR pool;

    all_from_here();
    pool = create(MEMF_ANY, 1000, 1001);
    P_NULL("threshold above the puddle", pool);
    pool = create(MEMF_ANY, 1024, 1024);
    P_NULL("both the same", pool);
    delete(pool);
    all_back("empty pool");

    all_from_here();
    pool = create(MEMF_ANY, 4096, 1024);
    for (i = 0, all = 0; i < 60; i++) {         /* 4 to 1180 bytes: small and large ones */
        p[i] = alloc(pool, 4 + i * 20 - i % 3);
        if (p[i] && !((ULONG)p[i] & 3))
            all++;
        if (p[i])
            fill(p[i], 4 + i * 20 - i % 3, i + 1);
    }
    P_LONG("blocks at multiples of 4", all);
    for (i = 0, all = 0; i < 60; i++)
        all += has(p[i], 4 + i * 20 - i % 3, i + 1);
    P_LONG("with what was written into them", all);
    used = memory_before - AvailMem(MEMF_ANY);
    for (i = 0; i < 60; i += 2)
        release(pool, p[i], 4 + i * 20 - i % 3);
    for (i = 1, all = 0; i < 60; i += 2)
        all += has(p[i], 4 + i * 20 - i % 3, i + 1);
    P_LONG("after every second one was freed", all);
    for (i = 60; i; i -= 2)                     /* the large ones first, which fit nowhere else */
        p[i - 2] = alloc(pool, 4 + (i - 2) * 20 - (i - 2) % 3);
    P_BOOL("the same again takes no more memory", memory_before - AvailMem(MEMF_ANY) <= used);
    for (i = 0; i < 60; i++)
        release(pool, p[59 - i], 4 + (59 - i) * 20 - (59 - i) % 3);
    P_BOOL("puddles are given back", memory_before - AvailMem(MEMF_ANY) < 4096);
    p[0] = alloc(pool, 1024);
    P_NULL("the pool works still", p[0]);
    delete(pool);
    all_back("with a block in it");

    all_from_here();
    pool = create(MEMF_ANY, 1000, 100);
    for (i = 0, all = 0; i < 60; i++)
        all += alloc(pool, i * 10 + 1) != NULL;
    P_LONG("blocks", all);
    delete(pool);
    all_back("LibDeletePool() with all of them");

    all_from_here();
    pool = create(MEMF_CLEAR, 2000, 500);
    for (i = 0, all = 0; i < 20; i++) {
        p[0] = alloc(pool, 77 + i * 40);
        all += has(p[0], 77 + i * 40, 0);
        fill(p[0], 77 + i * 40, 0xff);
        if (i & 1)
            release(pool, p[0], 77 + i * 40);
    }
    P_LONG("MEMF_CLEAR: cleared", all);
    delete(pool);
    all_back("MEMF_CLEAR");

    all_from_here();
    pool = create(MEMF_CHIP, 2000, 500);
    P_BOOL("MEMF_CHIP, small", TypeOfMem(alloc(pool, 100)) & MEMF_CHIP);
    P_BOOL("MEMF_CHIP, large", TypeOfMem(alloc(pool, 1000)) & MEMF_CHIP);
    P_NULL("1.5 GB", alloc(pool, 0x60000000));
    memory_gone();
    p[0] = alloc(pool, 3000);
    memory_here();
    P_NULL("without memory", p[0]);
    p[0] = alloc(pool, 3000);
    P_NULL("with memory again", p[0]);
    delete(pool);
    all_back("MEMF_CHIP");

    all_from_here();
    memory_gone();
    pool = create(MEMF_ANY, 2000, 500);
    memory_here();
    P_NULL("LibCreatePool() without memory", pool);
    all_back("no memory");
}

int main(void)
{
    P_SECTION("exec's pools");
    version = SysBase->LibNode.lib_Version;
    test();
    P_SECTION("their own");
    version = 37;
    test();
    return 0;
}
