/*
 * A drawer as a command: the names of the current directory that the CLI and
 * the process have afterwards, in System(), and through an assign to two
 * drawers (Task S23).
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <stdio.h>
#include <string.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

static void show(void)
{
    char name[128], dir[128];

    if (!GetCurrentDirName((STRPTR)name, sizeof(name)))
        strcpy(name, "-");
    if (!NameFromLock(((struct Process *)FindTask(NULL))->pr_CurrentDir, (STRPTR)dir, sizeof(dir)))
        strcpy(dir, "-");
    Printf((STRPTR)"  name '%s', directory '%s'\n", (LONG)name, (LONG)dir);
}

/* one shell runs the lines, and this program after each */
static void run(const char *const *lines)
{
    BPTR script = Open((STRPTR)"RAM:drawercmd.script", MODE_NEWFILE);

    if (!script)
        return;
    FPuts(script, (STRPTR)"FailAt 31\n");
    for (; *lines; lines++) {
        FPrintf(script, (STRPTR)"Echo \"*\"%s*\"\"\n%s\nRAM:drawercmd.prog show\n", (LONG)*lines, (LONG)*lines);
    }
    Close(script);
    SystemTags((STRPTR)"Execute RAM:drawercmd.script", TAG_DONE);
    Flush(Output());
    show();
}

static BOOL copy_self(void)
{
    static char name[128], buf[4096];
    BPTR from, to;
    LONG n;

    GetProgramName((STRPTR)name, sizeof(name));
    from = Open((STRPTR)name, MODE_OLDFILE);
    to = Open((STRPTR)"RAM:drawercmd.prog", MODE_NEWFILE);
    if (from && to)
        while ((n = Read(from, buf, sizeof(buf))) > 0)
            Write(to, buf, n);
    if (from)
        Close(from);
    if (to)
        Close(to);
    return from && to;
}

int main(int argc, char **argv)
{
    static const char *const lines[] = {
        "CD RAM:drawercmd", "one", "/", "one/two", "//", "ONE", "ram:drawercmd", ":", "RAM:drawercmd/one/",
        "DRC:", "DRC:two", "CD DRC:three", "DRC:three", "/", "CD ram:drawercmd", "\"one\"", "one x", NULL
    };
    static const char *const drawers[] = {
        "RAM:drawercmd", "RAM:drawercmd/one", "RAM:drawercmd/one/two", "RAM:drawercmd/other",
        "RAM:drawercmd/other/three"
    };
    int i;

    if (argc > 1) {
        show();
        return 0;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!copy_self()) {
        Printf((STRPTR)"no copy of this program\n");
        return 20;
    }
    for (i = 0; i < 5; i++)
        UnLock(CreateDir((STRPTR)drawers[i]));
    AssignLock((STRPTR)"DRC", Lock((STRPTR)drawers[1], SHARED_LOCK));
    AssignAdd((STRPTR)"DRC", Lock((STRPTR)drawers[3], SHARED_LOCK));

    UnLock(CurrentDir(Lock((STRPTR)"RAM:", SHARED_LOCK)));
    SetCurrentDirName((STRPTR)"RAM:");
    Printf((STRPTR)"in a script\n");
    run(lines);

    Printf((STRPTR)"System()\n");
    {
        static const char *const commands[] = { "drawercmd", "drawercmd/", "drawercmd x", ":", "\"drawercmd\"", "nothing" };

        for (i = 0; i < 6; i++) {
            LONG rc = SystemTags((STRPTR)commands[i], TAG_DONE), err = IoErr();

            Printf((STRPTR)"  %s: %ld, IoErr %ld\n", (LONG)commands[i], rc, err);
            show();
        }
    }

    AssignLock((STRPTR)"DRC", 0);
    for (i = 4; i >= 0; i--)
        DeleteFile((STRPTR)drawers[i]);
    DeleteFile((STRPTR)"RAM:drawercmd.script");
    DeleteFile((STRPTR)"RAM:drawercmd.prog");
    return 0;
}
