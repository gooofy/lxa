/*
 * Probe (Phase 258): the edit hook of a string gadget (StringExtend.EditHook):
 * what Intuition plans for each key (SGH_KEY) and click (SGH_CLICK), what it
 * makes of the hook's answer, and the Tab key with and without
 * GFLG_TABCYCLE.  asl.library's file requester is built on this.
 */
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/cghooks.h>
#include <intuition/sghooks.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct GfxBase *GfxBase;

static struct IOStdReq *inp;
static struct Window *w;
static UBYTE buf[3][16], undo[3][16], work[3][16];
static struct StringExtend ext[3];
static struct StringInfo si[3];
static struct Gadget g[3];
static struct Hook hook;

/* what the hook is to do */
enum { LEAVE, DROP, END, NEXT, PREV, REUSE, OTHER, ZERO };
static int answer;

static struct { ULONG cmd, actions, modes; UWORD code, op; WORD pos, num, oldpos; UBYTE cls, text[16], prev[16]; } calls[8];
static int ncalls;

static ULONG edit(register struct Hook *h __asm("a0"), register struct SGWork *sg __asm("a2"),
                  register ULONG *msg __asm("a1"))
{
    if (ncalls < 8) {
        calls[ncalls].cmd = *msg;
        calls[ncalls].actions = sg->Actions;
        calls[ncalls].modes = sg->Modes;
        calls[ncalls].code = sg->Code;
        calls[ncalls].op = sg->EditOp;
        calls[ncalls].pos = sg->BufferPos;
        calls[ncalls].num = sg->NumChars;
        calls[ncalls].oldpos = sg->StringInfo->BufferPos;
        calls[ncalls].cls = sg->IEvent ? sg->IEvent->ie_Class : 0;
        strncpy((char *)calls[ncalls].text, (char *)sg->WorkBuffer, 15);
        strncpy((char *)calls[ncalls].prev, (char *)sg->PrevBuffer, 15);
        ncalls++;
    }
    if (*msg != SGH_KEY)
        return *msg == SGH_CLICK;
    switch (answer) {
        case DROP:  sg->Actions &= ~SGA_USE; break;
        case END:   sg->Actions |= SGA_END; sg->Code = 0x123; break;
        case NEXT:  sg->Actions |= SGA_END | SGA_NEXTACTIVE; sg->Code = 0x124; break;
        case PREV:  sg->Actions |= SGA_END | SGA_PREVACTIVE; sg->Code = 0x125; break;
        case REUSE: sg->Actions = SGA_END | SGA_REUSE; sg->Code = 0x126; break;
        case OTHER: strcpy((char *)sg->WorkBuffer, "other"); sg->NumChars = 5; sg->BufferPos = 2;
                    sg->Actions |= SGA_USE | SGA_REDISPLAY; break;
        case ZERO:  strcpy((char *)sg->WorkBuffer, "zero"); sg->NumChars = 4; sg->BufferPos = 1;
                    sg->Actions = SGA_USE | SGA_END; return 0;
    }
    return 1;
}

static void event(UBYTE cls, UWORD code, UWORD qual)
{
    static struct InputEvent ie;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = cls;
    ie.ie_Code = code;
    ie.ie_Qualifier = qual;
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ie;
    inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)inp);
}

/* absolute pointer position, then the left button; in window coordinates */
static void click(WORD x, WORD y)
{
    static struct IEPointerPixel pp;
    static struct InputEvent ie;

    memset(&ie, 0, sizeof(ie));
    pp.iepp_Screen = w->WScreen;
    pp.iepp_Position.X = w->LeftEdge + x;
    pp.iepp_Position.Y = w->TopEdge + y;
    ie.ie_Class = IECLASS_NEWPOINTERPOS;
    ie.ie_SubClass = IESUBCLASS_PIXEL;
    ie.ie_EventAddress = (APTR)&pp;
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ie;
    inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)inp);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE);
}

static void report(const char *name)
{
    struct IntuiMessage *m;
    int i;

    Delay(3);
    probe_s("  ");
    probe_s(name);
    probe_s(":\n");
    for (i = 0; i < ncalls; i++) {
        probe_s(calls[i].cmd == SGH_KEY ? "    SGH_KEY" : calls[i].cmd == SGH_CLICK ? "    SGH_CLICK" : "    other");
        probe_s(" op "); probe_dec(calls[i].op);
        probe_s(" actions "); probe_hex(calls[i].actions, 2);
        probe_s(" code "); probe_hex(calls[i].code, 4);
        probe_s(" pos "); probe_dec(calls[i].oldpos); probe_s("->"); probe_dec(calls[i].pos);
        probe_s(" num "); probe_dec(calls[i].num);
        probe_s(" work ["); probe_s((char *)calls[i].text);
        probe_s("] prev ["); probe_s((char *)calls[i].prev);
        probe_s("] class "); probe_dec(calls[i].cls);
        probe_ch('\n');
    }
    ncalls = 0;
    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        if (!(m->Class == IDCMP_RAWKEY && (m->Code & IECODE_UP_PREFIX))) {
            probe_s(m->Class == IDCMP_GADGETUP ? "    GADGETUP of " : m->Class == IDCMP_GADGETDOWN ? "    GADGETDOWN of " : "    RAWKEY ");
            if (m->Class != IDCMP_RAWKEY) {
                probe_dec(((struct Gadget *)m->IAddress)->GadgetID);
                probe_s(" code ");
            }
            probe_hex(m->Code, 4);
            probe_ch('\n');
        }
        ReplyMsg((struct Message *)m);
    }
    probe_s("    ->");
    for (i = 0; i < 3; i++) {
        probe_s(g[i].Flags & GFLG_SELECTED ? " *[" : " [");
        probe_s((char *)buf[i]);
        probe_s("]@");
        probe_dec(si[i].BufferPos);
    }
    probe_ch('\n');
}

static void key(const char *name, UWORD code, UWORD qual, int what)
{
    answer = what;
    event(IECLASS_RAWKEY, code, qual);
    event(IECLASS_RAWKEY, code | IECODE_UP_PREFIX, qual);
    report(name);
    answer = LEAVE;
}

static void start(int n)
{
    static const char *text[3] = { "abc", "two", "three" };
    int i;

    click(300, 70);     /* no gadget is active */
    Delay(3);
    for (i = 0; i < 3; i++) {
        strcpy((char *)buf[i], text[i]);
        si[i].BufferPos = 1;
    }
    RefreshGadgets(g, w, NULL);
    ncalls = 0;
    ActivateGadget(&g[n], w, NULL);
    report("activated");
}

int main(void)
{
    int i;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (!IntuitionBase || !GfxBase || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    hook.h_Entry = (ULONG (*)())edit;
    for (i = 0; i < 3; i++) {
        ext[i].Font = GfxBase->DefaultFont;
        ext[i].Pens[0] = ext[i].ActivePens[0] = 1;
        ext[i].WorkBuffer = work[i];
        ext[i].EditHook = i == 1 ? NULL : &hook;
        si[i].Buffer = buf[i];
        si[i].UndoBuffer = undo[i];
        si[i].MaxChars = 7;
        si[i].Extension = &ext[i];
        g[i].NextGadget = i < 2 ? &g[i + 1] : NULL;
        g[i].LeftEdge = 20;
        g[i].TopEdge = 20 + 14 * i;
        g[i].Width = 200;
        g[i].Height = 8;
        g[i].Flags = GFLG_GADGHCOMP | (i < 2 ? GFLG_TABCYCLE : 0);
        g[i].Activation = GACT_RELVERIFY | GACT_IMMEDIATE | GACT_STRINGEXTEND;
        g[i].GadgetType = GTYP_STRGADGET;
        g[i].SpecialInfo = &si[i];
        g[i].GadgetID = i + 1;
    }
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 400, WA_Height, 80, WA_Title, (ULONG)"E",
                       WA_Activate, TRUE, WA_IDCMP, IDCMP_GADGETUP | IDCMP_GADGETDOWN | IDCMP_RAWKEY,
                       WA_Gadgets, (ULONG)g, TAG_END);
    if (!w)
        return 20;
    Delay(20);

    P_SECTION("what Intuition plans");
    start(0);
    key("x", 0x32, 0, LEAVE);
    key("Shift alone", 0x60, IEQUALIFIER_LSHIFT, LEAVE);
    key("cursor right", 0x4e, 0, LEAVE);
    key("cursor left", 0x4f, 0, LEAVE);
    key("Shift cursor right", 0x4e, IEQUALIFIER_LSHIFT, LEAVE);
    key("cursor right at the end", 0x4e, 0, LEAVE);
    key("cursor up", 0x4c, 0, LEAVE);
    key("Shift cursor down", 0x4d, IEQUALIFIER_LSHIFT, LEAVE);
    key("Backspace", 0x41, 0, LEAVE);
    key("Shift cursor left", 0x4f, IEQUALIFIER_LSHIFT, LEAVE);
    key("Backspace at the start", 0x41, 0, LEAVE);
    key("Del", 0x46, 0, LEAVE);
    key("F1", 0x50, 0, LEAVE);
    key("Help", 0x5f, 0, LEAVE);
    key("Escape", 0x45, 0, LEAVE);
    key("Ctrl-d", 0x22, IEQUALIFIER_CONTROL, LEAVE);
    key("Amiga-a", 0x20, IEQUALIFIER_RCOMMAND, LEAVE);
    key("Amiga-q", 0x10, IEQUALIFIER_RCOMMAND, LEAVE);
    key("Amiga-x", 0x32, IEQUALIFIER_RCOMMAND, LEAVE);
    for (i = 0; i < 7; i++)
        key("a", 0x20, 0, LEAVE);
    key("Shift Backspace", 0x41, IEQUALIFIER_LSHIFT, LEAVE);
    key("Return", 0x44, 0, LEAVE);

    P_SECTION("what the hook answers");
    start(0);
    key("x, dropped", 0x32, 0, DROP);
    key("x, other text", 0x32, 0, OTHER);
    key("cursor up, other text", 0x4c, 0, OTHER);
    key("x, returns 0", 0x32, 0, ZERO);
    start(0);
    key("x, ends", 0x32, 0, END);
    start(0);
    key("cursor down, ends", 0x4d, 0, END);
    start(0);
    key("x, next", 0x32, 0, NEXT);
    start(0);
    key("x, previous", 0x32, 0, PREV);
    start(0);
    key("x, reuse", 0x32, 0, REUSE);
    start(0);
    key("Return, dropped", 0x44, 0, DROP);

    P_SECTION("Tab");
    start(0);
    key("Tab", 0x42, 0, LEAVE);
    key("Tab without a hook", 0x42, 0, LEAVE);
    start(0);
    key("Shift Tab", 0x42, IEQUALIFIER_LSHIFT, LEAVE);
    start(2);
    key("Tab without GFLG_TABCYCLE", 0x42, 0, LEAVE);
    key("Shift Tab without GFLG_TABCYCLE", 0x42, IEQUALIFIER_LSHIFT, LEAVE);

    P_SECTION("replace mode");
    ext[0].InitialModes = ext[1].InitialModes = SGM_REPLACE;
    start(0);
    key("x", 0x32, 0, LEAVE);
    key("x", 0x32, 0, LEAVE);
    key("x at the end", 0x32, 0, LEAVE);
    key("Return", 0x44, 0, LEAVE);
    start(1);
    key("x without a hook", 0x32, 0, LEAVE);

    P_SECTION("clicks");
    start(1);
    click(20 + 2 * 8 + 3, 24);
    report("into the inactive gadget");
    click(120, 24);
    report("behind the text of the active gadget");
    answer = DROP;
    click(20 + 8 + 3, 24);
    report("on the second character");
    click(300, 70);
    report("beside the gadgets");

    CloseWindow(w);
    CloseDevice((struct IORequest *)inp);
    return 0;
}
