/*
 * Probe: Window.Parent and Window.Descendant, and which window is active after
 * the active one closes, also when it was opened without WFLG_ACTIVATE and
 * activated later (the progress window of Directory Opus 5).
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct Library *IntuitionBase;

static struct Screen *g_scr;
static struct Window *g_w[4];           /* A, B, C, D */

static void one(const struct Window *w)
{
    WORD i;

    for (i = 0; i < 4; i++)
        if (w && g_w[i] == w) {
            probe_ch('A' + i);
            return;
        }
    probe_s(w ? "other" : "none");
}

static void state(const char *label)
{
    WORD i;

    Delay(5);
    probe_s(label);
    probe_s(": active ");
    one(((struct IntuitionBase *)IntuitionBase)->ActiveWindow);
    for (i = 0; i < 4; i++)
        if (g_w[i]) {
            probe_s(", ");
            probe_ch('A' + i);
            probe_s(" parent ");
            one(g_w[i]->Parent);
            probe_s(" descendant ");
            one(g_w[i]->Descendant);
        }
    probe_ch('\n');
}

static void open_it(WORD i, BOOL active)
{
    g_w[i] = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_scr, WA_Left, i * 40, WA_Top, 20 + i * 10,
                            WA_Width, 150, WA_Height, 60, WA_DragBar, TRUE, WA_Activate, active, TAG_END);
}

static void close_it(WORD i)
{
    struct Window *w = g_w[i];

    g_w[i] = NULL;
    CloseWindow(w);
}

static void close_all(void)
{
    WORD i;

    for (i = 3; i >= 0; i--)
        if (g_w[i])
            close_it(i);
    Delay(5);
}

int main(void)
{
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    if (!IntuitionBase || !(g_scr = OpenScreenTags(NULL, SA_Depth, 2, SA_DisplayID, 0x8000, TAG_END)))
        return 0;

    P_SECTION("B activated later");
    open_it(0, TRUE);
    state("A");
    open_it(1, FALSE);
    state("B opened");
    ActivateWindow(g_w[1]);
    state("B activated");
    close_it(1);
    state("B closed");
    close_all();

    P_SECTION("C active in between");
    open_it(0, TRUE);
    open_it(1, FALSE);
    open_it(2, FALSE);
    ActivateWindow(g_w[2]);
    state("C activated");
    ActivateWindow(g_w[1]);
    state("B activated");
    close_it(1);
    state("B closed");
    close_all();

    P_SECTION("the parent closes first");
    open_it(0, TRUE);
    open_it(1, TRUE);
    open_it(2, TRUE);
    state("three");
    close_it(1);
    state("B closed");
    close_it(2);
    state("C closed");
    close_all();

    P_SECTION("two children, the parent closes");
    open_it(0, TRUE);
    open_it(1, TRUE);
    ActivateWindow(g_w[0]);
    Delay(5);
    open_it(2, TRUE);
    ActivateWindow(g_w[0]);
    Delay(5);
    open_it(3, TRUE);
    state("four");
    close_it(2);
    state("C closed");
    ActivateWindow(g_w[0]);
    Delay(5);
    close_it(0);
    state("A closed");
    ActivateWindow(g_w[1]);
    Delay(5);
    close_it(1);
    state("B closed");
    close_all();

    P_SECTION("two children, the grandparent takes them");
    open_it(0, TRUE);
    open_it(1, TRUE);
    open_it(2, TRUE);
    ActivateWindow(g_w[1]);
    Delay(5);
    open_it(3, TRUE);
    state("four");
    close_it(1);
    state("B closed");
    close_it(3);
    state("D closed");
    ActivateWindow(g_w[2]);
    Delay(5);
    close_it(2);
    state("C closed");
    close_all();

    P_SECTION("opened while another window is active, never activated");
    open_it(0, TRUE);
    open_it(1, FALSE);
    open_it(2, FALSE);
    state("three");
    close_it(0);
    state("A closed");
    ActivateWindow(g_w[2]);
    state("C activated");
    close_it(2);
    state("C closed");
    close_all();

    CloseScreen(g_scr);
    CloseLibrary(IntuitionBase);
    return 0;
}
