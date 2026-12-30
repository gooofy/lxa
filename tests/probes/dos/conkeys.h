/* Keys for the probes that read a CON: window: typed as input.device sends
 * them, at once or from a process of its own while the probe waits. */
#ifndef CONKEYS_H
#define CONKEYS_H

#include <exec/types.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/alib_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "../probe.h"

extern struct ExecBase *SysBase;

#define KEY_A 0x20
#define KEY_B 0x35
#define KEY_C 0x33
#define KEY_RETURN 0x44
#define KEY_UP 0x4c

/* `presses` times down and up, after each `repeats` repeats; `gap` ticks between two events */
static void type_key(UWORD code, LONG presses, LONG repeats, LONG gap)
{
    struct MsgPort *port = CreatePort(NULL, 0);
    struct IOStdReq *io = port ? (struct IOStdReq *)CreateExtIO(port, sizeof(*io)) : NULL;
    struct InputEvent ev;
    LONG n;

    if (io && !OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0)) {
        while (presses-- > 0) {
            for (n = 0; n < repeats + 2; n++) {
                ev.ie_NextEvent = NULL;
                ev.ie_Class = IECLASS_RAWKEY;
                ev.ie_SubClass = 0;
                ev.ie_Code = code | (n == repeats + 1 ? IECODE_UP_PREFIX : 0);
                ev.ie_Qualifier = n && n <= repeats ? IEQUALIFIER_REPEAT : 0;
                ev.ie_EventAddress = NULL;
                io->io_Command = IND_WRITEEVENT;
                io->io_Data = &ev;
                io->io_Length = sizeof(ev);
                DoIO((struct IORequest *)io);
                if (gap)
                    Delay(gap);
            }
        }
        CloseDevice((struct IORequest *)io);
        Delay(3);               /* the window's handler gets them after input.device */
    }
    if (io)
        DeleteExtIO((struct IORequest *)io);
    if (port)
        DeletePort(port);
}

static volatile LONG job_running;
static LONG job_wait, job_presses, job_repeats, job_gap;
static UWORD job_code;
static const UWORD *typing_keys;    /* instead of one key: these, each once; ends with 0 */

static void job(void)
{
    Delay(job_wait);
    if (typing_keys)
        for (; *typing_keys; typing_keys++)
            type_key(*typing_keys, 1, 0, job_gap);
    else
        type_key(job_code, job_presses, job_repeats, job_gap);
    typing_keys = NULL;
    Forbid();
    job_running = 0;
}

/* the same from another process, `wait` ticks from now */
static void type_later(LONG wait, UWORD code, LONG presses, LONG repeats, LONG gap)
{
    job_wait = wait;
    job_code = code;
    job_presses = presses;
    job_repeats = repeats;
    job_gap = gap;
    job_running = 1;
    CreateNewProcTags(NP_Entry, (ULONG)job, NP_Name, (ULONG)"typist", NP_StackSize, 8192, TAG_END);
}

static void type_done(void)
{
    while (job_running)
        Delay(1);
    Delay(5);
}

/* characters as they are, others as hex; runs of one character counted */
static void show_bytes(const UBYTE *b, LONG n)
{
    LONG i, run;

    if (n <= 0)
        probe_s(" nothing");
    for (i = 0; i < n; i += run) {
        for (run = 1; i + run < n && b[i + run] == b[i]; run++)
            ;
        probe_ch(' ');
        if (b[i] > 32 && b[i] < 127)
            probe_ch(b[i]);
        else
            probe_hex(b[i], 2);
        if (run > 1) {
            probe_ch('*');
            probe_dec(run);
        }
    }
    probe_ch('\n');
}

static UBYTE keybuf[2048];

/* everything there is to read; waits `micros` for more each time */
static void read_all(const char *what, BPTR fh, LONG micros)
{
    LONG n = 0, got;

    while (n < (LONG)sizeof(keybuf) - 256 && WaitForChar(fh, micros)) {
        got = Read(fh, keybuf + n, 256);
        if (got <= 0)
            break;
        n += got;
    }
    probe_s(what);
    probe_ch(':');
    show_bytes(keybuf, n);
}

#endif
