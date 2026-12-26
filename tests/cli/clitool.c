/*
 * What tests/cli/test_cli.py runs in lxa: one small deed per run, named by
 * the first argument.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <stdlib.h>
#include <string.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

static void say(const char *s)
{
    Write(Output(), (APTR)s, strlen(s));
}

static BOOL name_of(BPTR lock, char *name, LONG size)
{
    BOOL ok = lock && NameFromLock(lock, (STRPTR)name, size);

    say(ok ? name : "?");
    say("\n");
    return ok;
}

/* the names of the current directory and of PROGDIR:, and whether a file
 * made from the first one is found again */
static int names(const char *file)
{
    char name[256];
    BPTR lock, fh = 0;
    struct Process *me = (struct Process *)FindTask(NULL);

    if (name_of(me->pr_CurrentDir, name, sizeof(name)) && AddPart((STRPTR)name, (STRPTR)file, sizeof(name)))
        fh = Open((STRPTR)name, MODE_OLDFILE);
    say(fh ? "found\n" : "not found\n");
    if (fh)
        Close(fh);
    lock = Lock((STRPTR)"PROGDIR:", SHARED_LOCK);
    if (name_of(lock, name, sizeof(name)) && AddPart((STRPTR)name, (STRPTR)"clitool", sizeof(name)))
        fh = Open((STRPTR)name, MODE_OLDFILE);
    else
        fh = 0;
    say(fh ? "found\n" : "not found\n");
    if (fh)
        Close(fh);
    UnLock(lock);
    return 0;
}

int main(int argc, char **argv)
{
    const char *deed = argc > 1 ? argv[1] : "", *arg = argc > 2 ? argv[2] : "";
    static UBYTE buf[512];
    LONG n;

    if (!strcmp(deed, "rc"))
        return atoi(arg);
    if (!strcmp(deed, "names"))
        return names(arg);
    if (!strcmp(deed, "bytes"))                 /* every byte there is */
    {
        for (n = 0; n < 256; n++)
            buf[n] = n;
        return Write(Output(), buf, 256) == 256 ? 0 : 20;
    }
    if (!strcmp(deed, "copy"))                  /* input to output */
    {
        while ((n = Read(Input(), buf, sizeof(buf))) > 0)
            if (Write(Output(), buf, n) != n)
                return 10;
        return n ? 20 : 0;
    }
    if (!strcmp(deed, "console"))               /* past a redirection */
    {
        BPTR fh = Open((STRPTR)"*", MODE_OLDFILE);

        if (!fh)
            return 20;
        say("output\n");
        Write(fh, (APTR)"console\n", 8);
        Close(fh);
        return 0;
    }
    if (!strcmp(deed, "interactive"))
    {
        say(IsInteractive(Input()) ? "input yes\n" : "input no\n");
        say(IsInteractive(Output()) ? "output yes\n" : "output no\n");
        return 0;
    }
    if (!strcmp(deed, "run"))                   /* the current directory of a child */
        return SystemTagList((STRPTR)arg, NULL);
    if (!strcmp(deed, "crash"))
    {
        __asm volatile ("moveq #1,d0; divu.w #0,d0" : : : "d0", "cc");
        return 0;
    }
    if (!strcmp(deed, "wait"))                  /* a well-behaved program */
    {
        say("ready\n");
        Wait(SIGBREAKF_CTRL_C);
        say("break\n");
        return 5;
    }
    if (!strcmp(deed, "swallow"))               /* takes every break and goes on */
    {
        say("ready\n");
        for (;;)
        {
            Wait(SIGBREAKF_CTRL_C);
            say("break\n");
        }
    }
    if (!strcmp(deed, "deaf"))                  /* never looks at the signal */
    {
        say("ready\n");
        for (;;)
            Delay(5);
    }
    if (!strcmp(deed, "busy"))                  /* ... and lets nobody else run */
    {
        say("ready\n");
        Disable();
        for (;;)
            ;
    }
    say("clitool: which deed?\n");
    return 20;
}
