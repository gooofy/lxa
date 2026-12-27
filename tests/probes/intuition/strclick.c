/*
 * Probe: where a click puts the cursor of a string gadget when the program's
 * RastPort has a font of another width, spacing or bold text, and on a screen
 * whose font has another width than the default font.  Each line: the
 * characters shown (first, number), then for clicks at four columns of the
 * gadget BufferPos and the columns of the cursor.  "typed" is the same after
 * two more letters.  In a requester the gadget is activated, not clicked.
 */
#include <exec/types.h>
#include <exec/ports.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/gadgetclass.h>
#include <intuition/sghooks.h>
#include <graphics/gfxbase.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/alib_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;

#define GX 20
#define GY 30
#define GW 100

static struct IOStdReq *g_ireq;
static struct Screen *g_s;
static struct Window *g_w;
static struct TextFont *g_topaz, g_wide;        /* topaz 8 with 12 columns a character */
static struct TextAttr g_topaz_attr = {(STRPTR)"topaz.font", 8, 0, FPF_ROMFONT};
static struct TextAttr g_wide_attr = {(STRPTR)"strclick.font", 8, 0, 0};
static UBYTE g_buffer[40], g_undo[40], g_work[40];
static struct StringInfo g_si;
static struct StringExtend g_ext;
static struct Gadget g_g;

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
}

static void click(WORD x, WORD y)
{
    struct IEPointerPixel pp;

    pp.iepp_Screen = g_s;
    pp.iepp_Position.X = x;
    pp.iepp_Position.Y = y;
    event(IECLASS_NEWPOINTERPOS, IESUBCLASS_PIXEL, IECODE_NOBUTTON, 0, &pp);
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE, NULL);
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, NULL);
    Delay(1);
}

static void key(UWORD code)
{
    event(IECLASS_RAWKEY, 0, code, 0, NULL);
    event(IECLASS_RAWKEY, 0, code | IECODE_UP_PREFIX, 0, NULL);
    Delay(1);
}

/* the columns of the cursor: the last line of a capital letter's cell is empty.
 * x, y: the gadget's text on the screen */
static void cursor(struct StringInfo *si, WORD x, WORD y)
{
    struct RastPort rp;
    WORD i, first = -1, last = -1;

    InitRastPort(&rp);
    rp.BitMap = g_s->RastPort.BitMap;
    WaitBlit();
    for (i = 0; i < GW; i++)
        if (ReadPixel(&rp, x + i, y + 7) != ReadPixel(&rp, x + GW - 1, y + 7))
        {
            if (first < 0)
                first = i;
            last = i;
        }
    probe_ch(' ');
    probe_dec(si->BufferPos);
    probe_ch('@');
    probe_dec(first);
    probe_ch('-');
    probe_dec(last);
}

static void shown(struct StringInfo *si)
{
    probe_s(" shows ");
    probe_dec(si->DispPos);
    probe_ch('+');
    probe_dec(si->DispCount);
    probe_ch(':');
}

static void clicks(const char *what, struct Gadget *g, WORD y)
{
    static const WORD at[4] = {3, 30, 53, 97};
    struct StringInfo *si = (struct StringInfo *)g->SpecialInfo;
    WORD i;

    probe_s("  "); probe_s(what);
    shown(si);
    for (i = 0; i < 4; i++)
    {
        click(g_w->LeftEdge + GX + at[i], g_w->TopEdge + GY + 3);
        cursor(si, g_w->LeftEdge + GX, g_w->TopEdge + y);
    }
    probe_ch('\n');
}

static void gadget(UWORD activation, BOOL ext, struct TextFont *font)
{
    memset(&g_g, 0, sizeof(g_g));
    memset(&g_si, 0, sizeof(g_si));
    memset(&g_ext, 0, sizeof(g_ext));
    strcpy((char *)g_buffer, "ABCDEF");
    g_si.Buffer = g_buffer;
    g_si.UndoBuffer = g_undo;
    g_si.MaxChars = sizeof(g_buffer);
    g_g.LeftEdge = GX;
    g_g.TopEdge = GY;
    g_g.Width = GW;
    g_g.Height = 8;
    g_g.Flags = GFLG_GADGHCOMP | (ext ? GFLG_STRINGEXTEND : 0);
    g_g.Activation = GACT_RELVERIFY | activation;
    g_g.GadgetType = GTYP_STRGADGET;
    g_g.SpecialInfo = &g_si;
    if (ext)
    {
        g_si.Extension = &g_ext;
        g_ext.Font = font;
        g_ext.Pens[0] = g_ext.ActivePens[0] = 1;
        g_ext.WorkBuffer = g_work;
    }
}

static void try(const char *what, struct Gadget *g, WORD y)
{
    struct StringInfo *si = (struct StringInfo *)g->SpecialInfo;
    WORD i;

    AddGList(g_w, g, -1, 1, NULL);
    RefreshGList(g, g_w, NULL, 1);
    clicks(what, g, y);
    probe_s("    typed");
    for (i = 0; i < 2; i++)
        key(0x20);
    shown(si);
    cursor(si, g_w->LeftEdge + GX, g_w->TopEdge + y);
    probe_ch('\n');
    clicks("  again", g, y);
    RemoveGList(g_w, g, 1);
}

static void all(void)
{
    struct Gadget *g;

    gadget(0, FALSE, NULL);
    try("left", &g_g, GY);
    gadget(GACT_STRINGCENTER, FALSE, NULL);
    try("centred", &g_g, GY);
    gadget(GACT_STRINGRIGHT, FALSE, NULL);
    strcpy((char *)g_buffer, "ABCDEFGHIJKLMNOP");
    try("right, long", &g_g, GY);
    gadget(0, FALSE, NULL);     /* as many characters as fit, none for the cursor behind them */
    strcpy((char *)g_buffer, "ABCDEFGHIJKL");
    g_buffer[GW / g_w->IFont->tf_XSize] = '\0';
    try("left, full", &g_g, GY);
    gadget(0, TRUE, g_topaz);
    try("StringExtend, topaz", &g_g, GY);
    gadget(0, TRUE, &g_wide);
    try("StringExtend, wide", &g_g, GY);
    g = NewObject(NULL, (UBYTE *)"strgclass", GA_Left, GX, GA_Top, GY, GA_Width, GW, GA_Height, 8, GA_RelVerify, TRUE,
                  STRINGA_MaxChars, 40, STRINGA_TextVal, "ABCDEF", TAG_END);
    if (g)
    {
        try("strgclass", g, GY);
        DisposeObject(g);
    }
}

static void requester(void)
{
    struct Requester r;

    memset(&r, 0, sizeof(r));
    gadget(0, FALSE, NULL);
    g_g.LeftEdge = 10;
    g_g.TopEdge = 10;
    g_g.GadgetType |= GTYP_REQGADGET;
    g_si.BufferPos = 3;
    r.LeftEdge = 30;
    r.TopEdge = 20;
    r.Width = 130;
    r.Height = 40;
    r.ReqGadget = &g_g;
    if (!Request(&r, g_w))
        return;
    probe_s("  requester, activated: ");
    probe_dec(ActivateGadget(&g_g, g_w, &r) != 0);
    Delay(2);
    shown(&g_si);
    cursor(&g_si, g_w->LeftEdge + 40, g_w->TopEdge + 30);
    probe_ch('\n');
    EndRequest(&r, g_w);
}

static void run(const char *name, struct TextAttr *font)
{
    static const char *names[] = {"as it is", "SetFont()", "spacing", "bold"};
    struct RastPort clean;
    WORD i;

    g_s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 2, SA_Title, "S", SA_Font, font, TAG_END);
    if (!g_s)
        return;
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 10, WA_Top, 20, WA_Width, 200, WA_Height, 80,
                         WA_Borderless, TRUE, WA_Activate, TRUE, TAG_END);
    if (g_w)
    {
        clean = *g_w->RPort;
        for (i = 0; i < 4; i++)
        {
            probe_s(name); probe_s(", the program's RastPort: "); probe_s(names[i]); probe_ch('\n');
            *g_w->RPort = clean;
            switch (i)
            {
                case 1: SetFont(g_w->RPort, font == &g_wide_attr ? g_topaz : &g_wide); break;
                case 2: g_w->RPort->TxSpacing = 5; break;
                case 3: SetSoftStyle(g_w->RPort, FSF_BOLD, FSF_BOLD); break;
            }
            all();
            requester();
        }
        *g_w->RPort = clean;
        CloseWindow(g_w);
    }
    CloseScreen(g_s);
}

#ifndef RUNS            /* strclickscreen.c has another */
#define RUNS run("topaz screen", &g_topaz_attr);
#endif

int main(void)
{
    struct MsgPort *port = CreateMsgPort();

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    g_ireq = (struct IOStdReq *)CreateExtIO(port, sizeof(*g_ireq));
    if (!IntuitionBase || !GfxBase || !g_ireq || OpenDevice("input.device", 0, (struct IORequest *)g_ireq, 0))
        return 20;
    g_topaz = OpenFont(&g_topaz_attr);
    if (!g_topaz)
        return 20;
    g_wide = *g_topaz;
    g_wide.tf_Message.mn_Node.ln_Name = (char *)g_wide_attr.ta_Name;
    g_wide.tf_Message.mn_ReplyPort = NULL;
    g_wide.tf_Extension = NULL;
    g_wide.tf_Accessors = 0;
    g_wide.tf_XSize = 12;
    AddFont(&g_wide);
    RUNS
    RemFont(&g_wide);
    StripFont(&g_wide);
    CloseFont(g_topaz);
    CloseDevice((struct IORequest *)g_ireq);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
