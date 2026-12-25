/*
 * conmap.h - helpers of the console probes: a console unit on a window and a
 * character map of what is on screen.  Text uses only H and E, whose cells are
 * told apart by three pixels, so a map is cheap on the reference too:
 *   .  empty      H E  the letter      lower case or #  the same under the cursor
 */
#ifndef LXA_CONMAP_H
#define LXA_CONMAP_H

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
static struct ConUnit *cu;
static LONG cm_unit = CONU_STANDARD;     /* the unit con_open() asks for */

static int cm_init(void)
{
    IntuitionBase = OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    if (!IntuitionBase || !GfxBase)
        return 0;
    io = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    return io != NULL;
}

static void cm_exit(void)
{
    struct MsgPort *port = io->io_Message.mn_ReplyPort;

    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary(IntuitionBase);
}

static void con(const char *s)
{
    io->io_Command = CMD_WRITE;
    io->io_Data = (APTR)s;
    io->io_Length = -1;
    DoIO((struct IORequest *)io);
}

static int con_open(void)
{
    io->io_Data = (APTR)w;
    io->io_Length = sizeof(struct Window);
    if (OpenDevice((STRPTR)"console.device", cm_unit, (struct IORequest *)io, 0)) {
        probe_s("no console\n");
        return 0;
    }
    cu = (struct ConUnit *)io->io_Unit;
    return 1;
}

static void con_close(void)
{
    CloseDevice((struct IORequest *)io);
}

static LONG cm_x0(void) { return w->Flags & WFLG_GIMMEZEROZERO ? 0 : w->BorderLeft; }
static LONG cm_y0(void) { return w->Flags & WFLG_GIMMEZEROZERO ? 0 : w->BorderTop; }

/* the whole cells of the window's interior, rows separated by '|' */
static void con_map(void)
{
    LONG cols = (w->Width - w->BorderLeft - w->BorderRight) / 8;
    LONG rows = (w->Height - w->BorderTop - w->BorderBottom) / 8;
    LONG r, c, x, y, cur, stem;

    probe_ch(' ');
    for (r = 0; r < rows; r++) {
        if (r)
            probe_ch('|');
        for (c = 0; c < cols; c++) {
            x = cm_x0() + c * 8;
            y = cm_y0() + r * 8;
            cur = ReadPixel(w->RPort, x, y + 7) != 0;
            stem = ReadPixel(w->RPort, x + 1, y + 3) == (cur ? 2 : 1);
            if (!stem)
                probe_ch(cur ? '#' : '.');
            else if (ReadPixel(w->RPort, x + 4, y) == (cur ? 2 : 1))
                probe_ch(cur ? 'e' : 'E');
            else
                probe_ch(cur ? 'h' : 'H');
        }
    }
}

/* the answer to CSI 6n */
static void con_report(void)
{
    static char buf[32];
    LONG i;

    con("\2336n");
    io->io_Command = CMD_READ;
    io->io_Data = (APTR)buf;
    io->io_Length = sizeof(buf);
    DoIO((struct IORequest *)io);
    probe_s(" report=");
    for (i = 0; i < (LONG)io->io_Actual; i++)
        if ((UBYTE)buf[i] == 0x9b)
            probe_s("CSI");
        else
            probe_ch(buf[i]);
}

static void con_state(const char *label)
{
    probe_s(label);
    ps_kv("XCP", cu->cu_XCP);
    ps_kv("YCP", cu->cu_YCP);
    ps_kv("XCCP", cu->cu_XCCP);
    ps_kv("YCCP", cu->cu_YCCP);
    con_map();
    probe_ch('\n');
}

#endif
