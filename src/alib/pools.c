/*
 * pools.c - LibCreatePool(), LibDeletePool(), LibAllocPooled(), LibFreePooled()
 *
 * Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */

#include <exec/alerts.h>
#include <exec/execbase.h>
#include <exec/memory.h>

#include <proto/exec.h>
#include <clib/alib_protos.h>

/* From V39 on these are exec's pools.  Before, a pool is a list of puddles, each
 * of which is a memory header of its own for Allocate(), and a list of the
 * blocks that are too large for them. */
#define HAS_POOLS       (SysBase->LibNode.lib_Version >= 39)
#define ROUNDED(size)   (((size) + MEM_BLOCKMASK) & ~(ULONG)MEM_BLOCKMASK)
#define MOST            0xffffff00      /* a larger size and what we add to it do not fit into 32 bits */

struct pool
{
    struct MinList puddles, blocks;
    ULONG flags, puddle_size, threshold;
};

struct puddle
{
    struct MemHeader header;        /* ln_Name, which a header needs not, stays NULL */
    ULONG size;                     /* of all */
};

struct block
{
    struct MinNode node;
    ULONG size;                     /* of all */
    ULONG pad;                      /* the memory behind it is at a multiple of 8 */
};

APTR LibCreatePool(ULONG flags, ULONG puddle_size, ULONG threshold)
{
    struct pool *pool;

    if (HAS_POOLS)
        return CreatePool(flags, puddle_size, threshold);
    if (threshold > puddle_size || puddle_size > MOST)
        return NULL;
    pool = AllocMem(sizeof(*pool), MEMF_ANY);
    if (!pool)
        return NULL;
    NewList((struct List *)&pool->puddles);
    NewList((struct List *)&pool->blocks);
    pool->flags = flags;
    pool->puddle_size = ROUNDED(puddle_size);
    pool->threshold = threshold;
    return pool;
}

VOID LibDeletePool(APTR header)
{
    struct pool *pool = header;
    struct puddle *puddle;
    struct block *block;

    if (HAS_POOLS)
    {
        DeletePool(header);
        return;
    }
    if (!pool)
        return;
    while ((puddle = (struct puddle *)RemHead((struct List *)&pool->puddles)))
        FreeMem(puddle, puddle->size);
    while ((block = (struct block *)RemHead((struct List *)&pool->blocks)))
        FreeMem(block, block->size);
    FreeMem(pool, sizeof(*pool));
}

static APTR from_puddle(struct puddle *puddle, ULONG size, ULONG flags)
{
    ULONG *memory = Allocate(&puddle->header, size), *p = memory;

    if (memory && (flags & MEMF_CLEAR))
        for (size /= sizeof(*p); size; size--)
            *p++ = 0;
    return memory;
}

APTR LibAllocPooled(APTR header, ULONG size)
{
    struct pool *pool = header;
    struct puddle *puddle;
    struct MemChunk *all;
    APTR memory;
    ULONG whole;

    if (HAS_POOLS)
        return AllocPooled(header, size);
    if (!size || size > MOST)
        return NULL;

    if (size > pool->threshold)
    {
        struct block *block;

        whole = sizeof(*block) + size;
        block = AllocMem(whole, pool->flags);
        if (!block)
            return NULL;
        block->size = whole;
        AddHead((struct List *)&pool->blocks, (struct Node *)&block->node);
        return block + 1;
    }

    size = ROUNDED(size);
    for (puddle = (struct puddle *)pool->puddles.mlh_Head; puddle->header.mh_Node.ln_Succ;
         puddle = (struct puddle *)puddle->header.mh_Node.ln_Succ)
        if (puddle->header.mh_Free >= size && (memory = from_puddle(puddle, size, pool->flags)))
            return memory;

    whole = ROUNDED(sizeof(*puddle)) + pool->puddle_size;
    puddle = AllocMem(whole, pool->flags & ~MEMF_CLEAR);    /* each piece is cleared when it is given out */
    if (!puddle)
        return NULL;
    all = (struct MemChunk *)((UBYTE *)puddle + ROUNDED(sizeof(*puddle)));
    all->mc_Next = NULL;
    all->mc_Bytes = pool->puddle_size;
    puddle->size = whole;
    puddle->header.mh_Node.ln_Type = NT_MEMORY;
    puddle->header.mh_Node.ln_Pri = 0;
    puddle->header.mh_Node.ln_Name = NULL;
    puddle->header.mh_Attributes = pool->flags;
    puddle->header.mh_First = all;
    puddle->header.mh_Lower = all;
    puddle->header.mh_Upper = (UBYTE *)puddle + whole;
    puddle->header.mh_Free = pool->puddle_size;
    AddHead((struct List *)&pool->puddles, &puddle->header.mh_Node);
    return from_puddle(puddle, size, pool->flags);
}

VOID LibFreePooled(APTR header, APTR memory, ULONG size)
{
    struct pool *pool = header;
    struct puddle *puddle;
    struct block *block;

    if (HAS_POOLS)
    {
        FreePooled(header, memory, size);
        return;
    }

    if (size > pool->threshold)
    {
        for (block = (struct block *)pool->blocks.mlh_Head; block->node.mln_Succ;
             block = (struct block *)block->node.mln_Succ)
            if (memory == block + 1)
            {
                Remove((struct Node *)&block->node);
                FreeMem(block, block->size);
                return;
            }
    }
    else
    {
        for (puddle = (struct puddle *)pool->puddles.mlh_Head; puddle->header.mh_Node.ln_Succ;
             puddle = (struct puddle *)puddle->header.mh_Node.ln_Succ)
            if (memory >= puddle->header.mh_Lower && memory < puddle->header.mh_Upper)
            {
                Deallocate(&puddle->header, memory, ROUNDED(size));
                if (puddle->header.mh_Free == pool->puddle_size)
                {
                    Remove(&puddle->header.mh_Node);
                    FreeMem(puddle, puddle->size);
                }
                return;
            }
    }
    Alert(AN_BadFreeAddr);
}
