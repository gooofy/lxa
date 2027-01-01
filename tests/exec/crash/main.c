/*
 * Ends in ways that are no success, each after a line with PASS. CrashTest in exec_gtest.cpp: the
 * verdict of the tests (ExpectPassed() in lxa_test.h) has to refuse them.
 *   interrupt   an interrupt server hits an illegal instruction, which stops the system
 *   process     a process of ours does, and the program itself ends well
 *   gone        the program's task is removed
 *   none        nothing of that
 */
#include <exec/types.h>
#include <exec/interrupts.h>
#include <hardware/intbits.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <string.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

void crash(void);
asm(".globl _crash\n_crash:\n\tillegal\n\tmoveq #0,d0\n\trts\n");

static struct Interrupt server;

static void print(const char *s)
{
    Write(Output(), (APTR)s, strlen(s));
}

int main(int argc, char **argv)
{
    const char *how = argc > 1 ? argv[1] : "none";

    print("PASS: the first step\n");
    if (strcmp(how, "interrupt") == 0) {
        server.is_Node.ln_Type = NT_INTERRUPT;
        server.is_Code = (VOID (*)())crash;
        AddIntServer(INTB_VERTB, &server);
        Delay(50);
        RemIntServer(INTB_VERTB, &server);
    } else if (strcmp(how, "process") == 0) {
        struct TagItem tags[] = { { NP_Entry, (ULONG)crash }, { NP_Name, (ULONG)"crasher" }, { TAG_DONE, 0 } };

        CreateNewProc(tags);
        Delay(20);
    } else if (strcmp(how, "gone") == 0) {
        RemTask(NULL);
    }
    print("PASS: the end\n");
    return 0;
}
