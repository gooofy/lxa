/*
 * Probe (Task S12i): who repairs a simple refresh window with a console unit when
 * a window over it has closed.  GFA-BASIC has a CONU_STANDARD unit in its editor's
 * window and draws the text of a loaded file as soon as its file requester is closed.
 * For each kind of unit: the text of the unit, what the program had drawn, what it draws at once
 * after the damage, the layer's damage, and the messages; and the same with the
 * window made smaller and larger, by whole characters.
 */
#include <exec/types.h>
#include <exec/io.h>
#include <devices/conunit.h>
#include <graphics/gfx.h>
#include <graphics/layers.h>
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

/* the pens in each of six cells of a text row */
static void row(const char *label, WORD r)
{
    WORD c, x, y, pen;

    probe_s("  ");
    probe_s(label);
    for (c = 2; c < 8; c++)
    {
        UBYTE seen = 0;

        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++)
                seen |= 1 << (ReadPixel(w->RPort, w->BorderLeft + c * 8 + x, w->BorderTop + r * 8 + y) & 3);
        probe_ch(' ');
        for (pen = 0; pen < 4; pen++)
            if (seen & (1 << pen))
                probe_ch('0' + pen);
    }
    probe_ch('\n');
}

static void state(const char *label)
{
    struct IntuiMessage *m;

    probe_s(" ");
    probe_s(label);
    probe_ch(':');
    if (w->WLayer->Flags & LAYERREFRESH)
        probe_s(" LAYERREFRESH");
    if (w->WLayer->DamageList && w->WLayer->DamageList->RegionRectangle)
        probe_s(" damage");
    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort)))
    {
        if (m->Class == IDCMP_REFRESHWINDOW)
            probe_s(" REFRESHWINDOW");
        ReplyMsg((struct Message *)m);
    }
    probe_ch('\n');
    row("unit's text  ", 1);
    row("drawn before ", 2);
    row("drawn after  ", 3);
}

static void box(WORD r)
{
    SetAPen(w->RPort, 2);
    RectFill(w->RPort, w->BorderLeft + 16, w->BorderTop + r * 8, w->BorderLeft + 63, w->BorderTop + r * 8 + 7);
}

static void run(const char *name, LONG unit, ULONG refresh, ULONG idcmp)
{
    static const char text[] = "\nabHHHHHHcd";
    struct Window *o;
    struct Message *m;

    P_SECTION(name);
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 80, refresh, TRUE,
                       WA_SizeGadget, TRUE, WA_MinWidth, 40, WA_IDCMP, idcmp, WA_Activate, TRUE, TAG_END);
    if (!w)
        return;
    Delay(10);
    io->io_Data = (APTR)w;
    io->io_Length = sizeof(struct Window);
    if (unit != -1 && OpenDevice((STRPTR)"console.device", unit, (struct IORequest *)io, 0))
        return;
    if (unit != -1)
    {
        io->io_Command = CMD_WRITE;
        io->io_Data = (APTR)text;
        io->io_Length = -1;
        DoIO((struct IORequest *)io);
    }
    box(2);
    state("before");
    o = OpenWindowTags(NULL, WA_Left, w->LeftEdge + w->BorderLeft + 32, WA_Top, 25, WA_Width, 100, WA_Height, 60, TAG_END);
    Delay(10);
    SetTaskPri(FindTask(NULL), 21);     /* above whoever repairs the window */
    CloseWindow(o);
    box(3);
    SetTaskPri(FindTask(NULL), 0);
    Delay(20);
    state("uncovered");
    BeginRefresh(w);
    EndRefresh(w, TRUE);
    if (unit == CONU_STANDARD)      /* the other one lays out its text anew */
    {
        SizeWindow(w, -138, 0);
        Delay(20);
        SizeWindow(w, 138, 0);
        Delay(20);
        while ((m = GetMsg(w->UserPort)))       /* 3.1 has one more, for the smaller size */
            ReplyMsg(m);
        state("smaller and larger");
    }
    if (unit != -1)
        CloseDevice((struct IORequest *)io);
    CloseWindow(w);
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    WORD i;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    io = (struct IOStdReq *)CreateIORequest(port, sizeof(*io));
    for (i = 0; i < 2; i++)
    {
        ULONG id = i ? IDCMP_REFRESHWINDOW : IDCMP_CLOSEWINDOW;

        run(i ? "no unit, IDCMP_REFRESHWINDOW" : "no unit", -1, WA_SimpleRefresh, id);
        run(i ? "CONU_STANDARD, IDCMP_REFRESHWINDOW" : "CONU_STANDARD", CONU_STANDARD, WA_SimpleRefresh, id);
        if (!i)
            run("CONU_CHARMAP", CONU_CHARMAP, WA_SimpleRefresh, id);
    }
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
