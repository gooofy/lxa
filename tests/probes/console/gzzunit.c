/*
 * Probe (Phase 281): where console.device draws in a GIMMEZEROZERO window.
 * window->RPort is then the inner layer, whose origin is already inside the
 * borders, so the unit's raster starts at 0,0 and not at BorderLeft,BorderTop.
 * KickPascal mixes console output with its own Text() at the same cells.
 *
 * Every case runs on a plain and on a GIMMEZEROZERO window of the same size.
 * The interior is a whole number of character cells (partcell.c has the rest).
 * Pixels are read through window->RPort, the coordinates a program uses.
 * rdd: original look (prints numbers of text pixels)
 * rdd: the look is in pixels [1-9]\d*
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

/* bounding box and number of the pixels that are not pen 0 */
static void ink(const char *label, struct Window *w, WORD x0, WORD y0, WORD x1, WORD y1)
{
    WORD x, y, l = 9999, t = 9999, r = -1, b = -1;
    LONG n = 0;

    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++)
            if (ReadPixel(w->RPort, x, y) > 0) {
                n++;
                if (x < l) l = x;
                if (x > r) r = x;
                if (y < t) t = y;
                if (y > b) b = y;
            }
    probe_s(label);
    probe_s(" = ");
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
    struct ConUnit *cu;
    WORD x0, y0, x1, y1;

    P_SECTION(name);
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 142, WA_Height, 61,
                       WA_Title, (ULONG)"Con", WA_DragBar, TRUE, WA_CloseGadget, TRUE,
                       WA_SizeGadget, TRUE, WA_MinWidth, 60, WA_MinHeight, 40,
                       WA_MaxWidth, 300, WA_MaxHeight, 150,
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
    cu = (struct ConUnit *)io->io_Unit;
    x0 = gzz ? 0 : w->BorderLeft;
    y0 = gzz ? 0 : w->BorderTop;
    x1 = x0 + w->Width - w->BorderLeft - w->BorderRight - 1;
    y1 = y0 + w->Height - w->BorderTop - w->BorderBottom - 1;
    unit(cu);
    con("\2330 p");                             /* cursor off */
    con("H");
    ink("H at the home position", w, x0, y0, x1, y1);
    con("\2333;4HH");
    ink("H at row 3, column 4", w, x0, y0, x1, y1);

    /* the program clears that cell itself, as KickPascal's editor does */
    SetAPen(w->RPort, 0);
    RectFill(w->RPort, x0 + 24, y0 + 16, x0 + 31, y0 + 23);
    ink("cell cleared by the program", w, x0, y0, x1, y1);

    /* erase functions on an area the program filled */
    SetAPen(w->RPort, 1);
    RectFill(w->RPort, x0, y0, x1, y1);
    con("\2332;3H\233K");
    ink("erased to end of line: row 1", w, x0, y0, x1, y0 + 7);
    ink("erased to end of line: row 2", w, x0, y0 + 8, x1, y0 + 15);
    ink("erased to end of line: row 3", w, x0, y0 + 16, x1, y0 + 23);
    con("\f");
    ink("form feed", w, x0, y0, x1, y1);

    con("A\r\nB\r\nC\r\nD\r\nE\r\nF\r\nG\r\nH");
    ink("eight lines, scrolled", w, x0, y0, x1, y1);
    con("\2331;1H\233L");
    ink("line inserted", w, x0, y0, x1, y1);
    con("\2331;1H\233M\233M");
    ink("two lines deleted", w, x0, y0, x1, y1);

    SizeWindow(w, 40, 24);
    Delay(25);
    con("\f");
    unit(cu);
    con("\2337;17HH");
    ink("enlarged, H at row 7, column 17", w, x0, y0, x1 + 40, y1 + 24);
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
