/*
 * Probe (Phase 282): several CMD_READs wait at one console unit: they are
 * served one after the other; one can be aborted.
 */
#include "conmap.h"
#include <devices/input.h>
#include <devices/inputevent.h>

static struct IOStdReq *inp, *rd[3];
static UBYTE buf[3][16];

static void key(UWORD code)
{
    static struct InputEvent ie;

    ie.ie_NextEvent = NULL;
    ie.ie_Class = IECLASS_RAWKEY;
    ie.ie_Code = code;
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ie;
    inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)inp);
}

static BOOL used[3];

static void start(int i, LONG len)
{
    if (used[i])
        WaitIO((struct IORequest *)rd[i]);  /* takes it off its reply port */
    used[i] = TRUE;
    rd[i]->io_Command = CMD_READ;
    rd[i]->io_Data = (APTR)buf[i];
    rd[i]->io_Length = len;
    SendIO((struct IORequest *)rd[i]);
}

static void show(const char *what)
{
    int i, k;

    Delay(5);
    probe_s(what);
    probe_ch(':');
    for (i = 0; i < 3; i++) {
        probe_s(i ? " |" : "");
        if (!CheckIO((struct IORequest *)rd[i])) {
            probe_s(" waits");
            continue;
        }
        if (rd[i]->io_Error) {
            probe_s(" error ");
            probe_dec(rd[i]->io_Error);
            continue;
        }
        for (k = 0; k < (LONG)rd[i]->io_Actual; k++) {
            probe_ch(' ');
            probe_hex(buf[i][k], 2);
        }
        if (!rd[i]->io_Actual)
            probe_s(" 0 bytes");
    }
    probe_ch('\n');
}

int main(void)
{
    int i;

    if (!cm_init())
        return 20;
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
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
    for (i = 0; i < 3; i++) {
        rd[i] = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
        rd[i]->io_Device = io->io_Device;
        rd[i]->io_Unit = io->io_Unit;
        start(i, 8);
    }
    show("three reads");
    key(0x20);
    show("a");
    key(0x4c);
    show("cursor up");
    key(0x35);
    show("b");
    for (i = 0; i < 3; i++)
        start(i, i ? 8 : 1);
    key(0x4c);
    show("three reads, the first of one byte, cursor up");
    key(0x20);
    show("a");
    for (i = 0; i < 3; i++)
        if (CheckIO((struct IORequest *)rd[i]))
            start(i, 8);
    show("three reads");
    AbortIO((struct IORequest *)rd[1]);
    show("the second aborted");
    key(0x20);
    show("a");
    key(0x35);
    show("b");
    /* KickPascal sends a request again that still waits */
    start(0, 8);
    start(1, 8);
    SendIO((struct IORequest *)rd[1]);
    show("the second sent again");
    key(0x20);
    show("a");
    key(0x35);
    show("b");
    key(0x33);
    show("c");
    start(1, 8);
    show("the second");
    for (i = 0; i < 3; i++) {
        if (!CheckIO((struct IORequest *)rd[i]))
            AbortIO((struct IORequest *)rd[i]);
        WaitIO((struct IORequest *)rd[i]);
    }
    CloseDevice((struct IORequest *)io);
    CloseWindow(w);
    CloseDevice((struct IORequest *)inp);
    return 0;
}
