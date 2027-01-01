/*
 * Talk2Boopsi: a slider and a number that keep each other up to date.  Each one is the other's
 * target (ICA_TARGET), so Intuition passes the value on and the program only waits for the
 * close gadget.  Then it asks both for their value and returns 10 if they do not fit.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <intuition/gadgetclass.h>
#include <intuition/icclass.h>
#include <intuition/intuition.h>

#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>

#include "../check.h"

struct Library *IntuitionBase;

#define FIRST   15      /* the value at the start */
#define LARGEST 60
#define KNOB    12      /* in the slider's units */

/* under which name one calls the value and under which the other */
static struct TagItem g_to_number[] = { { PGA_Top, STRINGA_LongVal }, { TAG_END, 0 } };
static struct TagItem g_to_slider[] = { { STRINGA_LongVal, PGA_Top }, { TAG_END, 0 } };

static struct Gadget *make_number(struct Window *win)
{
    return NewObject(NULL, (STRPTR)"strgclass",
                     GA_ID, 20, GA_Left, 200, GA_Top, win->BorderTop + 9, GA_Width, 40, GA_Height, 10,
                     STRINGA_LongVal, FIRST, STRINGA_MaxChars, 4, STRINGA_Justification, GACT_STRINGRIGHT,
                     TAG_END);
}

static struct Gadget *make_slider(struct Window *win)
{
    return NewObject(NULL, (STRPTR)"propgclass",
                     GA_ID, 10, GA_Left, 14, GA_Top, win->BorderTop + 7, GA_Width, 170, GA_Height, 14,
                     PGA_Freedom, FREEHORIZ, PGA_NewLook, TRUE,
                     PGA_Total, LARGEST + KNOB, PGA_Visible, KNOB, PGA_Top, FIRST,
                     TAG_END);
}

/* from now on "to" hears of each change of "from", under the name that it knows */
static void connect(struct Gadget *from, struct Gadget *to, struct TagItem *names)
{
    SetGadgetAttrs(from, NULL, NULL, ICA_TARGET, (ULONG)to, ICA_MAP, (ULONG)names, TAG_END);
}

static void watch(struct Window *win)
{
    struct Message *msg;

    WaitPort(win->UserPort);        /* it has no other messages than for the close gadget */
    while ((msg = GetMsg(win->UserPort)))
        ReplyMsg(msg);
}

static void compare(struct Gadget *slider, struct Gadget *number)
{
    ULONG left = 0, value = ~0;

    GetAttr(PGA_Top, slider, &left);
    GetAttr(STRINGA_LongVal, number, &value);
    printf("number: %ld\n", (long)value);
    check("slider", left, value > LARGEST ? LARGEST : value);      /* it ends there */
}

int main(void)
{
    struct Window *win;
    struct Gadget *number, *slider = NULL;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase)
        return 20;
    g_rc = 20;
    win = OpenWindowTags(NULL, WA_Title, (ULONG)"Two Gadgets", WA_Width, 260, WA_InnerHeight, 30,
                         WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_NoCareRefresh, TRUE,
                         WA_IDCMP, IDCMP_CLOSEWINDOW, TAG_END);
    if (win)
    {
        number = make_number(win);
        if (number)
            slider = make_slider(win);
        if (slider)
        {
            g_rc = 0;
            connect(slider, number, g_to_number);
            connect(number, slider, g_to_slider);
            AddGadget(win, slider, (UWORD)~0);
            AddGadget(win, number, (UWORD)~0);
            RefreshGList(slider, win, NULL, 2);
            watch(win);
            RemoveGList(win, slider, 2);
            compare(slider, number);
        }
        if (slider)
            DisposeObject(slider);
        if (number)
            DisposeObject(number);
        CloseWindow(win);
    }
    CloseLibrary(IntuitionBase);
    return g_rc;
}
