/*
 * Probe (Task V1): Info() of a disk in bytes.  Programs multiply the free blocks by the
 * bytes of a block, in 32 bits, before they save (BeckerText II): a disk of today is
 * larger than that.  (The size of the whole disk is no such number on the reference.)
 */
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include "probe.h"

static struct InfoData id __attribute__((aligned(4)));

static BOOL fits(ULONG blocks)
{
    return blocks <= 0x7fffffffUL / (ULONG)id.id_BytesPerBlock;
}

int main(void)
{
    BPTR lock;

    lock = Lock((STRPTR)"SYS:", SHARED_LOCK);
    if (!lock || !Info(lock, &id))
        return 20;
    P_LONG("bytes in a block", id.id_BytesPerBlock);
    P_BOOL("the free bytes are a positive LONG", fits(id.id_NumBlocks - id.id_NumBlocksUsed));
    P_BOOL("no more is used than there is", (ULONG)id.id_NumBlocksUsed <= (ULONG)id.id_NumBlocks);
    P_BOOL("some is free", id.id_NumBlocksUsed < id.id_NumBlocks);
    UnLock(lock);
    return 0;
}
