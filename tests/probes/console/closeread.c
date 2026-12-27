/*
 * Probe (Phase 282): CloseDevice() while a CMD_READ waits at the unit: is the
 * read answered?  (It is not touched afterwards: the unit is gone.)
 */
#include "conmap.h"

int main(void)
{
    static UBYTE buf[8];
    static struct IOStdReq rd;
    struct MsgPort *port;

    if (!cm_init())
        return 20;
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 45,
                       WA_Title, (ULONG)"C", WA_Activate, TRUE, TAG_END);
    port = CreateMsgPort();
    if (!w || !port)
        return 20;
    Delay(25);
    io->io_Data = (APTR)w;
    io->io_Length = sizeof(struct Window);
    if (OpenDevice((STRPTR)"console.device", CONU_STANDARD, (struct IORequest *)io, 0))
        return 20;
    rd = *io;
    rd.io_Message.mn_ReplyPort = port;
    rd.io_Command = CMD_READ;
    rd.io_Data = (APTR)buf;
    rd.io_Length = sizeof(buf);
    SendIO((struct IORequest *)&rd);
    P_BOOL("answered before CloseDevice()", CheckIO((struct IORequest *)&rd) != NULL);
    CloseDevice((struct IORequest *)io);
    Delay(10);
    P_BOOL("answered after it", CheckIO((struct IORequest *)&rd) != NULL);
    P_BOOL("a message at its port", GetMsg(port) != NULL);
    P_LONG("io_Error", rd.io_Error);
    CloseWindow(w);
    return 0;
}
