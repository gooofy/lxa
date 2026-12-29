/*
 * Probe (Task S12f): buttons and moves in a window without IDCMP_MOUSEMOVE.
 * Nothing tells it of a move; a move while WFLG_REPORTMOUSE was off counts as
 * not told when both are on later, one while only the IDCMP flag was missing
 * does not once a button came.
 */
#include <exec/types.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;

#include "latemove.h"

int main(void)
{
    struct MsgPort *mp = CreateMsgPort();

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    inp = (struct IOStdReq *)CreateIORequest(mp, sizeof(struct IOStdReq));
    if (!IntuitionBase || !inp || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    run("pupumpupu", FALSE, 0);
    run("pupumpupu", TRUE, 0);
    run("puIpurpu", FALSE, 0);
    run("puIpu", TRUE, 0);
    run("mpurIpu", FALSE, 0);
    run("mrIpu", FALSE, 0);
    run("mrpuIpu", FALSE, 0);
    run("ipumpuIpu", FALSE, IDCMP_MOUSEMOVE);
    run("ipumrIpu", FALSE, IDCMP_MOUSEMOVE);
    run("impuIpu", TRUE, IDCMP_MOUSEMOVE);
    CloseDevice((struct IORequest *)inp);
    DeleteIORequest((struct IORequest *)inp);
    DeleteMsgPort(mp);
    CloseLibrary(IntuitionBase);
    return 0;
}
