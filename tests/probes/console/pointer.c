/*
 * Probe (Task S12f): which pointer events a console program gets that asks for
 * raw events 2 (mouse) and 4 (pointer position).  A move is one of class 2 with
 * the code IECODE_NOBUTTON, and only comes where Intuition would tell the
 * window: with ReportMouse(), and none after a button of a still pointer.
 */
#include <exec/types.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;

#include "ptrevent.h"

/* what a console program reads: its raw events without their time */
static void con_heard(BPTR fh, const char *what)
{
    LONG n[8];
    WORD field = 0, i;
    UBYTE c;

    probe_s("  ");
    probe_s(what);
    probe_ch(':');
    while (WaitForChar(fh, 100000) && Read(fh, &c, 1) == 1) {
        if (c == 0x9b) {
            field = 0;
            for (i = 0; i < 8; i++)
                n[i] = 0;
        } else if (c == ';')
            field++;
        else if (c == '|') {
            probe_s(" (");
            ps_kv("class", n[0]);
            ps_kv("code", n[2]);
            ps_kv("qualifier", n[3]);
            ps_kv("x", n[4]);
            ps_kv("y", n[5]);
            probe_ch(')');
        } else if (c >= '0' && c <= '9' && field < 8)
            n[field] = n[field] * 10 + c - '0';
    }
    probe_ch('\n');
}

/* p (press), u (release), m (move), M (the mouse itself moves), b (back), r and
 * o (ReportMouse() on and off) */
static void console(const char *what, const char *events)
{
    BPTR fh = Open((STRPTR)"RAW:50/20/240/100/R", MODE_OLDFILE);
    WORD x = 60;

    if (!fh)
        return;
    Delay(10);
    w = IntuitionBase ? ((struct IntuitionBase *)IntuitionBase)->ActiveWindow : NULL;
    probe_s("console ");
    probe_s(events + 1);
    probe_ch(' ');
    probe_s(what);
    probe_ch('\n');
    Write(fh, (APTR)events, strlen(events));
    go(60, 60);
    con_heard(fh, "start");
    for (; *what; what++) {
        char t[2] = { *what, 0 };

        switch (*what) {
        case 'p': button(TRUE); break;
        case 'u': button(FALSE); break;
        case 'm': go(x += 10, 60); break;
        case 'b': go(60, 60); break;
        case 'M': event(IECLASS_RAWMOUSE, IECODE_NOBUTTON, IEQUALIFIER_RELATIVEMOUSE, 5, 0); break;
        case 'r': ReportMouse(TRUE, w); Delay(2); break;
        case 'o': ReportMouse(FALSE, w); Delay(2); break;
        }
        con_heard(fh, t);
    }
    w = NULL;
    Close(fh);
    Delay(10);
}

int main(void)
{
    struct MsgPort *mp = CreateMsgPort();

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    inp = (struct IOStdReq *)CreateIORequest(mp, sizeof(struct IOStdReq));
    if (!IntuitionBase || !inp || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    console("pupupumpubpu", "\2332;4{");
    console("MpuMpurMmpumpupuoMpu", "\2332;4{");
    console("pupumpu", "\2334{");
    console("rmMpumpu", "\2334{");
    console("pupumpu", "\2332{");
    CloseDevice((struct IORequest *)inp);
    DeleteIORequest((struct IORequest *)inp);
    DeleteMsgPort(mp);
    CloseLibrary(IntuitionBase);
    return 0;
}
