/*
 * Probe: a gadget of buttongclass or frbuttonclass is held: which notifications it
 * sends, to the window's IDCMP and to an object, and what its methods return.
 * How to read a line: gtheld.h.  The second line has the timer events too, and
 * after them the calls of the gadget and of its target:
 *   active, timer, button = the GMR_ value (a move's only if it is not 0)
 *   notify(GA_ID, opu_Flags)  OM_NOTIFY that reaches the gadget's own class
 *   update(GA_ID, opu_Flags)  OM_UPDATE of the target
 *   inactive(gpgi_Abort)
 */
#include <intuition/icclass.h>
#include <intuition/imageclass.h>
#include "gtheld.h"

static struct IClass *watch[2], *target;
static Object *frame, *aim;
static struct call {
    char what;          /* first letter of the word */
    WORD at;            /* nev */
    LONG a, b;
} calls[64];
static volatile WORD ncalls;

static void note(char what, LONG a, LONG b)
{
    if (ncalls < 64) {
        calls[ncalls].what = what;
        calls[ncalls].at = nev;
        calls[ncalls].a = a;
        calls[ncalls].b = b;
        ncalls++;
    }
}

static LONG ga_id(struct TagItem *t)
{
    for (; t->ti_Tag != TAG_END; t++)
        if (t->ti_Tag == GA_ID)
            return (LONG)t->ti_Data;
    return -99;
}

typedef ULONG (*Entry)(register struct IClass *cl __asm("a0"), register Object *o __asm("a2"),
                       register Msg msg __asm("a1"));

static ULONG watcher(register struct IClass *cl __asm("a0"), register Object *o __asm("a2"),
                     register Msg msg __asm("a1"))
{
    struct InputEvent *ie;
    ULONG r;

    if (msg->MethodID == OM_NOTIFY)
        note('n', ga_id(((struct opUpdate *)msg)->opu_AttrList), ((struct opUpdate *)msg)->opu_Flags);
    r = ((Entry)cl->cl_Super->cl_Dispatcher.h_Entry)(cl->cl_Super, o, msg);
    switch (msg->MethodID) {
    case GM_GOACTIVE:
        note('a', r, 0);
        break;
    case GM_HANDLEINPUT:
        ie = ((struct gpInput *)msg)->gpi_IEvent;
        if (ie->ie_Class == IECLASS_TIMER)
            note('t', r, 0);
        else if (ie->ie_Code != IECODE_NOBUTTON)
            note('b', r, 0);
        else if (r)             /* 3.1 adds moves to other events */
            note('m', r, 0);
        break;
    case GM_GOINACTIVE:
        note('i', ((struct gpGoInactive *)msg)->gpgi_Abort, 0);
        break;
    }
    return r;
}

static ULONG aimed(register struct IClass *cl __asm("a0"), register Object *o __asm("a2"),
                   register Msg msg __asm("a1"))
{
    if (msg->MethodID == OM_UPDATE) {
        note('u', ga_id(((struct opUpdate *)msg)->opu_AttrList), ((struct opUpdate *)msg)->opu_Flags);
        return 0;
    }
    return ((Entry)cl->cl_Super->cl_Dispatcher.h_Entry)(cl->cl_Super, o, msg);
}

static void show_calls(void)
{
    WORD i, n = 0;

    probe_s("   ");
    for (i = 0; i < ncalls; i++) {
        struct call *c = &calls[i];

        for (; n < c->at; n++)
            probe_s(" .");
        probe_s(c->what == 'a' ? " active=" : c->what == 't' ? " timer=" : c->what == 'm' ? " move=" :
                c->what == 'b' ? " button=" : c->what == 'n' ? " notify(" :
                c->what == 'u' ? " update(" : " inactive(");
        probe_dec(c->a);
        if (c->what == 'n' || c->what == 'u') {
            probe_ch(',');
            probe_dec(c->b);
        }
        if (c->what == 'n' || c->what == 'u' || c->what == 'i')
            probe_ch(')');
    }
    probe_ch('\n');
    ncalls = 0;
}

static void button_gadget(const char *name, WORD class, BOOL imm, BOOL rel, BOOL toggle, Object *to_whom)
{
    P_SECTION(name);
    list = NULL;
    pub = NewObject(watch[class], NULL, GA_Left, 20, GA_Top, 30, GA_Image, frame, GA_ID, 7, GA_Immediate, imm,
                    GA_RelVerify, rel, GA_ToggleSelect, toggle, ICA_TARGET, to_whom, TAG_END);
    open_win(ALL_IDCMP | IDCMP_IDCMPUPDATE);
    AddGList(win, pub, -1, 1, NULL);
    RefreshGList(pub, win, NULL, 1);
    ncalls = 0;
}

static void end_gadget(void)
{
    RemoveGList(win, pub, 1);
    close_win();
    DisposeObject(pub);
}

#define ON 50, 36
#define BESIDE 130, 100

static void press_it(const char *label)
{
    ncalls = 0;
    hold(label, ON);
}

static void in_and_out(void)
{
    press_it("out and back");
    wait(2);
    to("on it", 55, 38);
    wait(1);
    to("out", BESIDE);
    wait(2);
    to("back", ON);
    wait(1);
    release();
    show_calls();
}

static void beside(void)
{
    press_it("released beside it");
    wait(1);
    to("out", BESIDE);
    wait(1);
    release();
    show_calls();
}

static void unanswered(void)
{
    press_it("no answer for 4");
    late = -1;
    wait(4);
    late = 0;
    wait(1);
    release();
    show_calls();
}

int main(void)
{
    if (!gt_init())
        return 20;
    attr = 0;
    no_level = TRUE;            /* GADGETUP's code is anything */
    watch[0] = MakeClass(NULL, (STRPTR)"buttongclass", NULL, 0, 0);
    watch[1] = MakeClass(NULL, (STRPTR)"frbuttonclass", NULL, 0, 0);
    target = MakeClass(NULL, (STRPTR)"rootclass", NULL, 0, 0);
    if (!watch[0] || !watch[1] || !target)
        return 20;
    watch[0]->cl_Dispatcher.h_Entry = watch[1]->cl_Dispatcher.h_Entry = (HOOKFUNC)watcher;
    target->cl_Dispatcher.h_Entry = (HOOKFUNC)aimed;
    aim = NewObject(target, NULL, TAG_END);
    frame = NewObject(NULL, (STRPTR)"frameiclass", IA_Width, 60, IA_Height, 14, TAG_END);

    button_gadget("buttongclass, ICTARGET_IDCMP", 0, TRUE, TRUE, FALSE, (Object *)ICTARGET_IDCMP);
    in_and_out();
    beside();
    press_it("menu button");
    wait(1);
    write_event(IECLASS_RAWMOUSE, IECODE_RBUTTON,
                IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON | IEQUALIFIER_RBUTTON);
    wait(2);
    write_event(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX,
                IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON);
    release();
    show_calls();
    press_it("another window active");
    wait(1);
    ActivateWindow(b);
    wait(2);
    release();
    show_calls();
    ActivateWindow(win);
    unanswered();
    end_gadget();
    rptqueue = 1;
    button_gadget("WA_RptQueue 1", 0, FALSE, TRUE, FALSE, (Object *)ICTARGET_IDCMP);
    unanswered();
    rptqueue = 3;
    end_gadget();

    button_gadget("the same, neither GA_Immediate nor GA_RelVerify", 0, FALSE, FALSE, FALSE, (Object *)ICTARGET_IDCMP);
    beside();
    end_gadget();
    button_gadget("GA_ToggleSelect", 0, FALSE, TRUE, TRUE, (Object *)ICTARGET_IDCMP);
    in_and_out();
    end_gadget();
    button_gadget("no target", 0, FALSE, TRUE, FALSE, NULL);
    beside();
    end_gadget();
    button_gadget("an object", 0, FALSE, TRUE, FALSE, aim);
    in_and_out();
    beside();
    end_gadget();
    button_gadget("frbuttonclass, an object", 1, FALSE, TRUE, FALSE, aim);
    in_and_out();
    beside();
    end_gadget();

    DisposeObject(frame);
    DisposeObject(aim);
    FreeClass(watch[0]);
    FreeClass(watch[1]);
    FreeClass(target);
    FreeVisualInfo(ng.ng_VisualInfo);
    tick_exit();
    return 0;
}
