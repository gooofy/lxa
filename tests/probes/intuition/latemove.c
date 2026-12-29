/*
 * Probe (Task S12f): a program that wants to hear of the pointer's moves only
 * after they have happened.  AmigaWriter is busy with its tool bar when the
 * user drags over the text, and calls ReportMouse() and ModifyIDCMP() then.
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

#define REPORT  1       /* ReportMouse(TRUE) late */
#define IDCMP   2       /* ModifyIDCMP(+MOUSEMOVE) late */
#define PRESS   4
#define STILL   8       /* no move after the press */
#define BACK    16      /* moved and back to the place of the press */

static void one(const char *label, WORD how, ULONG more)
{
    ULONG idcmp = IDCMP_MOUSEBUTTONS | more;

    probe_s(label);
    probe_ch('\n');
    w = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 20, WA_Width, 240, WA_Height, 100, WA_Title, (ULONG)"M",
                       WA_Activate, TRUE, WA_ReportMouse, !(how & REPORT),
                       WA_IDCMP, how & IDCMP ? idcmp : idcmp | IDCMP_MOUSEMOVE, TAG_END);
    if (!w)
        return;
    Delay(10);
    go(60, 60);
    if (how & PRESS)
        button(TRUE);
    if (!(how & STILL)) {
        go(100, 62);
        go(140, 64);
    }
    if (how & BACK)
        go(60, 60);
    heard("before");
    if (how & REPORT)
        ReportMouse(TRUE, w);
    if (how & IDCMP)
        ModifyIDCMP(w, idcmp | IDCMP_MOUSEMOVE);
    heard("at once");
    Delay(20);
    heard("later");
    Delay(20);
    heard("and later");
    if (how & PRESS)
        button(FALSE);
    heard("released");
    go(150, 66);
    heard("moved");
    CloseWindow(w);
    w = NULL;
}

static void script(const char *what, BOOL report)
{
    run(what, report, IDCMP_MOUSEMOVE);
}

int main(void)
{
    struct MsgPort *mp = CreateMsgPort();

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    inp = (struct IOStdReq *)CreateIORequest(mp, sizeof(struct IOStdReq));
    if (!IntuitionBase || !inp || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    one("both late", REPORT | IDCMP | PRESS, 0);
    one("both late, ticks", REPORT | IDCMP | PRESS, IDCMP_INTUITICKS);
    one("ReportMouse() late", REPORT | PRESS, 0);
    one("ModifyIDCMP() late", IDCMP | PRESS, 0);
    one("both late, no move", REPORT | IDCMP | PRESS | STILL, 0);
    one("both late, and back", REPORT | IDCMP | PRESS | BACK, 0);
    one("both late, no button", REPORT | IDCMP, 0);
    one("both late, no button, ticks", REPORT | IDCMP, IDCMP_INTUITICKS);
    script("rpu", FALSE);
    script("rkpu", FALSE);
    script("rRpu", FALSE);
    script("prkuu", FALSE);
    script("prmu", FALSE);
    script("prouru", FALSE);
    script("pru", TRUE);
    script("poru", TRUE);
    script("mrpmu", FALSE);
    script("pmrupu", FALSE);
    script("ombrpu", TRUE);
    script("omrpu", TRUE);
    CloseDevice((struct IORequest *)inp);
    DeleteIORequest((struct IORequest *)inp);
    DeleteMsgPort(mp);
    CloseLibrary(IntuitionBase);
    return 0;
}
