/*
 * Probe (Phase 281): how a string gadget moves its text when the cursor leaves
 * the visible cells: typing past the end, cursor keys, Backspace, Delete and
 * insertion in the middle, left, centred and right justified.
 * rdd: original look (prints hashes of text)
 * rdd: the look is in 0x[0-9a-f]{8}
 */
#include <exec/memory.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GfxBase;

static struct Window *w;
static struct IOStdReq *inp;
static struct Gadget g;
static struct StringInfo si;
static UBYTE buf[64], undo[64];

/* state, and per cell: . empty, h text, # cursor (its pen is text or 1) */
static void state(const char *label)
{
    WORD x, y, i;

    probe_s(label);
    ps_kv("pos", si.BufferPos);
    ps_kv("num", si.NumChars);
    ps_kv("disp", si.DispPos);
    ps_kv("count", si.DispCount);
    ps_kv("cleft", si.CLeft);
    probe_ch(' ');
    for (i = 0; i < 5; i++) {
        LONG sum = 0;

        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++)
                sum = sum * 3 + ReadPixel(w->RPort, 24 + i * 8 + x, 30 + y);
        probe_ch(' ');
        probe_hex(sum, 8);
    }
    probe_ch('\n');
}

static void key(UWORD code, UWORD qual, const char *label)
{
    static struct InputEvent ie;
    int i;

    for (i = 0; i < 2; i++) {
        ie.ie_NextEvent = NULL;
        ie.ie_Class = IECLASS_RAWKEY;
        ie.ie_SubClass = 0;
        ie.ie_Code = i ? code | IECODE_UP_PREFIX : code;
        ie.ie_Qualifier = qual;
        ie.ie_EventAddress = NULL;
        inp->io_Command = IND_WRITEEVENT;
        inp->io_Data = (APTR)&ie;
        inp->io_Length = sizeof(ie);
        DoIO((struct IORequest *)inp);
    }
    Delay(3);
    state(label);
}

#define LEFT  0x4f
#define RIGHT 0x4e

static void run(UWORD act, const char *name)
{
    static const UWORD abc[] = { 0x20, 0x35, 0x33, 0x22, 0x12, 0x23, 0x24 };
    int i;

    P_SECTION(name);
    memset(&g, 0, sizeof(g));
    memset(&si, 0, sizeof(si));
    memset(buf, 0, sizeof(buf));
    si.Buffer = buf;
    si.UndoBuffer = undo;
    si.MaxChars = 12;
    g.LeftEdge = 24;
    g.TopEdge = 30;
    g.Width = 36;
    g.Height = 11;
    g.Activation = GACT_RELVERIFY | act;
    g.GadgetType = GTYP_STRGADGET;
    g.SpecialInfo = &si;
    SetAPen(w->RPort, 0);
    RectFill(w->RPort, 8, 20, 120, 50);
    AddGList(w, &g, -1, 1, NULL);
    RefreshGList(&g, w, NULL, 1);
    ActivateGadget(&g, w, NULL);
    Delay(5);
    state("active");
    for (i = 0; i < 7; i++)
        key(abc[i], 0, "type");
    for (i = 0; i < 6; i++)
        key(LEFT, 0, "left");
    for (i = 0; i < 6; i++)
        key(RIGHT, 0, "right");
    for (i = 0; i < 3; i++)
        key(0x41, 0, "backspace");
    key(LEFT, IEQUALIFIER_LSHIFT, "shift left");
    key(0x20, 0, "type");
    key(0x46, 0, "delete");
    key(RIGHT, IEQUALIFIER_LSHIFT, "shift right");
    for (i = 0; i < 7; i++)
        key(abc[i], 0, "type");
    key(LEFT, IEQUALIFIER_LSHIFT, "shift left");
    key(RIGHT, IEQUALIFIER_LSHIFT, "shift right");
    key(0x41, IEQUALIFIER_LSHIFT, "shift backspace");
    key(0x10, IEQUALIFIER_RCOMMAND, "Amiga Q");
    key(0x44, 0, "return");
    ActivateGadget(&g, w, NULL);
    Delay(5);
    key(0x20, 0, "active again, type");
    key(0x45, 0, "escape");
    key(0x35, 0, "type");
    ActivateGadget(&g, w, NULL);
    Delay(5);
    state("active again");
    key(0x4f, IEQUALIFIER_LSHIFT, "shift left");
    key(0x46, IEQUALIFIER_LSHIFT, "shift delete");
    key(0x44, 0, "return");
    RemoveGList(w, &g, 1);

    /* a long text, not active */
    strcpy((char *)buf, "abcdefg");
    si.BufferPos = 7;
    si.DispPos = 0;
    RefreshGList(&g, w, NULL, 1);
    state("cursor behind the text, not active");
    si.DispPos = 5;
    RefreshGList(&g, w, NULL, 1);
    state("DispPos 5");
    si.BufferPos = 2;
    RefreshGList(&g, w, NULL, 1);
    state("BufferPos 2");
}

int main(void)
{
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 37);
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    w = OpenWindowTags(NULL, WA_Left, 0, WA_Top, 20, WA_Width, 240, WA_Height, 70,
                       WA_Title, (ULONG)"S", WA_Activate, TRUE, WA_IDCMP, IDCMP_GADGETUP, TAG_END);
    if (!w)
        return 20;
    Delay(10);
    run(0, "left");
    run(GACT_STRINGCENTER, "centre");
    run(GACT_STRINGRIGHT, "right");
    CloseWindow(w);
    CloseDevice((struct IORequest *)inp);
    return 0;
}
