/*
 * Probe (Task S12b): on which screen OpenWindowTagList() opens a window that
 * several tags name one for, and whether it is a visitor there (closing the
 * screen has to wait for it).  W: the Workbench, A and B: public screens of
 * the program, B is the default one.
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/modeid.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <utility/tagitem.h>
#include "probe.h"

struct Library *IntuitionBase;

static BYTE g_sig;
static struct Screen *g_w, *g_a, *g_b;

static WORD visitors(struct Screen *s)
{
    struct List *l = LockPubScreenList();
    struct PubScreenNode *n;
    WORD v = -1;

    for (n = (struct PubScreenNode *)l->lh_Head; n->psn_Node.ln_Succ; n = (struct PubScreenNode *)n->psn_Node.ln_Succ)
        if (n->psn_Screen == s)
            v = n->psn_VisitorCount;
    UnlockPubScreenList();
    return v;
}

static void one(const char *name, struct NewWindow *nw, ULONG tag1, ULONG data1, ULONG tag2, ULONG data2)
{
    struct TagItem tags[5];
    struct Window *w;
    WORD a = visitors(g_a), b = visitors(g_b), ww = visitors(g_w);

    tags[0].ti_Tag = tag1; tags[0].ti_Data = data1;
    tags[1].ti_Tag = tag2; tags[1].ti_Data = data2;
    tags[2].ti_Tag = WA_Width; tags[2].ti_Data = 100;
    tags[3].ti_Tag = WA_Height; tags[3].ti_Data = 40;
    tags[4].ti_Tag = TAG_END;
    probe_s(name); probe_s(": ");
    w = OpenWindowTagList(nw, tags);
    if (!w)
    {
        probe_s("no window\n");
        return;
    }
    probe_s(w->WScreen == g_a ? "A" : w->WScreen == g_b ? "B" : w->WScreen == g_w ? "W" : "?");
    if (w->Flags & WFLG_VISITOR)
        probe_s(" visitor");
    probe_s(" counts +");
    probe_dec(visitors(g_a) - a); probe_s(" +");
    probe_dec(visitors(g_b) - b); probe_s(" +");
    probe_dec(visitors(g_w) - ww);
    SetSignal(0, 1UL << g_sig);
    CloseWindow(w);
    if (SetSignal(0, 1UL << g_sig) & (1UL << g_sig))
        probe_s(" signal");
    probe_s(" closed +");
    probe_dec(visitors(g_a) - a); probe_s(" +");
    probe_dec(visitors(g_b) - b); probe_s(" +");
    probe_dec(visitors(g_w) - ww);
    probe_ch('\n');
}

/* the default public screen by name and by lock */
static void def(const char *when)
{
    UBYTE name[MAXPUBSCREENNAME + 1];
    struct Screen *s;

    name[0] = 0;
    GetDefaultPubScreen(name);
    s = LockPubScreen(NULL);
    probe_s(when); probe_s(": "); probe_s((char *)name); probe_ch(' ');
    probe_s(s == g_a ? "A" : s == g_b ? "B" : s == g_w ? "W" : "?");
    probe_ch('\n');
    if (s)
        UnlockPubScreen(NULL, s);
}

int main(void)
{
    static struct NewWindow nw = { 0, 20, 100, 40, 0xff, 0xff, 0, 0, NULL, NULL, NULL, NULL, NULL,
                                   0, 0, 0, 0, WBENCHSCREEN };
    ULONG a, b, w;
    struct Screen *s;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    if (!IntuitionBase)
        return 20;
    g_w = LockPubScreen((STRPTR)"Workbench");
    g_sig = AllocSignal(-1);
    g_a = OpenScreenTags(NULL, SA_DisplayID, HIRES_KEY, SA_Depth, 1, SA_PubName, (ULONG)"PROBE_A",
                         SA_PubSig, g_sig, SA_PubTask, (ULONG)FindTask(NULL), TAG_END);
    g_b = OpenScreenTags(NULL, SA_DisplayID, HIRES_KEY, SA_Depth, 1, SA_PubName, (ULONG)"PROBE_B", TAG_END);
    if (!g_w || !g_a || !g_b)
        return 20;
    P_SECTION("a screen with a public name that is still private");
    one("Custom A", NULL, WA_CustomScreen, (ULONG)g_a, TAG_IGNORE, 0);
    one("Pub A", NULL, WA_PubScreen, (ULONG)g_a, TAG_IGNORE, 0);
    one("PubName A", NULL, WA_PubScreenName, (ULONG)"PROBE_A", TAG_IGNORE, 0);
    P_SECTION("? is a screen without a public name");
    s = OpenScreenTags(NULL, SA_DisplayID, HIRES_KEY, SA_Depth, 1, TAG_END);
    one("Custom ?", NULL, WA_CustomScreen, (ULONG)s, TAG_IGNORE, 0);
    one("Pub ?", NULL, WA_PubScreen, (ULONG)s, TAG_IGNORE, 0);
    nw.Type = PUBLICSCREEN;
    nw.Screen = s;
    one("PUBLICSCREEN on ?", &nw, TAG_IGNORE, 0, TAG_IGNORE, 0);
    nw.Type = WBENCHSCREEN;
    nw.Screen = NULL;
    CloseScreen(s);
    PubScreenStatus(g_a, 0);
    PubScreenStatus(g_b, 0);
    SetDefaultPubScreen((STRPTR)"PROBE_B");
    a = (ULONG)g_a; b = (ULONG)g_b; w = (ULONG)g_w;

    P_SECTION("one tag");
    one("none", NULL, TAG_IGNORE, 0, TAG_IGNORE, 0);
    one("Custom W", NULL, WA_CustomScreen, w, TAG_IGNORE, 0);
    one("Pub W", NULL, WA_PubScreen, w, TAG_IGNORE, 0);
    one("Custom A", NULL, WA_CustomScreen, a, TAG_IGNORE, 0);
    one("Pub A", NULL, WA_PubScreen, a, TAG_IGNORE, 0);
    one("Custom NULL", NULL, WA_CustomScreen, 0, TAG_IGNORE, 0);
    one("Pub NULL", NULL, WA_PubScreen, 0, TAG_IGNORE, 0);
    one("PubName A", NULL, WA_PubScreenName, (ULONG)"PROBE_A", TAG_IGNORE, 0);
    P_SECTION("two tags, the same screen");
    one("Custom W, Pub W", NULL, WA_CustomScreen, w, WA_PubScreen, w);
    one("Pub W, Custom W", NULL, WA_PubScreen, w, WA_CustomScreen, w);
    one("Custom A, PubName A", NULL, WA_CustomScreen, a, WA_PubScreenName, (ULONG)"PROBE_A");
    one("PubName A, Custom A", NULL, WA_PubScreenName, (ULONG)"PROBE_A", WA_CustomScreen, a);
    P_SECTION("two tags, two screens");
    one("Custom A, Pub W", NULL, WA_CustomScreen, a, WA_PubScreen, w);
    one("Pub W, Custom A", NULL, WA_PubScreen, w, WA_CustomScreen, a);
    one("Custom W, Pub A", NULL, WA_CustomScreen, w, WA_PubScreen, a);
    one("Custom A, PubName B", NULL, WA_CustomScreen, a, WA_PubScreenName, (ULONG)"PROBE_B");
    one("PubName B, Custom A", NULL, WA_PubScreenName, (ULONG)"PROBE_B", WA_CustomScreen, a);
    one("Pub A, PubName W", NULL, WA_PubScreen, a, WA_PubScreenName, (ULONG)"Workbench");
    one("PubName W, Pub A", NULL, WA_PubScreenName, (ULONG)"Workbench", WA_PubScreen, a);
    P_SECTION("with a name that no screen has");
    one("PubName X", NULL, WA_PubScreenName, (ULONG)"PROBE_X", TAG_IGNORE, 0);
    one("PubName X, FallBack", NULL, WA_PubScreenName, (ULONG)"PROBE_X", WA_PubScreenFallBack, TRUE);
    one("Custom A, PubName X", NULL, WA_CustomScreen, a, WA_PubScreenName, (ULONG)"PROBE_X");
    one("PubName X, Custom A", NULL, WA_PubScreenName, (ULONG)"PROBE_X", WA_CustomScreen, a);
    one("PubName X, Pub A", NULL, WA_PubScreenName, (ULONG)"PROBE_X", WA_PubScreen, a);
    P_SECTION("one of them NULL");
    one("Custom NULL, Pub A", NULL, WA_CustomScreen, 0, WA_PubScreen, a);
    one("Pub A, Custom NULL", NULL, WA_PubScreen, a, WA_CustomScreen, 0);
    one("Custom A, Pub NULL", NULL, WA_CustomScreen, a, WA_PubScreen, 0);
    one("Pub NULL, Custom A", NULL, WA_PubScreen, 0, WA_CustomScreen, a);
    P_SECTION("NewWindow of type WBENCHSCREEN");
    one("none", &nw, TAG_IGNORE, 0, TAG_IGNORE, 0);
    one("Custom A", &nw, WA_CustomScreen, a, TAG_IGNORE, 0);
    one("Pub A", &nw, WA_PubScreen, a, TAG_IGNORE, 0);
    P_SECTION("NewWindow of type CUSTOMSCREEN on A");
    nw.Type = CUSTOMSCREEN;
    nw.Screen = g_a;
    one("none", &nw, TAG_IGNORE, 0, TAG_IGNORE, 0);
    one("Custom B", &nw, WA_CustomScreen, b, TAG_IGNORE, 0);
    one("Pub B", &nw, WA_PubScreen, b, TAG_IGNORE, 0);
    one("Pub NULL", &nw, WA_PubScreen, 0, TAG_IGNORE, 0);
    P_SECTION("NewWindow of type PUBLICSCREEN on A");
    nw.Type = PUBLICSCREEN;
    one("none", &nw, TAG_IGNORE, 0, TAG_IGNORE, 0);
    one("Custom B", &nw, WA_CustomScreen, b, TAG_IGNORE, 0);

    P_SECTION("the default public screen");
    def("now");
    SetDefaultPubScreen((STRPTR)"PROBE_X");
    def("after a name that no screen has");
    SetDefaultPubScreen((STRPTR)"probe_a");
    def("after probe_a");
    PubScreenStatus(g_a, PSNF_PRIVATE);
    def("PROBE_A private");
    PubScreenStatus(g_a, 0);
    def("PROBE_A public again");
    SetDefaultPubScreen((STRPTR)"PROBE_B");
    probe_s("CloseScreen(B): "); probe_dec(CloseScreen(g_b) ? 1 : 0); probe_ch('\n');
    def("PROBE_B closed");
    SetDefaultPubScreen((STRPTR)"PROBE_A");
    def("after PROBE_A");
    SetDefaultPubScreen(NULL);
    def("after NULL");
    CloseScreen(g_a);
    UnlockPubScreen(NULL, g_w);
    CloseLibrary(IntuitionBase);
    return 0;
}
