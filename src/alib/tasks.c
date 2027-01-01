/*
 * tasks.c - CreateTask(), DeleteTask()
 *
 * Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */

#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/tasks.h>

#include <proto/exec.h>
#include <clib/alib_protos.h>

/* One MemList with the task and its stack: RemTask() gives both back. */
struct two_blocks
{
    struct MemList list;        /* has room for one entry */
    struct MemEntry second;
};

struct Task *CreateTask(CONST_STRPTR name, LONG pri, APTR entry, ULONG stack_size)
{
    struct two_blocks wanted = {{{0}}};
    struct MemList *blocks;
    struct Task *task;

    stack_size = (stack_size + 3) & ~3UL;
    wanted.list.ml_NumEntries = 2;
    wanted.list.ml_ME[0].me_Reqs = MEMF_PUBLIC | MEMF_CLEAR;
    wanted.list.ml_ME[0].me_Length = sizeof(*task);
    wanted.second.me_Reqs = MEMF_CLEAR;
    wanted.second.me_Length = stack_size;

    blocks = AllocEntry(&wanted.list);
    if (!blocks || ((ULONG)blocks & 0x80000000))    /* then the rest says what was not there */
        return NULL;

    task = blocks->ml_ME[0].me_Addr;
    task->tc_Node.ln_Type = NT_TASK;
    task->tc_Node.ln_Name = (char *)name;
    task->tc_Node.ln_Pri = pri;
    task->tc_SPLower = blocks->ml_ME[1].me_Addr;
    task->tc_SPUpper = (UBYTE *)task->tc_SPLower + stack_size;
    task->tc_SPReg = task->tc_SPUpper;
    NewList(&task->tc_MemEntry);
    AddHead(&task->tc_MemEntry, &blocks->ml_Node);

    /* before V37 AddTask() could not fail and returned nothing */
    if (!AddTask(task, entry, NULL) && SysBase->LibNode.lib_Version >= 37)
    {
        FreeEntry(blocks);
        return NULL;
    }
    return task;
}

VOID DeleteTask(struct Task *task)
{
    RemTask(task);
}
