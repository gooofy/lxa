/*
 * gtheld.h - for the probes about GadTools gadgets that are held down
 * (gadtools/arrow*, list*, levelmsgs): a window with one gadget, and what
 * GT_GetIMsg() gives its program while the user holds the select button.
 *
 * How to read a line: "." is a timer event of input.device (one every 6 frames,
 * tickprobe.h); after it what the program got: "down", "up" and "move" with the
 * message's code, "button" with its code, "tick".  "*": the message has the time
 * of a timer event.  (w): its IAddress is the window, (?): neither that nor the
 * gadget that CreateGadget() returned.  [top:line] is a listview's GTLV_Top and
 * the line that is highlighted (-: none), when they change.
 *
 * intuition/btnheld uses the same lines for the button classes; "update" with the
 * GA_ID is an IDCMP_IDCMPUPDATE.
 */
#ifndef LXA_GTHELD_H
#define LXA_GTHELD_H
#include "tickprobe.h"

static struct Window *win;
static struct Gadget *list, *pub, *shown_in;    /* shown_in: GTLV_ShowSelected's string gadget */
static struct NewGadget ng;
static struct List items;       /* "00" to "39" */
static struct Node nodes[40];
static char numbers[40][4];
static ULONG attr;              /* the gadget's level */
static WORD ax, ay, bx, by;     /* its arrows: less and more */
static WORD dots;
static WORD late;               /* a message is answered so many timer events later; -1: none is taken */
static BOOL quiet, raw, lines, no_level;       /* GetMsg() only; a listview: show its lines; codes mean nothing */
static LONG last_top, last_line;
static char last_text[20];

#define ALL_IDCMP (IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_MOUSEMOVE | IDCMP_MOUSEBUTTONS | IDCMP_INTUITICKS)

static BOOL gt_init(void)
{
    WORD i;

    if (!tick_init())
        return FALSE;
    NewList(&items);
    for (i = 0; i < 40; i++) {
        numbers[i][0] = '0' + i / 10;
        numbers[i][1] = '0' + i % 10;
        nodes[i].ln_Name = numbers[i];
        AddTail(&items, &nodes[i]);
    }
    memset(&ng, 0, sizeof(ng));
    ng.ng_VisualInfo = GetVisualInfo(w->WScreen, TAG_END);
    ng.ng_GadgetID = 5;
    return ng.ng_VisualInfo != NULL;
}

/* begin a gadget list; the box is in the window */
static struct Gadget *box(WORD width, WORD height)
{
    ng.ng_LeftEdge = ng.ng_TopEdge = 20;
    ng.ng_Width = width;
    ng.ng_Height = height;
    list = NULL;
    shown_in = NULL;
    return CreateContext(&list);
}

static WORD rptqueue = 3;       /* WA_RptQueue; 3 is the default */

static void open_win(ULONG idcmp)
{
    win = OpenWindowTags(NULL, WA_Left, 300, WA_Top, 20, WA_Width, 200, WA_Height, 130, WA_Activate, TRUE,
                         WA_Title, (ULONG)"GadTools", WA_Gadgets, (ULONG)list, WA_IDCMP, idcmp,
                         WA_RptQueue, rptqueue, TAG_END);
    GT_RefreshWindow(win, NULL);
    last_top = last_line = -2;
    last_text[0] = 0;
    dots = nev = 0;
}

/* Top 5 of 40, 4 visible; the arrows are below or at the right end */
static void scroller(const char *name, BOOL vert, BOOL imm, BOOL rel, ULONG idcmp)
{
    struct Gadget *x = box(vert ? 16 : 120, vert ? 80 : 12);

    P_SECTION(name);
    attr = GTSC_Top;
    pub = CreateGadget(SCROLLER_KIND, x, &ng, GTSC_Top, 5, GTSC_Total, 40, GTSC_Visible, 4, GTSC_Arrows, 12,
                       PGA_Freedom, vert ? LORIENT_VERT : LORIENT_HORIZ, GA_Immediate, imm, GA_RelVerify, rel,
                       TAG_END);
    ax = vert ? 28 : 122;
    ay = vert ? 80 : 26;
    bx = vert ? 28 : 135;
    by = vert ? 95 : 26;
    open_win(idcmp);
}

/* GTLV_Top 5; 9 lines of 8 rows from row 22 on */
#define LINE(n) (26 + (n) * 8)

static void listview(const char *name, struct List *labels, ULONG tag, ULONG data, ULONG idcmp)
{
    struct Gadget *x = box(100, 80);

    P_SECTION(name);
    pub = CreateGadget(LISTVIEW_KIND, x, &ng, GTLV_Labels, (ULONG)labels, GTLV_Top, 5, tag, data, TAG_END);
    ax = bx = 112;
    ay = 80;
    by = 90;
    lines = TRUE;
    attr = GTLV_Selected;
    open_win(idcmp);
}

static void close_win(void)
{
    CloseWindow(win);
    FreeGadgets(list);
    raw = FALSE;
}

static void update(const struct IntuiMessage *m)
{
    struct TagItem *t = (struct TagItem *)m->IAddress;

    for (; t && t->ti_Tag != TAG_END; t++) {
        if (t->ti_Tag == GA_ID)
            probe_dec(t->ti_Data);
        else
            ps_kx("and tag", t->ti_Tag, 8);
    }
    if (m->Code || m->Qualifier)
        ps_kx("qualifier", m->Qualifier, 4);
}

static void message(const struct IntuiMessage *m)
{
    const char *what = m->Class == IDCMP_GADGETDOWN ? " down=" : m->Class == IDCMP_GADGETUP ? " up=" :
                       m->Class == IDCMP_MOUSEMOVE ? " move=" : m->Class == IDCMP_MOUSEBUTTONS ? " button=" :
                       m->Class == IDCMP_INTUITICKS ? " tick" : m->Class == IDCMP_IDCMPUPDATE ? " update=" :
                       " other";

    if (quiet && m->Class == IDCMP_INTUITICKS)
        return;
    probe_s(what);
    if (m->Class == IDCMP_IDCMPUPDATE)
        update(m);
    else if (what[1] != 't' && what[1] != 'o') {
        /* what is no level is left out: anything may be there on 3.1 */
        if (raw || no_level || m->IAddress == (APTR)win)
            probe_s(m->Class == IDCMP_MOUSEBUTTONS ? (m->Code & IECODE_UP_PREFIX ? "released" : "pressed") : "..");
        else
            probe_dec((WORD)m->Code);
    }
    if (m->IAddress != (APTR)pub && m->Class != IDCMP_IDCMPUPDATE)
        probe_s(m->IAddress == (APTR)win ? "(w)" : "(?)");
    if (find(m->Seconds, m->Micros))
        probe_ch('*');
}

/* a listview's state, if it is another one */
static void show_lines(void)
{
    LONG top = -1, line = -1;
    WORD i;
    char *text;

    GT_GetGadgetAttrs(pub, win, NULL, GTLV_Top, (ULONG)&top, TAG_END);
    for (i = 0; i < 9; i++)
        if (ReadPixel(win->RPort, 90, 25 + i * 8))
            line = i;
    if (top != last_top || line != last_line) {
        probe_s(" [");
        probe_dec(top);
        probe_ch(':');
        if (line < 0)
            probe_ch('-');
        else
            probe_dec(line);
        probe_ch(']');
        last_top = top;
        last_line = line;
    }
    if (shown_in) {
        text = (char *)((struct StringInfo *)shown_in->SpecialInfo)->Buffer;
        if (strcmp(text, last_text)) {
            ps_str("", text);
            strcpy(last_text, text);
        }
    }
}

static void show_dots(void)
{
    for (; dots < nev; dots++)
        if (!quiet)
            probe_s(" .");
}

static void listen(void)
{
    struct IntuiMessage *m;
    LONG t;
    WORD n;

    show_dots();
    while (late >= 0 && (m = raw ? (struct IntuiMessage *)GetMsg(win->UserPort) : GT_GetIMsg(win->UserPort))) {
        show_dots();
        message(m);
        if (lines)
            show_lines();
        if (late) {
            for (n = nev + late, t = now(); nev < n; t = now())
                WaitTOF();
            while (!gone(t, 2))
                WaitTOF();
        }
        if (raw)
            ReplyMsg((struct Message *)m);
        else
            GT_ReplyIMsg(m);
    }
    show_dots();
    if (lines)
        show_lines();
}

/* until n more timer events have come, and two frames, so that what the user
 * does next is never near one */
static void wait(WORD n)
{
    LONG t = now();

    for (n += nev; nev < n; t = now()) {
        WaitTOF();
        listen();
    }
    while (!gone(t, 2)) {
        WaitTOF();
        listen();
    }
}

/* the pointer to x, y of the window */
static void point(WORD x, WORD y)
{
    static struct InputEvent ie;
    static struct IEPointerPixel pp;

    memset(&ie, 0, sizeof(ie));
    pp.iepp_Screen = win->WScreen;
    pp.iepp_Position.X = win->LeftEdge + x;
    pp.iepp_Position.Y = win->TopEdge + y;
    ie.ie_Class = IECLASS_NEWPOINTERPOS;
    ie.ie_SubClass = IESUBCLASS_PIXEL;
    ie.ie_Code = IECODE_NOBUTTON;
    ie.ie_EventAddress = (APTR)&pp;
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ie;
    inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)inp);
}

static void button(BOOL on)
{
    write_event(IECLASS_RAWMOUSE, on ? IECODE_LBUTTON : IECODE_LBUTTON | IECODE_UP_PREFIX,
                IEQUALIFIER_RELATIVEMOUSE | (on ? IEQUALIFIER_LEFTBUTTON : 0));
}

/* a line begins: the button goes down at x, y */
static void hold(const char *label, WORD x, WORD y)
{
    struct IntuiMessage *m;
    WORD n;

    point(x, y);
    for (n = nev + 1; nev < n;) {
        WaitTOF();
        while ((m = (struct IntuiMessage *)GetMsg(win->UserPort)))
            ReplyMsg((struct Message *)m);
    }
    Delay(2);
    while ((m = (struct IntuiMessage *)GetMsg(win->UserPort)))
        ReplyMsg((struct Message *)m);
    nev = dots = 0;
    probe_s(label);
    probe_ch(':');
    button(TRUE);
}

static void to(const char *label, WORD x, WORD y)
{
    probe_ch(' ');
    probe_s(label);
    point(x, y);
}

/* the line ends with what one more tick does and the gadget's state; the one
 * before that is not shown, as the last lines may take 3.1 longer to draw */
static void ended(void)
{
    LONG v = -1;

    quiet = TRUE;
    wait(1);
    quiet = FALSE;
    wait(1);
    if (attr) {
        GT_GetGadgetAttrs(pub, win, NULL, attr, (ULONG)&v, TAG_END);
        ps_kv("; at", v);
    }
    probe_ch('\n');
}

static void release(void)
{
    probe_s(" released");
    button(FALSE);
    late = 0;
    ended();
}

/* the pointer leaves the gadget before the button is released */
static void release_beside(void)
{
    to("out", 150, 100);
    wait(1);
    release();
}

#endif
