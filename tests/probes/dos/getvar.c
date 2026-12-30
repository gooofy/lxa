/*
 * Probe (Task S12j): what GetVar() copies and returns, for buffer sizes around the
 * value's length, as text and binary, for local and global variables.  '#' is what
 * the buffer held before.
 *
 * Not shown, because it is whatever lies in memory: the byte that a local variable
 * gets too much with GVF_DONT_NULL_TERM ('?'), and the result for a global variable
 * read as text without termination where the text has no end in the buffer.
 * A name with the colon of a device that is not there ends in an alert on 3.1.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/var.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include "probe.h"

static const struct { const char *text; LONG len; } values[] = {
    {"words", 5}, {"a\nb\0c", 5}, {"a\0b", 3}, {"ab\n\n", 4}, {"ab\r\n", 4}, {"\nab", 3}, {"", 0}
};

static void get_named(const char *name, LONG size, ULONG flags, LONG len)
{
    char b[16];
    LONG i, r, err;
    BOOL ended = FALSE;

    for (i = 0; i < 16; i++)
        b[i] = '#';
    SetIoErr(-7);
    r = GetVar(name, b, size, flags);
    err = IoErr();
    for (i = 0; i < size && i < len; i++)
        if (!b[i])
            ended = TRUE;
    probe_dec(size); probe_s(": ");
    if ((flags & (GVF_GLOBAL_ONLY | GVF_BINARY_VAR | GVF_DONT_NULL_TERM)) == (GVF_GLOBAL_ONLY | GVF_DONT_NULL_TERM)
        && len > 0 && !ended)
        probe_ch('?');
    else
        probe_dec(r);
    probe_s(", IoErr "); probe_dec(err);
    probe_s(", ");
    for (i = 0; i < 9; i++)
        if (i == len && r == len + 1)
            probe_ch('?');
        else if (b[i] == '\n')
            probe_s("\\n");
        else if (b[i] == '\r')
            probe_s("\\r");
        else if (!b[i])
            probe_s("\\0");
        else
            probe_ch(b[i]);
    probe_ch('\n');
}

static void get(LONG size, ULONG flags, LONG len)
{
    get_named("probevar", size, flags, len);
}

/* sizes below 0, only 0 is refused */
static void below(ULONG where)
{
    static const LONG sizes[] = {-1, -2, -5};
    static const ULONG kinds[] = {0, GVF_BINARY_VAR, GVF_BINARY_VAR | GVF_DONT_NULL_TERM};
    int i, k;

    for (k = 0; k < 3; k++)
        for (i = 0; i < 3; i++)
            get(sizes[i], where | kinds[k], 5);
}

static void look(ULONG where)
{
    static const ULONG kinds[] = {0, GVF_BINARY_VAR, GVF_BINARY_VAR | GVF_DONT_NULL_TERM, GVF_DONT_NULL_TERM};
    static const char *names[] = {"text", "binary", "binary, not terminated", "text, not terminated"};
    int v, k;
    LONG size;

    for (v = 0; v < 7; v++)
        for (k = 0; k < 4; k++)
        {
            SetVar("probevar", values[v].text, values[v].len, where | GVF_BINARY_VAR);
            probe_s("-- "); probe_s(where == GVF_LOCAL_ONLY ? "local" : "global");
            probe_s(" value "); probe_dec(v);
            probe_s(" of "); probe_dec(values[v].len);
            probe_s(", "); probe_s(names[k]); probe_ch('\n');
            for (size = values[v].len > 2 ? values[v].len - 2 : 1; size <= values[v].len + 2; size++)
                get(size, where | kinds[k], values[v].len);
            get(1, where | kinds[k], values[v].len);
            get(15, where | kinds[k], values[v].len);
            probe_flush();
        }
    DeleteVar("probevar", where);
}

/* which characters end a text */
static void ends(ULONG where)
{
    static UBYTE text[4] = "a?b";
    char b[8];
    int c;

    probe_s(where == GVF_LOCAL_ONLY ? "local" : "global");
    probe_s(" text ends at");
    for (c = 0; c < 256; c++)
    {
        text[1] = c;
        SetVar("probevar", (STRPTR)text, 3, where | GVF_BINARY_VAR);
        if (GetVar("probevar", b, 8, where) != 3)
        {
            probe_ch(' ');
            probe_hex(c, 2);
        }
    }
    probe_ch('\n');
    DeleteVar("probevar", where);
}

int main(void)
{
    static char big[70000];
    static char out[70000];
    LONG r, err;
    BPTR dir;

    look(GVF_LOCAL_ONLY);
    look(GVF_GLOBAL_ONLY);
    P_SECTION("ends of a text");
    ends(GVF_LOCAL_ONLY);
    ends(GVF_GLOBAL_ONLY);
    P_SECTION("none");
    get(15, GVF_LOCAL_ONLY, 0);
    get(15, GVF_GLOBAL_ONLY, 0);
    get(0, GVF_LOCAL_ONLY, 0);
    get(-1, GVF_LOCAL_ONLY, 0);
    get(-1, GVF_GLOBAL_ONLY, 0);
    P_SECTION("no name, a directory");
    get_named("", 15, GVF_LOCAL_ONLY, 0);
    get_named("", 15, GVF_GLOBAL_ONLY, 0);
    get_named("", 15, 0, 0);
    dir = CreateDir("ENV:probedir");
    if (dir)
        UnLock(dir);
    get_named("probedir", 15, GVF_GLOBAL_ONLY, 0);
    get_named("probedir", 15, 0, 0);
    get_named("probedir/none", 15, 0, 0);
    get_named("nodir/none", 15, 0, 0);
    DeleteFile("ENV:probedir");
    P_SECTION("size 0");
    P_LONG("SetVar()", SetVar("probevar", "words", 5, GVF_LOCAL_ONLY));
    get(0, GVF_LOCAL_ONLY, 5);
    get(0, GVF_LOCAL_ONLY | GVF_BINARY_VAR | GVF_DONT_NULL_TERM, 5);
    P_SECTION("below 0");
    below(GVF_LOCAL_ONLY);
    DeleteVar("probevar", GVF_LOCAL_ONLY);
    SetVar("probevar", "words", 5, GVF_GLOBAL_ONLY);
    get(0, GVF_GLOBAL_ONLY, 5);
    below(GVF_GLOBAL_ONLY);
    P_SECTION("either");
    get(15, 0, 5);
    SetVar("probevar", "mine", 4, GVF_LOCAL_ONLY);
    get(15, 0, 4);
    DeleteVar("probevar", GVF_LOCAL_ONLY);
    DeleteVar("probevar", GVF_GLOBAL_ONLY);
    P_SECTION("more than 32767");
    for (r = 0; r < 40000; r++)
        big[r] = 'x';
    SetVar("probevar", big, 40000, GVF_LOCAL_ONLY);
    r = GetVar("probevar", out, 70000, GVF_LOCAL_ONLY);
    err = IoErr();
    P_LONG("local", r);
    P_LONG("IoErr", err);
    DeleteVar("probevar", GVF_LOCAL_ONLY);
    return 0;
}
