/*
 * Test (Task S24): how long console output takes, in emulated milliseconds.
 * console_gtest has the limits.  "name: ms" on a line of its own.
 */
#include <exec/types.h>
#include <devices/timer.h>
#include <graphics/rastport.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <clib/timer_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/graphics.h>
#include <inline/intuition.h>
#include <inline/timer.h>
#include "../../probes/probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
struct GfxBase *GfxBase = NULL;
struct IntuitionBase *IntuitionBase = NULL;
struct Device *TimerBase = NULL;

static struct EClockVal begun;

static void start(void)
{
    ReadEClock(&begun);
}

static void stop(const char *name)
{
    struct EClockVal now;
    ULONG rate = ReadEClock(&now);

    probe_s(name);
    probe_s(": ");
    probe_dec((now.ev_lo - begun.ev_lo) / (rate / 1000));
    probe_ch('\n');
}

/* lines of len characters, so many with each Write() */
static void lines(const char *name, const char *spec, const char *first, WORD n, WORD len, WORD chunk)
{
    static char line[100];
    BPTR con = Open((STRPTR)spec, MODE_NEWFILE);
    WORD i, k;

    if (!con) {
        probe_s("no window\n");
        return;
    }
    for (i = 0; i < len; i++)
        line[i] = (char)('a' + i % 26);
    line[len++] = '\n';
    for (i = 0; first[i]; i++)
        ;
    Write(con, (APTR)first, i);
    Delay(10);
    start();
    for (i = 0; i < n; i++)
        for (k = 0; k < len; k += chunk)
            Write(con, line + k, len - k < chunk ? len - k : chunk);
    stop(name);
    Close(con);
    Delay(5);
}

static void text(const char *name, WORD n, WORD len)
{
    static const char str[] = "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvw";
    struct Window *w = OpenWindowTags(NULL, WA_Width, 640, WA_Height, 100, TAG_DONE);

    if (!w) {
        probe_s("no window\n");
        return;
    }
    SetDrMd(w->RPort, JAM2);
    start();
    while (n-- > 0) {
        Move(w->RPort, 8, 30);
        Text(w->RPort, (STRPTR)str, len);
    }
    stop(name);
    CloseWindow(w);
}

int main(void)
{
    struct timerequest tr;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    if (OpenDevice((STRPTR)TIMERNAME, UNIT_ECLOCK, (struct IORequest *)&tr, 0))
        return 20;
    TimerBase = tr.tr_node.io_Device;
    lines("lines", "CON:0/0/640/200/a", "x\n", 60, 75, 100);
    lines("raw", "RAW:0/0/640/200/a", "x\n", 60, 75, 100);
    lines("colours", "CON:0/0/640/200/a", "\x9b" "32;43mx\n", 60, 75, 100);
    lines("bold", "CON:0/0/640/200/a", "\x9b" "1mx\n", 60, 75, 100);
    lines("empty", "CON:0/0/640/200/a", "x\n", 60, 0, 100);
    lines("short", "CON:0/0/640/200/a", "x\n", 60, 5, 100);
    lines("characters", "CON:0/0/640/200/a", "x\n", 10, 75, 1);
    text("text", 100, 75);
    text("letters", 100, 1);
    CloseDevice((struct IORequest *)&tr);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
