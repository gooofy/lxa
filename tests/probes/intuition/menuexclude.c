/*
 * Probe: MutualExclude when the user picks a CHECKIT item, with the mouse and
 * with its key: masks with the item itself in them (Final Writer's "Ansicht"
 * menu, whose masks are two items off), with and without MENUTOGGLE, checked
 * and not.  Prints which items are checked after each pick.
 */
#include <exec/types.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;

static struct Window *g_w;
static struct IOStdReq *g_inp;
static struct Menu g_menu;
static struct MenuItem g_item[4];
static struct IntuiText g_text[4];
static UBYTE *g_name[4] = {(UBYTE *)"one", (UBYTE *)"two", (UBYTE *)"three", (UBYTE *)"four"};
static const UBYTE g_key[4] = {0x20, 0x21, 0x22, 0x23};     /* a, s, d, f */

static void event(UBYTE class, UWORD code, UWORD qual, WORD x, WORD y)
{
    static struct InputEvent ie;
    static struct IEPointerPixel pp;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = class;
    ie.ie_Code = code;
    ie.ie_Qualifier = qual;
    if (class == IECLASS_NEWPOINTERPOS)
    {
        pp.iepp_Screen = g_w->WScreen;
        pp.iepp_Position.X = x;
        pp.iepp_Position.Y = y;
        ie.ie_SubClass = IESUBCLASS_PIXEL;
        ie.ie_EventAddress = (APTR)&pp;
    }
    g_inp->io_Command = IND_WRITEEVENT;
    g_inp->io_Data = (APTR)&ie;
    g_inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)g_inp);
    Delay(1);
}

static void pick(WORD i, BOOL key)
{
    if (key)
    {
        event(IECLASS_RAWKEY, g_key[i], IEQUALIFIER_RCOMMAND, 0, 0);
        event(IECLASS_RAWKEY, g_key[i] | IECODE_UP_PREFIX, IEQUALIFIER_RCOMMAND, 0, 0);
        return;
    }
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, 20, 4);
    event(IECLASS_RAWMOUSE, IECODE_RBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_RBUTTON, 0, 0);
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, IEQUALIFIER_RBUTTON, 20, 20 + i * 12);
    event(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, 0, 0);
}

static void run(LONG exclude, UWORD extra, UWORD checked, BOOL key)
{
    WORD i, k;

    for (i = 0; i < 4; i++)
    {
        g_item[i].MutualExclude = exclude;
        g_item[i].Flags = ITEMTEXT | ITEMENABLED | HIGHCOMP | COMMSEQ | CHECKIT | extra |
                          (checked & (1 << i) ? CHECKED : 0);
    }
    SetMenuStrip(g_w, &g_menu);
    probe_s(key ? "key   " : "mouse ");
    probe_s(extra ? "toggle " : "       ");
    probe_s("exclude ");
    probe_hex(exclude & 0xffff, 4);
    probe_s(" checked ");
    probe_dec(checked);
    probe_ch(':');
    for (i = 0; i < 4; i++)
    {
        struct IntuiMessage *m;
        UWORD now = 0;

        pick(i % 4 == 3 ? 1 : i % 3, key);
        for (k = 0; k < 4; k++)
            now |= g_item[k].Flags & CHECKED ? 1 << k : 0;
        probe_ch(' ');
        while ((m = (struct IntuiMessage *)GetMsg(g_w->UserPort)))
        {
            if (m->Code == MENUNULL)
                probe_ch('-');
            else
                probe_dec(ITEMNUM(m->Code));
            ReplyMsg((struct Message *)m);
        }
        probe_ch('>');
        probe_dec(now);
    }
    probe_ch('\n');
    ClearMenuStrip(g_w);
}

int main(void)
{
    static const LONG mask[] = {0, -2, -5, 2, -1};
    struct MsgPort *port = CreateMsgPort();
    WORD i, k;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    g_inp = (struct IOStdReq *)CreateIORequest(port, sizeof(*g_inp));
    if (OpenDevice("input.device", 0, (struct IORequest *)g_inp, 0))
        return 20;
    for (i = 0; i < 4; i++)
    {
        g_text[i].FrontPen = 0;
        g_text[i].BackPen = 1;
        g_text[i].DrawMode = JAM2;
        g_text[i].LeftEdge = CHECKWIDTH;
        g_text[i].TopEdge = 1;
        g_text[i].IText = g_name[i];
        g_item[i].NextItem = i < 3 ? &g_item[i + 1] : NULL;
        g_item[i].TopEdge = i * 12;
        g_item[i].Width = 150;
        g_item[i].Height = 12;
        g_item[i].ItemFill = &g_text[i];
        g_item[i].Command = "ASDF"[i];
    }
    g_menu.Width = 80;
    g_menu.Height = 10;
    g_menu.Flags = MENUENABLED;
    g_menu.MenuName = "Menu";
    g_menu.FirstItem = g_item;
    g_w = OpenWindowTags(NULL, WA_Width, 300, WA_Height, 100, WA_Top, 60, WA_IDCMP, IDCMP_MENUPICK,
                         WA_Activate, TRUE, TAG_END);
    Delay(10);
    for (k = 0; k < 2; k++)
        for (i = 0; i < (k ? 3 : 5); i++)
        {
            run(mask[i], 0, 0, k);
            run(mask[i], 0, 1, k);
            run(mask[i], MENUTOGGLE, 0, k);
            run(mask[i], MENUTOGGLE, 2, k);
        }
    CloseWindow(g_w);
    CloseDevice((struct IORequest *)g_inp);
    DeleteIORequest((struct IORequest *)g_inp);
    DeleteMsgPort(port);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
