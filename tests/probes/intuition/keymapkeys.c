/*
 * Probe (Phase 281): the default keymap decides what keys mean to Intuition:
 * IDCMP_VANILLAKEY, menu shortcuts and string gadgets, with a keymap whose Y
 * and Z and X and C are swapped and whose key 0x2B gives characters; dead keys, Alt and
 * Ctrl, keys without a character and repeats of keys that do not repeat.
 */
#include <devices/input.h>
#include <devices/inputevent.h>
#include <devices/keymap.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/intuition_protos.h>
#include <clib/keymap_protos.h>
#include <inline/keymap.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *KeymapBase;

static struct IOStdReq *inp;
static struct Window *w;
static UBYTE buf[64], undo[64];
static struct StringInfo si = { buf, undo, 0, sizeof(buf) };
static struct Gadget g = { NULL, 20, 30, 300, 10, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_STRGADGET, NULL, NULL, NULL, 0, &si };
static UBYTE p1c, p1q, p2c, p2q;

static struct IntuiText it[2] = { { 0, 1, JAM2, 0, 0, NULL, (UBYTE *)"Y item" }, { 0, 1, JAM2, 0, 0, NULL, (UBYTE *)"# item" } };
static struct MenuItem item[2] = {
    { &item[1], 0, 0, 100, 10, ITEMTEXT | ITEMENABLED | COMMSEQ | HIGHCOMP, 0, &it[0], NULL, 'Y' },
    { NULL, 0, 10, 100, 10, ITEMTEXT | ITEMENABLED | COMMSEQ | HIGHCOMP, 0, &it[1], NULL, '#' }
};
static struct Menu menu = { NULL, 2, 0, 60, 10, MENUENABLED, (BYTE *)"Menu", &item[0] };

#define SHIFT IEQUALIFIER_LSHIFT
#define ALT   IEQUALIFIER_LALT
#define CTRL  IEQUALIFIER_CONTROL
#define RAMIGA IEQUALIFIER_RCOMMAND
#define CAPS  IEQUALIFIER_CAPSLOCK
#define PAD   IEQUALIFIER_NUMERICPAD
#define REP   IEQUALIFIER_REPEAT

static const struct { UWORD code, qual; const char *name; } keys[] = {
    { 0x15, 0, "y position" }, { 0x31, SHIFT, "Shift-z position" }, { 0x31, CAPS, "Caps Lock z position" },
    { 0x01, CAPS, "Caps Lock 1" }, { 0x2b, 0, "0x2b" }, { 0x2b, SHIFT, "Shift-0x2b" }, { 0x30, 0, "0x30" },
    { 0x20, ALT, "Alt-a" }, { 0x21, SHIFT | ALT, "Shift-Alt-s" },
    { 0x23, ALT, "Alt-f (dead acute)" }, { 0x20, 0, "a" }, { 0x23, ALT, "Alt-f" }, { 0x40, 0, "space" }, { 0x20, 0, "a" },
    { 0x20, REP, "a again" }, { 0x2e, PAD, "keypad 5" }, { 0x5a, PAD, "keypad (" }, { 0x4a, PAD, "keypad -" },
    { 0x22, CTRL, "Ctrl-d" }, { 0x1a, CTRL, "Ctrl-[" }, { 0x20, RAMIGA, "Amiga-a" }, { 0x20, IEQUALIFIER_LCOMMAND, "left Amiga-a" },
    { 0x45, 0, "Escape" }, { 0x5f, 0, "Help" }, { 0x50, 0, "F1" }, { 0x4c, 0, "cursor up" }, { 0x42, ALT, "Alt-Tab" },
    { 0x44, REP, "Return again" }, { 0x43, REP | PAD, "Enter again" }, { 0x45, REP, "Escape again" },
    { 0x40, SHIFT, "Shift-space" }, { 0x40, ALT, "Alt-space" }, { 0x43, PAD, "Enter" }, { 0x44, 0, "Return" },
    { 0x15, RAMIGA, "Amiga-y position" }, { 0x31, RAMIGA, "Amiga-z position" }, { 0x31, RAMIGA | SHIFT, "Shift-Amiga-z position" },
    { 0x2b, RAMIGA, "Amiga-0x2b" }, { 0x31, RAMIGA | REP, "Amiga-z position again" },
    { 0x32, RAMIGA, "Amiga-x position" }, { 0x20, 0, "a" }, { 0x33, RAMIGA, "Amiga-c position" }, { 0x10, RAMIGA, "Amiga-q position" }
};
#define NKEYS ((int)(sizeof(keys) / sizeof(keys[0])))

static void event(UWORD code, UWORD qual)
{
    static struct InputEvent ie;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = IECLASS_RAWKEY;
    ie.ie_Code = code;
    ie.ie_Qualifier = qual;
    ie.ie_Prev1DownCode = p1c;
    ie.ie_Prev1DownQual = p1q;
    ie.ie_Prev2DownCode = p2c;
    ie.ie_Prev2DownQual = p2q;
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ie;
    inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)inp);
}

static void key(int i)
{
    probe_s("  ");
    probe_s(keys[i].name);
    probe_ch(':');
    event(keys[i].code, keys[i].qual);
    p2c = p1c;
    p2q = p1q;
    p1c = (UBYTE)keys[i].code;
    p1q = (UBYTE)keys[i].qual;
    event(keys[i].code | IECODE_UP_PREFIX, keys[i].qual & ~REP);
    Delay(3);
}

static BOOL messages(void)
{
    struct IntuiMessage *m;
    BOOL up = FALSE;

    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        if (!(m->Class == IDCMP_RAWKEY && (m->Code & IECODE_UP_PREFIX))) {
            probe_s(m->Class == IDCMP_VANILLAKEY ? " vanilla " : m->Class == IDCMP_RAWKEY ? " raw " :
                    m->Class == IDCMP_MENUPICK ? " menu " : m->Class == IDCMP_GADGETUP ? " up " : " other ");
            probe_hex(m->Code, m->Class == IDCMP_MENUPICK ? 4 : 2);
        }
        up |= m->Class == IDCMP_GADGETUP;
        ReplyMsg((struct Message *)m);
    }
    return up;
}

static void window(const char *name, ULONG idcmp, BOOL gadget)
{
    int i, k;

    P_SECTION(name);
    p1c = p1q = p2c = p2q = 0;
    buf[0] = 0;
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 400, WA_Height, 60, WA_Title, (ULONG)"K",
                       WA_Activate, TRUE, WA_IDCMP, idcmp, gadget ? WA_Gadgets : TAG_IGNORE, (ULONG)&g, TAG_END);
    if (!w)
        return;
    SetMenuStrip(w, &menu);
    Delay(20);
    if (gadget)
        ActivateGadget(&g, w, NULL);
    for (i = 0; i < NKEYS; i++) {
        key(i);
        if (messages() && gadget)
            ActivateGadget(&g, w, NULL);
        if (gadget) {
            probe_s(" buffer");
            for (k = 0; buf[k]; k++) {
                probe_ch(' ');
                probe_hex(buf[k], 2);
            }
            if (k > 5) {
                /* start again: Shift-Backspace */
                event(0x41, SHIFT);
                event(0x41 | IECODE_UP_PREFIX, SHIFT);
                Delay(2);
            }
        }
        probe_ch('\n');
    }
    ClearMenuStrip(w);
    CloseWindow(w);
}

int main(void)
{
    static struct KeyMap km;
    static UBYTE types[0x40];
    static ULONG map[0x40];
    struct KeyMap *old;
    ULONG t;
    int pass;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    KeymapBase = OpenLibrary((STRPTR)"keymap.library", 37);
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (!IntuitionBase || !KeymapBase || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    old = AskKeyMapDefault();
    km = *old;
    memcpy(types, old->km_LoKeyMapTypes, sizeof(types));
    memcpy(map, old->km_LoKeyMap, sizeof(map));
    t = map[0x15];
    map[0x15] = map[0x31];
    map[0x31] = t;
    t = types[0x15];
    types[0x15] = types[0x31];
    types[0x31] = (UBYTE)t;
    t = map[0x32];
    map[0x32] = map[0x33];
    map[0x33] = t;
    t = types[0x32];
    types[0x32] = types[0x33];
    types[0x33] = (UBYTE)t;
    types[0x2b] = KCF_SHIFT;
    map[0x2b] = ('^' << 8) | '#';
    km.km_LoKeyMapTypes = types;
    km.km_LoKeyMap = map;
    for (pass = 0; pass < 2; pass++) {
        if (pass)
            SetKeyMapDefault(&km);
        window(pass ? "own keymap, IDCMP_VANILLAKEY" : "default keymap, IDCMP_VANILLAKEY",
               IDCMP_VANILLAKEY | IDCMP_RAWKEY | IDCMP_MENUPICK, FALSE);
        window(pass ? "own keymap, string gadget" : "default keymap, string gadget",
               IDCMP_GADGETUP | IDCMP_VANILLAKEY | IDCMP_RAWKEY | IDCMP_MENUPICK, TRUE);
    }
    SetKeyMapDefault(old);
    CloseDevice((struct IORequest *)inp);
    return 0;
}
