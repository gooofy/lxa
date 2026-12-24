/*
 * Probe: the number of OPTIONS FAILAT.  Every script first creates and
 * drops strings of digits, so that an interpreter that reads past the end
 * of the counted options string sees more digits there.
 * Output compared with AmigaOS 3.1.
 */
#include "rexxprobe.h"

#define OUTFILE "T:failat.out"

/* leave freed strings of n digits behind */
#define DIGITS(n) "do i = 1 to 20; x.i = copies('9', " #n "); end; drop x.; "

static void rx(const char *label, const char *cmd)
{
    BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE);
    BPTR out = Open((STRPTR)OUTFILE, MODE_NEWFILE);
    LONG rc = SystemTags((STRPTR)cmd, SYS_Input, in, SYS_Output, out, TAG_DONE);

    Close(in);
    Close(out);
    probe_s(label);
    probe_s(": rc=");
    probe_dec(rc);
    probe_ch('\n');
    P_FILE("  out", OUTFILE);
    DeleteFile((STRPTR)OUTFILE);
}

#define RX(label, script) rx(label, "SYS:Rexxc/RX \"" script "\"")

int main(void)
{
    RexxSysBase = (struct RxsLib *)OpenLibrary((STRPTR)"rexxsyslib.library", 0);
    if (!RexxSysBase || !start_rexxmast()) {
        probe_s("no ARexx\n");
        return 20;
    }

    P_SECTION("options failat");
    RX("failat 10", DIGITS(12) "options failat 10; address command 'nosuchcommand'; say rc");
    RX("failat 11", DIGITS(12) "options failat 11; address command 'nosuchcommand'; say rc");

    stop_rexxmast();
    CloseLibrary((struct Library *)RexxSysBase);
    return 0;
}
