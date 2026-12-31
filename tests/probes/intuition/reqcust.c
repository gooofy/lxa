/*
 * Probe: BOOPSI gadgets in a requester: their methods for a click, with GadgetInfo and the
 * coordinates that they get, the messages, SetGadgetAttrs(), DoGadgetMethod(),
 * ActivateGadget() and RefreshGList() with the requester, a gadget of
 * buttongclass, and one with GACT_ENDGADGET.
 * rdd: original look (prints hashes of gadgets with texts)
 * rdd: the look is in ^  [0-9a-f]{8}$
 */
#include "reqgad.h"

static struct IClass *g_class;
static struct Gadget *g_own;
static volatile BOOL g_say;

/* GM_... called in input.device's task: what they say waits for the program */
static char g_log[2000];

static void say(const char *what, struct GadgetInfo *gi)
{
    struct RastPort *rp;
    WORD n = strlen(g_log);

    if (!g_say || n > 1800)
        return;
    sprintf(g_log + n, " [%s", what);
    n = strlen(g_log);
    if (gi) {
        rp = ObtainGIRPort(gi);
        sprintf(g_log + n, " %s %s layer %s domain %d,%d,%d,%d rport %s", gi->gi_Window == g_a ? "window" : "?",
                gi->gi_Requester == &g_rq ? "requester" : gi->gi_Requester ? "?" : "no requester",
                gi->gi_Layer == g_rq.ReqLayer ? "requester's" : gi->gi_Layer == g_a->WLayer ? "window's" : "?",
                gi->gi_Domain.Left, gi->gi_Domain.Top, gi->gi_Domain.Width, gi->gi_Domain.Height,
                !rp ? "none" : rp->Layer == g_rq.ReqLayer ? "requester's" : rp->Layer == g_a->WLayer ? "window's" : "?");
        if (rp)
            ReleaseGIRPort(rp);
    } else
        strcpy(g_log + n, " no info");
    strcat(g_log, "]");
}

static ULONG dispatch(register struct IClass *cl __asm("a0"), register Object *o __asm("a2"),
                      register Msg msg __asm("a1"))
{
    typedef ULONG (*Entry)(register struct IClass *cl __asm("a0"), register Object *o __asm("a2"),
                           register Msg msg __asm("a1"));
    struct gpInput *in = (struct gpInput *)msg;
    char t[40];

    switch (msg->MethodID) {
    case GM_HITTEST:
        sprintf(t, "HITTEST %d,%d", ((struct gpHitTest *)msg)->gpht_Mouse.X, ((struct gpHitTest *)msg)->gpht_Mouse.Y);
        say(t, ((struct gpHitTest *)msg)->gpht_GInfo);
        return GMR_GADGETHIT;
    case GM_GOACTIVE:
        sprintf(t, "GOACTIVE %s %d,%d", in->gpi_IEvent ? "event" : "none", in->gpi_Mouse.X, in->gpi_Mouse.Y);
        say(t, in->gpi_GInfo);
        return GMR_MEACTIVE;
    case GM_HANDLEINPUT:
        if (in->gpi_IEvent->ie_Class == IECLASS_TIMER)
            return GMR_MEACTIVE;
        sprintf(t, "HANDLEINPUT %x/%x %d,%d", in->gpi_IEvent->ie_Class, in->gpi_IEvent->ie_Code, in->gpi_Mouse.X, in->gpi_Mouse.Y);
        say(t, in->gpi_GInfo);
        if (in->gpi_IEvent->ie_Class == IECLASS_RAWMOUSE && in->gpi_IEvent->ie_Code == LUP) {
            *in->gpi_Termination = 0x55;
            return GMR_NOREUSE | GMR_VERIFY;
        }
        return GMR_MEACTIVE;
    case GM_GOINACTIVE:
        say(((struct gpGoInactive *)msg)->gpgi_Abort ? "GOINACTIVE abort" : "GOINACTIVE", ((struct gpGoInactive *)msg)->gpgi_GInfo);
        return 0;
    case GM_RENDER: {
        struct gpRender *r = (struct gpRender *)msg;

        sprintf(t, "RENDER %s", !r->gpr_RPort ? "none" : r->gpr_RPort->Layer == g_rq.ReqLayer ? "requester's" :
                r->gpr_RPort->Layer == g_a->WLayer ? "window's" : "?");
        say(t, r->gpr_GInfo);
        SetAPen(r->gpr_RPort, 3);
        RectFill(r->gpr_RPort, ((struct Gadget *)o)->LeftEdge, ((struct Gadget *)o)->TopEdge, ((struct Gadget *)o)->LeftEdge + ((struct Gadget *)o)->Width - 1, ((struct Gadget *)o)->TopEdge + ((struct Gadget *)o)->Height - 1);
        return 0;
    }
    case GM_LAYOUT:
        say("LAYOUT", ((struct gpLayout *)msg)->gpl_GInfo);
        return 0;
    case OM_SET:
        if (((struct opSet *)msg)->ops_GInfo)
            say("SET", ((struct opSet *)msg)->ops_GInfo);
        break;
    case 0x7777:
        say("77", ((struct opSet *)msg)->ops_GInfo);
        return 78;
    }
    return ((Entry)cl->cl_Super->cl_Dispatcher.h_Entry)(cl->cl_Super, o, msg);
}

static void state(const char *what)
{
    g_say = FALSE;
    told(what);
    if (g_log[0])
        printf("   %s\n", g_log);
    g_log[0] = 0;
    printf("    selected %d active %d drawn %ld %ld requester %d\n", (g_own->Flags & GFLG_SELECTED) != 0,
           (g_own->Activation & GACT_ACTIVEGADGET) != 0, ReadPixel(&g_s->RastPort, 40 + 30 + g_own->LeftEdge + 1, 40 + 30 + g_own->TopEdge + 1),
           ReadPixel(&g_s->RastPort, 40 + g_own->LeftEdge + 1, 40 + g_own->TopEdge + 1), g_a->FirstRequest != NULL);
    g_say = TRUE;
}

static void clicks(void)
{
    to(30 + 30, 30 + 20);
    button(IECODE_LBUTTON);
    state("press");
    to(30 + 100, 30 + 20);
    state("beside");
    to(30 + 33, 30 + 22);
    state("back");
    button(LUP);
    state("release");
}

int main(void)
{
    struct gpHitTest m;
    struct Image *frame;

    if (!rg_begin())
        return 20;
    g_class = MakeClass(NULL, (UBYTE *)"gadgetclass", NULL, 0, 0);
    g_class->cl_Dispatcher.h_Entry = (ULONG (*)())dispatch;
    g_own = (struct Gadget *)NewObject(g_class, NULL, GA_Left, 20, GA_Top, 15, GA_Width, 50, GA_Height, 15, GA_ID, 6,
                                       GA_RelVerify, TRUE, GA_Immediate, TRUE, TAG_END);
    g_codes = TRUE;
    printf("own class in the window, type %x\n", g_own->GadgetType);
    AddGList(g_a, g_own, -1, 1, NULL);
    to(200, 130);
    quiet();
    g_say = TRUE;
    to(30, 20);
    button(IECODE_LBUTTON);
    state("press");
    button(LUP);
    state("release");
    button(IECODE_LBUTTON);
    state("press there again");
    button(LUP);
    state("release");
    to(35, 22);
    to(30, 20);
    button(IECODE_LBUTTON);
    state("press there again after moves");
    button(LUP);
    state("release");
    g_own->Activation |= GACT_FOLLOWMOUSE;
    to(35, 22);
    button(IECODE_LBUTTON);
    state("GACT_FOLLOWMOUSE, press");
    button(LUP);
    state("release");
    g_own->Activation &= ~GACT_FOLLOWMOUSE;
    RemoveGList(g_a, g_own, 1);
    printf("own class in a requester\n");
    to(200, 130);
    quiet();
    g_say = TRUE;
    Request(requester(&g_rq, 30, 30, 120, 60, g_own, 0), g_a);
    state("shown");
    clicks();
    SetGadgetAttrs(g_own, g_a, &g_rq, GA_ID, 8, TAG_END);
    state("SetGadgetAttrs()");
    m.MethodID = GM_HELPTEST;
    m.gpht_Mouse.X = m.gpht_Mouse.Y = 1;
    printf("  DoGadgetMethodA() %ld\n", DoGadgetMethodA(g_own, g_a, &g_rq, (Msg)&m));
    state("so");
    RefreshGList(g_own, g_a, &g_rq, 1);
    state("RefreshGList()");
    printf("  ActivateGadget() without the requester %ld\n", ActivateGadget(g_own, g_a, NULL));
    state("so");
    printf("  ActivateGadget() %ld\n", ActivateGadget(g_own, g_a, &g_rq));
    state("so");
    EndRequest(&g_rq, g_a);
    state("EndRequest() while active");
    g_own->Activation |= GACT_ENDGADGET;
    printf("own class, GACT_ENDGADGET\n");
    Request(requester(&g_rq, 30, 30, 120, 60, g_own, 0), g_a);
    state("shown");
    clicks();
    if (g_a->FirstRequest)
        EndRequest(&g_rq, g_a);
    quiet();
    g_own->Activation &= ~GACT_ENDGADGET;
    g_own->Flags |= GFLG_RELRIGHT | GFLG_RELBOTTOM | GFLG_RELWIDTH;
    g_own->LeftEdge = -99;
    g_own->TopEdge = -44;
    g_own->Width = -70;
    printf("own class, relative to the size\n");
    Request(requester(&g_rq, 30, 30, 120, 60, g_own, 0), g_a);
    g_say = FALSE;
    told("shown");
    printf("   %s\n", g_log);
    g_log[0] = 0;
    g_say = TRUE;
    to(30 + 30, 30 + 20);
    button(IECODE_LBUTTON);
    button(LUP);
    g_say = FALSE;
    told("click");
    printf("   %s\n", g_log);
    g_log[0] = 0;
    EndRequest(&g_rq, g_a);
    quiet();
    DisposeObject(g_own);

    frame = (struct Image *)NewObject(NULL, (STRPTR)"frameiclass", IA_FrameType, FRAME_BUTTON, TAG_END);
    g_own = (struct Gadget *)NewObject(NULL, (STRPTR)"frbuttonclass", GA_Left, 20, GA_Top, 15,
                                       GA_ID, 6, GA_RelVerify, TRUE, GA_Image, (ULONG)frame, GA_Text, (ULONG)"Button", TAG_END);
    g_codes = FALSE;
    printf("frbuttonclass\n");
    Request(requester(&g_rq, 30, 30, 120, 60, g_own, 0), g_a);
    printf("  %08lx\n", shown(70, 70, 120, 60));
    to(30 + 30, 30 + 20);
    button(IECODE_LBUTTON);
    told("press");
    printf("  %08lx\n", shown(70, 70, 120, 60));
    to(30 + 100, 30 + 20);
    told("beside");
    printf("  %08lx\n", shown(70, 70, 120, 60));
    to(30 + 33, 30 + 22);
    button(LUP);
    told("release");
    printf("  %08lx\n", shown(70, 70, 120, 60));
    EndRequest(&g_rq, g_a);
    quiet();
    DisposeObject(g_own);
    DisposeObject(frame);
    FreeClass(g_class);
    rg_end();
    return 0;
}
