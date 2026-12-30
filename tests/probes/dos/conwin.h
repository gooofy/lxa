/* For the probes of CON: windows with options (Task S23): which window a handle opened,
 * one line about it, and what the user does to it. */
#ifndef CONWIN_H
#define CONWIN_H

#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <clib/intuition_protos.h>
#include <inline/intuition.h>
#include "conkeys.h"

struct IntuitionBase *IntuitionBase;

#define KEY_BACKSLASH 0x0d
#define CON_WINDOWS 64
static struct Window *known[CON_WINDOWS];
static int nknown;

static struct Window *each_window(BOOL (*wanted)(struct Window *))
{
    struct Screen *s;
    struct Window *w, *found = NULL;
    ULONG lock = LockIBase(0);

    for (s = IntuitionBase->FirstScreen; s && !found; s = s->NextScreen)
        for (w = s->FirstWindow; w && !found; w = w->NextWindow)
            if (wanted(w))
                found = w;
    UnlockIBase(lock);
    return found;
}

static BOOL is_new(struct Window *w)
{
    int i;

    for (i = 0; i < nknown && known[i] != w; i++)
        ;
    return i == nknown;
}

static BOOL note(struct Window *w)
{
    if (is_new(w) && nknown < CON_WINDOWS)
        known[nknown++] = w;
    return FALSE;
}

/* the windows that are open now do not count from here on */
static void note_windows(void)
{
    nknown = 0;
    each_window(note);
}

/* the window that was opened since, NULL: none */
static struct Window *new_window(void)
{
    return each_window(is_new);
}

static void put_box(WORD x, WORD y, WORD w, WORD h)
{
    probe_dec(x);
    probe_ch('/');
    probe_dec(y);
    probe_ch('/');
    probe_dec(w);
    probe_ch('/');
    probe_dec(h);
}

static void put_gadgets(struct Window *w)
{
    struct Gadget *g;

    for (g = w->FirstGadget; g; g = g->NextGadget)
        switch (g->GadgetType & GTYP_SYSTYPEMASK) {
        case GTYP_SIZING: probe_s(" size"); break;
        case GTYP_WDRAGGING: probe_s(" drag"); break;
        case GTYP_WUPFRONT: probe_s(" depth"); break;
        case GTYP_WDOWNBACK: probe_s(" zoom"); break;
        case GTYP_CLOSE: probe_s(" close"); break;
        default: probe_s(" other");
        }
}

/* title, flags (without WFLG_WINDOWACTIVE), box, smallest size, gadgets */
static void put_window(struct Window *w)
{
    if (!w) {
        probe_s("no window\n");
        return;
    }
    probe_ch('"');
    probe_s(w->Title ? (char *)w->Title : "(NULL)");
    probe_s("\" ");
    probe_hex(w->Flags & ~WFLG_WINDOWACTIVE, 8);
    probe_ch(' ');
    put_box(w->LeftEdge, w->TopEdge, w->Width, w->Height);
    probe_s(" min ");
    probe_dec(w->MinWidth);
    probe_ch('/');
    probe_dec(w->MinHeight);
    put_gadgets(w);
    probe_ch('\n');
}

static void input_event(UBYTE class, UBYTE sub, UWORD code, UWORD qual, APTR addr)
{
    struct MsgPort *port = CreatePort(NULL, 0);
    struct IOStdReq *io = port ? (struct IOStdReq *)CreateExtIO(port, sizeof(*io)) : NULL;
    struct InputEvent ev;

    if (io && !OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0)) {
        ev.ie_NextEvent = NULL;
        ev.ie_Class = class;
        ev.ie_SubClass = sub;
        ev.ie_Code = code;
        ev.ie_Qualifier = qual;
        ev.ie_X = ev.ie_Y = 0;
        ev.ie_EventAddress = addr;
        io->io_Command = IND_WRITEEVENT;
        io->io_Data = &ev;
        io->io_Length = sizeof(ev);
        DoIO((struct IORequest *)io);
        CloseDevice((struct IORequest *)io);
    }
    if (io)
        DeleteExtIO((struct IORequest *)io);
    if (port)
        DeletePort(port);
}

static void click(struct Window *w, WORD x, WORD y)
{
    struct IEPointerPixel pp;

    pp.iepp_Screen = w->WScreen;
    pp.iepp_Position.X = w->LeftEdge + x;
    pp.iepp_Position.Y = w->TopEdge + y;
    input_event(IECLASS_NEWPOINTERPOS, IESUBCLASS_PIXEL, IECODE_NOBUTTON, 0, &pp);
    Delay(3);
    input_event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, NULL);
    Delay(3);
    input_event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, NULL);
    Delay(10);
}

static void click_close(struct Window *w)
{
    click(w, 8, 5);
}

static void key(UWORD code, UWORD qual)
{
    input_event(IECLASS_RAWKEY, 0, code, qual, NULL);
    input_event(IECLASS_RAWKEY, 0, code | IECODE_UP_PREFIX, qual, NULL);
    Delay(5);
}

#endif
