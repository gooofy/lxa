/*
 * Probe (Task S12g): the handlers PAR: and SER: as programs see them before
 * they print (PageStream opens PAR: with MODE_OLDFILE).  Nothing is written:
 * the reference has no printer, a Write() would wait for one.
 * rdd: before the agent, which holds the serial port: Open("SER:") fails then.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <clib/dos_protos.h>
#include <inline/dos.h>
#include "probe.h"

static void try_open(const char *label, const char *name, LONG mode)
{
    BPTR fh = Open((STRPTR)name, mode);
    probe_s(label);
    probe_s(fh ? " = non-NULL" : " = NULL");
    if (!fh) {
        probe_s(" IoErr ");
        probe_dec(IoErr());
    }
    probe_ch('\n');
    if (fh) {
        P_BOOL("  IsInteractive", IsInteractive(fh));
        P_LONG("  Close", Close(fh));
    }
}

static void try_lock(const char *label, const char *name)
{
    BPTR lock = Lock((STRPTR)name, SHARED_LOCK);
    LONG err = IoErr();

    probe_s(label);
    if (lock) {
        probe_s(" = non-NULL\n");
        UnLock(lock);
        return;
    }
    probe_s(" = NULL IoErr ");
    probe_dec(err);
    probe_ch('\n');
}

int main(void)
{
    P_SECTION("PAR:");
    try_open("Open PAR: MODE_OLDFILE", "PAR:", MODE_OLDFILE);
    try_open("Open PAR: MODE_NEWFILE", "PAR:", MODE_NEWFILE);
    try_open("Open par: MODE_READWRITE", "par:", MODE_READWRITE);
    try_lock("Lock PAR:", "PAR:");
    P_SECTION("SER:");
    try_open("Open SER: MODE_OLDFILE", "SER:", MODE_OLDFILE);
    try_open("Open SER: MODE_NEWFILE", "SER:", MODE_NEWFILE);
    try_open("Open ser: MODE_READWRITE", "ser:", MODE_READWRITE);
    try_lock("Lock SER:", "SER:");
    return 0;
}
