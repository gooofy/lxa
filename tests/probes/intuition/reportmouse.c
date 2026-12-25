/*
 * Probe (Phase 281): when a window with IDCMP_MOUSEMOVE hears of pointer
 * moves: WFLG_REPORTMOUSE, or an active gadget with GACT_FOLLOWMOUSE.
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

struct Library *IntuitionBase;

static struct Window *w;
static struct IOStdReq *inp;
static struct PropInfo pi[2] = { { FREEHORIZ | AUTOKNOB, 0x8000, 0, 0x2000, 0xffff }, { FREEHORIZ | AUTOKNOB, 0x8000, 0, 0x2000, 0xffff } };
static struct Image im[2];
static struct Gadget g[4];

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
    Delay(4);
}

static void go(WORD x, WORD y)
{
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, x, y);
}

static void messages(void)
{
    struct IntuiMessage *m;

    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        probe_ch(' ');
        probe_s(m->Class == IDCMP_GADGETDOWN ? "down" : m->Class == IDCMP_GADGETUP ? "up" :
                m->Class == IDCMP_MOUSEBUTTONS ? "button" : m->Class == IDCMP_MOUSEMOVE ? "move" : "other");
        if (m->Class == IDCMP_MOUSEMOVE)
            probe_s(!m->IAddress ? "(NULL)" : m->IAddress == (APTR)w ? "(window)" :
                    (struct Gadget *)m->IAddress >= g && (struct Gadget *)m->IAddress < g + 4 ? "(gadget)" : "(other)");
        ReplyMsg((struct Message *)m);
    }
    probe_s(" |");
}

/* point at it, press, two moves, release, one more move */
static void drag(const char *label, WORD x, WORD y)
{
    probe_s(label);
    probe_ch(':');
    go(x, y);
    messages();
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, 0, 0);
    messages();
    go(x + 8, y);
    messages();
    go(x + 16, y);
    messages();
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    messages();
    go(x + 20, y);
    messages();
    probe_ch('\n');
}

int main(void)
{
    WORD i, k;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    for (i = 0; i < 4; i++) {
        g[i].NextGadget = i < 3 ? &g[i + 1] : NULL;
        g[i].LeftEdge = 20;
        g[i].TopEdge = 20 + i * 20;
        g[i].Width = 100;
        g[i].Height = 12;
        g[i].Activation = GACT_IMMEDIATE | GACT_RELVERIFY | (i & 1 ? GACT_FOLLOWMOUSE : 0);
        g[i].GadgetType = i < 2 ? GTYP_BOOLGADGET : GTYP_PROPGADGET;
        if (i >= 2) {
            g[i].SpecialInfo = &pi[i - 2];
            g[i].GadgetRender = &im[i - 2];
        }
    }
    w = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 30, WA_Width, 240, WA_Height, 130, WA_Title, (ULONG)"R",
                       WA_Activate, TRUE, WA_Gadgets, (ULONG)g,
                       WA_IDCMP, IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE, TAG_END);
    if (!w)
        return 20;
    Delay(20);
    for (k = 0; k < 2; k++) {
        probe_s(k ? "WFLG_REPORTMOUSE\n" : "without\n");
        drag("no gadget", 160, 60);
        drag("bool", 40, 26);
        drag("bool, GACT_FOLLOWMOUSE", 40, 46);
        for (i = 2; i < 4; i++)                 /* the knob back to the middle */
            NewModifyProp(&g[i], w, NULL, pi[i - 2].Flags, 0x8000, 0, 0x2000, 0xffff, 1);
        drag("knob", 70, 66);
        drag("knob, GACT_FOLLOWMOUSE", 70, 86);
        ReportMouse(TRUE, w);
    }
    CloseWindow(w);
    CloseDevice((struct IORequest *)inp);
    return 0;
}
