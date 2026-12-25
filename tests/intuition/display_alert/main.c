/*
 * Test: intuition/display_alert
 * DisplayAlert() return values for recovery and dead-end alerts.
 *
 * DisplayAlert() blocks until the user presses a mouse button (left =
 * TRUE, right = FALSE); intuition_gtest answers each alert after the
 * READY line.  A dead-end alert returns FALSE on lxa (AmigaOS reboots), so
 * the program is lxa-only (tests/ref_suite.yaml).
 */

#include <exec/types.h>
#include <exec/alerts.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/intuition.h>
#include <inline/dos.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
extern struct IntuitionBase *IntuitionBase;

static void print(const char *s)
{
    LONG len = 0;
    const char *p = s;

    while (*p++)
        len++;
    Write(Output(), (CONST APTR)s, len);
}

static UBYTE alert_text[] = {
    0x00, 0x20, 0x10,   /* x (WORD), y (BYTE) */
    'T', 'e', 's', 't', ' ', 'a', 'l', 'e', 'r', 't', 0,
    0
};

int main(void)
{
    int errors = 0;

    print("Testing DisplayAlert()...\n");

    print("READY: alert 1 (left button)\n");
    if (DisplayAlert(RECOVERY_ALERT, alert_text, 40) == TRUE) {
        print("  OK: left button returns TRUE\n");
    } else {
        print("  FAIL: left button did not return TRUE\n");
        errors++;
    }

    print("READY: alert 2 (right button)\n");
    if (DisplayAlert(RECOVERY_ALERT, alert_text, 40) == FALSE) {
        print("  OK: right button returns FALSE\n");
    } else {
        print("  FAIL: right button did not return FALSE\n");
        errors++;
    }

    print("READY: alert 3 (dead-end, left button)\n");
    if (DisplayAlert(DEADEND_ALERT, alert_text, 40) == FALSE) {
        print("  OK: DisplayAlert returns FALSE for dead-end alerts\n");
    } else {
        print("  FAIL: DisplayAlert did not return FALSE for dead-end alerts\n");
        errors++;
    }

    /* the select button is held on a gadget when the alert comes up and let go
     * before it is answered: CloseWindow() must not wait for that */
    {
        static struct Gadget gad = { NULL, 20, 20, 100, 20, GFLG_GADGHCOMP, GACT_IMMEDIATE | GACT_RELVERIFY, GTYP_BOOLGADGET };
        static struct NewWindow nw = { 50, 30, 200, 80, 0, 1, IDCMP_GADGETDOWN, WFLG_ACTIVATE, &gad, NULL,
                                       (UBYTE *)"Alert", NULL, NULL, 0, 0, 0, 0, WBENCHSCREEN };
        struct Window *w = OpenWindow(&nw);

        if (w) {
            print("READY: gadget\n");
            WaitPort(w->UserPort);
            print("READY: alert 4\n");
            DisplayAlert(RECOVERY_ALERT, alert_text, 40);
            CloseWindow(w);
            print("  OK: the window closed\n");
        } else
            errors++;
    }

    if (errors == 0) {
        print("PASS: display_alert all tests completed\n");
        return 0;
    }
    print("FAIL: display_alert had errors\n");
    return 20;
}
