/*
 * Probe (Task S12e): files that LoadSeg() refuses: IoErr(), and what a shell
 * says that finds such a file as a command.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

#define FILE_NAME "T:loadfail.program"
#define FILE_TEXT "T:loadfail.text"

/* HUNK_HEADER, no names, one hunk: number 0 */
#define HEADER 0x3f3, 0, 1, 0, 0
#define CODE 0x3e9
#define END 0x3f2
#define RTS 0x70004e75UL        /* moveq #0,d0; rts */

static const ULONG data[] = {
    HEADER, 1, CODE, 1, RTS, END,               /* 0: a program */
    HEADER, 1, 0x123, 1, RTS, END,              /* 10: an unknown hunk */
    HEADER, 0x20000000UL, CODE, 1, RTS, END,    /* 20: 2 GB */
    HEADER, 100, CODE, 100, RTS                 /* 30: ends in the code */
};

static const struct { const char *what; int first, bytes; } files[] = {
    { "a program", 0, 40 },
    { "empty", 0, 0 },
    { "two bytes", 0, 2 },
    { "no program", 1, 16 },
    { "ends after the first word", 0, 4 },
    { "ends in the table of hunks", 0, 16 },
    { "ends before the first hunk", 0, 24 },
    { "ends in a hunk", 30, 36 },
    { "ends before the hunk's end", 0, 36 },
    { "an unknown hunk", 10, 40 },
    { "needs 2 GB", 20, 40 }
};

/* System()'s result, IoErr() and what the shell says */
static void shell(const char *command)
{
    static char text[200];
    BPTR f = Open((STRPTR)FILE_TEXT, MODE_NEWFILE);
    LONG n, rc;

    SetIoErr(-7);
    rc = SystemTags((STRPTR)command, SYS_Input, (ULONG)Input(), SYS_Output, (ULONG)f, TAG_END);
    n = IoErr();
    Close(f);
    probe_s("the shell ");
    probe_dec(rc);
    probe_ch('/');
    probe_dec(n);
    probe_s(": ");
    f = Open((STRPTR)FILE_TEXT, MODE_OLDFILE);
    n = Read(f, text, sizeof(text) - 1);
    Close(f);
    text[n > 0 ? n : 0] = 0;
    probe_s(n > 0 ? text : "\n");
}

int main(void)
{
    int i;

    for (i = 0; i < (int)(sizeof(files) / sizeof(files[0])); i++) {
        BPTR f = Open((STRPTR)FILE_NAME, MODE_NEWFILE), seg;
        LONG n;

        if (!f)
            return 20;
        Write(f, (APTR)&data[files[i].first], files[i].bytes);
        Close(f);
        SetIoErr(-7);
        seg = LoadSeg((STRPTR)FILE_NAME);
        n = IoErr();
        probe_s(files[i].what);
        if (seg) {
            /* not run: 3.1 crashes with half a program */
            UnLoadSeg(seg);
            probe_s(": loaded\n");
            continue;
        }
        probe_s(": IoErr ");
        probe_dec(n);
        probe_s(", ");
        shell(FILE_NAME);
    }
    DeleteFile((STRPTR)FILE_NAME);
    P_SECTION("IoErr() after other commands");
    shell("Echo well");
    shell("NoSuchCommand");
    shell("Type T:nosuchfile");
    shell("FailAt nonsense");
    DeleteFile((STRPTR)FILE_TEXT);
    return 0;
}
