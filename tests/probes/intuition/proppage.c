/*
 * Probe (Task S12i): how far a click beside the knob of a proportional gadget moves
 * it: the pot after each of several clicks below the knob, then above it, for
 * bodies as programs calculate them from a list's length.
 */
#include <exec/types.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase = NULL;

static struct Window *w;
static struct IOStdReq *inp;
static struct PropInfo pi;
static struct Image im;
static struct Gadget g;

static void event(UBYTE class, UWORD code, UWORD qual, WORD x, WORD y)
{
    static struct InputEvent ie;
    static struct IEPointerPixel pp;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = class;
    ie.ie_Code = code;
    ie.ie_Qualifier = qual;
    if (class == IECLASS_NEWPOINTERPOS) {
        pp.iepp_Screen = w->WScreen;
        pp.iepp_Position.X = w->LeftEdge + x;
        pp.iepp_Position.Y = w->TopEdge + y;
        ie.ie_SubClass = IESUBCLASS_PIXEL;
        ie.ie_EventAddress = (APTR)&pp;
    }
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ie;
    inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)inp);
}

static void click(WORD y)
{
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, 25, y);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, 0, 0);
    Delay(1);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    Delay(1);
    probe_ch(' ');
    probe_dec(pi.VertPot);
}

static void pages(UWORD body, WORD n)
{
    WORD i;

    NewModifyProp(&g, w, NULL, pi.Flags, 0, 0, 0xffff, body, 1);
    ps_kv("body", body);
    probe_ch(':');
    for (i = 0; i < n; i++)
        click(20 + 79);
    probe_s(" |");
    for (i = 0; i < n; i++)
        click(20);
    probe_ch('\n');
}

int main(void)
{
    static const UWORD bodies[] = { 1, 100, 1000, 4096, 6000, 8192, 10000, 13107, 13943, 13944, 16384, 20000, 21845,
                                    26214, 30000, 32767, 32768, 40000, 50000, 65534, 65535 };
    struct MsgPort *port;
    WORD i;

    IntuitionBase = OpenLibrary("intuition.library", 37);
    port = CreateMsgPort();
    inp = (struct IOStdReq *)CreateIORequest(port, sizeof(*inp));
    if (!IntuitionBase || !inp || OpenDevice("input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    g.LeftEdge = g.TopEdge = 20;
    g.Width = 12;
    g.Height = 80;
    g.Activation = GACT_IMMEDIATE | GACT_RELVERIFY;
    g.GadgetType = GTYP_PROPGADGET;
    g.GadgetRender = (APTR)&im;
    g.SpecialInfo = (APTR)&pi;
    pi.Flags = AUTOKNOB | FREEVERT | PROPNEWLOOK;
    w = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 30, WA_Width, 100, WA_Height, 120, WA_Title, (ULONG)"R",
                       WA_Activate, TRUE, WA_Gadgets, (ULONG)&g, TAG_END);
    if (!w)
        return 20;
    Delay(20);
    for (i = 0; i < (WORD)(sizeof(bodies) / sizeof(bodies[0])); i++)
        pages(bodies[i], 5);
    pi.Flags &= ~PROPNEWLOOK;
    pages(13944, 5);
    CloseWindow(w);
    CloseDevice((struct IORequest *)inp);
    DeleteIORequest((struct IORequest *)inp);
    DeleteMsgPort(port);
    CloseLibrary(IntuitionBase);
    return 0;
}
