/*
 * Probe (Task S1): where ExecBase is: in fast memory, its vectors in front of
 * it and the supervisor stack behind it, all of it in use (SysInfo names the
 * kind of memory and the address of every library).
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

int main(void)
{
    ULONG base = (ULONG)SysBase;

    P_HEX("SysBase", base);
    P_HEX("the longword at 4", *(ULONG *)4);
    P_HEX("TypeOfMem(SysBase)", TypeOfMem(SysBase));
    P_HEX("TypeOfMem(its vectors)", TypeOfMem((APTR)(base - SysBase->LibNode.lib_NegSize)));
    P_LONG("lib_NegSize", SysBase->LibNode.lib_NegSize);
    P_LONG("lib_PosSize", SysBase->LibNode.lib_PosSize);
    P_BOOL("the supervisor stack begins behind it", (ULONG)SysBase->SysStkLower == base + SysBase->LibNode.lib_PosSize);
    P_NULL("AllocAbs(SysBase)", AllocAbs(8, SysBase));
    P_NULL("AllocAbs(its first vector)", AllocAbs(8, (APTR)(base - 8)));
    P_NULL("AllocAbs(its last vector)", AllocAbs(8, (APTR)(base - SysBase->LibNode.lib_NegSize)));
    return 0;
}
