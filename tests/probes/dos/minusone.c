/*
 * Probe (Task S12e): what the shell says when a program returns -1, which is
 * also how RunCommand() says that it could not start one, and other negative
 * codes.  A C program whose main() returns nothing can do that (DICE's
 * test/lib/fd.c).
 *
 * The probe starts copies of itself; the argument is the code and IoErr().
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static char self[256], command[400], output[300];

static const char *const args[] = { "m0", "m205", "m103", "m121", "2m0", "5m205", "10m205" };

static char *add(char *p, const char *s)
{
    while ((*p = *s++))
        p++;
    return p;
}

/* "m205": returns -1 with IoErr() 205; "5m205": returns -5 */
static LONG child(const char *s)
{
    LONG code = 0, error = 0;

    for (; *s != 'm'; s++)
        code = code * 10 + *s - '0';
    for (s++; *s; s++)
        error = error * 10 + *s - '0';
    SetIoErr(error);
    return code ? -code : -1;
}

/* direct: with System() alone.  Else a script runs the command and then prints
 * the shell's $RC and $Result2 */
static void run(const char *arg, BOOL direct)
{
    BPTR f = Open((STRPTR)"T:probe-minusone", MODE_NEWFILE), in;
    LONG n, rc;
    char *p;

    if (!f)
        return;
    p = add(add(add(add(command, "FailAt 1000\n"), self), " "), arg);
    p = add(p, "\nEcho \"RC $RC Result2 $Result2\"\n");
    Write(f, command, p - command);
    Close(f);
    if (direct)
        add(add(add(command, self), " "), arg);
    f = Open((STRPTR)"T:probe-minusone.out", MODE_NEWFILE);
    in = Open((STRPTR)"NIL:", MODE_OLDFILE);
    rc = SystemTags((STRPTR)(direct ? command : "Execute T:probe-minusone"), SYS_Input, in, SYS_Output, f, TAG_END);
    Close(in);
    Close(f);
    f = Open((STRPTR)"T:probe-minusone.out", MODE_OLDFILE);
    n = f ? Read(f, output, sizeof(output) - 1) : 0;
    output[n < 0 ? 0 : n] = 0;
    if (f)
        Close(f);
    probe_s(direct ? "-- System() " : "-- script ");
    probe_s(arg);
    probe_s(": ");
    probe_dec(rc);
    probe_ch('\n');
    /* the program's own name has a directory in front of it */
    for (p = output; *p; p++) {
        const char *q = self, *r = p;

        while (*q && *q == *r) {
            q++;
            r++;
        }
        if (!*q) {
            probe_s("<self>");
            p = (char *)r - 1;
        } else
            probe_ch(*p);
    }
    DeleteFile((STRPTR)"T:probe-minusone");
    DeleteFile((STRPTR)"T:probe-minusone.out");
}

int main(int argc, char **argv)
{
    int i;

    if (argc > 1)
        return child(argv[1]);
    if (!GetProgramName((STRPTR)self, sizeof(self)))
        return 20;
    for (i = 0; i < (int)(sizeof(args) / sizeof(args[0])); i++)
        run(args[i], FALSE);
    for (i = 0; i < (int)(sizeof(args) / sizeof(args[0])); i++)
        run(args[i], TRUE);
    return 0;
}
