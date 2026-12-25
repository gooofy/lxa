/*
 * typeline.c - prints what is typed, character for character
 *
 * One line in a CON: window, then one in a string gadget; then it waits until
 * one of its two windows is closed and says which.  The driver hostinput_gtest
 * does all that through SDL events.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>

struct Library *IntuitionBase;

static UBYTE buf[80], undo[80];
static struct StringInfo si = { buf, undo, 0, sizeof(buf) };
static struct Gadget gad = { NULL, 20, 30, 400, 10, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_STRGADGET, NULL, NULL, NULL, 0, &si };

int main(void)
{
    static UBYTE line[80];
    struct Window *w, *w2;
    struct IntuiMessage *m;
    BPTR con;
    BOOL done = FALSE;

    if (!(IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37)))
        return 20;
    if (!(con = Open((STRPTR)"CON:0/20/600/80/Type a line", MODE_OLDFILE)))
        return 20;
    Printf((STRPTR)"READY console\n");
    Flush(Output());
    if (FGets(con, line, sizeof(line) - 1)) {
        line[strcspn((char *)line, "\n")] = 0;
        Printf((STRPTR)"console [%s]\n", (LONG)line);
    }
    Close(con);

    w = OpenWindowTags(NULL, WA_Left, 0, WA_Top, 20, WA_Width, 600, WA_Height, 80, WA_Title, (ULONG)"Type into the gadget",
                       WA_Activate, TRUE, WA_Gadgets, (ULONG)&gad, WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW,
                       WA_CloseGadget, TRUE, TAG_END);
    if (!w)
        return 20;
    ActivateGadget(&gad, w, NULL);
    Printf((STRPTR)"READY gadget\n");
    Flush(Output());
    while (!done) {
        WaitPort(w->UserPort);
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            done |= m->Class == IDCMP_GADGETUP;
            ReplyMsg((struct Message *)m);
        }
    }
    Printf((STRPTR)"gadget [%s]\n", (LONG)buf);

    w2 = OpenWindowTags(NULL, WA_Left, 30, WA_Top, 110, WA_Width, 300, WA_Height, 60, WA_Title, (ULONG)"Second",
                        WA_CloseGadget, TRUE, WA_IDCMP, IDCMP_CLOSEWINDOW, TAG_END);
    if (!w2)
        return 20;
    Printf((STRPTR)"READY close\n");
    Flush(Output());
    Wait((1L << w->UserPort->mp_SigBit) | (1L << w2->UserPort->mp_SigBit));
    Printf((STRPTR)"closed [%s]\n", (LONG)(GetMsg(w2->UserPort) ? w2->Title : w->Title));
    CloseWindow(w2);
    CloseWindow(w);
    CloseLibrary(IntuitionBase);
    return 0;
}
