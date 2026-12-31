/*
 * Probe: what Intuition tells the BOOPSI image of a gadget.  A class of its
 * own (as Final Writer's swshell.library makes one) notes the state of every
 * IM_DRAW and the attributes it is asked for: opened, refreshed, clicked,
 * disabled, in an inactive window, in the window's border; with an image that
 * draws the disabled state itself (IA_SupportsDisable) and one that does not.
 * And the font of the gadget's text.
 * rdd: original look (prints numbers of text and gadget pixels)
 * rdd: the look is in (?<=0x[0-9a-f]{4}) [1-9]\d* [1-9]\d* under ^(image, the same|text: )
 * rdd: the look is in ^  [^:]+: 0x[0-9a-f]{4}(?P<look>( \d+){4}) under ^string gadget: image
 * rdd: the look is in ^    [.#]+$ under ^text: 
 */
#include <exec/types.h>
#include <exec/ports.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/imageclass.h>
#include <intuition/gadgetclass.h>
#include <graphics/displayinfo.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/alib_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static struct IOStdReq *g_ireq;
static struct Screen *g_s;
static struct Window *g_w;
static struct Gadget g_g;
static Class *g_class;
static BOOL g_supports;

/* what the class saw; written by whichever task draws */
static struct { ULONG what, a, b; BYTE image, task, dri; WORD x, y; } g_log[40];
static volatile int g_logged;
static struct Image *g_img[2];
static struct Task *g_me;

static ULONG dispatch(register Class *cl __asm("a0"), register Object *o __asm("a2"),
                               register Msg msg __asm("a1"))
{
    int n = g_logged;

    if (msg->MethodID == IM_DRAW || msg->MethodID == IM_DRAWFRAME || msg->MethodID == IM_ERASE ||
        msg->MethodID == IM_ERASEFRAME || msg->MethodID == IM_HITTEST || msg->MethodID == IM_HITFRAME)
    {
        struct impDraw *d = (struct impDraw *)msg;

        if (n < 40)
        {
            g_log[n].what = msg->MethodID;
            g_log[n].a = msg->MethodID == IM_DRAW || msg->MethodID == IM_DRAWFRAME ? d->imp_State : 99;
            g_log[n].image = o == (Object *)g_img[1];
            g_log[n].task = FindTask(NULL) == g_me;
            g_log[n].dri = d->imp_DrInfo != NULL;
            g_log[n].x = d->imp_Offset.X;
            g_log[n].y = d->imp_Offset.Y;
            g_logged = n + 1;
        }
        if (msg->MethodID == IM_DRAW)
        {
            /* the state is the height of what it draws */
            SetAPen(d->imp_RPort, o == (Object *)g_img[1] ? 2 : 1);
            SetDrMd(d->imp_RPort, JAM1);
            RectFill(d->imp_RPort, d->imp_Offset.X + 2, d->imp_Offset.Y + 2, d->imp_Offset.X + 9,
                     d->imp_Offset.Y + 3 + d->imp_State);
        }
        return 1;
    }
    if (msg->MethodID == OM_GET)
    {
        struct opGet *g = (struct opGet *)msg;

        if (n < 40)
        {
            g_log[n].what = OM_GET;
            g_log[n].a = g->opg_AttrID;
            g_log[n].image = o == (Object *)g_img[1];
            g_logged = n + 1;
        }
        if (g->opg_AttrID == IA_SupportsDisable && g_supports)
        {
            *g->opg_Storage = TRUE;
            return TRUE;
        }
    }
    return DoSuperMethodA(cl, o, msg);
}

static void event(UBYTE class, UWORD code, UWORD qualifier, APTR address, UBYTE subclass)
{
    struct InputEvent ie;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = class;
    ie.ie_SubClass = subclass;
    ie.ie_Code = code;
    ie.ie_Qualifier = qualifier;
    ie.ie_EventAddress = address;
    g_ireq->io_Command = IND_WRITEEVENT;
    g_ireq->io_Data = (APTR)&ie;
    g_ireq->io_Length = sizeof(ie);
    DoIO((struct IORequest *)g_ireq);
    Delay(1);
}

static void point(WORD x, WORD y)
{
    struct IEPointerPixel pp;

    pp.iepp_Screen = g_s;
    pp.iepp_Position.X = x;
    pp.iepp_Position.Y = y;
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, &pp, IESUBCLASS_PIXEL);
}

static void button(BOOL down)
{
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | (down ? 0 : IECODE_UP_PREFIX), IEQUALIFIER_RELATIVEMOUSE, NULL, 0);
}

/* the gadget's flags, what the class was told, pixels of each pen */
static void look(const char *what)
{
    LONG n[4] = {0, 0, 0, 0};
    WORD x, y, left, top;
    int i;

    Delay(1);
    WaitBlit();
    probe_s("  "); probe_s(what); probe_s(": "); probe_hex(g_g.Flags, 4);
    left = g_w->LeftEdge + g_g.LeftEdge + (g_g.Flags & GFLG_RELRIGHT ? g_w->Width - 1 : 0);
    top = g_w->TopEdge + g_g.TopEdge;
    for (y = top; y < top + g_g.Height; y++)
        for (x = left; x < left + g_g.Width; x++)
            n[ReadPixel(&g_s->RastPort, x, y) & 3]++;
    for (i = 0; i < 4; i++)
    {
        probe_ch(' ');
        probe_dec(n[i]);
    }
    for (i = 0; i < g_logged; i++)
    {
        if (g_log[i].what == OM_GET)
        {
            probe_s(", get "); probe_hex(g_log[i].a, 8);
        }
        else
        {
            probe_s(g_log[i].what == IM_DRAW ? ", draw " : g_log[i].what == IM_DRAWFRAME ? ", drawframe " :
                    g_log[i].what == IM_HITTEST ? ", hittest " : ", other ");
            probe_dec(g_log[i].a);
            probe_s(" at "); probe_dec(g_log[i].x); probe_ch(','); probe_dec(g_log[i].y);
            probe_s(g_log[i].dri ? " dri" : " no dri");
        }
        probe_s(g_log[i].image ? " (2nd)" : "");
    }
    g_logged = 0;
    probe_ch('\n');
}

static UWORD __chip g_plain[] = {0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff};
static struct Image g_image = {12, 2, 16, 8, 1, g_plain, 1, 0, NULL};

static const struct { const char *name; UWORD flags; BYTE select, plain; } g_kinds[] = {
    {"image, the same", GFLG_GADGHIMAGE, 0, 0},
    {"image, another", GFLG_GADGHIMAGE, 1, 0},
    {"image, none", GFLG_GADGHIMAGE, -1, 0},
    {"complement", GFLG_GADGHCOMP, -1, 0},
    {"box", GFLG_GADGHBOX, -1, 0},
    {"none", GFLG_GADGHNONE, -1, 0},
    {"after a plain image", GFLG_GADGHIMAGE, 0, 1},
};

static void gadget(int i, UWORD flags, UWORD activation)
{
    memset(&g_g, 0, sizeof(g_g));
    g_g.LeftEdge = 20;
    g_g.TopEdge = 30;
    g_g.Width = 40;
    g_g.Height = 16;
    g_g.Flags = g_kinds[i].flags | GFLG_GADGIMAGE | flags;
    g_g.Activation = activation;
    g_g.GadgetType = GTYP_BOOLGADGET;
    g_g.GadgetRender = g_img[0];
    if (g_kinds[i].plain)
    {
        g_image.NextImage = g_img[0];
        g_g.GadgetRender = &g_image;
    }
    g_g.SelectRender = g_kinds[i].select < 0 ? NULL : g_kinds[i].select ? (APTR)g_img[1] : g_g.GadgetRender;
    probe_s(g_kinds[i].name);
    probe_s(g_supports ? ", draws disabled\n" : "\n");
}

static void open_window(void)
{
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 0, WA_Width, 160, WA_Height, 100,
                         WA_Activate, TRUE, WA_SmartRefresh, TRUE, WA_IDCMP, IDCMP_GADGETUP, WA_Gadgets, &g_g, TAG_END);
    Delay(2);
    look("opened");
}

static void run(int i, UWORD activation, UWORD flags)
{
    struct Window *other;
    UWORD pos;

    gadget(i, flags, activation | GACT_RELVERIFY);
    open_window();
    RefreshGList(&g_g, g_w, NULL, 1);
    look("RefreshGList");
    point(g_g.LeftEdge + 5 + (flags & GFLG_RELRIGHT ? 159 : 0), g_g.TopEdge + 5);
    button(TRUE);
    look("pressed");
    point(100, 80);
    look("beside it");
    point(g_g.LeftEdge + 5 + (flags & GFLG_RELRIGHT ? 159 : 0), g_g.TopEdge + 5);
    look("over it");
    button(FALSE);
    look("released");
    OffGadget(&g_g, g_w, NULL);
    look("OffGadget");
    OnGadget(&g_g, g_w, NULL);
    look("OnGadget");
    other = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 170, WA_Top, 0, WA_Width, 100, WA_Height, 50,
                           WA_Activate, TRUE, TAG_END);
    Delay(2);
    look("inactive");
    RefreshGList(&g_g, g_w, NULL, 1);
    look("RefreshGList");
    OffGadget(&g_g, g_w, NULL);
    look("OffGadget");
    OnGadget(&g_g, g_w, NULL);
    look("OnGadget");
    g_g.Flags |= GFLG_SELECTED;
    RefreshGList(&g_g, g_w, NULL, 1);
    look("selected");
    OffGadget(&g_g, g_w, NULL);
    look("OffGadget");
    CloseWindow(other);
    ActivateWindow(g_w);
    Delay(2);
    look("active");
    OnGadget(&g_g, g_w, NULL);
    look("OnGadget");
    pos = RemoveGList(g_w, &g_g, 1);
    look("RemoveGList");
    g_g.Flags &= ~GFLG_IMAGEDISABLE;
    AddGList(g_w, &g_g, pos, 1, NULL);
    look("AddGList");
    RemoveGadget(g_w, &g_g);
    g_g.Flags &= ~GFLG_IMAGEDISABLE;
    AddGadget(g_w, &g_g, 0);
    look("AddGadget");
    g_g.Flags &= ~GFLG_IMAGEDISABLE;
    RefreshGadgets(&g_g, g_w, NULL);
    look("without the flag, RefreshGadgets");
    CloseWindow(g_w);
    g_logged = 0;
}

/* a requester's gadgets, and a gadget with a text */
static void in_requester(void)
{
    static struct IntuiText it = {1, 0, JAM1, 14, 4, NULL, (UBYTE *)"Wg", NULL};
    static struct Requester req;

    gadget(0, 0, GACT_RELVERIFY);
    g_g.GadgetText = &it;
    open_window();
    OffGadget(&g_g, g_w, NULL);
    look("OffGadget");
    CloseWindow(g_w);
    gadget(0, 0, GACT_RELVERIFY);
    g_g.GadgetType |= GTYP_REQGADGET;
    g_g.GadgetText = &it;
    req.LeftEdge = 0;
    req.TopEdge = 0;
    req.Width = 100;
    req.Height = 80;
    req.ReqGadget = &g_g;
    req.BackFill = 0;
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 0, WA_Width, 160, WA_Height, 100,
                         WA_Activate, TRUE, WA_SmartRefresh, TRUE, TAG_END);
    Delay(2);
    Request(&req, g_w);
    look("Request");
    OffGadget(&g_g, g_w, &req);
    look("OffGadget");
    OnGadget(&g_g, g_w, &req);
    look("OnGadget");
    EndRequest(&req, g_w);
    CloseWindow(g_w);
    g_logged = 0;
}

/* gadgets of other kinds: a string gadget and one of the button class */
static void other_kinds(void)
{
    static UBYTE buffer[8];
    static struct StringInfo si;
    struct Gadget *b;

    strcpy((char *)buffer, "ab");
    si.Buffer = buffer;
    si.MaxChars = 8;
    probe_s("string gadget: ");
    gadget(0, 0, GACT_RELVERIFY);
    g_g.GadgetType = GTYP_STRGADGET;
    g_g.SpecialInfo = &si;
    g_g.SelectRender = NULL;
    open_window();
    point(g_g.LeftEdge + 5, g_g.TopEdge + 5);
    button(TRUE);
    button(FALSE);
    look("active");
    event(IECLASS_RAWKEY, 0x20, 0, NULL, 0);
    look("a key");
    RefreshGList(&g_g, g_w, NULL, 1);
    look("RefreshGList");
    event(IECLASS_RAWKEY, 0x44, 0, NULL, 0);
    look("Return");
    CloseWindow(g_w);
    g_logged = 0;

    b = (struct Gadget *)NewObject(NULL, "buttongclass", GA_Left, 20, GA_Top, 30, GA_Width, 40, GA_Height, 16,
                                   GA_Image, g_img[0], GA_RelVerify, TRUE, TAG_END);
    probe_s(g_supports ? "button class, draws disabled\n" : "button class\n");
    memset(&g_g, 0, sizeof(g_g));
    g_g.LeftEdge = 20;
    g_g.TopEdge = 30;
    g_g.Width = 40;
    g_g.Height = 16;
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 0, WA_Width, 160, WA_Height, 100,
                         WA_Activate, TRUE, WA_SmartRefresh, TRUE, WA_IDCMP, IDCMP_GADGETUP, WA_Gadgets, b, TAG_END);
    Delay(2);
    g_g.Flags = b->Flags;
    look("opened");
    OffGadget(b, g_w, NULL);
    g_g.Flags = b->Flags;
    look("OffGadget");
    OnGadget(b, g_w, NULL);
    g_g.Flags = b->Flags;
    look("OnGadget");
    CloseWindow(g_w);
    DisposeObject(b);
    g_logged = 0;
}

static void picture(void)
{
    WORD x, y;

    for (y = g_g.TopEdge; y < g_g.TopEdge + g_g.Height; y++)
    {
        probe_s("    ");
        for (x = g_g.LeftEdge; x < g_g.LeftEdge + g_g.Width; x++)
            probe_ch(".#o*"[ReadPixel(&g_s->RastPort, x, y) & 3]);
        probe_ch('\n');
    }
}

/* who draws the disabled state of a gadget object: its class */
static void disabled_object(const char *name, struct Gadget *b)
{
    probe_s("disabled object: "); probe_s(name); probe_ch('\n');
    if (!b)
        return;
    memset(&g_g, 0, sizeof(g_g));
    g_g.LeftEdge = 20;
    g_g.TopEdge = 30;
    g_g.Width = 40;
    g_g.Height = 14;
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 0, WA_Width, 160, WA_Height, 100,
                         WA_Activate, TRUE, WA_SmartRefresh, TRUE, WA_Gadgets, b, TAG_END);
    Delay(2);
    g_g.Flags = b->Flags;
    look("opened");
    picture();
    CloseWindow(g_w);
    DisposeObject(b);
}

static struct TextAttr g_big = {(STRPTR)"topaz.font", 9, 0, FPF_ROMFONT};
static struct TextAttr g_bold = {(STRPTR)"topaz.font", 8, FSF_BOLD, FPF_ROMFONT};
static struct TextAttr g_missing = {(STRPTR)"nosuch.font", 8, 0, 0};
static struct IntuiText g_text2 = {1, 0, JAM1, 2, 8, NULL, (UBYTE *)"Wg", NULL};
static struct IntuiText g_text = {1, 0, JAM1, 2, 0, NULL, (UBYTE *)"Wg", NULL};

static void text(const char *what, struct TextAttr *ta, struct TextAttr *ta2)
{
    WORD x, y;

    memset(&g_g, 0, sizeof(g_g));
    g_g.LeftEdge = 20;
    g_g.TopEdge = 30;
    g_g.Width = 24;
    g_g.Height = 18;
    g_g.Flags = GFLG_GADGHCOMP;
    g_g.GadgetType = GTYP_BOOLGADGET;
    g_g.GadgetText = &g_text;
    g_text.ITextFont = ta;
    g_text.NextText = ta2 ? &g_text2 : NULL;
    g_text2.ITextFont = ta2;
    probe_s("text: "); probe_s(what); probe_ch('\n');
    open_window();
    for (y = 30; y < 48; y++)
    {
        probe_s("    ");
        for (x = 20; x < 44; x++)
            probe_ch(ReadPixel(&g_s->RastPort, x, y) ? '#' : '.');
        probe_ch('\n');
    }
    CloseWindow(g_w);
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    int i;

    g_me = FindTask(NULL);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    g_ireq = (struct IOStdReq *)CreateExtIO(port, sizeof(*g_ireq));
    if (!IntuitionBase || !GfxBase || !g_ireq || OpenDevice("input.device", 0, (struct IORequest *)g_ireq, 0))
        return 20;
    g_class = MakeClass(NULL, "imageclass", NULL, 0, 0);
    if (!g_class)
        return 20;
    g_class->cl_Dispatcher.h_Entry = (ULONG (*)())dispatch;
    g_img[0] = (struct Image *)NewObject(g_class, NULL, IA_Width, 10, IA_Height, 12, TAG_END);
    g_img[1] = (struct Image *)NewObject(g_class, NULL, IA_Width, 10, IA_Height, 12, TAG_END);
    g_s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 2, TAG_END);
    g_logged = 0;
    for (i = 0; i < (int)(sizeof(g_kinds) / sizeof(g_kinds[0])); i++)
    {
        g_supports = FALSE;
        run(i, 0, 0);
        g_supports = TRUE;
        if (i == 0 || i == 1 || i == 3)
            run(i, 0, 0);
    }
    probe_s("in the border: ");
    g_supports = TRUE;
    run(0, GACT_TOPBORDER, 0);
    probe_s("toggle: ");
    run(0, GACT_TOGGLESELECT, 0);
    in_requester();
    other_kinds();
    g_supports = FALSE;
    in_requester();
    other_kinds();
    disabled_object("gadgetclass",
                    (struct Gadget *)NewObject(NULL, "gadgetclass", GA_Left, 20, GA_Top, 30, GA_Width, 40, GA_Height, 14,
                                               GA_Disabled, TRUE, TAG_END));
    disabled_object("buttongclass with a text",
                    (struct Gadget *)NewObject(NULL, "buttongclass", GA_Left, 20, GA_Top, 30, GA_Width, 40, GA_Height, 14,
                                               GA_Image, g_img[0], GA_Text, "Wg", GA_Disabled, TRUE, TAG_END));
    disabled_object("propgclass",
                    (struct Gadget *)NewObject(NULL, "propgclass", GA_Left, 20, GA_Top, 30, GA_Width, 40, GA_Height, 14,
                                               PGA_Freedom, FREEHORIZ, PGA_Total, 10, PGA_Visible, 5, PGA_NewLook, TRUE,
                                               GA_Disabled, TRUE, TAG_END));
    text("no font", NULL, NULL);
    text("topaz 9", &g_big, NULL);
    text("bold", &g_bold, NULL);
    text("no such font", &g_missing, NULL);
    text("topaz 9, then bold", &g_big, &g_bold);
    CloseScreen(g_s);
    DisposeObject(g_img[0]);
    DisposeObject(g_img[1]);
    FreeClass(g_class);
    CloseDevice((struct IORequest *)g_ireq);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
