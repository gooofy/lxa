/*
 * Probe: system requesters that are larger than the screen: they open, cut to
 * its size, although OpenWindow() refuses such a window (probe
 * intuition/winfit).
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;

static void show(WORD lines, WORD tens)
{
    static char body[4000];
    struct EasyStruct es = {sizeof(es), 0, "Title", body, "Yes|No"};
    struct Window *w;
    WORD i;

    body[0] = 0;
    for (i = 0; i < lines; i++)
        strcat(body, "line\n");
    for (i = 0; i < tens; i++)
        strcat(body, "0123456789");
    probe_dec(lines);
    probe_s(" lines and ");
    probe_dec(tens * 10);
    probe_s(" characters: ");
    w = BuildEasyRequestArgs(NULL, &es, 0, NULL);
    if ((ULONG)w < 2)
    {
        probe_dec((LONG)w);
        probe_ch('\n');
        return;
    }
    probe_dec(w->LeftEdge);
    probe_ch(' ');
    probe_dec(w->TopEdge);
    probe_ch(' ');
    probe_dec(w->Width);
    probe_ch(' ');
    probe_dec(w->Height);
    probe_ch('\n');
    FreeSysRequest(w);
}

int main(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    show(3, 1);
    show(20, 1);
    show(30, 1);
    show(3, 9);
    show(40, 12);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
