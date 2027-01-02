/*
 * Runs a program without fast memory (rdd scenarios with `fast: false`,
 * Phase 282):  NoFastMem <program> [<arguments>]
 *
 * Programs that are not 32 bit clean (AmigaBASIC keeps pointers in 24 bits)
 * need Workbench 3.1's System/NoFastMem, a process that holds all fast memory.
 * The reference runs that one.  lxa starts one program only, so this one takes
 * the memory and then runs the program in its own process.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

static char program[256];

int main(void)
{
    struct Task *me = FindTask(NULL);
    struct Chunk { struct Chunk *next; ULONG size; } *held = NULL, *m;
    ULONG size;
    char *args = (char *)GetArgStr(), *end;
    int n = 0;
    BPTR seg, dir, old, oldcur;
    LONG rc = RETURN_FAIL;

    while (*args == ' ')
        args++;
    if (*args == '"')
    {
        for (args++; *args && *args != '"' && n < (int)sizeof(program) - 1; args++)
            program[n++] = *args;
        if (*args == '"')
            args++;
    }
    else
        while (*args > ' ' && n < (int)sizeof(program) - 1)
            program[n++] = *args++;
    while (*args == ' ')
        args++;
    if (!n)
    {
        PutStr((STRPTR)"usage: NoFastMem <program> [<arguments>]\n");
        return RETURN_WARN;
    }
    for (end = args; *end; end++)
        ;

    while ((size = AvailMem(MEMF_FAST | MEMF_LARGEST)) >= sizeof(*m) && (m = AllocMem(size, MEMF_FAST)))
    {
        m->next = held;
        m->size = size;
        held = m;
    }

    seg = LoadSeg((STRPTR)program);
    if (seg)
    {
        /* as if it had been started itself: its drawer is the current one, too,
         * where AmigaBASIC looks for a name without a drawer */
        SetProgramName((STRPTR)program);
        *PathPart((STRPTR)program) = 0;
        dir = Lock((STRPTR)program, SHARED_LOCK);
        old = SetProgramDir(dir);
        oldcur = CurrentDir(dir);
        rc = RunCommand(seg, (char *)me->tc_SPUpper - (char *)me->tc_SPLower, (STRPTR)args, end - args);
        CurrentDir(oldcur);
        SetProgramDir(old);
        UnLock(dir);
        UnLoadSeg(seg);
    }
    else
        PrintFault(IoErr(), (STRPTR)program);

    while ((m = held))
    {
        held = m->next;
        FreeMem(m, m->size);
    }
    return rc;
}
