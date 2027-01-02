/*
 * Probe (Task V1): a GadTools button, checkbox or cycle gadget under the select button: held, beside it, over
 * it again, released, for each kind of highlighting, with GadTools' images and with the
 * program's, which are smaller than the gadget (the tool bar of GadToolsBox 3).
 *
 * Not looked at: a cycle gadget with the program's images, which stops 3.1 at the
 * release.  With GadTools' own only what is right of the arrow is counted; the labels,
 * a blank and a block, are in a font of the probe's own.
 *
 * A line has the number of pixels of each pen from 1 to 7 in the window.  GadTools' pen
 * for the frame is 3 and 4, for the selected inside 5; 7 is what is inverted from 0.
 */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/gadgetclass.h>
#include <libraries/gadtools.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/gadtools_protos.h>
#include <utility/tagitem.h>
#include <string.h>
#include "probe.h"

struct Library *IntuitionBase = NULL, *GfxBase = NULL, *GadToolsBase = NULL;

static struct Screen *g_scr;
static struct Window *g_win;
static APTR g_vi;
static struct IOStdReq *g_input;
static WORD g_left;
static struct Gadget *g_level;     /* the gadget, if it has a level */
static struct RastPort g_temp;
static struct TextAttr g_attr = { (STRPTR)"v1mark.font", 8, 0, FPF_ROMFONT };
static struct TextFont g_block;
static UWORD g_bits[8] = { 0x00ff, 0x00ff, 0x00ff, 0x00ff, 0x00ff, 0x00ff, 0x00ff, 0x00ff };
static ULONG g_loc[97];
/* boxes of 6x3 in pen 1 and of 6x4 in pen 2 */
static struct Image g_img = { 3, 2, 6, 3, 3, NULL, 0, 1, NULL };
static struct Image g_sel = { 5, 1, 6, 4, 3, NULL, 0, 2, NULL };

enum { OWN = 1, TOGGLE = 2, GRAY = 4 };

static void event(UBYTE class, UWORD code, WORD x, WORD y)
{
    static struct InputEvent ie;
    static struct IEPointerPixel pp;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = class;
    ie.ie_Code = code;
    if (class == IECLASS_NEWPOINTERPOS)
    {
        pp.iepp_Screen = g_scr;
        pp.iepp_Position.X = x;
        pp.iepp_Position.Y = y;
        ie.ie_SubClass = IESUBCLASS_PIXEL;
        ie.ie_EventAddress = (APTR)&pp;
    }
    else
        ie.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE | (code & IECODE_UP_PREFIX ? 0 : IEQUALIFIER_LEFTBUTTON);
    g_input->io_Command = IND_WRITEEVENT;
    g_input->io_Data = (APTR)&ie;
    g_input->io_Length = sizeof(ie);
    DoIO((struct IORequest *)g_input);
    Delay(2);
}

/* the pixels, GFLG_SELECTED, and what the program gets */
static void count(const char *name, struct Gadget *g, BOOL listen)
{
    struct IntuiMessage *m;
    UWORD n[8];
    WORD x, i;

    while (listen && (m = GT_GetIMsg(g_win->UserPort)))
    {
        probe_s(m->Class == IDCMP_GADGETUP ? "    GADGETUP" : "    other");
        if (m->IAddress == (APTR)g_level)       /* a button's code is anything on 3.1 */
        {
            probe_ch(' ');
            probe_dec(m->Code);
        }
        probe_ch('\n');
        GT_ReplyIMsg(m);
    }
    for (i = 0; i < 8; i++)
        n[i] = 0;
    /* ReadPixel() is too slow for so many on the reference */
    SetRast(&g_temp, 0);
    ClipBlit(g_win->RPort, g_left, 24, &g_temp, 0, 0, 76 - g_left, 22, 0xc0);
    WaitBlit();
    for (i = 0; i < 22 * 8; i++)
    {
        WORD at = i / 8 * g_temp.BitMap->BytesPerRow + i % 8;
        UBYTE a = g_temp.BitMap->Planes[0][at], b = g_temp.BitMap->Planes[1][at], c = g_temp.BitMap->Planes[2][at];

        for (x = 7; x >= 0; x--)
            n[(a >> x & 1) | (b >> x & 1) << 1 | (c >> x & 1) << 2]++;
    }
    probe_s("  ");
    probe_s(name);
    probe_ch(':');
    for (i = 1; i < 8; i++)
    {
        probe_ch(' ');
        probe_dec(n[i]);
    }
    probe_s(g->Flags & GFLG_SELECTED ? " selected\n" : "\n");
}

static void press(const char *name, ULONG kind, UWORD high, UWORD what)
{
    struct NewGadget ng = { 20, 30, 44, 12, NULL, &g_attr, 1, 0, NULL, NULL };
    struct Gadget *list = NULL, *g;
    static STRPTR names[] = { (STRPTR)" ", (STRPTR)"M", NULL };
    struct TagItem tags[] = { { kind == CYCLE_KIND ? GTCY_Labels : TAG_IGNORE, (ULONG)names }, { TAG_END, 0 } };
    APTR render, select;
    WORD i;

    ng.ng_VisualInfo = g_vi;
    if (kind == BUTTON_KIND)
    {
        ng.ng_Width = 24;
        ng.ng_Height = 10;
    }
    g = CreateGadgetA(kind, CreateContext(&list), &ng, tags);
    probe_s(name);
    probe_s(high == GFLG_GADGHCOMP ? ", GADGHCOMP" : high == GFLG_GADGHBOX ? ", GADGHBOX" :
            high == GFLG_GADGHIMAGE ? ", GADGHIMAGE" : ", GADGHNONE");
    probe_ch('\n');
    if (!g)
        return;
    g_left = kind == CYCLE_KIND ? 44 : 12;
    g_level = kind == BUTTON_KIND ? NULL : g;
    render = g->GadgetRender;
    select = g->SelectRender;
    if (what & OWN)
    {
        g->GadgetRender = &g_img;
        g->SelectRender = &g_sel;
    }
    if (what & TOGGLE)
        g->Activation |= GACT_TOGGLESELECT;
    if (what & GRAY)
        g->Flags |= GFLG_DISABLED;
    g->Flags = (g->Flags & ~GFLG_GADGHIGHBITS) | high;
    SetRast(g_win->RPort, 0);
    AddGList(g_win, list, -1, -1, NULL);
    RefreshGList(list, g_win, NULL, -1);
    GT_RefreshWindow(g_win, NULL);
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 30, 46);
    count("before", g, TRUE);
    for (i = 0; i < 2; i++)
    {
        event(IECLASS_RAWMOUSE, IECODE_LBUTTON, 0, 0);
        count("held", g, FALSE);
        event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 150, 46);
        count("beside", g, FALSE);
        event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 30, 46);
        count("again", g, FALSE);
        event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, 0, 0);
        count("released", g, TRUE);
        count("then", g, TRUE);
        if (kind == BUTTON_KIND && !(what & TOGGLE))
            break;      /* the others change with each click */
    }
    /* released beside it */
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON, 0, 0);
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 150, 46);
    event(IECLASS_RAWMOUSE, IECODE_LBUTTON | IECODE_UP_PREFIX, 0, 0);
    count("released beside it", g, TRUE);
    RemoveGList(g_win, list, -1);
    g->GadgetRender = render;
    g->SelectRender = select;
    FreeGadgets(list);
}

int main(void)
{
    static UWORD dri[] = { 0, 1, 2, 3, 4, 5, 6, 0, 7, (UWORD)~0 };
    static const UWORD high[] = { GFLG_GADGHIMAGE, GFLG_GADGHCOMP, GFLG_GADGHBOX, GFLG_GADGHNONE };
    struct MsgPort *port;
    WORD i;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    port = CreateMsgPort();
    g_input = (struct IOStdReq *)CreateIORequest(port, sizeof(*g_input));
    if (!IntuitionBase || !GfxBase || !GadToolsBase || !g_input ||
        OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)g_input, 0))
        return 20;
    g_block.tf_Message.mn_Node.ln_Name = (char *)"v1mark.font";
    g_block.tf_Message.mn_Node.ln_Type = NT_FONT;
    g_block.tf_YSize = g_block.tf_XSize = 8;
    g_block.tf_Flags = FPF_ROMFONT | FPF_DESIGNED;
    g_block.tf_Baseline = 6;
    g_block.tf_BoldSmear = 1;
    g_block.tf_LoChar = 32;
    g_block.tf_HiChar = 127;
    g_block.tf_CharData = g_bits;
    g_block.tf_Modulo = 2;
    g_block.tf_CharLoc = g_loc;
    for (i = 0; i < 97; i++)
        g_loc[i] = i ? (8UL << 16) | 8 : 8;
    AddFont(&g_block);
    g_scr = OpenScreenTags(NULL, SA_DisplayID, 0x29000, SA_Depth, 3, SA_Width, 640, SA_Height, 200, SA_Pens, (ULONG)dri,
                           TAG_END);
    g_win = g_scr ? OpenWindowTags(NULL, WA_Left, 0, WA_Top, 11, WA_Width, 200, WA_Height, 120, WA_CustomScreen, (ULONG)g_scr,
                                   WA_Borderless, TRUE, WA_Activate, TRUE, WA_IDCMP, IDCMP_GADGETUP, TAG_END) : NULL;
    if (!g_win)
        return 20;
    InitRastPort(&g_temp);
    g_temp.BitMap = AllocBitMap(64, 22, 3, BMF_CLEAR, NULL);
    g_vi = GetVisualInfoA(g_scr, NULL);
    Delay(10);
    for (i = 0; i < 4; i++)
    {
        press("button", BUTTON_KIND, high[i], 0);
        press("button, own images", BUTTON_KIND, high[i], OWN);
        press("toggle", BUTTON_KIND, high[i], TOGGLE);
        press("toggle, own images", BUTTON_KIND, high[i], TOGGLE | OWN);
        press("disabled", BUTTON_KIND, high[i], GRAY);
        press("disabled, own images", BUTTON_KIND, high[i], GRAY | OWN);
        press("checkbox, own images", CHECKBOX_KIND, high[i], OWN);
        press("cycle", CYCLE_KIND, high[i], 0);
    }
    FreeVisualInfo(g_vi);
    CloseWindow(g_win);
    CloseScreen(g_scr);
    RemFont(&g_block);
    FreeBitMap(g_temp.BitMap);
    CloseDevice((struct IORequest *)g_input);
    DeleteIORequest((struct IORequest *)g_input);
    DeleteMsgPort(port);
    CloseLibrary(GadToolsBase);
    CloseLibrary(GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
