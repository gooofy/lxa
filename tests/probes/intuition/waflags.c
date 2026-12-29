/*
 * Probe: WA_Flags together with the tags for single flags, before and after it, on and off:
 * window->Flags, and with a NewWindow.
 */
#include <string.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct Library *IntuitionBase;

#define KNOWN (WFLG_SIZEGADGET | WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET | WFLG_SIMPLE_REFRESH | \
               WFLG_REPORTMOUSE | WFLG_BORDERLESS | WFLG_RMBTRAP | WFLG_NOCAREREFRESH | WFLG_SIZEBRIGHT | WFLG_SIZEBBOTTOM)

static void one(const char *what, struct NewWindow *nw, Tag a, ULONG av, Tag b, ULONG bv, Tag c, ULONG cv)
{
    struct TagItem tags[] = { { WA_Width, 200 }, { WA_Height, 60 }, { a, av }, { b, bv }, { c, cv }, { TAG_END, 0 } };
    struct Window *w = OpenWindowTagList(nw, tags);

    printf("%s: ", what);
    if (w) {
        printf("%lx top %d\n", w->Flags & KNOWN, w->BorderTop);
        CloseWindow(w);
    } else
        printf("none\n");
}

int main(void)
{
    struct NewWindow nw;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    memset(&nw, 0, sizeof(nw));
    nw.Width = 200;
    nw.Height = 60;
    nw.DetailPen = nw.BlockPen = -1;
    nw.MinWidth = nw.MinHeight = 10;
    nw.MaxWidth = nw.MaxHeight = 200;
    nw.Flags = WFLG_CLOSEGADGET | WFLG_NOCAREREFRESH;
    nw.Type = WBENCHSCREEN;
    one("WA_DragBar, WA_Flags 0", NULL, WA_DragBar, TRUE, WA_Flags, 0, TAG_IGNORE, 0);
    one("WA_Flags 0, WA_DragBar", NULL, WA_Flags, 0, WA_DragBar, TRUE, TAG_IGNORE, 0);
    one("WA_DragBar, WA_Flags depth", NULL, WA_DragBar, TRUE, WA_Flags, WFLG_DEPTHGADGET, TAG_IGNORE, 0);
    one("WA_DragBar FALSE, WA_Flags drag", NULL, WA_DragBar, FALSE, WA_Flags, WFLG_DRAGBAR, TAG_IGNORE, 0);
    one("WA_Flags drag, WA_DragBar FALSE", NULL, WA_Flags, WFLG_DRAGBAR, WA_DragBar, FALSE, TAG_IGNORE, 0);
    one("WA_Flags drag, WA_Flags depth", NULL, WA_Flags, WFLG_DRAGBAR, WA_Flags, WFLG_DEPTHGADGET, TAG_IGNORE, 0);
    one("WA_Flags drag, WA_Flags 0", NULL, WA_Flags, WFLG_DRAGBAR, WA_Flags, 0, TAG_IGNORE, 0);
    one("WA_RMBTrap, WA_Flags drag, WA_DepthGadget", NULL, WA_RMBTrap, TRUE, WA_Flags, WFLG_DRAGBAR, WA_DepthGadget, TRUE);
    one("WA_SimpleRefresh, WA_Flags drag, WA_Borderless", NULL, WA_SimpleRefresh, TRUE, WA_Flags, WFLG_DRAGBAR, WA_Borderless, TRUE);
    one("WA_ReportMouse, WA_NoCareRefresh, WA_Flags drag", NULL, WA_ReportMouse, TRUE, WA_NoCareRefresh, TRUE, WA_Flags, WFLG_DRAGBAR);
    one("NewWindow alone", &nw, TAG_IGNORE, 0, TAG_IGNORE, 0, TAG_IGNORE, 0);
    one("NewWindow, WA_Flags drag", &nw, WA_Flags, WFLG_DRAGBAR, TAG_IGNORE, 0, TAG_IGNORE, 0);
    one("NewWindow, WA_Flags 0", &nw, WA_Flags, 0, TAG_IGNORE, 0, TAG_IGNORE, 0);
    one("NewWindow, WA_CloseGadget FALSE, WA_Flags drag", &nw, WA_CloseGadget, FALSE, WA_Flags, WFLG_DRAGBAR, TAG_IGNORE, 0);
    CloseLibrary(IntuitionBase);
    return 0;
}
