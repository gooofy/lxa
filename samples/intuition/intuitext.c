/*
 * IntuiText: PrintIText() with a list of texts and with a single one at the right edge, in a
 * window as large as the screen.  It closes after two seconds.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>

#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>

#include <stdio.h>

struct Library *IntuitionBase;

static struct IntuiText g_platform = {
    .FrontPen = 2, .BackPen = 3, .DrawMode = JAM2, .LeftEdge = 200, .TopEdge = 0, .IText = (UBYTE *)"Platform 9"
};
static struct IntuiText g_train = {
    .FrontPen = 3, .DrawMode = JAM1, .LeftEdge = 16, .TopEdge = 12, .IText = (UBYTE *)"Night train to Bergen", .NextText = &g_platform
};
static struct IntuiText g_time = {
    .DrawMode = JAM1, .IText = (UBYTE *)"23:25", .NextText = &g_train       /* in the color for texts */
};

static void write_texts(struct Window *win, struct DrawInfo *look)
{
    struct IntuiText late = {
        .FrontPen = look->dri_Pens[TEXTPEN], .DrawMode = JAM1,
        .ITextFont = win->WScreen->Font,        /* the others take the window's */
        .IText = (UBYTE *)"40 minutes late"
    };

    g_time.FrontPen = look->dri_Pens[TEXTPEN];
    PrintIText(win->RPort, &g_time, 36, 20);
    printf("three texts written\n");
    PrintIText(win->RPort, &late, win->Width - win->BorderRight - 8 - IntuiTextLength(&late), 60);
    printf("one text written at the right\n");
}

int main(void)
{
    struct Screen *scr;
    struct DrawInfo *look;
    struct Window *win = NULL;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase)
        return 20;
    scr = LockPubScreen(NULL);
    look = scr ? GetScreenDrawInfo(scr) : NULL;
    if (look)
        win = OpenWindowTags(NULL, WA_PubScreen, (ULONG)scr, WA_NoCareRefresh, TRUE, TAG_END);      /* no size */
    if (win)
    {
        printf("window %dx%d, frame %d, %d, %d, %d\n", win->Width, win->Height,
               win->BorderLeft, win->BorderTop, win->BorderRight, win->BorderBottom);
        write_texts(win, look);
        Delay(100);
        CloseWindow(win);
        printf("closed\n");
    }
    if (look)
        FreeScreenDrawInfo(scr, look);
    if (scr)
        UnlockPubScreen(NULL, scr);
    CloseLibrary(IntuitionBase);
    return win ? 0 : 20;
}
