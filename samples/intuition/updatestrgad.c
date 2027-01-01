/*
 * UpdateStrGad: a program that changes the text of a string gadget while its window shows it:
 * when the window becomes active, and after the user has entered something.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <intuition/intuition.h>

#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/utility_protos.h>

#include <stdio.h>
#include <string.h>

struct Library *IntuitionBase, *UtilityBase;

#define ROOM   40
#define WIDTH  230
#define HEIGHT 10

static UBYTE g_text[ROOM] = "nobody", g_undo[ROOM];
static struct StringInfo g_string = { .Buffer = g_text, .UndoBuffer = g_undo, .MaxChars = ROOM };

/* a line above and one below the text, joined at the sides */
static WORD g_lines[] = { WIDTH + 7, 0, 0, 0, 0, HEIGHT + 5, WIDTH + 7, HEIGHT + 5, WIDTH + 7, 0 };
static struct Border g_frame = {
    .LeftEdge = -4, .TopEdge = -3, .FrontPen = 1, .DrawMode = JAM1, .Count = 5, .XY = g_lines
};

static struct Gadget g_name = {
    .LeftEdge = 36, .TopEdge = 32, .Width = WIDTH, .Height = HEIGHT,
    .Flags = GFLG_GADGHCOMP, .Activation = GACT_RELVERIFY | GACT_STRINGCENTER,
    .GadgetType = GTYP_STRGADGET, .GadgetRender = &g_frame, .SpecialInfo = &g_string
};

/* Intuition must not use the text while it changes, so the gadget leaves the window for that. */
static void show_text(struct Window *win, const char *text)
{
    UWORD place = RemoveGList(win, &g_name, 1);

    strncpy((char *)g_text, text, ROOM - 1);
    g_string.BufferPos = g_string.DispPos = 0;
    AddGList(win, &g_name, place, 1, NULL);
    RefreshGList(&g_name, win, NULL, 1);
}

static void answer(struct Window *win)
{
    char name[ROOM];
    int i;

    for (i = 0; g_text[i]; i++)
        name[i] = ToUpper(g_text[i]);
    name[i] = 0;
    printf("entered '%s', shown '%s'\n", g_text, name);
    show_text(win, name);
}

static void watch(struct Window *win)
{
    struct IntuiMessage *msg;
    ULONG class = 0;

    while (class != IDCMP_CLOSEWINDOW)
    {
        WaitPort(win->UserPort);
        msg = (struct IntuiMessage *)GetMsg(win->UserPort);
        class = msg->Class;
        ReplyMsg((struct Message *)msg);
        if (class == IDCMP_ACTIVEWINDOW)
        {
            show_text(win, "who is there?");
            printf("active, the gadget too: %s\n", ActivateGadget(&g_name, win, NULL) ? "yes" : "no");
        }
        else if (class == IDCMP_GADGETUP)
            answer(win);
    }
    printf("close\n");
}

int main(void)
{
    struct Window *win = NULL;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    UtilityBase = OpenLibrary((STRPTR)"utility.library", 37);
    if (IntuitionBase && UtilityBase)
        win = OpenWindowTags(NULL, WA_Title, (ULONG)"Name", WA_Width, 310, WA_Height, 64, WA_CloseGadget, TRUE,
                             WA_Gadgets, (ULONG)&g_name, WA_Activate, TRUE,
                             WA_IDCMP, IDCMP_ACTIVEWINDOW | IDCMP_GADGETUP | IDCMP_CLOSEWINDOW, TAG_END);
    if (win)
    {
        watch(win);
        CloseWindow(win);
    }
    if (UtilityBase)
        CloseLibrary(UtilityBase);
    if (IntuitionBase)
        CloseLibrary(IntuitionBase);
    return win ? 0 : 20;
}
