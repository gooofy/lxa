/*
 * Probe: the arrow of a scroller is held in a window without one of the message
 * classes that belong to it, in a program that uses GetMsg(), and what
 * GT_FilterIMsg() and GT_PostFilterIMsg() return.  How to read a line: gtheld.h.
 */
#include "gtheld.h"

static void more(void)
{
    hold("more", bx, by);
    wait(6);
    release();
    hold("released beside it", bx, by);
    release_beside();
}

/* what the two functions return: - NULL, = the message, + a copy; then the code of
 * Intuition's message, if the program got one */
static void filter(void)
{
    struct IntuiMessage *m, *f, *p;
    BOOL held = TRUE, last;

    raw = TRUE;
    hold("more", bx, by);
    do {
        WaitTOF();
        last = nev >= 9;                /* asked before the messages are: its own is among them */
        while ((m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
            if (nev == 7 && held)       /* before the 7th tick's message is filtered, whenever it came */
                button(held = FALSE);
            f = GT_FilterIMsg(m);
            p = GT_PostFilterIMsg(f);
            message(m);
            probe_ch(!f ? '-' : f == m ? '=' : '+');
            probe_ch(!p ? '-' : p == m ? '=' : '+');
            if (f)
                probe_dec((WORD)m->Code);
            ReplyMsg((struct Message *)m);
        }
    } while (!last);
    probe_ch('\n');
}

int main(void)
{
    if (!gt_init())
        return 20;
    scroller("no IDCMP_INTUITICKS", TRUE, TRUE, TRUE, ALL_IDCMP & ~IDCMP_INTUITICKS);
    more();
    close_win();
    scroller("no IDCMP_MOUSEMOVE", TRUE, FALSE, TRUE, ALL_IDCMP & ~IDCMP_MOUSEMOVE);
    more();
    close_win();
    scroller("no IDCMP_GADGETDOWN", TRUE, TRUE, TRUE, ALL_IDCMP & ~IDCMP_GADGETDOWN);
    more();
    close_win();
    scroller("no IDCMP_MOUSEBUTTONS", TRUE, TRUE, TRUE, ALL_IDCMP & ~IDCMP_MOUSEBUTTONS);
    more();
    hold("then beside all gadgets", 150, 100);
    release();
    hold("then again", bx, by);
    wait(5);
    release();
    close_win();
    scroller("GetMsg()", TRUE, TRUE, TRUE, ALL_IDCMP);
    raw = TRUE;
    more();
    close_win();
    scroller("GT_FilterIMsg() itself", TRUE, TRUE, TRUE, ALL_IDCMP);
    filter();
    close_win();
    FreeVisualInfo(ng.ng_VisualInfo);
    tick_exit();
    return 0;
}
