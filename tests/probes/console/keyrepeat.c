/*
 * Probe (Phase 281): a held key sends its event again with IEQUALIFIER_REPEAT.
 * What console.device makes of that: with a reader waiting, the keymap says
 * which keys repeat; with none, repeats are dropped.  A key without a
 * character gives nothing.  Also a dead key: the event after it says so.
 */
#include "conmap.h"
#include <devices/input.h>
#include <devices/inputevent.h>

static struct IOStdReq *inp, *rd;
static UBYTE buf[64];

static void event_after(UWORD code, UWORD qual, UBYTE prev, UBYTE prev_qual)
{
    static struct InputEvent ie;

    ie.ie_NextEvent = NULL;
    ie.ie_Class = IECLASS_RAWKEY;
    ie.ie_SubClass = 0;
    ie.ie_Code = code;
    ie.ie_Qualifier = qual;
    ie.ie_EventAddress = NULL;
    ie.ie_Prev1DownCode = prev;
    ie.ie_Prev1DownQual = prev_qual;
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ie;
    inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)inp);
}

static void event(UWORD code, UWORD qual)
{
    event_after(code, qual, 0, 0);
}

static void read_start(void)
{
    rd->io_Command = CMD_READ;
    rd->io_Data = (APTR)buf;
    rd->io_Length = sizeof(buf);
    SendIO((struct IORequest *)rd);
}

/* what the read got; starts the next one */
static void got(void)
{
    int k;

    Delay(4);
    if (!CheckIO((struct IORequest *)rd)) {
        probe_s(" -");
        return;
    }
    WaitIO((struct IORequest *)rd);
    for (k = 0; k < (LONG)rd->io_Actual; k++) {
        probe_ch(' ');
        probe_hex(buf[k], 2);
    }
    read_start();
}

/* no read is pending; the read takes all there is, a "c" at the end */
static void unread(const char *name)
{
    int k;

    event(0x33, 0);
    Delay(4);
    read_start();
    WaitIO((struct IORequest *)rd);
    probe_s(name);
    for (k = 0; k < (LONG)rd->io_Actual; k++) {
        probe_ch(' ');
        probe_hex(buf[k], 2);
    }
    probe_ch('\n');
}

int main(void)
{
    static const struct { UWORD code; const char *name; } keys[] = {
        { 0x20, "a" }, { 0x40, "space" }, { 0x41, "Backspace" }, { 0x42, "Tab" }, { 0x43, "Enter" }, { 0x44, "Return" },
        { 0x45, "Escape" }, { 0x46, "Del" }, { 0x4c, "cursor up" }, { 0x4f, "cursor left" }, { 0x50, "F1" }, { 0x5f, "Help" },
        { 0x2b, "0x2b" }, { 0x30, "0x30" }
    };
    int i;

    if (!cm_init())
        return 20;
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    rd = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 45,
                       WA_Title, (ULONG)"C", WA_Activate, TRUE, TAG_END);
    if (!w)
        return 20;
    Delay(25);
    io->io_Data = (APTR)w;
    io->io_Length = sizeof(struct Window);
    if (OpenDevice((STRPTR)"console.device", CONU_STANDARD, (struct IORequest *)io, 0))
        return 20;
    rd->io_Device = io->io_Device;
    rd->io_Unit = io->io_Unit;
    P_SECTION("a read is pending: key, repeated, repeated");
    read_start();
    for (i = 0; i < (int)(sizeof(keys) / sizeof(keys[0])); i++) {
        probe_s(keys[i].name);
        probe_ch(':');
        event(keys[i].code, 0);
        got();
        probe_s(" |");
        event(keys[i].code, IEQUALIFIER_REPEAT);
        got();
        probe_s(" |");
        event(keys[i].code, IEQUALIFIER_REPEAT);
        got();
        event(keys[i].code | IECODE_UP_PREFIX, 0);
        probe_ch('\n');
    }
    event(0x23, IEQUALIFIER_LALT);
    event_after(0x20, 0, 0x23, IEQUALIFIER_LALT);
    probe_s("Alt-f, a:");
    got();
    probe_ch('\n');
    AbortIO((struct IORequest *)rd);
    WaitIO((struct IORequest *)rd);

    P_SECTION("nobody reads");
    event(0x20, 0);
    event(0x20, IEQUALIFIER_REPEAT);
    event(0x20, IEQUALIFIER_REPEAT);
    unread("a, twice again:");
    event(0x20, IEQUALIFIER_REPEAT);
    event(0x20, IEQUALIFIER_REPEAT);
    unread("read, twice again:");
    event(0x20, 0);
    event(0x35, 0);
    event(0x35, IEQUALIFIER_REPEAT);
    event(0x20, 0);
    unread("a, b, again, a:");
    for (i = 0; i < 700; i++)
        event(0x20, 0);
    Delay(4);
    for (i = 0; ; i += rd->io_Actual) {
        read_start();
        Delay(2);
        if (!CheckIO((struct IORequest *)rd))
            break;
        WaitIO((struct IORequest *)rd);
    }
    AbortIO((struct IORequest *)rd);
    WaitIO((struct IORequest *)rd);
    P_LONG("kept of 700 keys", i);
    CloseDevice((struct IORequest *)io);
    CloseWindow(w);
    CloseDevice((struct IORequest *)inp);
    return 0;
}
