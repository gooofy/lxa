/*
 * Probe (Phase 281): what a line feed does to the column in a console unit:
 * by default, and after "set/reset linefeed-newline mode" (CSI 20h, CSI 20l)
 * and a terminal reset.  KickPascal's compiler ends its messages with LF only.
 */
#include <exec/types.h>
#include <exec/io.h>
#include <devices/conunit.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <clib/alib_protos.h>
#include "idump.h"

struct Library *IntuitionBase;
struct GfxBase *GfxBase;

static struct IOStdReq *io;

static void con(const char *s)
{
    io->io_Command = CMD_WRITE;
    io->io_Data = (APTR)s;
    io->io_Length = -1;
    DoIO((struct IORequest *)io);
}

/* write s, then print the unit's cursor position (cu_XCP, cu_YCP) */
static void pos(const char *label, struct ConUnit *cu, const char *s)
{
    con(s);
    probe_s(label);
    ps_kv("column", cu->cu_XCP);
    ps_kv("row", cu->cu_YCP);
    probe_ch('\n');
}

int main(void)
{
    struct MsgPort *port;
    struct Window *w;
    struct ConUnit *cu;

    IntuitionBase = OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    if (!IntuitionBase || !GfxBase)
        return 20;
    port = CreateMsgPort();
    io = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq));
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 60,
                       WA_Title, (ULONG)"Con", WA_DragBar, TRUE, TAG_END);
    if (!w)
        return 20;
    io->io_Data = (APTR)w;
    io->io_Length = sizeof(struct Window);
    if (OpenDevice((STRPTR)"console.device", CONU_STANDARD, (struct IORequest *)io, 0))
        return 20;
    cu = (struct ConUnit *)io->io_Unit;

    P_SECTION("line feed");
    pos("default, LF", cu, "\fabc\n");
    pos("default, CR", cu, "\fabc\r");
    pos("default, vertical tab", cu, "\f\nabc\013");
    pos("default, index", cu, "\fabc\204");
    pos("default, next line", cu, "\fabc\205");
    pos("default, LF in the last row", cu, "\f1\n2\n3\n4\n5\nabc\n");
    pos("CSI 20l, LF", cu, "\f\23320labc\n");
    pos("CSI 20l, LF in the last row", cu, "\f\n\n\n\n\n\nabc\n");
    pos("CSI 20h, LF", cu, "\f\23320habc\n");
    pos("CSI 20l, reset, LF", cu, "\f\23320l\033c\fabc\n");

    CloseDevice((struct IORequest *)io);
    CloseWindow(w);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
