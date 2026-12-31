/*
 * Probe (Task S12i): a program draws over the cursor of its console unit, as
 * GFA-BASIC does with its menu line; then the window becomes inactive and active
 * again.  What is in the cursor's cell?
 * rdd: original look (prints the glyphs under and beside the cursor, pixel by pixel)
 * rdd: the look is in (?<=^  A: ).*
 */
#include <exec/types.h>
#include <exec/io.h>
#include <devices/conunit.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/alib_protos.h>
#include "idump.h"

struct Library *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;

static struct IOStdReq *io;
static struct Window *w;

static void con(const char *s)
{
    io->io_Command = CMD_WRITE;
    io->io_Data = (APTR)s;
    io->io_Length = -1;
    DoIO((struct IORequest *)io);
}

/* the first lines of the first cells of row 0 */
static void cell(const char *label)
{
    WORD x, y;

    probe_s("  ");
    probe_s(label);
    probe_ch(':');
    for (y = 0; y < 2; y++)
    {
        probe_ch(' ');
        for (x = 0; x < 16; x++)
            probe_ch('0' + ReadPixel(w->RPort, w->BorderLeft + x, w->BorderTop + y));
    }
    probe_ch('\n');
}

static void run(const char *name, LONG unit, WORD over, const char *text)
{
    static struct TagItem other[] = { { WA_Left, 300 }, { WA_Top, 100 }, { WA_Width, 100 }, { WA_Height, 40 },
                                      { WA_Activate, TRUE }, { TAG_END } };
    struct Window *o;

    probe_s(name);
    probe_ch('\n');
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 60, WA_Activate, TRUE, TAG_END);
    if (!w)
        return;
    Delay(10);
    io->io_Data = (APTR)w;
    io->io_Length = sizeof(struct Window);
    if (OpenDevice((STRPTR)"console.device", unit, (struct IORequest *)io, 0))
        return;
    cell("opened");
    if (text)
    {
        con(text);
        cell("text");
    }
    if (over >= 0)
    {
        SetAPen(w->RPort, over);
        RectFill(w->RPort, w->BorderLeft, w->BorderTop, w->BorderLeft + 60, w->BorderTop + 7);
        cell("drawn over");
    }
    o = OpenWindowTagList(NULL, other);
    Delay(10);
    cell("inactive");
    CloseWindow(o);
    ActivateWindow(w);
    Delay(10);
    cell("active");
    con("A");
    cell("A");
    CloseDevice((struct IORequest *)io);
    CloseWindow(w);
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    io = (struct IOStdReq *)CreateIORequest(port, sizeof(*io));
    run("cursor", CONU_STANDARD, -1, NULL);
    run("drawn over in pen 1", CONU_STANDARD, 1, NULL);
    run("drawn over in pen 0", CONU_STANDARD, 0, NULL);
    run("drawn over in pen 2", CONU_STANDARD, 2, NULL);
    run("CONU_CHARMAP, drawn over in pen 1", CONU_CHARMAP, 1, NULL);
    run("cursor off, drawn over in pen 1", CONU_STANDARD, 1, "\x9b" "0 p");
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
