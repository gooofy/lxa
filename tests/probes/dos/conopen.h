/* A table of names for CON: windows: which window opens, and when (Task S23) */
#ifndef CONOPEN_H
#define CONOPEN_H

#include "conwin.h"

static struct Screen *pub;      /* a second public screen, if the probe has one */

/* opens it, writes a byte, closes it; zip: also where its zoom gadget leads to */
static void show_name(const char *spec, BOOL zip)
{
    BPTR con;
    struct Window *w;

    note_windows();
    con = Open((STRPTR)spec, MODE_NEWFILE);
    probe_s(spec);
    probe_s("\n    ");
    if (!con) {
        probe_s("Open() fails\n");
        return;
    }
    Delay(1);
    if (!new_window())
        probe_s("at the first Write(): ");
    if (Write(con, (APTR)"x", 1) != 1)
        probe_s("Write() fails ");
    Delay(2);
    w = new_window();
    if (w && pub)
        probe_s(w->WScreen == pub ? "S23PUB " : "Workbench ");
    put_window(w);
    if (w && zip) {
        ZipWindow(w);
        Delay(5);
        probe_s("    zoomed ");
        put_box(w->LeftEdge, w->TopEdge, w->Width, w->Height);
        probe_ch('\n');
    }
    Close(con);
    Delay(2);
    w = new_window();
    if (w) {
        probe_s("    stays after Close()");
        ActivateWindow(w);
        Delay(3);
        key(KEY_BACKSLASH, IEQUALIFIER_CONTROL);
        probe_s(new_window() ? ", also with Ctrl-\\\n" : " until Ctrl-\\\n");
    }
}

static BOOL open_intuition(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    return IntuitionBase != NULL;
}

#endif
