/*
 * Probe (Task S12b): the width of a system requester whose title is longer
 * than its text or than the screen, and where its buttons are then.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;

static void show(WORD title_len, WORD body_len, const char *labels)
{
    static char title[200], body[200];
    struct EasyStruct es = {sizeof(es), 0, (UBYTE *)title, (UBYTE *)body, (UBYTE *)labels};
    struct Window *w;
    struct Gadget *g;

    memset(title, 'T', title_len); title[title_len] = 0;
    memset(body, 'b', body_len); body[body_len] = 0;
    probe_s("title "); probe_dec(title_len);
    probe_s(" text "); probe_dec(body_len);
    probe_s(": ");
    w = BuildEasyRequestArgs(NULL, &es, 0, NULL);
    if ((ULONG)w < 2)
    {
        probe_dec((LONG)w);
        probe_ch('\n');
        return;
    }
    probe_dec(w->Width); probe_ch('x'); probe_dec(w->Height);
    for (g = w->FirstGadget; g; g = g->NextGadget)
        if (!(g->GadgetType & GTYP_SYSGADGET) && g->Width)
        {
            probe_s(" ["); probe_dec(g->LeftEdge); probe_ch(','); probe_dec(g->TopEdge);
            probe_ch(' '); probe_dec(g->Width); probe_ch(']');
        }
    probe_ch('\n');
    FreeSysRequest(w);
}

int main(void)
{
    static const WORD lens[] = { 0, 5, 12, 13, 20, 40, 60, 70, 74, 75, 76, 80, 120 };
    WORD i;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    if (!IntuitionBase)
        return 20;
    for (i = 0; i < (WORD)(sizeof(lens) / sizeof(lens[0])); i++)
        show(lens[i], 10, "Yes|No");
    P_SECTION("one button, three buttons");
    show(90, 10, "Ok");
    show(90, 10, "Yes|Perhaps|No");
    P_SECTION("the text is wider than the screen");
    show(5, 74, "Yes|No");
    show(5, 76, "Yes|No");
    show(5, 90, "Yes|No");
    show(5, 150, "Yes|Perhaps|No");
    show(90, 90, "Yes|No");
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
