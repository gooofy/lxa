/*
 * Probe: a window is opened while another task closes the active one.  Its
 * Parent must be a window that is still there (the chain: probe parentwin).
 * The priorities make the two tasks take turns inside of CloseWindow().
 */
#include <exec/types.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/alib_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct Library *IntuitionBase;

#define ROUNDS 30

static struct Screen *g_s;
static struct Window *volatile g_new;
static volatile int g_go, g_opened, g_quit;

static void opener(void)
{
    int last = 0;

    while (!g_quit) {
        while (g_go == last && !g_quit)
            Delay(1);
        if (g_quit)
            break;
        last = g_go;
        Delay(1);
        g_new = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 10, WA_Top, 20, WA_Width, 60,
                               WA_Height, 40, TAG_END);
        g_opened = last;
    }
    g_quit = 2;
}

int main(void)
{
    struct Window *a, *w;
    int i, gone = 0;
    volatile LONG k;

    if (!(IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39)))
        return 20;
    g_s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 4, SA_DisplayID, 0x8000, TAG_END);
    a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Width, 640, WA_Height, 250, WA_Activate, TRUE,
                       WA_SimpleRefresh, TRUE, TAG_END);
    CreateNewProcTags(NP_Entry, (ULONG)opener, NP_Priority, 5, NP_StackSize, 16384, TAG_END);
    for (i = 1; i <= ROUNDS; i++) {
        w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Width, 600, WA_Height, 240, WA_Activate, TRUE,
                           WA_GimmeZeroZero, TRUE, WA_DragBar, TRUE, TAG_END);
        Delay(2);
        g_go = i;
        Delay(1);
        for (k = 0; k < i * 1200; k++)
            ;
        CloseWindow(w);
        while (g_opened != i)
            Delay(1);
        if (g_new->Parent && g_new->Parent != a) {
            gone++;
            g_new->Parent = NULL;       /* closing it would write into freed memory */
        }
        CloseWindow(g_new);
    }
    g_quit = 1;
    while (g_quit != 2)
        Delay(1);
    Delay(5);
    P_LONG("rounds", ROUNDS);
    P_LONG("the parent is a closed window", gone);
    CloseWindow(a);
    CloseScreen(g_s);
    CloseLibrary(IntuitionBase);
    return 0;
}
