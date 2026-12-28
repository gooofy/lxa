/*
 * depth_order - overlapping windows on the Workbench screen that change their
 * depth, for the driver screenview_gtest (a host window for each).
 *
 * Window 1 is filled with pen 1, window 2 with pen 2, window 3 with pen 3; 1 is
 * opened first, each next one covers part of the ones before.  After each key it
 * does the next of these, then prints "key":
 *   1 WindowToFront(1)     2 window 1 is filled with pen 0
 *   3 WindowToBack(1)      4 MoveWindowInFrontOf(1, 2): 3 1 2 from the front
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <stdio.h>

static struct Window *w[3];

static void fill(struct Window *win, UBYTE pen)
{
    SetAPen(win->RPort, pen);
    RectFill(win->RPort, 10, 20, win->Width - 11, win->Height - 11);
}

int main(void)
{
    static const char *titles[] = {"One", "Two", "Three"};
    struct Screen *wb = LockPubScreen(NULL);
    WORD i, step;

    for (i = 0; i < 3; i++)
    {
        w[i] = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)wb, WA_Left, 20 + 60 * i, WA_Top, 20 + 30 * i,
                              WA_Width, 200, WA_Height, 100, WA_Title, (ULONG)titles[i], WA_DragBar, TRUE,
                              WA_SmartRefresh, TRUE, WA_Activate, TRUE, WA_IDCMP, IDCMP_VANILLAKEY, TAG_DONE);
        if (!w[i])
            return 20;
        fill(w[i], i + 1);
        Delay(5);           /* seen before the next one covers it */
    }
    printf("READY\n");
    fflush(stdout);
    for (step = 1; step <= 4; step++)
    {
        struct Message *m;

        WaitPort(w[2]->UserPort);       /* the active one, whatever its depth */
        while ((m = GetMsg(w[2]->UserPort)))
            ReplyMsg(m);
        switch (step)
        {
            case 1: WindowToFront(w[0]); break;
            case 2: fill(w[0], 0); break;
            case 3: WindowToBack(w[0]); break;
            case 4: MoveWindowInFrontOf(w[0], w[1]); break;
        }
        Delay(5);
        printf("key %d\n", step);
        fflush(stdout);
    }
    Wait(SIGBREAKF_CTRL_C);
    return 0;
}
