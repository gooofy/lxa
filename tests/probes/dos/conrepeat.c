/*
 * Probe (Phase 282): held keys in a CON: window.  console.device drops the
 * repeats of a held key while no read is pending (probe console/keyrepeat).
 * What a program gets that waits in WaitForChar(), that reads, or that does
 * neither, and how much is kept.  Vim waits with WaitForChar().
 * Then: what is left of a line when the window goes to raw mode, and back.
 */
#include "conkeys.h"

static const UWORD edited[] = { KEY_A, KEY_B, 0x41 /* Backspace */, KEY_C, KEY_RETURN, 0 };

static BPTR open(const char *mode)
{
    BPTR fh = Open((STRPTR)"CON:0/20/500/100/conrepeat", MODE_OLDFILE);

    probe_s("-- ");
    probe_s(mode);
    probe_ch('\n');
    if (fh && mode[0] == 'r')
        SetMode(fh, 1);
    Delay(10);
    return fh;
}

static void early(BPTR fh)
{
    probe_s("  WaitForChar()");
    probe_s(WaitForChar(fh, 1000) ? " = yes\n" : " = no\n");
}

int main(void)
{
    BPTR fh;
    LONG n;

    fh = open("raw");
    if (!fh)
        return 20;
    type_later(10, KEY_A, 1, 10, 2);
    read_all("held while the program waits in WaitForChar()", fh, 1000000);
    type_done();
    type_later(10, KEY_UP, 1, 4, 2);
    read_all("cursor key held", fh, 1000000);
    type_done();
    type_later(10, KEY_A, 1, 10, 2);
    n = Read(fh, keybuf, 1);
    type_done();
    probe_s("held while it reads one character:");
    show_bytes(keybuf, n);
    read_all("  and later", fh, 1000);
    type_key(KEY_A, 1, 10, 2);
    read_all("held while it does neither", fh, 1000);
    type_key(KEY_A, 1, 10, 0);
    read_all("the same without a pause between the events", fh, 1000);
    type_key(KEY_B, 1, 3, 2);
    type_key(KEY_A, 1, 3, 2);
    read_all("two keys held while it does neither", fh, 1000);
    type_key(KEY_A, 700, 0, 0);
    type_key(KEY_B, 1, 0, 0);
    read_all("701 keys while it does neither", fh, 100000);
    type_key(KEY_A, 1, 700, 0);
    type_key(KEY_B, 1, 0, 0);
    read_all("a key with 700 repeats, and one more", fh, 100000);
    Close(fh);

    fh = open("cooked");
    if (!fh)
        return 20;
    type_later(10, KEY_A, 1, 5, 2);
    type_done();
    type_key(KEY_RETURN, 1, 0, 0);
    read_all("held while the program does nothing", fh, 1000);
    type_later(10, KEY_A, 1, 5, 2);
    probe_s(WaitForChar(fh, 600000) ? "a line\n" : "no line\n");
    type_done();
    type_key(KEY_RETURN, 1, 0, 0);
    read_all("held while it waits in WaitForChar()", fh, 1000);

    probe_s("a line read in part, then raw mode\n");
    type_key(KEY_A, 1, 0, 0);
    type_key(KEY_B, 1, 0, 0);
    type_key(KEY_C, 1, 0, 0);
    type_key(KEY_RETURN, 1, 0, 0);
    Delay(5);
    n = Read(fh, keybuf, 2);
    probe_s("  read:");
    show_bytes(keybuf, n);
    early(fh);
    SetMode(fh, 1);
    early(fh);
    type_key(KEY_A, 1, 0, 0);
    read_all("  a key more", fh, 1000);
    SetMode(fh, 0);
    probe_s("a line not ended, then raw mode\n");
    type_key(KEY_A, 1, 0, 0);
    type_key(KEY_B, 1, 0, 0);
    Delay(5);
    early(fh);
    SetMode(fh, 1);
    early(fh);
    type_key(KEY_C, 1, 0, 0);
    read_all("  a key more", fh, 1000);
    probe_s("keys not read, then cooked mode\n");
    type_key(KEY_A, 1, 0, 0);
    type_key(KEY_B, 1, 0, 0);
    Delay(5);
    early(fh);
    SetMode(fh, 0);
    early(fh);
    type_key(KEY_C, 1, 0, 0);
    type_key(KEY_RETURN, 1, 0, 0);
    Delay(5);
    read_all("  a key and Return more", fh, 1000);
    SetMode(fh, 1);
    type_key(KEY_A, 1, 0, 0);
    type_key(KEY_B, 1, 0, 0);
    Delay(5);
    early(fh);
    SetMode(fh, 0);
    type_later(10, KEY_RETURN, 1, 0, 0);
    n = Read(fh, keybuf, 100);
    probe_s("  the same, one read:");
    show_bytes(keybuf, n);
    type_done();
    read_all("  and later", fh, 1000);

    probe_s("a line edited while a read waits\n");
    typing_keys = edited;
    type_later(10, 0, 0, 0, 2);
    n = Read(fh, keybuf, 100);
    probe_s("  read:");
    show_bytes(keybuf, n);
    type_done();

    P_LONG("SetMode(1)", SetMode(fh, 1));
    P_LONG("SetMode(0)", SetMode(fh, 0));
    P_LONG("SetMode(2)", SetMode(fh, 2));
    P_LONG("SetMode(99)", SetMode(fh, 99));
    type_key(KEY_A, 1, 0, 0);
    Delay(5);
    early(fh);
    type_key(KEY_RETURN, 1, 0, 0);
    read_all("  and Return", fh, 1000);
    SetMode(fh, 0);

    /* a program without a free signal reads and writes all the same */
    for (n = 0; AllocSignal(-1) != -1; n++)
        ;
    P_LONG("without a free signal: Write()", Write(fh, "x", 1));
    type_later(10, KEY_RETURN, 1, 0, 0);    /* another process has signals */
    P_LONG("without a free signal: Read()", Read(fh, keybuf, 10));
    Close(fh);
    return 0;
}
