/*
 * Probe (Phase 281): when a window with IDCMP_MOUSEMOVE hears of pointer
 * moves: WFLG_REPORTMOUSE, or an active gadget with GACT_FOLLOWMOUSE; also
 * when the pointer leaves the gadget and the window, and which one of two
 * windows hears of them.
 */
#include <exec/types.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/gadtools_protos.h>
#include <libraries/gadtools.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GadToolsBase;

static struct Window *w, *other;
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
    Delay(2);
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

/* the moves (and what else) a window heard of, with their positions; a GadTools
 * message shows the gadget's level in Code */
static void heard(const char *who, struct Window *win, BOOL gt)
{
    struct IntuiMessage *m;

    probe_ch(' ');
    probe_s(who);
    probe_ch(':');
    while ((m = gt ? GT_GetIMsg(win->UserPort) : (struct IntuiMessage *)GetMsg(win->UserPort))) {
        probe_ch(' ');
        probe_s(m->Class == IDCMP_GADGETDOWN ? "down" : m->Class == IDCMP_GADGETUP ? "up" :
                m->Class == IDCMP_MOUSEBUTTONS ? "button" : m->Class == IDCMP_MOUSEMOVE ? "move" : "other");
        if (m->Class == IDCMP_MOUSEMOVE) {
            probe_s(m->IAddress == (APTR)win ? "(window" : "(gadget");
            if (gt && m->IAddress != (APTR)win)
                ps_kv("level", m->Code);
            ps_kv("x", m->MouseX);
            ps_kv("y", m->MouseY);
            probe_ch(')');
        }
        if (gt)
            GT_ReplyIMsg(m);
        else
            ReplyMsg((struct Message *)m);
    }
}

/* press at (x, y), move within the window, below it (three times), back into it */
static void leave(const char *label, WORD x, WORD y, BOOL gt)
{
    static const WORD dx[] = { 4, 8, 12, 16, 20 };
    WORD k;

    probe_s(label);
    probe_ch('\n');
    go(x, y);
    heard(" there", w, gt);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, 0, 0);
    heard("press", w, gt);
    probe_ch('\n');
    for (k = 0; k < 5; k++) {
        go(x + dx[k], k == 0 ? y : k < 4 ? w->Height + 10 + 2 * k : y + 16);
        heard(k == 0 ? " inside" : k < 4 ? " outside" : " back", w, gt);
        if (other)
            heard("| other", other, FALSE);
        probe_ch('\n');
    }
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    heard(" release", w, gt);
    probe_ch('\n');
}

/* press on a gadget, release the button below the window */
static void release(const char *label, WORD x, WORD y)
{
    probe_s(label);
    probe_ch(':');
    go(x, y);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, 0, 0);
    heard("press", w, TRUE);
    go(x, w->Height + 12);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    heard("| release", w, TRUE);
    if (other)
        heard("| other", other, FALSE);
    probe_ch('\n');
}

/* a window above, the other one (or the Workbench) below it */
static void outside(BOOL with_other)
{
    static STRPTR labels[] = { (STRPTR)"one", (STRPTR)"two", NULL };
    static struct TextAttr topaz = { (STRPTR)"topaz.font", 8, 0, 0 };
    struct Screen *scr;
    struct Gadget *list = NULL, *last;
    struct NewGadget ng;
    WORD i, k;

    if (with_other)
        other = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 130, WA_Width, 240, WA_Height, 100, WA_Title, (ULONG)"O",
                               WA_Activate, FALSE, WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE, TAG_END);
    probe_s(with_other ? "another window below\n" : "the Workbench below\n");
    for (i = 0; i < 4; i++)
        g[i].NextGadget = i < 3 ? &g[i + 1] : NULL;
    for (i = 0; i < 2; i++)
        pi[i].HorizPot = 0x8000;
    w = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 12, WA_Width, 240, WA_Height, 110, WA_Title, (ULONG)"R",
                       WA_Activate, TRUE, WA_Gadgets, (ULONG)g,
                       WA_IDCMP, IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE, TAG_END);
    if (!w)
        return;
    Delay(20);
    leave("bool", 40, 26, FALSE);
    leave("bool, GACT_FOLLOWMOUSE", 40, 46, FALSE);
    leave("knob", 70, 66, FALSE);
    leave("knob, GACT_FOLLOWMOUSE", 70, 86, FALSE);
    release("bool", 40, 26);
    release("no gadget", 200, 60);
    CloseWindow(w);

    /* GadTools */
    scr = LockPubScreen(NULL);
    memset(&ng, 0, sizeof(ng));
    ng.ng_VisualInfo = GetVisualInfo(scr, TAG_END);
    ng.ng_TextAttr = &topaz;
    ng.ng_LeftEdge = 20;
    ng.ng_Width = 100;
    ng.ng_Height = 12;
    last = CreateContext(&list);
    ng.ng_TopEdge = 20;
    last = CreateGadget(SLIDER_KIND, last, &ng, GTSL_Min, 0, GTSL_Max, 10, GTSL_Level, 5, GA_Immediate, TRUE, GA_RelVerify, TRUE, TAG_END);
    ng.ng_TopEdge = 40;
    last = CreateGadget(SCROLLER_KIND, last, &ng, GTSC_Total, 20, GTSC_Visible, 5, GTSC_Top, 7, GA_Immediate, TRUE, GA_RelVerify, TRUE, TAG_END);
    ng.ng_TopEdge = 56;
    ng.ng_GadgetText = (STRPTR)"Button";
    ng.ng_Flags = PLACETEXT_IN;
    last = CreateGadget(BUTTON_KIND, last, &ng, TAG_END);
    ng.ng_TopEdge = 70;
    ng.ng_GadgetText = NULL;
    last = CreateGadget(CHECKBOX_KIND, last, &ng, TAG_END);
    ng.ng_TopEdge = 84;
    ng.ng_Height = 14;
    last = CreateGadget(CYCLE_KIND, last, &ng, GTCY_Labels, (ULONG)labels, TAG_END);
    w = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 12, WA_Width, 240, WA_Height, 110, WA_Title, (ULONG)"G", WA_CloseGadget, TRUE,
                       WA_Activate, TRUE, WA_Gadgets, (ULONG)list,
                       WA_IDCMP, SLIDERIDCMP | SCROLLERIDCMP | IDCMP_MOUSEBUTTONS, TAG_END);
    if (w && last) {
        GT_RefreshWindow(w, NULL);
        Delay(20);
        leave("GadTools slider", 70, 26, TRUE);
        leave("GadTools scroller", 65, 46, TRUE);
        release("GadTools button", 40, 61);
        release("GadTools checkbox", 30, 75);
        release("GadTools cycle", 40, 91);
        release("close gadget", 8, 5);
        CloseWindow(w);
    }
    FreeGadgets(list);
    FreeVisualInfo(ng.ng_VisualInfo);
    UnlockPubScreen(NULL, scr);

    /* no gadget: the active window and the one under the pointer */
    if (other) {
        w = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 12, WA_Width, 240, WA_Height, 110, WA_Title, (ULONG)"R",
                           WA_Activate, TRUE, WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE, TAG_END);
        Delay(20);
        for (k = 0; k < 4; k++) {
            ReportMouse((k & 1) != 0, w);
            ReportMouse((k & 2) != 0, other);
            probe_s("no gadget, WFLG_REPORTMOUSE:");
            probe_s(k == 0 ? " none\n" : k == 1 ? " active\n" : k == 2 ? " other\n" : " both\n");
            for (i = 0; i < 3; i++) {
                go(150 + 10 * i, i == 0 ? 60 : i == 1 ? 150 : 232);
                heard(i == 0 ? " over active:  active" : i == 1 ? " over other:   active" : " over neither: active", w, FALSE);
                heard("| other", other, FALSE);
                ps_kv(" active", w->MouseX);
                ps_kv("", w->MouseY);
                ps_kv(" other", other->MouseX);
                ps_kv("", other->MouseY);
                probe_ch('\n');
            }
        }
        CloseWindow(w);
        CloseWindow(other);
        other = NULL;
    }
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
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 37);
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
    outside(FALSE);
    outside(TRUE);
    CloseDevice((struct IORequest *)inp);
    return 0;
}
