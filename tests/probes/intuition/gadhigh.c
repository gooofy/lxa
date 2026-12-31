/*
 * Probe (Phase 281): how a selected boolean gadget looks, for every highlight
 * mode and imagery: opened selected, refreshed, clicked, changed by the
 * program, damaged; the picture must follow GFLG_SELECTED.
 * rdd: original look (prints numbers of text and gadget pixels)
 * rdd: the look is in (?<= )[1-9]\d*(?=( \d+){0,3}$) under text$
 */
#include <exec/types.h>
#include <exec/ports.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/displayinfo.h>
#include <graphics/modeid.h>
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

/* the window is at 0,0 */
static UBYTE pen(WORD x, WORD y)
{
    struct BitMap *bm = g_s->RastPort.BitMap;
    LONG at = (LONG)y * bm->BytesPerRow + (x >> 3);
    UBYTE bit = 0x80 >> (x & 7);

    return (bm->Planes[0][at] & bit ? 1 : 0) | (bm->Planes[1][at] & bit ? 2 : 0);
}

static void event(UBYTE class, UBYTE subclass, UWORD code, UWORD qualifier, APTR address)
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
    event(IECLASS_NEWPOINTERPOS, IESUBCLASS_PIXEL, IECODE_NOBUTTON, 0, &pp);
}

static void button(BOOL down)
{
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON | (down ? 0 : IECODE_UP_PREFIX), IEQUALIFIER_RELATIVEMOUSE, NULL);
}

static void click(void)
{
    point(g_g.LeftEdge + 5, g_g.TopEdge + 5);
    button(TRUE);
    button(FALSE);
}

/* pens left of, at the corner of, on the imagery of and in the gadget; pixels
 * of each pen in and around it */
static void look(const char *what)
{
    static const BYTE at[4][2] = {{-3, 8}, {0, 0}, {6, 4}, {34, 12}};
    LONG n[4] = {0, 0, 0, 0};
    WORD x, y, i;

    probe_s("  "); probe_s(what); probe_s(g_g.Flags & GFLG_SELECTED ? ": on " : ": off ");
    WaitBlit();
    for (y = g_g.TopEdge - 6; y < g_g.TopEdge + g_g.Height + 6; y++)
        for (x = g_g.LeftEdge - 8; x < g_g.LeftEdge + g_g.Width + 8; x++)
            n[pen(x, y)]++;
    for (i = 0; i < 4; i++)
        probe_dec(pen(g_g.LeftEdge + at[i][0], g_g.TopEdge + at[i][1]));
    for (i = 0; i < 4; i++)
    {
        probe_ch(' ');
        probe_dec(n[i]);
    }
    probe_ch('\n');
}

static void open_window(ULONG refresh)
{
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 0, WA_Width, 160, WA_Height, 100,
                         WA_Borderless, TRUE, WA_Activate, TRUE, refresh, TRUE, WA_IDCMP,
                         IDCMP_MOUSEBUTTONS | IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_REFRESHWINDOW,
                         WA_Gadgets, &g_g, TAG_END);
    Delay(2);
}

/* another window over it for a moment */
static void damage(void)
{
    struct Window *w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 0, WA_Width, 200,
                                      WA_Height, 120, WA_Borderless, TRUE, TAG_END);

    Delay(2);
    CloseWindow(w);
    Delay(2);
}

static UWORD __chip g_plain[] = {0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff};
static UWORD __chip g_other[] = {0xff00, 0xff00, 0xff00, 0xff00, 0x00ff, 0x00ff, 0x00ff, 0x00ff};
static struct Image g_image = {2, 2, 16, 8, 1, g_plain, 1, 0, NULL};
static struct Image g_select = {2, 2, 16, 8, 1, g_other, 2, 1, NULL};
static WORD g_xy[] = {0, 0, 39, 0, 39, 15, 0, 15, 0, 0};
static WORD g_xy2[] = {4, 4, 20, 4, 20, 10, 4, 10, 4, 4};
static struct Border g_border = {0, 0, 1, 0, JAM1, 5, g_xy, NULL};
static struct Border g_selborder = {0, 0, 2, 0, JAM1, 5, g_xy2, NULL};
static struct TextAttr g_topaz = {(STRPTR)"topaz.font", 8, 0, FPF_ROMFONT};
static struct IntuiText g_text = {2, 0, JAM2, 4, 4, &g_topaz, (UBYTE *)"Hi", NULL};

static const struct { const char *name; UWORD flags; APTR render, select; struct IntuiText *text; } g_kinds[] = {
    {"complement, nothing", GFLG_GADGHCOMP, NULL, NULL, NULL},
    {"complement, border", GFLG_GADGHCOMP, &g_border, NULL, NULL},
    {"complement, text", GFLG_GADGHCOMP, NULL, NULL, &g_text},
    {"complement, image", GFLG_GADGHCOMP | GFLG_GADGIMAGE, &g_image, NULL, NULL},
    {"complement, image and text", GFLG_GADGHCOMP | GFLG_GADGIMAGE, &g_image, NULL, &g_text},
    {"box, nothing", GFLG_GADGHBOX, NULL, NULL, NULL},
    {"box, image and text", GFLG_GADGHBOX | GFLG_GADGIMAGE, &g_image, NULL, &g_text},
    {"image, image", GFLG_GADGHIMAGE | GFLG_GADGIMAGE, &g_image, &g_select, NULL},
    {"image, image and text", GFLG_GADGHIMAGE | GFLG_GADGIMAGE, &g_image, &g_select, &g_text},
    {"image, border", GFLG_GADGHIMAGE, &g_border, &g_selborder, NULL},
    {"image, image without another", GFLG_GADGHIMAGE | GFLG_GADGIMAGE, &g_image, NULL, NULL},
    {"none, image", GFLG_GADGHNONE | GFLG_GADGIMAGE, &g_image, &g_select, NULL},
    {"none, border", GFLG_GADGHNONE, &g_border, &g_selborder, NULL},
};

static void gadget(int i, UWORD flags, UWORD activation)
{
    memset(&g_g, 0, sizeof(g_g));
    g_g.LeftEdge = 20;
    g_g.TopEdge = 30;
    g_g.Width = 40;
    g_g.Height = 16;
    g_g.Flags = g_kinds[i].flags | flags;
    g_g.Activation = activation;
    g_g.GadgetType = GTYP_BOOLGADGET;
    g_g.GadgetRender = g_kinds[i].render;
    g_g.SelectRender = g_kinds[i].select;
    g_g.GadgetText = g_kinds[i].text;
}

static void toggle(int i)
{
    UWORD pos;

    probe_s(g_kinds[i].name); probe_ch('\n');
    gadget(i, GFLG_SELECTED, GACT_TOGGLESELECT | GACT_RELVERIFY);
    open_window(WA_SmartRefresh);
    look("opened");
    RefreshGList(&g_g, g_w, NULL, 1);
    look("RefreshGList");
    RefreshGList(&g_g, g_w, NULL, 1);
    look("again");
    click();
    look("click");
    RefreshGList(&g_g, g_w, NULL, 1);
    look("RefreshGList");
    click();
    look("click");
    damage();
    look("uncovered");
    g_g.Flags &= ~GFLG_SELECTED;
    RefreshGadgets(&g_g, g_w, NULL);
    look("flag changed, RefreshGadgets");
    g_g.Flags |= GFLG_SELECTED;
    RefreshGadgets(&g_g, g_w, NULL);
    look("flag changed, RefreshGadgets");
    pos = RemoveGList(g_w, &g_g, 1);
    look("RemoveGList");
    g_g.Flags &= ~GFLG_SELECTED;
    AddGList(g_w, &g_g, pos, 1, NULL);
    look("flag changed, AddGList");
    RefreshGList(&g_g, g_w, NULL, 1);
    look("RefreshGList");
    pos = RemoveGList(g_w, &g_g, 1);
    g_g.Flags |= GFLG_SELECTED;
    AddGList(g_w, &g_g, pos, 1, NULL);
    RefreshGList(&g_g, g_w, NULL, 1);
    look("the same, on");
    click();
    look("click");
    CloseWindow(g_w);
}

static void simple(int i)
{
    probe_s("simple refresh: "); probe_s(g_kinds[i].name); probe_ch('\n');
    gadget(i, GFLG_SELECTED, GACT_TOGGLESELECT | GACT_RELVERIFY);
    open_window(WA_SimpleRefresh);
    look("opened");
    damage();
    look("uncovered");
    BeginRefresh(g_w);
    RefreshGList(&g_g, g_w, NULL, 1);
    EndRefresh(g_w, TRUE);
    look("RefreshGList between BeginRefresh and EndRefresh");
    click();
    look("click");
    CloseWindow(g_w);
}

static void held(int i)
{
    probe_s("held: "); probe_s(g_kinds[i].name); probe_ch('\n');
    gadget(i, 0, GACT_RELVERIFY);
    open_window(WA_SmartRefresh);
    look("opened");
    point(25, 35);
    button(TRUE);
    look("pressed");
    RefreshGList(&g_g, g_w, NULL, 1);
    look("RefreshGList");
    point(150, 90);
    look("beside it");
    point(25, 35);
    look("over it");
    button(FALSE);
    look("released");
    CloseWindow(g_w);
}

static void disabled(int i)
{
    probe_s("disabled: "); probe_s(g_kinds[i].name); probe_ch('\n');
    gadget(i, GFLG_SELECTED | GFLG_DISABLED, GACT_TOGGLESELECT | GACT_RELVERIFY);
    open_window(WA_SmartRefresh);
    look("opened");
    OnGadget(&g_g, g_w, NULL);
    look("OnGadget");
    OffGadget(&g_g, g_w, NULL);
    look("OffGadget");
    CloseWindow(g_w);
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    int i;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    g_ireq = (struct IOStdReq *)CreateExtIO(port, sizeof(*g_ireq));
    if (!IntuitionBase || !GfxBase || !g_ireq || OpenDevice("input.device", 0, (struct IORequest *)g_ireq, 0))
        return 20;
    g_s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 2, TAG_END);
    for (i = 0; i < (int)(sizeof(g_kinds) / sizeof(g_kinds[0])); i++)
        toggle(i);
    for (i = 0; i < (int)(sizeof(g_kinds) / sizeof(g_kinds[0])); i++)
        if (i == 0 || i == 1 || i == 3 || i == 5 || i == 7 || i == 9)
        {
            simple(i);
            held(i);
            disabled(i);
        }
    CloseScreen(g_s);
    g_s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 200, SA_Depth, 2, SA_DisplayID, HIRES_KEY, TAG_END);
    probe_s("hires\n");
    simple(5);
    CloseScreen(g_s);
    CloseDevice((struct IORequest *)g_ireq);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
