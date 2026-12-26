/*
 * Two windows with different menus; the one opened first is not active.
 * The harness's `menu` step must select from the active window's menus, as
 * the reference's agent does (tests/rdd/test_restart.py).
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
struct IntuitionBase *IntuitionBase = NULL;

static struct IntuiText text = {0, 1, JAM2, 0, 1, NULL, (UBYTE *)"Pick", NULL};
static struct MenuItem item = {NULL, 0, 0, 60, 10, ITEMTEXT | ITEMENABLED | HIGHCOMP, 0, &text, NULL, 0, NULL, 0};
static struct Menu first = {NULL, 0, 0, 60, 10, MENUENABLED, (BYTE *)"First", &item};
static struct Menu second = {NULL, 0, 0, 60, 10, MENUENABLED, (BYTE *)"Second", &item};

int main(void)
{
    static struct NewWindow nw = {0, 20, 200, 60, 0, 1, IDCMP_MENUPICK, WFLG_DEPTHGADGET, NULL, NULL,
                                  (UBYTE *)"First", NULL, NULL, 0, 0, 0, 0, WBENCHSCREEN};
    struct Window *a, *b = NULL;
    struct IntuiMessage *msg;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase)
        return RETURN_FAIL;
    a = OpenWindow(&nw);
    nw.LeftEdge = 220;
    nw.Title = (UBYTE *)"Second";
    nw.Flags |= WFLG_ACTIVATE;
    if (a)
        b = OpenWindow(&nw);
    if (b)
    {
        SetMenuStrip(a, &first);
        SetMenuStrip(b, &second);
        WaitPort(b->UserPort);
        while ((msg = (struct IntuiMessage *)GetMsg(b->UserPort)))
            ReplyMsg((struct Message *)msg);
        PutStr((STRPTR)"picked in the second window\n");
        ClearMenuStrip(b);
        ClearMenuStrip(a);
        CloseWindow(b);
    }
    if (a)
        CloseWindow(a);
    CloseLibrary((struct Library *)IntuitionBase);
    return b ? RETURN_OK : RETURN_FAIL;
}
