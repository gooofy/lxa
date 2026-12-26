/*
 * Probe (Phase 261): string gadgets have no clipboard on AmigaOS 3.1, also
 * with ConClip running: right Amiga-V and right Amiga-C type the letters.
 */
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <clib/intuition_protos.h>
#include <inline/intuition.h>
#include "clipasync.h"

struct IntuitionBase *IntuitionBase = NULL;

static struct IOStdReq *input;

static UBYTE text[60] = "abcdef", undo[60];
static struct StringInfo info = {text, undo, 3, sizeof(text)};
static struct Gadget gadget = {NULL, 20, 30, 200, 10, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_STRGADGET,
                               NULL, NULL, NULL, 0, &info, 1, NULL};
static struct NewWindow nw = {0, 20, 400, 100, 0, 1, 0, WFLG_ACTIVATE | WFLG_DRAGBAR, NULL, NULL,
                              (UBYTE *)"String", NULL, NULL, 0, 0, 0, 0, WBENCHSCREEN};

static void amiga_key(const char *name, UWORD code)
{
    static struct InputEvent ie;
    int up;

    for (up = 0; up < 2; up++) {
        ie.ie_Class = IECLASS_RAWKEY;
        ie.ie_Code = up ? code | IECODE_UP_PREFIX : code;
        ie.ie_Qualifier = IEQUALIFIER_RCOMMAND | IEQUALIFIER_RELATIVEMOUSE;
        input->io_Command = IND_WRITEEVENT;
        input->io_Data = &ie;
        input->io_Length = sizeof(ie);
        DoIO((struct IORequest *)input);
    }
    Delay(10);
    P_STR(name, (const char *)text);
    P_LONG("  BufferPos", info.BufferPos);
}

int main(void)
{
    static const char clip[] = "FORM\0\0\0\x12" "FTXTCHRS\0\0\0\x06" "pasted";
    static UBYTE buf[40];
    struct MsgPort *port = CreateMsgPort();
    struct Window *w;
    int i;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    input = (struct IOStdReq *)CreateIORequest(port, sizeof(*input));
    if (!input || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)input, 0) != 0)
        return 20;
    for (i = 0; i < 2; i++)
        if (!open_job(i, port, 0))
            return 20;
    setup(0, 0, 0, (APTR)clip, 26);
    run(0, CMD_WRITE);
    run(0, CMD_UPDATE);

    w = OpenWindow(&nw);
    if (!w)
        return 20;
    AddGList(w, &gadget, -1, -1, NULL);
    RefreshGList(&gadget, w, NULL, -1);
    Delay(10);
    P_BOOL("ActivateGadget", ActivateGadget(&gadget, w, NULL));
    Delay(10);
    amiga_key("right Amiga-V", 0x34);
    amiga_key("right Amiga-C", 0x33);
    CloseWindow(w);

    setup(1, 0, 0, buf, sizeof(buf));
    run(1, CMD_READ);
    P_BYTES("the clip", buf, 26);
    run(1, CMD_READ);
    for (i = 0; i < 2; i++)
        close_job(i);
    CloseDevice((struct IORequest *)input);
    DeleteIORequest((struct IORequest *)input);
    DeleteMsgPort(port);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
