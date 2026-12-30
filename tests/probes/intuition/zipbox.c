/*
 * Probe (Task S23): ZipWindow() of a window with WA_Zoom.  Do its limits count
 * for the other box, those at the beginning or those of now, and what does -1/-1
 * as its place mean?  And without a sizing gadget?
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <dos/dos.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct IntuitionBase *IntuitionBase;

static void box(const char *what, WORD x, WORD y, WORD w, WORD h)
{
    probe_s(what);
    probe_dec(x);
    probe_ch('/');
    probe_dec(y);
    probe_ch('/');
    probe_dec(w);
    probe_ch('/');
    probe_dec(h);
}

static BOOL sizeable = TRUE;

static void show(const char *what, LONG min, LONG max, WORD x, WORD y, WORD w, WORD h, char change)
{
    WORD zoom[4];
    struct Window *win;
    int i;

    zoom[0] = x;
    zoom[1] = y;
    zoom[2] = w;
    zoom[3] = h;
    win = OpenWindowTags(NULL, WA_Left, 10, WA_Top, 20, WA_Width, 300, WA_Height, 100,
                         min ? WA_MinWidth : TAG_IGNORE, 80, min ? WA_MinHeight : TAG_IGNORE, 50,
                         max ? WA_MaxWidth : TAG_IGNORE, max < 0 ? -1 : 400,
                         max ? WA_MaxHeight : TAG_IGNORE, max < 0 ? -1 : 150,
                         WA_SizeGadget, sizeable, WA_DepthGadget, TRUE, WA_DragBar, TRUE, WA_Zoom, (ULONG)zoom, TAG_DONE);
    if (!win)
        return;
    probe_s(what);
    box(": limits ", win->MinWidth, win->MinHeight, win->MaxWidth, win->MaxHeight);
    switch (change) {
    case 'l': WindowLimits(win, 150, 90, 350, 110); break;
    case 's': WindowLimits(win, 10, 10, 0, 0); break;
    case 'm': MoveWindow(win, 40, 30); break;
    }
    Delay(5);
    for (i = 0; i < 3; i++) {
        ZipWindow(win);
        Delay(5);
        box(", ", win->LeftEdge, win->TopEdge, win->Width, win->Height);
        if (change == 'm' && i == 1) {
            MoveWindow(win, 5, 5);
            Delay(5);
        }
    }
    probe_ch('\n');
    CloseWindow(win);
}

int main(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase)
        return 20;
    show("small", 1, 1, 30, 40, 20, 20, 0);
    show("large", 1, 1, 30, 40, 500, 200, 0);
    show("large, no greatest size", 1, -1, 30, 40, 500, 200, 0);
    show("large, no limits given", 0, 0, 30, 40, 500, 200, 0);
    show("small, no limits given", 0, 0, 30, 40, 100, 60, 0);
    show("small, limits change", 1, 1, 30, 40, 120, 60, 'l');
    show("large, limits change", 1, 1, 30, 40, 390, 140, 'l');
    show("small, smaller limits", 1, 1, 30, 40, 20, 20, 's');
    show("-1/-1, moved", 1, 1, -1, -1, 200, 60, 'm');
    show("-1/-1/-1/-1", 1, 1, -1, -1, -1, -1, 'm');
    show("-2/-1, moved", 1, 1, -2, -1, 200, 60, 'm');
    P_SECTION("no sizing gadget");
    sizeable = FALSE;
    show("small", 1, 1, 30, 40, 20, 20, 0);
    show("large", 1, 1, 30, 40, 500, 200, 0);
    show("large, no limits given", 0, 0, 30, 40, 500, 200, 0);
    show("small, no limits given", 0, 0, 30, 40, 100, 60, 0);
    show("small, limits change", 1, 1, 30, 40, 120, 60, 'l');
    show("large, limits change", 1, 1, 30, 40, 390, 140, 'l');
    show("-1/-1, moved", 1, 1, -1, -1, 200, 60, 'm');
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
