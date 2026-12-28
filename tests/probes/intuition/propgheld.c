/*
 * Probe (Task S12b): the knob of a propgclass gadget is held: what the window
 * hears, how the gadget looks, and what becomes of the knob when its program
 * sets the attributes meanwhile, as programs do that answer each update.
 * A line: the messages since the one before, then PGA_Top and the pot.
 *   U(top,flags) IDCMP_IDCMPUPDATE, ! interim   down, up  gadget messages
 */
#include <exec/types.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <intuition/icclass.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/utility_protos.h>
#include <string.h>
#include "../idump.h"

struct Library *IntuitionBase, *GfxBase, *UtilityBase;

static struct Window *w;
static struct Gadget *g;
static struct IOStdReq *inp;
static WORD answer;         /* 1: sets PGA_Top as told, 2: another PGA_Total, too */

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

static void show(const char *label)
{
    struct IntuiMessage *m;
    ULONG top = 0;
    WORD i, n = 0;

    probe_s(label);
    probe_ch(':');
    for (i = 0; i < 2; i++) {       /* two frames, to answer what comes */
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            if (m->Class == IDCMP_IDCMPUPDATE) {
                struct TagItem *t = (struct TagItem *)m->IAddress;
                LONG v = GetTagData(PGA_Top, -1, t);

                if (++n < 12) {
                    probe_s(" U(");
                    probe_dec(v);
                    probe_ch(')');
                    if (m->Code)
                        probe_dec(m->Code);
                }
                ReplyMsg((struct Message *)m);
                if (answer == 1)
                    SetGadgetAttrs(g, w, NULL, PGA_Top, v, TAG_DONE);
                else if (answer == 2)
                    SetGadgetAttrs(g, w, NULL, PGA_Top, v, PGA_Visible, 10, PGA_Total, 90 + v, TAG_DONE);
                continue;
            }
            probe_s(m->Class == IDCMP_GADGETDOWN ? " down" : m->Class == IDCMP_GADGETUP ? " up" :
                    m->Class == IDCMP_MOUSEMOVE ? " move" : " other");
            ReplyMsg((struct Message *)m);
        }
        Delay(1);
    }
    GetAttr(PGA_Top, g, &top);
    ps_kv("top", top);
    ps_kx("pot", ((struct PropInfo *)g->SpecialInfo)->VertPot, 4);
    ps_kv("selected", (g->Flags & GFLG_SELECTED) != 0);
    probe_ch('\n');
}

static void column(const char *label, WORD x)
{
    WORD y;

    probe_s(label);
    probe_ch(' ');
    for (y = g->TopEdge - 1; y <= g->TopEdge + g->Height; y++)
        probe_dec(ReadPixel(w->RPort, x, y));
    probe_ch('\n');
}

static void look(const char *label)
{
    probe_s(label);
    probe_ch('\n');
    column("  through", g->LeftEdge + 6);
    column("  beside", g->LeftEdge + 7);
    column("  edge", g->LeftEdge);
}

static void go(WORD y, const char *label)
{
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, g->LeftEdge + 6, g->TopEdge + y);
    show(label);
}

static void hold(const char *name, WORD how, BOOL newlook, BOOL borderless, WORD follow)
{
    P_SECTION(name);
    answer = how;
    g = NewObject(NULL, "propgclass", GA_Left, 20, GA_Top, 20, GA_Width, 14, GA_Height, 60, GA_ID, 7,
                  GA_Immediate, TRUE, GA_RelVerify, TRUE, GA_FollowMouse, follow == 1, PGA_Freedom, FREEVERT,
                  PGA_NewLook, newlook, PGA_Borderless, borderless, PGA_Top, 20, PGA_Visible, 10,
                  PGA_Total, 90, ICA_TARGET, ICTARGET_IDCMP, TAG_DONE);
    w = OpenWindowTags(NULL, WA_Left, 40, WA_Top, 20, WA_Width, 200, WA_Height, 100, WA_Activate, TRUE,
                       WA_DragBar, TRUE, WA_ReportMouse, follow == 2, WA_IDCMP,
                       IDCMP_IDCMPUPDATE | IDCMP_GADGETDOWN | IDCMP_GADGETUP |
                       IDCMP_MOUSEMOVE, TAG_DONE);
    AddGList(w, g, -1, 1, NULL);
    RefreshGList(g, w, NULL, 1);
    Delay(10);
    look("free");
    go(18, "pointer on it");
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_LEFTBUTTON | IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    show("pressed");
    look("held");
    show("held longer");
    go(21, "moved 3");
    go(33, "moved 12");
    look("held");
    go(43, "moved 10");
    go(44, "moved 1");
    go(44, "moved 0");
    go(20, "moved back");
    show("held longer");
    go(100, "far below");
    go(-10, "far above");
    go(30, "in it");
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    show("released");
    look("free");
    go(58, "beside the knob");
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_LEFTBUTTON | IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    show("pressed");
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    show("released");
    SetGadgetAttrs(g, w, NULL, PGA_Top, 33, TAG_DONE);
    show("set to 33");
    SetGadgetAttrs(g, w, NULL, PGA_Top, 33, TAG_DONE);
    show("again");
    RemoveGList(w, g, 1);
    DisposeObject(g);
    CloseWindow(w);
}

static void pots(const char *label, ULONG tag, ...)
{
    struct PropInfo *pi = (struct PropInfo *)g->SpecialInfo;
    ULONG top = 0;

    SetGadgetAttrsA(g, w, NULL, (struct TagItem *)&tag);
    GetAttr(PGA_Top, g, &top);
    probe_s(label);
    ps_kv("top", top);
    ps_kx("pots", pi->HorizPot, 4);
    ps_kx("", pi->VertPot, 4);
    ps_kx("bodies", pi->HorizBody, 4);
    ps_kx("", pi->VertBody, 4);
    probe_ch('\n');
}

/* PGA_VertPot and PGA_VertBody beside or instead of PGA_Top and its kin */
static void attributes(void)
{
    P_SECTION("attributes");
    answer = 0;
    g = NewObject(NULL, "propgclass", GA_Left, 20, GA_Top, 20, GA_Width, 14, GA_Height, 60, PGA_Freedom, FREEVERT,
                  PGA_Top, 20, PGA_Visible, 10, PGA_Total, 90, TAG_DONE);
    w = OpenWindowTags(NULL, WA_Left, 40, WA_Top, 20, WA_Width, 200, WA_Height, 100, WA_IDCMP, IDCMP_GADGETUP,
                       WA_Gadgets, (ULONG)g, TAG_DONE);
    pots("no tags", TAG_DONE);
    pots("same top", PGA_Top, 20, TAG_DONE);
    pots("pot 0x4100", PGA_VertPot, 0x4100, TAG_DONE);
    pots("same top", PGA_Top, 20, TAG_DONE);
    pots("pot 0x8000", PGA_VertPot, 0x8000, TAG_DONE);
    pots("same top", PGA_Top, 20, TAG_DONE);
    pots("pot 18 with same top", PGA_VertPot, 18, PGA_Top, 20, TAG_DONE);
    pots("same top with pot 18", PGA_Top, 20, PGA_VertPot, 18, TAG_DONE);
    pots("same total", PGA_Total, 90, TAG_DONE);
    pots("same visible", PGA_Visible, 10, TAG_DONE);
    pots("body 1", PGA_VertBody, 1, TAG_DONE);
    pots("same top", PGA_Top, 20, TAG_DONE);
    pots("body 1 with same visible", PGA_VertBody, 1, PGA_Visible, 10, TAG_DONE);
    pots("other pot and body", PGA_HorizPot, 0x1111, PGA_HorizBody, 0x2222, TAG_DONE);
    pots("all, as before", PGA_VertPot, 18, PGA_VertBody, 0, PGA_Top, 20, PGA_Total, 90, TAG_DONE);
    pots("top 21", PGA_Top, 21, TAG_DONE);
    pots("top 200", PGA_Top, 200, TAG_DONE);
    pots("same top", PGA_Top, 200, TAG_DONE);
    pots("total 300", PGA_Total, 300, TAG_DONE);
    pots("visible 100", PGA_Visible, 100, TAG_DONE);
    pots("visible 400", PGA_Visible, 400, TAG_DONE);
    pots("total 0", PGA_Total, 0, TAG_DONE);
    CloseWindow(w);
    DisposeObject(g);
}

static void in_border(const char *name, BOOL newlook, BOOL borderless, BOOL answers)
{
    WORD x;

    P_SECTION(name);
    answer = answers;
    g = NewObject(NULL, "propgclass", GA_RelRight, -13, GA_Top, 13, GA_Width, 10, GA_RelHeight, -25, GA_ID, 7,
                  GA_RightBorder, TRUE, GA_Immediate, TRUE, GA_RelVerify, TRUE, PGA_Freedom, FREEVERT,
                  PGA_NewLook, newlook, PGA_Borderless, borderless, PGA_Top, 20, PGA_Visible, 10,
                  PGA_Total, 90, ICA_TARGET, ICTARGET_IDCMP, TAG_DONE);
    w = OpenWindowTags(NULL, WA_Left, 40, WA_Top, 20, WA_Width, 200, WA_Height, 100, WA_Activate, TRUE,
                       WA_DragBar, TRUE, WA_SizeGadget, TRUE, WA_SizeBRight, TRUE, WA_Gadgets, (ULONG)g,
                       WA_MinWidth, 50, WA_IDCMP, IDCMP_IDCMPUPDATE | IDCMP_GADGETDOWN | IDCMP_GADGETUP, TAG_DONE);
    Delay(10);
    ps_kx("flags", g->Flags, 4);
    ps_kx("activation", g->Activation, 4);
    probe_ch('\n');
    for (x = 0; x < 3; x++) {
        WORD y;

        probe_s(x == 0 ? "free     " : x == 1 ? "held     " : "released ");
        if (x == 1) {
            event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, w->Width - 9, 36);
            event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_LEFTBUTTON | IEQUALIFIER_RELATIVEMOUSE, 0, 0);
        } else if (x == 2)
            event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
        Delay(4);
        for (y = 11; y < 90; y++)
            probe_dec(ReadPixel(w->RPort, w->Width - 9, y));
        probe_s("\n         ");
        for (y = w->Width - 19; y < w->Width; y++)
            probe_dec(ReadPixel(w->RPort, y, 36));
        probe_ch(' ');
        for (y = w->Width - 19; y < w->Width; y++)
            probe_dec(ReadPixel(w->RPort, y, 70));
        probe_ch('\n');
        if (x == 1) {
            event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, w->Width - 9, 46);
            show("moved");
            for (y = 11; y < 90; y++)
                probe_dec(ReadPixel(w->RPort, w->Width - 9, y));
            probe_ch('\n');
        }
    }
    CloseWindow(w);
    DisposeObject(g);
}

/* is anything drawn?  The gadget is painted over before */
static void drawn(const char *label, ULONG tag, ...)
{
    WORD x, y, x0 = 99, x1 = 0, y0 = 99, y1 = 0;
    ULONG r;

    SetAPen(w->RPort, 1);
    RectFill(w->RPort, 20, 20, 33, 79);
    r = SetGadgetAttrsA(g, w, NULL, (struct TagItem *)&tag);
    for (y = 20; y < 80; y++)
        for (x = 20; x < 34; x++)
            if (ReadPixel(w->RPort, x, y) != 1) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                y1 = y;
            }
    probe_s(label);
    ps_kv("result", r);
    if (y1) {
        ps_kv("x", x0);
        ps_kv("to", x1);
        ps_kv("y", y0);
        ps_kv("to", y1);
    } else
        probe_s(" nothing");
    probe_ch('\n');
}

static void drawing(void)
{
    P_SECTION("drawn by SetGadgetAttrs()");
    g = NewObject(NULL, "propgclass", GA_Left, 20, GA_Top, 20, GA_Width, 14, GA_Height, 60, PGA_Freedom, FREEVERT,
                  PGA_NewLook, TRUE, PGA_Top, 20, PGA_Visible, 10, PGA_Total, 90, TAG_DONE);
    w = OpenWindowTags(NULL, WA_Left, 40, WA_Top, 20, WA_Width, 200, WA_Height, 100, WA_IDCMP, IDCMP_GADGETUP,
                       WA_Gadgets, (ULONG)g, TAG_DONE);
    drawn("no tags", TAG_DONE);
    drawn("same top", PGA_Top, 20, TAG_DONE);
    drawn("same total and visible", PGA_Total, 90, PGA_Visible, 10, TAG_DONE);
    drawn("pot", PGA_VertPot, 0x8000, TAG_DONE);
    drawn("body", PGA_VertBody, 0x8000, TAG_DONE);
    drawn("same freedom", PGA_Freedom, FREEVERT, TAG_DONE);
    drawn("same look", PGA_NewLook, TRUE, TAG_DONE);
    drawn("top 21", PGA_Top, 21, TAG_DONE);
    drawn("total 95", PGA_Total, 95, TAG_DONE);
    drawn("visible 11", PGA_Visible, 11, TAG_DONE);
    drawn("top 200", PGA_Top, 200, TAG_DONE);
    drawn("top 200 again", PGA_Top, 200, TAG_DONE);
    drawn("top 84", PGA_Top, 84, TAG_DONE);
    drawn("borderless", PGA_Borderless, TRUE, TAG_DONE);
    drawn("same ID", GA_ID, 0, TAG_DONE);
    drawn("same user data", GA_UserData, 0, TAG_DONE);
    drawn("same place", GA_Left, 20, TAG_DONE);
    drawn("same highlight", GA_Selected, FALSE, TAG_DONE);
    drawn("same disabled", GA_Disabled, FALSE, TAG_DONE);
    drawn("ID 5", GA_ID, 5, TAG_DONE);
    drawn("user data 5", GA_UserData, 5, TAG_DONE);
    drawn("highlight", GA_Selected, TRUE, TAG_DONE);
    drawn("no highlight", GA_Selected, FALSE, TAG_DONE);
    drawn("immediate", GA_Immediate, TRUE, TAG_DONE);
    drawn("disabled", GA_Disabled, TRUE, TAG_DONE);
    drawn("enabled", GA_Disabled, FALSE, TAG_DONE);
    drawn("top 3 and highlight", PGA_Top, 3, GA_Selected, TRUE, TAG_DONE);
    drawn("width 16", GA_Width, 16, TAG_DONE);
    CloseWindow(w);
    DisposeObject(g);
}

/* the messages of 50 frames while the knob is held still; how: 0 the program only
 * replies, 1 it sets the same PGA_Top for each, 2 other attributes */
static void still(const char *name, WORD how, BOOL border)
{
    struct IntuiMessage *m;
    WORD i, moves = 0, ticks = 0, others = 0;

    g = NewObject(NULL, "propgclass", GA_Left, 20, GA_Top, 20, GA_Width, 14, GA_Height, 60, GA_ID, 7,
                  GA_Immediate, TRUE, GA_RelVerify, TRUE, PGA_Freedom, FREEVERT, PGA_NewLook, TRUE,
                  PGA_Top, 20, PGA_Visible, 10, PGA_Total, 90, TAG_DONE);
    w = OpenWindowTags(NULL, WA_Left, 40, WA_Top, 20, WA_Width, 200, WA_Height, 100, WA_Activate, TRUE,
                       WA_Gadgets, (ULONG)g, WA_ReportMouse, TRUE,
                       WA_IDCMP, IDCMP_MOUSEMOVE | IDCMP_INTUITICKS | IDCMP_MOUSEBUTTONS, TAG_DONE);
    Delay(10);
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, 26, 38);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_LEFTBUTTON | IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    Delay(5);
    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort)))
        ReplyMsg((struct Message *)m);
    for (i = 0; i < 50; i++) {
        Delay(1);
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            if (m->Class == IDCMP_MOUSEMOVE)
                moves++;
            else if (m->Class == IDCMP_INTUITICKS)
                ticks++;
            else
                others++;
            ReplyMsg((struct Message *)m);
            if (how == 1)
                SetGadgetAttrs(g, w, NULL, PGA_Top, 20, TAG_DONE);
            else if (how == 2)
                SetGadgetAttrs(g, w, NULL, PGA_VertPot, -1, PGA_VertBody, 1, PGA_Top, 20, PGA_Total, 90, TAG_DONE);
        }
    }
    probe_s(name);
    probe_ch(':');
    ps_kv("moves", moves > 5 ? 99 : moves);
    ps_kv("ticks", ticks > 12 && ticks < 20);
    ps_kv("others", others);
    probe_ch('\n');
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
    CloseWindow(w);
    DisposeObject(g);
}

int main(void)
{
    IntuitionBase = OpenLibrary("intuition.library", 39);
    GfxBase = OpenLibrary("graphics.library", 39);
    UtilityBase = OpenLibrary("utility.library", 39);
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(*inp));
    OpenDevice("input.device", 0, (struct IORequest *)inp, 0);

    hold("only told", 0, FALSE, FALSE, FALSE);
    hold("new look, answers with PGA_Top", 1, TRUE, FALSE, FALSE);
    hold("new look, borderless, answers with another total", 2, TRUE, TRUE, FALSE);
    hold("GA_FollowMouse", 0, FALSE, FALSE, 1);
    hold("WFLG_REPORTMOUSE", 1, FALSE, FALSE, 2);
    in_border("in the border", TRUE, TRUE, FALSE);
    in_border("in the border, with a border, answers", TRUE, FALSE, TRUE);
    in_border("in the border, old look", FALSE, FALSE, FALSE);

    attributes();
    drawing();
    P_SECTION("held still");
    still("only replies", 0, FALSE);
    still("sets the same", 1, FALSE);
    still("sets pots, too", 2, FALSE);

    CloseDevice((struct IORequest *)inp);
    CloseLibrary(UtilityBase);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
