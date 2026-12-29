/*
 * helpprobe.h - for the probes about gadget help (intuition/gadgethelp and
 * intuition/helpgroup): the windows A and B, of one help group, and C, gadgets of
 * all kinds in A, and what each window is told.  Intuition looks where the
 * pointer is with the timer events, every six frames: said() waits longer.
 */
#ifndef LXA_HELPPROBE_H
#define LXA_HELPPROBE_H
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include "holdprobe.h"

static struct Window *c;
static struct IClass *cl;
static struct Gadget *hit, *code, *none, *unasked, *off;
static struct ExtGadget ext, noext, str;
static WORD tests, lastx, lasty;
static ULONG lastmethod;

static ULONG dispatch(register struct IClass *cls __asm("a0"), register Object *o __asm("a2"),
                      register Msg msg __asm("a1"))
{
    typedef ULONG (*Entry)(register struct IClass *cl __asm("a0"), register Object *o __asm("a2"),
                           register Msg msg __asm("a1"));

    switch (msg->MethodID) {
    case GM_HELPTEST:
        tests++;
        lastx = ((struct gpHitTest *)msg)->gpht_Mouse.X;
        lasty = ((struct gpHitTest *)msg)->gpht_Mouse.Y;
        switch (((struct Gadget *)o)->GadgetID) {
        case 11: return GMR_HELPHIT;
        case 12: return GMR_HELPCODE | 0x1234;
        case 13: return GMR_NOHELPHIT;
        default: return GMR_HELPHIT;
        }
    case GM_HITTEST:
        return GMR_GADGETHIT;
    case GM_GOACTIVE:
        return GMR_MEACTIVE;
    case GM_HANDLEINPUT:
        return ((struct gpInput *)msg)->gpi_IEvent->ie_Class == IECLASS_RAWMOUSE &&
               ((struct gpInput *)msg)->gpi_IEvent->ie_Code == (IECODE_LBUTTON | IECODE_UP_PREFIX) ? GMR_NOREUSE : GMR_MEACTIVE;
    case GM_GOINACTIVE:
    case GM_RENDER:
        return 0;
    }
    return ((Entry)cls->cl_Super->cl_Dispatcher.h_Entry)(cls->cl_Super, o, msg);
}

static void port(const char *who, struct Window *win)
{
    struct IntuiMessage *m;
    struct Gadget *gad;

    while ((m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
        if (m->Class == IDCMP_GADGETHELP) {
            gad = (struct Gadget *)m->IAddress;
            probe_s(" "); probe_s(who); probe_s(":");
            if (!gad)
                probe_s("0");
            else if (gad == (struct Gadget *)w || gad == (struct Gadget *)b || gad == (struct Gadget *)c)
                probe_s(gad == (struct Gadget *)w ? "A" : gad == (struct Gadget *)b ? "B" : "C");
            else if (gad->GadgetType & GTYP_SYSGADGET) {
                probe_s("sys");
                probe_hex(gad->GadgetType & GTYP_SYSTYPEMASK, 2);
            } else
                probe_dec(gad->GadgetID);
            probe_ch('/');
            probe_hex(m->Code, 4);
            if (m->IDCMPWindow != win)
                probe_s("(other window)");
            if (m->MouseX != win->MouseX || m->MouseY != win->MouseY)
                probe_s("(other place)");
        } else {
            probe_s(" "); probe_s(who);
            probe_s(m->Class == IDCMP_ACTIVEWINDOW ? "+" : m->Class == IDCMP_INACTIVEWINDOW ? "-" : m->Class == IDCMP_GADGETDOWN ? " down" :
                    m->Class == IDCMP_GADGETUP ? " up" : m->Class == IDCMP_MOUSEBUTTONS ? " button" : " other");
        }
        ReplyMsg((struct Message *)m);
    }
}

static void said(const char *label)
{
    Delay(10);
    probe_s(label);
    probe_s(":");
    port("A", w);
    port("B", b);
    port("C", c);
    if (tests) {
        probe_s(" asked ");
        probe_s(tests == 1 ? "once" : "more than once");
        probe_s(" at ");
        probe_dec(lastx); probe_ch('/'); probe_dec(lasty);
        tests = 0;
    }
    probe_ch('\n');
}

static void to(const char *label, WORD x, WORD y)
{
    go(x, y);
    said(label);
}

static struct Gadget *make(WORD id, WORD x, BOOL help)
{
    return (struct Gadget *)NewObject(cl, NULL, GA_ID, id, GA_Left, x, GA_Top, 70, GA_Width, 30, GA_Height, 10,
                                      GA_GadgetHelp, help, TAG_END);
}

static void plain(struct ExtGadget *e, WORD id, WORD x, UWORD flags, ULONG more)
{
    memset(e, 0, sizeof(*e));
    e->LeftEdge = x;
    e->TopEdge = 85;
    e->Width = 30;
    e->Height = 10;
    e->Flags = flags;
    e->GadgetType = GTYP_BOOLGADGET;
    e->GadgetID = id;
    e->MoreFlags = more;
}

static BOOL help_init(void)
{
    WORD i;

    if (!hold_init())
        return FALSE;
    cl = MakeClass(NULL, (STRPTR)"gadgetclass", NULL, 0, 0);
    if (!cl)
        return FALSE;
    cl->cl_Dispatcher.h_Entry = (HOOKFUNC)dispatch;
    for (i = 0; i < 3; i++) {
        struct Window *n = OpenWindowTags(NULL, WA_Left, i == 1 ? 370 : 50, WA_Top, i == 2 ? 132 : 12,
            WA_Width, i == 1 ? 80 : 300, WA_Height, i == 2 ? 50 : 100, WA_Title, (ULONG)(i == 0 ? "A" : i == 1 ? "B" : "C"),
            WA_Flags, WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET | WFLG_SIZEGADGET | WFLG_ACTIVATE,
            WA_IDCMP, IDCMP_GADGETHELP | IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW | IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS,
            i == 0 ? WA_HelpGroup : i == 1 ? WA_HelpGroupWindow : TAG_IGNORE, i == 0 ? 4711 : (ULONG)w, TAG_END);
        if (i == 0) w = n;
        if (i == 1) b = n;
        if (i == 2) c = n;
        if (!n)
            return FALSE;
    }
    hit = make(11, 10, TRUE);
    code = make(12, 50, TRUE);
    none = make(13, 90, TRUE);
    unasked = make(14, 130, FALSE);
    off = make(15, 170, TRUE);
    off->Flags |= GFLG_DISABLED;
    AddGList(w, hit, -1, 1, NULL);
    AddGList(w, code, -1, 1, NULL);
    AddGList(w, none, -1, 1, NULL);
    AddGList(w, unasked, -1, 1, NULL);
    AddGList(w, off, -1, 1, NULL);
    plain(&ext, 21, 10, GFLG_EXTENDED | GFLG_GADGHNONE, GMORE_GADGETHELP);
    plain(&noext, 22, 50, GFLG_EXTENDED | GFLG_GADGHNONE, 0);
    AddGList(w, (struct Gadget *)&ext, -1, 1, NULL);
    AddGList(w, (struct Gadget *)&noext, -1, 1, NULL);
    return TRUE;
}

static void help_exit(void)
{
    RemoveGList(w, hit, 1);
    RemoveGList(w, code, 1);
    RemoveGList(w, none, 1);
    RemoveGList(w, unasked, 1);
    RemoveGList(w, off, 1);
    RemoveGList(w, (struct Gadget *)&ext, 1);
    RemoveGList(w, (struct Gadget *)&noext, 1);
    CloseWindow(c);
    CloseWindow(b);
    CloseWindow(w);
    DisposeObject(hit);
    DisposeObject(code);
    DisposeObject(none);
    DisposeObject(unasked);
    DisposeObject(off);
    FreeClass(cl);
    CloseDevice((struct IORequest *)inp);
}

#endif
