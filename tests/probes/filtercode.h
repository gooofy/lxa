/*
 * filtercode.h - for the probes gadtools/filtercode, filterlist, filterall and
 * getcode: what GT_FilterIMsg(), GT_PostFilterIMsg(), GT_GetIMsg() and
 * GT_ReplyIMsg() write into Intuition's own message.
 *
 * A line has one entry for each message: what Intuition sent ((w): its
 * IAddress is the window), ">", what the program gets ("-": nothing), then what is
 * different in Intuition's message than before, after "f:" the first and after "p:"
 * the second call.  Numbers are codes.
 * 3.1 sends any code with a gadget's message, so where GadTools makes the code itself
 * the message is given the code 99 first.  "all": the program has changed each field
 * of the message that it got before it gave it back.
 */
#ifndef LXA_FILTERCODE_H
#define LXA_FILTERCODE_H
#include "gtheld.h"

static BOOL marked;     /* the gadget is one of those */
static WORD how;        /* 0: the filter functions, 1: the program changes the message, 2: GT_GetIMsg() */

static const char *name(ULONG class)
{
    return class == IDCMP_GADGETDOWN ? "down" : class == IDCMP_GADGETUP ? "up" : class == IDCMP_MOUSEMOVE ? "move" :
           class == IDCMP_MOUSEBUTTONS ? "button" : class == IDCMP_INTUITICKS ? "tick" : "other";
}

static void differs(const char *when, const struct IntuiMessage *was, const struct IntuiMessage *is)
{
    probe_s(when);
    if (is->Code != was->Code) {
        probe_ch(' ');
        probe_dec((WORD)is->Code);
    }
    if (is->Class != was->Class) {
        probe_ch(' ');
        probe_s(name(is->Class));
    }
    if (is->Qualifier != was->Qualifier)
        probe_s(" qualifier");
    if (is->IAddress != was->IAddress)
        probe_s(is->IAddress == (APTR)pub ? " gadget" : " address");
    if (is->MouseX != was->MouseX || is->MouseY != was->MouseY)
        probe_s(" mouse");
    if (is->Seconds != was->Seconds || is->Micros != was->Micros)
        probe_s(" time");
    if (is->IDCMPWindow != was->IDCMPWindow)
        probe_s(" window");
}

/* 77 is a code that nothing here has */
static void change(struct IntuiMessage *m)
{
    m->Class = IDCMP_RAWKEY;
    m->Code = 77;
    m->Qualifier ^= 0x4000;
    m->IAddress = (APTR)&how;
    m->MouseX++;
    m->Seconds++;
}

static void look(void)
{
    struct IntuiMessage *m, *f, was, got = { { { NULL } } }, first, second;
    BOOL odd;

    for (;;) {
        Forbid();
        m = (struct IntuiMessage *)win->UserPort->mp_MsgList.lh_Head;
        if (!m->ExecMessage.mn_Node.ln_Succ)
            m = NULL;
        else {
            if (marked && m->Class != IDCMP_MOUSEBUTTONS)
                m->Code = 99;
            was = *m;
        }
        Permit();
        if (!m)
            return;
        f = how == 2 ? GT_GetIMsg(win->UserPort) : GT_FilterIMsg((struct IntuiMessage *)GetMsg(win->UserPort));
        if (f)
            got = *f;
        /* GT_GetIMsg() may have taken several; one that it keeps it has replied */
        if (how == 2 && f && (f->Seconds != was.Seconds || f->Micros != was.Micros || f->Class != was.Class)) {
            probe_s(" ?");
            GT_ReplyIMsg(f);
            continue;
        }
        first = *m;
        if (f && how == 1)
            change(f);
        Forbid();               /* the message is Intuition's again after the reply */
        if (how == 2) {
            if (f)
                GT_ReplyIMsg(f);
        }
        else
            GT_PostFilterIMsg(f);
        second = *m;
        Permit();
        if (how < 2)
            ReplyMsg((struct Message *)m);

        odd = first.Code != was.Code || second.Code != first.Code;
        if (was.Class == IDCMP_INTUITICKS && !odd && !(how == 1 && f))
            continue;
        probe_ch(' ');
        probe_s(name(was.Class));
        if (was.IAddress == (APTR)win)
            probe_s("(w)");
        probe_ch('>');
        if (!f)
            probe_ch('-');
        else {
            probe_s(name(got.Class));
            if (got.IAddress == (APTR)pub && !no_level)
                probe_dec((WORD)got.Code);
        }
        if (!marked && how != 1 && !no_level && was.Class != IDCMP_MOUSEBUTTONS) {
            if (f) {                    /* the code it had may be the same by chance */
                was.Code = ~second.Code;
                first.Code = was.Code;
            }
        }
        differs(" f:", &was, &first);
        differs(" p:", &first, &second);
        probe_ch(',');
    }
}

static void gaze(WORD n)
{
    LONG t = now();

    for (n += nev; nev < n; t = now()) {
        WaitTOF();
        look();
    }
    while (!gone(t, 2)) {
        WaitTOF();
        look();
    }
}

static void drag(const char *label, WORD x, WORD y, WORD dx, WORD dy, WORD ticks)
{
    hold(label, x, y);
    gaze(ticks);
    if (dx || dy) {
        to("moved", x + dx, y + dy);
        gaze(1);
    }
    probe_s(" released");
    button(FALSE);
    gaze(1);
    probe_ch('\n');
}

/* a slider that has only some of its message classes, and what the pointer does later */
static void slider(const char *title, ULONG idcmp, BOOL report)
{
    struct Gadget *x = box(16, 100);

    P_SECTION(title);
    pub = CreateGadget(SLIDER_KIND, x, &ng, GTSL_Min, 0, GTSL_Max, 20, GTSL_Level, 10, PGA_Freedom, LORIENT_VERT,
                       GA_Immediate, TRUE, GA_RelVerify, TRUE, TAG_END);
    open_win(idcmp);
    if (report)
        ReportMouse(TRUE, win);
    drag("knob", 28, 70, 0, -10, 1);
    probe_s("later:");
    to("moved", 150, 100);
    gaze(1);
    probe_ch('\n');
    drag("beside", 150, 90, 0, 5, 1);
    probe_s("later:");
    to("moved", 150, 100);
    gaze(1);
    probe_ch('\n');
    close_win();
}

static void sliders(void)
{
    struct Gadget *x;

    scroller("scroller", TRUE, TRUE, TRUE, ALL_IDCMP);
    drag("arrow", bx, by, 0, 0, 5);
    drag("arrow, beside", bx, by, 100, 0, 5);
    drag("knob", 28, 32, 0, 20, 1);
    close_win();
    x = box(16, 100);
    pub = CreateGadget(SLIDER_KIND, x, &ng, GTSL_Min, 0, GTSL_Max, 20, GTSL_Level, 10, PGA_Freedom, LORIENT_VERT,
                       GA_Immediate, TRUE, GA_RelVerify, TRUE, TAG_END);
    open_win(ALL_IDCMP);
    drag("slider", 28, 70, 0, -10, 1);
    drag("by nothing", 28, 60, 0, 1, 1);
    close_win();
}

/* with other message classes than GadTools asks for */
static void slider_classes(void)
{
    slider("slider, no IDCMP_GADGETDOWN", ALL_IDCMP & ~IDCMP_GADGETDOWN, FALSE);
    slider("slider, no IDCMP_GADGETUP", ALL_IDCMP & ~IDCMP_GADGETUP, FALSE);
    slider("slider, WFLG_REPORTMOUSE", ALL_IDCMP, TRUE);
    slider("the same, no IDCMP_GADGETDOWN", ALL_IDCMP & ~IDCMP_GADGETDOWN, TRUE);
    slider("the same, no IDCMP_GADGETUP", ALL_IDCMP & ~IDCMP_GADGETUP, TRUE);
}

static void listviews(void)
{
    listview("listview", &items, GTLV_ShowSelected, 0, ALL_IDCMP);
    drag("line", 60, LINE(2), 0, 16, 1);
    drag("arrow", ax, ay, 0, 0, 5);
    close_win();
}

/* what the program does not get */
static void kept(void)
{
    struct Gadget *x;
    WORD i;

    listview("listview, knob and ends", &items, GTLV_ShowSelected, 0, ALL_IDCMP);
    drag("knob", 112, 36, 0, 10, 1);
    drag("beside", 112, 70, 0, 0, 1);
    close_win();
    for (i = 0; i < 2; i++) {
        listview(i ? "at the end" : "at the start", &items, TAG_IGNORE, 0, ALL_IDCMP);
        GT_SetGadgetAttrs(pub, win, NULL, GTLV_Top, i ? 31 : 0, TAG_END);
        drag("arrow", 112, i ? by : ay, 0, 0, 6);
        close_win();
    }
    for (i = 0; i < 4; i++) {
        x = box(16, 100);
        P_SECTION("neither GA_Immediate nor GA_RelVerify");
        pub = CreateGadget(i ? SCROLLER_KIND : SLIDER_KIND, x, &ng, GTSL_Min, 0, GTSL_Max, 20, GTSL_Level, 10,
                           GTSC_Total, 40, GTSC_Visible, 20, GTSC_Top, i == 1 ? 5 : i == 2 ? 0 : 20,
                           GTSC_Arrows, 12, PGA_Freedom, LORIENT_VERT, TAG_END);
        open_win(ALL_IDCMP);
        if (i < 2) {
            drag("knob", 28, i ? 45 : 70, 0, 10, 1);
            drag("by nothing", 28, i ? 55 : 80, 0, 1, 1);
            drag("beside", 28, i ? 85 : 110, 0, 0, 1);
        }
        else
            drag(i == 2 ? "arrow at the start" : "arrow at the end", 28, i == 2 ? 102 : 114, 0, 0, 6);
        close_win();
    }
}

static void others(void)
{
    static STRPTR labels[] = { (STRPTR)"a", (STRPTR)"b", (STRPTR)"c", NULL };
    struct Gadget *x;

    P_SECTION("others");
    x = box(80, 40);
    pub = CreateGadget(PALETTE_KIND, x, &ng, GTPA_Depth, 2, GTPA_Color, 1, TAG_END);
    open_win(ALL_IDCMP);
    drag("palette", 30, 40, 50, 10, 1);
    close_win();
    marked = FALSE;
    x = box(16, 40);
    pub = CreateGadget(MX_KIND, x, &ng, GTMX_Labels, (ULONG)labels, GTMX_Active, 0, GTMX_Spacing, 6, TAG_END);
    open_win(ALL_IDCMP);
    drag("mx", 25, 40, 0, 0, 1);
    close_win();
    x = box(80, 14);
    pub = CreateGadget(CYCLE_KIND, x, &ng, GTCY_Labels, (ULONG)labels, TAG_END);
    open_win(ALL_IDCMP);
    drag("cycle", 30, 26, 0, 0, 1);
    drag("again", 30, 26, 0, 0, 1);
    close_win();
    x = box(26, 11);
    pub = CreateGadget(CHECKBOX_KIND, x, &ng, TAG_END);
    open_win(ALL_IDCMP);
    drag("checkbox", 30, 26, 0, 0, 1);
    drag("again", 30, 26, 0, 0, 1);
    close_win();
    x = box(80, 14);
    pub = CreateGadget(BUTTON_KIND, x, &ng, TAG_END);
    no_level = TRUE;
    open_win(ALL_IDCMP);
    drag("button", 30, 26, 0, 0, 1);
    drag("no gadget", 150, 100, 0, 0, 1);
    no_level = FALSE;
    close_win();
}

static BOOL filter_init(WORD which)
{
    how = which;
    marked = TRUE;
    return gt_init();
}

static int filter_exit(void)
{
    FreeVisualInfo(ng.ng_VisualInfo);
    tick_exit();
    return 0;
}

#endif
