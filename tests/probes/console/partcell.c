/*
 * Probe (Phase 281): a console unit in a window whose interior is not a whole
 * number of character cells: the unit's extents, and which pixels the erase,
 * insert, delete and scroll functions touch in the partial cells at the right
 * and bottom edges.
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

/* fill the interior with pen 1, write s and report what became pen 0 */
static void filled(const char *label, struct Window *w, WORD x0, WORD y0,
                   WORD x1, WORD y1, const char *s)
{
    WORD x, y, l = 9999, t = 9999, r = -1, b = -1;
    LONG n = 0;

    SetAPen(w->RPort, 1);
    RectFill(w->RPort, x0, y0, x1, y1);
    con(s);
    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++)
            if (ReadPixel(w->RPort, x, y) == 0) {
                n++;
                if (x < l) l = x;
                if (x > r) r = x;
                if (y < t) t = y;
                if (y > b) b = y;
            }
    probe_s(label);
    probe_s(" clears ");
    probe_dec(l); probe_ch(','); probe_dec(t); probe_ch('-');
    probe_dec(r); probe_ch(','); probe_dec(b);
    probe_s(" pixels "); probe_dec(n); probe_ch('\n');
}

static void unit(struct ConUnit *cu)
{
    P_LONG("cu_XMax", cu->cu_XMax);
    P_LONG("cu_YMax", cu->cu_YMax);
    P_LONG("cu_XROrigin", cu->cu_XROrigin);
    P_LONG("cu_YROrigin", cu->cu_YROrigin);
    P_LONG("cu_XRExtant", cu->cu_XRExtant);
    P_LONG("cu_YRExtant", cu->cu_YRExtant);
}

static void run(const char *name, ULONG gzz)
{
    struct Window *w;
    WORD x0, y0, x1, y1;

    P_SECTION(name);
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 129, WA_Height, 66,
                       WA_Title, (ULONG)"Con", WA_DragBar, TRUE,
                       WA_GimmeZeroZero, gzz, TAG_END);
    if (!w) {
        probe_s("no window\n");
        return;
    }
    io->io_Data = (APTR)w;
    io->io_Length = sizeof(struct Window);
    if (OpenDevice((STRPTR)"console.device", CONU_STANDARD, (struct IORequest *)io, 0)) {
        probe_s("no console\n");
        CloseWindow(w);
        return;
    }
    x0 = gzz ? 0 : w->BorderLeft;
    y0 = gzz ? 0 : w->BorderTop;
    x1 = x0 + w->Width - w->BorderLeft - w->BorderRight - 1;
    y1 = y0 + w->Height - w->BorderTop - w->BorderBottom - 1;
    P_LONG("interior width", x1 - x0 + 1);
    P_LONG("interior height", y1 - y0 + 1);
    unit((struct ConUnit *)io->io_Unit);
    con("\2330 p");                             /* cursor off */

    filled("form feed", w, x0, y0, x1, y1, "\f");
    filled("erase to end of line, row 2", w, x0, y0, x1, y1, "\2332;3H\233K");
    filled("erase to end of display, row 2", w, x0, y0, x1, y1, "\2332;3H\233J");
    filled("insert line, row 2", w, x0, y0, x1, y1, "\2332;1H\233L");
    filled("delete line, row 2", w, x0, y0, x1, y1, "\2332;1H\233M");
    filled("scroll up", w, x0, y0, x1, y1, "\2331;1H\233S");
    filled("scroll down", w, x0, y0, x1, y1, "\2331;1H\233T");
    filled("insert character, row 2", w, x0, y0, x1, y1, "\2332;3H\233@");
    filled("delete character, row 2", w, x0, y0, x1, y1, "\2332;3H\233P");
    CloseDevice((struct IORequest *)io);
    CloseWindow(w);
}

int main(void)
{
    struct MsgPort *port;

    IntuitionBase = OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    if (!IntuitionBase || !GfxBase)
        return 20;
    port = CreateMsgPort();
    io = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq));
    run("plain window", FALSE);
    run("GimmeZeroZero window", TRUE);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
