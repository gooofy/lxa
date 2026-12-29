/*
 * Probe (Task S12b): what an integer gadget (GACT_LONGINT) takes from the
 * keyboard: every key with the gadget's text, LongInt and what an edit hook sees.
 */
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/cghooks.h>
#include <intuition/sghooks.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/keymap_protos.h>
#include <inline/keymap.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *KeymapBase;

static struct IOStdReq *inp;
static struct Window *w;
static UBYTE buf[16], undo[16], work[16];
static struct StringExtend ext;
static struct StringInfo si = { buf, undo, 0, sizeof(buf) };
static struct Gadget g = { NULL, 20, 30, 200, 10, GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_LONGINT, GTYP_STRGADGET, NULL, NULL, NULL, 0, &si };
static struct Hook hook;
static ULONG seen_op, seen_actions, seen_number;
static BOOL seen;

static ULONG edit(register struct Hook *h __asm("a0"), register struct SGWork *sg __asm("a2"),
                  register ULONG *msg __asm("a1"))
{
    if (*msg != SGH_KEY)
        return 0;
    if (!(sg->IEvent->ie_Code & IECODE_UP_PREFIX)) {
        seen = TRUE;
        seen_op = sg->EditOp;
        seen_actions = sg->Actions;
        seen_number = sg->LongInt;
    }
    return ~0UL;
}

static void event(UWORD code, UWORD qualifier)
{
    static struct InputEvent ie;
    WORD up;

    for (up = 0; up < 2; up++) {
        memset(&ie, 0, sizeof(ie));
        ie.ie_Class = IECLASS_RAWKEY;
        ie.ie_Code = up ? code | IECODE_UP_PREFIX : code;
        ie.ie_Qualifier = qualifier;
        inp->io_Command = IND_WRITEEVENT;
        inp->io_Data = (APTR)&ie;
        inp->io_Length = sizeof(ie);
        DoIO((struct IORequest *)inp);
    }
    Delay(2);
}

static void state(void)
{
    probe_s(" \"");
    probe_s((char *)buf);
    probe_ch('"');
    ps_kv(" pos", si.BufferPos);
    ps_kv(" is", si.LongInt);
    if (seen) {
        ps_kv(" | op", seen_op);
        probe_s(" actions ");
        probe_hex(seen_actions, 2);
        ps_kv(" is", seen_number);
    }
    seen = FALSE;
    probe_ch('\n');
}

/* start: its text; keys: a character each, '<' backspace, '{' to the first column, '}' Return,
 * '!' right Amiga-X, '?' right Amiga-Q */
static void one(const char *start, LONG number, WORD pos, const char *keys, BOOL hooked)
{
    probe_s(hooked ? "-- hook, from" : "-- from");
    strcpy((char *)buf, start);
    si.LongInt = number;
    si.BufferPos = pos;
    si.DispPos = 0;
    si.Extension = NULL;
    g.Activation &= ~GACT_STRINGEXTEND;
    if (hooked) {
        si.Extension = &ext;
        g.Activation |= GACT_STRINGEXTEND;
    }
    AddGadget(w, &g, 0);
    RefreshGList(&g, w, NULL, 1);
    ActivateGadget(&g, w, NULL);
    state();
    for (; *keys; keys++) {
        UBYTE k[2];

        probe_s("  ");
        probe_ch(*keys);
        probe_ch(':');
        if (*keys == '<')
            event(0x41, 0);
        else if (*keys == '{')
            event(0x4f, IEQUALIFIER_LSHIFT);
        else if (*keys == '}')
            event(0x44, 0);
        else if (*keys == '!')
            event(0x32, IEQUALIFIER_RCOMMAND);
        else if (*keys == '?')
            event(0x10, IEQUALIFIER_RCOMMAND);
        else if (MapANSI((STRPTR)keys, 1, (STRPTR)k, 1, NULL) == 1)
            event(k[0], k[1]);
        state();
    }
    event(0x44, 0);
    seen = FALSE;
    RemoveGadget(w, &g);
}

int main(void)
{
    WORD i;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    KeymapBase = OpenLibrary((STRPTR)"keymap.library", 37);
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (!IntuitionBase || !KeymapBase || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    hook.h_Entry = (ULONG (*)())edit;
    ext.EditHook = &hook;
    ext.WorkBuffer = work;
    ext.Pens[0] = ext.ActivePens[0] = 1;
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 400, WA_Height, 60, WA_Title, (ULONG)"L",
                       WA_Activate, TRUE, TAG_END);
    if (w) {
        Delay(20);
        for (i = 0; i < 2; i++) {
            one("12", 12, 2, "a3 .,$xyz}", i);
            one("", 0, 0, "-5-<<<", i);
            one("", 0, 0, "+7", i);
            one("", 0, 0, " 8 9", i);
            one("12", 12, 2, "{-{-{+{a{ ", i);
            one("21474836", 21474836, 8, "4748999", i);
            one("abc", 5, 3, "1<<<<2", i);
            one("007", 7, 3, "<<<", i);
            one("-214748364", -214748364, 10, "98<5", i);
            one("+214748364", 214748364, 10, "87", i);
            one("12", 12, 1, "!4!?", i);
            one("214748364", 214748364, 9, "87", i);
            one("abc", 5, 3, "!7", i);
            one("abc", 5, 3, "}", i);
            one(" 12", 5, 3, "3}", i);
            one("12", 5, 2, "}", i);
        }
        CloseWindow(w);
    }
    CloseDevice((struct IORequest *)inp);
    return 0;
}
