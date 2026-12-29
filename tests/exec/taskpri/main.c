/*
 * Test: exec/taskpri
 *
 * Prints the priority the program was started with (`priority` of
 * tests/scenarios/interactive/priority.yaml).
 */
#include <exec/tasks.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

int main(void)
{
    Printf((STRPTR)"priority %ld\n", (LONG)FindTask(NULL)->tc_Node.ln_Pri);
    return 0;
}
