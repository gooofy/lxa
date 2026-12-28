/*
 * Probe (Task S12b): the knob of a scroll bar in the window's border is held
 * while its program disables the gadget, or while another window becomes the
 * active one and the program sets PGA_Top; how knob and bar look then.
 *   U(top) IDCMP_IDCMPUPDATE, a number after it: its flags
 */
#include <exec/types.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <intuition/icclass.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/utility_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase, *GfxBase, *UtilityBase;

static struct Window *w;
static struct Gadget *g;
static struct IOStdReq *inp;

static void event(UBYTE class, UWORD code, UWORD qual, WORD x, WORD y)
{
    static struct InputEvent ie;
    static struct IEPointerPixel pp;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = class;
    ie.ie_Code = code;
    ie.ie_Qualifier = qual;
    if (class == IECLASS_NEWPOINTERPOS) {
        pp.iepp_Screen = w->WScreen;
        pp.iepp_Position.X = w->LeftEdge + x;
        pp.iepp_Position.Y = w->TopEdge + y;
        ie.ie_SubClass = IESUBCLASS_PIXEL;
        ie.ie_EventAddress = (APTR)&pp;
    }
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ie;
    inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)inp);
}

static void show(const char *label)
{
    struct IntuiMessage *m;
    ULONG top = 0;
    WORD i, n = 0;

    probe_s(label);
    probe_ch(':');
    for (i = 0; i < 2; i++) {       /* two frames, to answer what comes */
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            if (m->Class == IDCMP_IDCMPUPDATE) {
                struct TagItem *t = (struct TagItem *)m->IAddress;
                LONG v = GetTagData(PGA_Top, -1, t);

                if (++n < 12) {
                    probe_s(" U(");
                    probe_dec(v);
                    probe_ch(')');
                    if (m->Code)
                        probe_dec(m->Code);
                }
                ReplyMsg((struct Message *)m);
                continue;
            }
            probe_s(m->Class == IDCMP_GADGETDOWN ? " down" : m->Class == IDCMP_GADGETUP ? " up" :
                    m->Class == IDCMP_MOUSEMOVE ? " move" : " other");
            ReplyMsg((struct Message *)m);
        }
        Delay(1);
    }
    GetAttr(PGA_Top, g, &top);
    ps_kv("top", top);
    ps_kx("pot", ((struct PropInfo *)g->SpecialInfo)->VertPot, 4);
    ps_kv("selected", (g->Flags & GFLG_SELECTED) != 0);
    probe_ch('\n');
}

/* the column through the middle of the knob */
static void column(const char *label)
{
    WORD y;

    probe_s("  ");
    probe_s(label);
    probe_ch(' ');
    for (y = 11; y < 90; y++)
        probe_dec(ReadPixel(w->RPort, w->Width - 9, y));
    probe_ch('\n');
}

static void both(const char *label)
{
    show(label);
    column(label);
}

static void to(WORD y)
{
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, w->Width - 9, y);
}

int main(void)
{
    static const char *names[] = {"## moved", "## disabled", "## other window active"};
    struct MsgPort *port;
    WORD k;

    IntuitionBase = OpenLibrary("intuition.library", 39);
    GfxBase = OpenLibrary("graphics.library", 39);
    UtilityBase = OpenLibrary("utility.library", 39);
    port = CreateMsgPort();
    inp = (struct IOStdReq *)CreateIORequest(port, sizeof(*inp));
    OpenDevice("input.device", 0, (struct IORequest *)inp, 0);
    for (k = 0; k < 3; k++) {
        struct Window *other;

        probe_s(names[k]);
        probe_ch('\n');
        g = NewObject(NULL, "propgclass", GA_RelRight, -13, GA_Top, 13, GA_Width, 10, GA_RelHeight, -25, GA_ID, 7,
                      GA_RightBorder, TRUE, GA_Immediate, TRUE, GA_RelVerify, TRUE, PGA_Freedom, FREEVERT,
                      PGA_NewLook, TRUE, PGA_Borderless, TRUE, PGA_Top, 20, PGA_Visible, 10, PGA_Total, 90,
                      ICA_TARGET, ICTARGET_IDCMP, TAG_DONE);
        other = OpenWindowTags(NULL, WA_Left, 300, WA_Top, 20, WA_Width, 100, WA_Height, 60, TAG_DONE);
        w = OpenWindowTags(NULL, WA_Left, 40, WA_Top, 20, WA_Width, 200, WA_Height, 100, WA_Activate, TRUE,
                           WA_DragBar, TRUE, WA_SizeGadget, TRUE, WA_SizeBRight, TRUE, WA_Gadgets, (ULONG)g,
                           WA_MinWidth, 50, WA_IDCMP, IDCMP_IDCMPUPDATE | IDCMP_GADGETDOWN | IDCMP_GADGETUP,
                           TAG_DONE);
        Delay(10);
        both("free");
        to(36);
        event(IECLASS_RAWMOUSE, IECODE_LBUTTON, IEQUALIFIER_LEFTBUTTON | IEQUALIFIER_RELATIVEMOUSE, 0, 0);
        both("held");
        if (k == 1) {
            SetGadgetAttrs(g, w, NULL, GA_Disabled, TRUE, TAG_DONE);
            both("disabled");
        } else if (k == 2) {
            ActivateWindow(other);
            Delay(5);
            both("other active");
        }
        to(46);
        both("moved");
        SetGadgetAttrs(g, w, NULL, PGA_Top, 60, TAG_DONE);
        both("set to 60");
        to(47);
        both("moved by 1");
        event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
        both("released");
        if (k == 1) {       /* disabled and drawn so; then the knob goes elsewhere */
            struct PropInfo *pi = (struct PropInfo *)g->SpecialInfo;

            RefreshGList(g, w, NULL, 1);
            both("drawn");
            SetGadgetAttrs(g, w, NULL, PGA_Top, 50, TAG_DONE);
            both("set to 50");
            NewModifyProp(g, w, NULL, pi->Flags, 0, 0x2000, pi->HorizBody, pi->VertBody, 1);
            both("NewModifyProp");
        }
        CloseWindow(w);
        CloseWindow(other);
        DisposeObject(g);
    }
    CloseDevice((struct IORequest *)inp);
    DeleteIORequest((struct IORequest *)inp);
    DeleteMsgPort(port);
    CloseLibrary(UtilityBase);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
