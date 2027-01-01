/*
 * SimpleGad: a window without a title, with one button that is a frame drawn around it.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <intuition/intuition.h>

#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>

#include <stdio.h>

struct Library *IntuitionBase;

#define WIDTH  110
#define HEIGHT 44

/* two pixels outside of the button on all sides */
static WORD g_corners[] = { 0, HEIGHT + 3, 0, 0, WIDTH + 3, 0, WIDTH + 3, HEIGHT + 3, 0, HEIGHT + 3 };

static struct Border g_frame = {
    .LeftEdge = -2, .TopEdge = -2, .FrontPen = 1, .DrawMode = JAM1, .Count = 5, .XY = g_corners
};

static struct Gadget g_button = {
    .LeftEdge = 30, .TopEdge = 24, .Width = WIDTH, .Height = HEIGHT,
    .Flags = GFLG_GADGHCOMP,
    .Activation = GACT_IMMEDIATE | GACT_RELVERIFY,      /* tells when it goes down and when it comes up */
    .GadgetType = GTYP_BOOLGADGET,
    .GadgetRender = &g_frame,
    .GadgetID = 7
};

int main(void)
{
    struct Window *win;
    struct IntuiMessage *msg;
    ULONG class = 0;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase)
        return 20;
    win = OpenWindowTags(NULL,
                         WA_Width, 360, WA_Height, 110,
                         WA_Gadgets, (ULONG)&g_button,
                         WA_CloseGadget, TRUE, WA_Activate, TRUE,
                         WA_IDCMP, IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_CLOSEWINDOW,
                         TAG_END);
    while (win && class != IDCMP_CLOSEWINDOW)
    {
        WaitPort(win->UserPort);
        msg = (struct IntuiMessage *)GetMsg(win->UserPort);
        class = msg->Class;
        if (class == IDCMP_CLOSEWINDOW)
            printf("close\n");
        else
            printf("button %d %s\n", ((struct Gadget *)msg->IAddress)->GadgetID, class == IDCMP_GADGETDOWN ? "down" : "up");
        ReplyMsg((struct Message *)msg);
    }
    if (win)
        CloseWindow(win);
    CloseLibrary(IntuitionBase);
    return win ? 0 : 20;
}
