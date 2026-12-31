/*
 * Probe (Phase 281): when console.device shows its cursor - always, not only
 * while a read is pending - and what it looks like in the active and in an
 * inactive window.  KickPascal's compiler prints while a read is pending.
 * rdd: original look (prints the glyphs under and beside the cursor, pixel by pixel)
 * rdd: the look is in ^  [0-3]{16}$ under after a write|on a character|italic|row|after activation|^cursor( off| on)?$|it left|after deactivation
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
static struct Window *w;

static void con(const char *s)
{
    io->io_Command = CMD_WRITE;
    io->io_Data = (APTR)s;
    io->io_Length = -1;
    DoIO((struct IORequest *)io);
}

/* the pens of character cells col..col+n-1 of a row: which ones each cell has, whatever
 * the glyphs look like (3 is the cursor, 0 and 3 a ghosted one), then all pixels, one
 * text line per raster line */
static void cells(const char *label, WORD row, WORD col, WORD n)
{
    WORD x, y, c, pen;

    probe_s(label);
    probe_s("\n  pens");
    for (c = 0; c < n; c++) {
        UBYTE seen = 0;

        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++)
                seen |= 1 << (ReadPixel(w->RPort, w->BorderLeft + (col + c) * 8 + x,
                                        w->BorderTop + row * 8 + y) & 3);
        probe_ch(' ');
        for (pen = 0; pen < 4; pen++)
            if (seen & (1 << pen))
                probe_ch('0' + pen);
    }
    probe_ch('\n');
    for (y = 0; y < 8; y++) {
        probe_s("  ");
        for (x = 0; x < n * 8; x++)
            probe_ch('0' + ReadPixel(w->RPort, w->BorderLeft + col * 8 + x,
                                     w->BorderTop + row * 8 + y));
        probe_ch('\n');
    }
}

/* an inactive window at an odd position: is the pattern the window's? */
static void ghost(const char *name, WORD left, WORD top, ULONG gzz)
{
    struct Window *save = w;
    WORD x, y, x0, y0;

    P_SECTION(name);
    w = OpenWindowTags(NULL, WA_Left, left, WA_Top, top, WA_Width, 160, WA_Height, 40,
                       WA_Title, (ULONG)"Ghost", WA_DragBar, TRUE,
                       WA_GimmeZeroZero, gzz, TAG_END);
    if (!w)
        return;
    io->io_Data = (APTR)w;
    io->io_Length = sizeof(struct Window);
    if (!OpenDevice((STRPTR)"console.device", CONU_STANDARD, (struct IORequest *)io, 0)) {
        x0 = gzz ? 0 : w->BorderLeft;
        y0 = gzz ? 0 : w->BorderTop;
        for (y = 0; y < 2; y++) {
            probe_s("  ");
            for (x = 0; x < 8; x++)
                probe_ch('0' + ReadPixel(w->RPort, x0 + x, y0 + y));
            probe_ch('\n');
        }
        CloseDevice((struct IORequest *)io);
    }
    CloseWindow(w);
    w = save;
}

int main(void)
{
    struct MsgPort *port;
    struct Window *other;
    struct IOStdReq *rd;
    UBYTE key[4];

    IntuitionBase = OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    if (!IntuitionBase || !GfxBase)
        return 20;
    port = CreateMsgPort();
    io = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq));
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 60,
                       WA_Title, (ULONG)"Cursor", WA_DragBar, TRUE, WA_Activate, TRUE, TAG_END);
    other = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 100, WA_Width, 200, WA_Height, 40,
                       WA_Title, (ULONG)"Other", WA_DragBar, TRUE, TAG_END);
    if (!w || !other)
        return 20;
    Delay(25);
    io->io_Data = (APTR)w;
    io->io_Length = sizeof(struct Window);
    if (OpenDevice((STRPTR)"console.device", CONU_STANDARD, (struct IORequest *)io, 0))
        return 20;

    P_SECTION("active window, no read pending");
    P_BOOL("active", w->Flags & WFLG_WINDOWACTIVE);
    cells("after OpenDevice", 0, 0, 2);
    con("H");
    cells("after a write", 0, 0, 2);
    con("\b");
    cells("cursor on a character", 0, 0, 2);
    con("\2333;33;42m");
    cells("other pens and italic", 0, 0, 2);
    con("\2330m");
    con("\2330 p");
    cells("cursor off", 0, 0, 2);
    con("\233 p");
    cells("cursor on", 0, 0, 2);

    P_SECTION("while a read is pending");
    rd = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq));
    *rd = *io;
    rd->io_Message.mn_ReplyPort = CreateMsgPort();
    rd->io_Command = CMD_READ;
    rd->io_Data = (APTR)key;
    rd->io_Length = 1;
    SetAPen(w->RPort, 2);
    SetDrMd(w->RPort, JAM1);
    SendIO((struct IORequest *)rd);
    Delay(5);
    cells("cursor", 0, 0, 2);
    con("\fA\r\nB\r\n");
    Delay(5);
    cells("row 1", 0, 0, 2);
    cells("row 2", 1, 0, 2);
    cells("row 3", 2, 0, 2);
    P_LONG("the window's FgPen", w->RPort->FgPen);
    P_LONG("the window's DrawMode", w->RPort->DrawMode);
    AbortIO((struct IORequest *)rd);
    WaitIO((struct IORequest *)rd);
    cells("read aborted", 2, 0, 2);
    DeleteMsgPort(rd->io_Message.mn_ReplyPort);
    DeleteIORequest((struct IORequest *)rd);
    con("\fH\b");

    P_SECTION("inactive window");
    ActivateWindow(other);
    Delay(25);
    P_BOOL("active", w->Flags & WFLG_WINDOWACTIVE);
    cells("after deactivation", 0, 0, 2);
    con("\2332;2HX");
    cells("the cell it left", 0, 0, 2);
    cells("after a write", 1, 1, 2);
    ActivateWindow(w);
    Delay(25);
    P_BOOL("active", w->Flags & WFLG_WINDOWACTIVE);
    cells("after activation", 1, 1, 2);

    P_SECTION("cursor and scrolling");
    con("\f1\r\n2\r\n3\r\n4\r\n5\r\n6");
    cells("last row", 4, 0, 2);
    con("\r\n");
    cells("last row after a line feed", 4, 0, 2);
    cells("row above", 3, 0, 2);
    CloseDevice((struct IORequest *)io);
    cells("last row after CloseDevice", 4, 0, 2);

    ghost("inactive window at 301,20", 301, 20, FALSE);
    ghost("inactive window at 300,21", 300, 21, FALSE);
    ghost("inactive GimmeZeroZero window at 301,20", 301, 20, TRUE);
    CloseWindow(other);
    CloseWindow(w);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
