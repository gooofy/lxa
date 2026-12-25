/*
 * Probe (Phase 281): keys the keymap gives a string for, of 1 to 200
 * characters: what console.device reads, what IDCMP_VANILLAKEY windows and
 * string gadgets make of them.
 */
#include <devices/console.h>
#include <devices/conunit.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <devices/keymap.h>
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

static struct IOStdReq *inp, *con;
static struct Window *w;
static UBYTE buf[64], undo[64], data[256];
static struct StringInfo si = { buf, undo, 0, sizeof(buf) };
static struct Gadget g = { NULL, 20, 30, 300, 10, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_STRGADGET, NULL, NULL, NULL, 0, &si };

/* the lengths; the keys are 0x01 ... */
static const UBYTE len[] = { 1, 2, 8, 9, 16, 17, 40, 200 };
#define NKEYS ((WORD)sizeof(len))
static UBYTE strings[NKEYS][2 + 200];

static void key(UWORD code)
{
    static struct InputEvent ie;
    WORD up;

    for (up = 0; up < 2; up++) {
        memset(&ie, 0, sizeof(ie));
        ie.ie_Class = IECLASS_RAWKEY;
        ie.ie_Code = up ? code | IECODE_UP_PREFIX : code;
        inp->io_Command = IND_WRITEEVENT;
        inp->io_Data = (APTR)&ie;
        inp->io_Length = sizeof(ie);
        DoIO((struct IORequest *)inp);
    }
    Delay(4);
}

static void text(const char *label, const UBYTE *p, LONG n)
{
    probe_s(label);
    ps_kv("", n);
    probe_s(" \"");
    while (n-- > 0)
        probe_ch(*p++);
    probe_s("\"\n");
}

static void sections(void)
{
    WORD i;
    struct IntuiMessage *m;

    P_SECTION("console.device, a read is pending");
    con->io_Data = (APTR)w;
    con->io_Length = sizeof(struct Window);
    if (OpenDevice((STRPTR)"console.device", CONU_STANDARD, (struct IORequest *)con, 0))
        return;
    for (i = 0; i < NKEYS; i++) {
        con->io_Command = CMD_READ;
        con->io_Data = (APTR)data;
        con->io_Length = sizeof(data);
        SendIO((struct IORequest *)con);
        key(1 + i);
        ps_kv("length", len[i]);
        if (!CheckIO((struct IORequest *)con)) {
            AbortIO((struct IORequest *)con);
            WaitIO((struct IORequest *)con);
            probe_s(": nothing\n");
            continue;
        }
        WaitIO((struct IORequest *)con);
        text(":", data, con->io_Actual);
    }
    P_SECTION("console.device, read afterwards");
    for (i = 1; i < 6; i++)
        key(1 + i);
    con->io_Command = CMD_READ;
    con->io_Data = (APTR)data;
    con->io_Length = sizeof(data);
    DoIO((struct IORequest *)con);
    text("all:", data, con->io_Actual);
    CloseDevice((struct IORequest *)con);

    P_SECTION("IDCMP_VANILLAKEY");
    ModifyIDCMP(w, IDCMP_VANILLAKEY | IDCMP_RAWKEY);
    for (i = 0; i < NKEYS; i++) {
        key(1 + i);
        ps_kv("length", len[i]);
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            if (!(m->Code & IECODE_UP_PREFIX)) {
                probe_s(m->Class == IDCMP_VANILLAKEY ? " vanilla " : m->Class == IDCMP_RAWKEY ? " raw " : " other ");
                probe_hex(m->Code, 2);
            }
            ReplyMsg((struct Message *)m);
        }
        probe_ch('\n');
    }

    P_SECTION("string gadget");
    ActivateGadget(&g, w, NULL);
    for (i = 0; i < NKEYS; i++) {
        key(1 + i);
        ps_kv("length", len[i]);
        text(":", buf, strlen((char *)buf));
        ps_kv("pos", si.BufferPos);
        probe_ch('\n');
    }
}

int main(void)
{
    static struct KeyMap km;
    static UBYTE types[0x40];
    static ULONG map[0x40];
    struct KeyMap *old;
    WORD i, k;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    KeymapBase = OpenLibrary((STRPTR)"keymap.library", 37);
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    con = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (!IntuitionBase || !KeymapBase || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    old = AskKeyMapDefault();
    km = *old;
    memcpy(types, old->km_LoKeyMapTypes, sizeof(types));
    memcpy(map, old->km_LoKeyMap, sizeof(map));
    for (i = 0; i < NKEYS; i++) {
        strings[i][0] = len[i];
        strings[i][1] = 2;
        for (k = 0; k < len[i]; k++)
            strings[i][2 + k] = (UBYTE)('a' + (i + k) % 26);
        types[1 + i] = KCF_STRING;
        map[1 + i] = (ULONG)strings[i];
    }
    km.km_LoKeyMapTypes = types;
    km.km_LoKeyMap = map;
    SetKeyMapDefault(&km);
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 400, WA_Height, 60, WA_Title, (ULONG)"K",
                       WA_Activate, TRUE, WA_Gadgets, (ULONG)&g, TAG_END);
    if (w) {
        Delay(20);
        sections();
        CloseWindow(w);
    }
    SetKeyMapDefault(old);
    CloseDevice((struct IORequest *)inp);
    return 0;
}
