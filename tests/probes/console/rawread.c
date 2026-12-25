/*
 * Probe (Phase 281): what console.device does with typed keys.  It does not
 * show them, whether or not a read is pending, and it edits nothing: Backspace
 * and Return are characters like others, and a read returns what is there.
 * Echo and line editing are the CON: handler's (or the program's).
 */
#include "conmap.h"
#include <devices/input.h>
#include <devices/inputevent.h>

static struct IOStdReq *inp, *rd;
static UBYTE buf[32];

static void key(UWORD code, UWORD qual)
{
    static struct InputEvent ie;
    int i;

    for (i = 0; i < 2; i++) {
        ie.ie_NextEvent = NULL;
        ie.ie_Class = IECLASS_RAWKEY;
        ie.ie_SubClass = 0;
        ie.ie_Code = i ? code | IECODE_UP_PREFIX : code;
        ie.ie_Qualifier = qual;
        ie.ie_EventAddress = NULL;
        inp->io_Command = IND_WRITEEVENT;
        inp->io_Data = (APTR)&ie;
        inp->io_Length = sizeof(ie);
        DoIO((struct IORequest *)inp);
    }
    Delay(4);
}

static void read_start(LONG len)
{
    rd->io_Command = CMD_READ;
    rd->io_Data = (APTR)buf;
    rd->io_Length = len;
    SendIO((struct IORequest *)rd);
}

static void got(const char *label)
{
    LONG i;

    probe_s(label);
    if (!CheckIO((struct IORequest *)rd)) {
        probe_s(" waits");
    } else {
        WaitIO((struct IORequest *)rd);
        for (i = 0; i < (LONG)rd->io_Actual; i++) {
            probe_ch(' ');
            probe_hex(buf[i], 2);
        }
    }
    con_map();
    ps_kv("x", cu->cu_XCP);
    ps_kv("y", cu->cu_YCP);
    probe_ch('\n');
}

#define BS     0x41
#define TABKEY 0x42
#define RET    0x44
#define ESC    0x45
#define DEL    0x46
#define KEY_H  0x25
#define KEY_E  0x12
#define UP     0x4c

int main(void)
{
    static const UWORD one[] = { KEY_H, BS, RET, ESC, DEL, TABKEY, UP };
    int i, unit;

    if (!cm_init())
        return 20;
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    rd = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    for (unit = 0; unit < 2; unit++) {
        w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 72, WA_Height, 45,
                           WA_Title, (ULONG)"C", WA_Activate, TRUE, TAG_END);
        if (!w)
            return 20;
        Delay(25);
        io->io_Data = (APTR)w;
        io->io_Length = sizeof(struct Window);
        if (OpenDevice((STRPTR)"console.device", unit ? CONU_CHARMAP : CONU_STANDARD, (struct IORequest *)io, 0))
            return 20;
        cu = (struct ConUnit *)io->io_Unit;
        rd->io_Device = io->io_Device;
        rd->io_Unit = io->io_Unit;
        P_SECTION(unit ? "character map unit" : "standard unit");

        con("H");
        for (i = 0; i < 7; i++) {
            read_start(16);
            key(one[i], 0);
            got("read, then one key:");
        }
        for (i = 0; i < 7; i++) {
            read_start(1);
            key(one[i], 0);
            got("read of one byte:");
            while (CheckIO((struct IORequest *)rd) && rd->io_Actual == 1 && buf[0] == 0x9b) {
                read_start(1);
                got("  the next:");
            }
        }
        key(KEY_H, 0);
        key(KEY_E, 0);
        key(BS, 0);
        key(KEY_E, 0);
        key(RET, 0);
        key(KEY_H, 0);
        probe_s("typed ahead:");
        con_map();
        probe_ch('\n');
        read_start(16);
        got("read:");
        key(KEY_H, 0);
        key(BS, 0);
        key(KEY_H, 0);
        key(BS, 0);
        key(BS, 0);
        read_start(16);
        got("more Backspace than text:");
        CloseDevice((struct IORequest *)io);
        CloseWindow(w);
    }
    CloseDevice((struct IORequest *)inp);
    return 0;
}
