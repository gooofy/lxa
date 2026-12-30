#include "emucalls.h"
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include <dos/dos.h>

#include "../../src/rom/util.h"

void lputc(int level, char c)
{
    (void)level;
    (void)c;
}

void lputs(int level, const char *s)
{
    (void)level;
    (void)s;
}

void lprintf(int level, const char *format, ...)
{
    (void)level;
    (void)format;
}

__stdargs void __assert_func(const char *file_name, int line_number, const char *e)
{
    (void)file_name;
    (void)line_number;
    (void)e;

    for (;;)
    {
    }
}

/* Phase 203: disk libraries report stubs through the same EMU_CALL as the
 * ROM (LXA_UNIMPLEMENTED in util.h), so stub telemetry covers them too. */
ULONG emucall3(ULONG func, ULONG param1, ULONG param2, ULONG param3)
{
    ULONG res;
    asm volatile( "move.l    %1, d0\n\t"
         "move.l    %2, d1\n\t"
         "move.l    %3, d2\n\t"
         "move.l    %4, d3\n\t"
         EMU_CALL_INSTR "\n\t"
         "move.l    d0, %0\n"
        : "=r" (res)
        : "r" (func), "r" (param1), "r" (param2), "r" (param3)
        : "cc", "d0", "d1", "d2", "d3"
        );
    return res;
}

ULONG emucall0(ULONG func)
{
    return emucall3(func, 0, 0, 0);
}

ULONG emucall1(ULONG func, ULONG param1)
{
    return emucall3(func, param1, 0, 0);
}

ULONG emucall2(ULONG func, ULONG param1, ULONG param2)
{
    return emucall3(func, param1, param2, 0);
}

/* Free a library base, as an init routine that fails has to */
void disklib_free_base(struct Library *lib)
{
    struct ExecBase *SysBase = *(struct ExecBase * volatile *)4;

    FreeMem((UBYTE *)lib - lib->lib_NegSize, lib->lib_NegSize + lib->lib_PosSize);
}

/* The Expunge vector's work (devices, too): while the library is open, note that the last
 * Close has to expunge it (LIBF_DELEXP) and return FALSE.  Otherwise take
 * it off the library list and return TRUE: the caller frees what it holds,
 * then the base with disklib_free_base(), and returns its segment list,
 * which exec unloads.  Called under Forbid() like every Expunge vector. */
BOOL disklib_begin_expunge(struct Library *lib)
{
    struct ExecBase *SysBase = *(struct ExecBase * volatile *)4;

    if (lib->lib_OpenCnt)
    {
        lib->lib_Flags |= LIBF_DELEXP;
        return FALSE;
    }
    Remove(&lib->lib_Node);
    return TRUE;
}

/* PRIVATE_FUNCTION_ERROR(), as in the ROM's util.c */
void lxa_private_function(const char *lib, const char *func)
{
    LPRINTF(LOG_ERROR, "%s: %s() error: private function called.\n", lib, func);
    LXA_UNIMPLEMENTED(lib, func, "stub: private/reserved library slot called");
}
