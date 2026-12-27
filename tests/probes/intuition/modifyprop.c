/*
 * Probe: what ModifyProp() draws, compared with NewModifyProp() of one gadget.
 * The window is filled with pen 3, then for each gadget the rows and columns
 * that changed are printed.  PageStream 2 sets its scroll bars with
 * ModifyProp() only.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;

enum { BEFORE, FIRST, SECOND, AFTER, GADGETS };

static struct Screen *g_s;
static struct Window *g_w;
static struct Gadget g_g[GADGETS];
static struct PropInfo g_pi[GADGETS];
static struct Image g_im[GADGETS];

static UBYTE pen(WORD x, WORD y)
{
    struct BitMap *bm = g_s->RastPort.BitMap;
    LONG at = (LONG)(y + g_w->TopEdge) * bm->BytesPerRow + ((x + g_w->LeftEdge) >> 3);
    UBYTE bit = 0x80 >> ((x + g_w->LeftEdge) & 7);

    return (bm->Planes[0][at] & bit ? 1 : 0) | (bm->Planes[1][at] & bit ? 2 : 0);
}

static void fill(void)
{
    struct RastPort own = *g_w->RPort;

    SetAPen(&own, 3);
    SetDrMd(&own, JAM1);
    RectFill(&own, 0, 0, g_w->Width - 1, g_w->Height - 1);
}

static void look(const char *what)
{
    WORD i, x, y;

    WaitBlit();
    probe_s("  "); probe_s(what); probe_ch(':');
    for (i = 0; i < GADGETS; i++)
    {
        WORD x0 = 999, x1 = -1, y0 = 999, y1 = -1;
        LONG n = 0;

        for (y = 0; y < g_g[i].Height; y++)
            for (x = 0; x < g_g[i].Width; x++)
                if (pen(g_g[i].LeftEdge + x, g_g[i].TopEdge + y) != 3)
                {
                    n++;
                    if (x < x0) x0 = x;
                    if (x > x1) x1 = x;
                    if (y < y0) y0 = y;
                    if (y > y1) y1 = y;
                }
        probe_s(i ? ", " : " ");
        if (!n)
            probe_ch('-');
        else
        {
            probe_dec(n); probe_s(" in "); probe_dec(x0); probe_ch(','); probe_dec(y0);
            probe_ch('-'); probe_dec(x1); probe_ch(','); probe_dec(y1);
        }
    }
    probe_s("; knob "); probe_dec(g_im[FIRST].TopEdge); probe_ch('+'); probe_dec(g_im[FIRST].Height);
    probe_s(" flags "); probe_hex(g_pi[FIRST].Flags, 4);
    probe_ch('\n');
}

static void run(const char *name, UWORD flags)
{
    static const UWORD values[][2] = {      /* pot, body */
        {0x8000, 0x4000}, {0xc000, 0x4000}, {0xc000, 0x4000}, {0xc000, 0x8000}, {0, 0xffff}, {0x4000, 0},
    };
    WORD i, k;

    probe_s(name); probe_ch('\n');
    for (i = 0; i < GADGETS; i++)
    {
        memset(&g_g[i], 0, sizeof(g_g[i]));
        memset(&g_im[i], 0, sizeof(g_im[i]));
        g_g[i].LeftEdge = 10 + 25 * i;
        g_g[i].TopEdge = 15;
        g_g[i].Width = 14;
        g_g[i].Height = 50;
        g_g[i].Flags = GFLG_GADGHCOMP | GFLG_GADGIMAGE;
        g_g[i].GadgetType = GTYP_PROPGADGET;
        g_g[i].GadgetRender = &g_im[i];
        g_g[i].SpecialInfo = &g_pi[i];
        g_pi[i].Flags = flags;
        g_pi[i].HorizPot = g_pi[i].VertPot = 0;
        g_pi[i].HorizBody = g_pi[i].VertBody = 0x2000;
    }
    for (i = 0; i < GADGETS; i++)
        AddGList(g_w, &g_g[i], -1, 1, NULL);
    fill();
    ModifyProp(&g_g[FIRST], g_w, NULL, flags, 0, 0x1000, MAXBODY, 0x2000);
    look("ModifyProp, never drawn");
    for (k = 0; k < (WORD)(sizeof(values) / sizeof(values[0])); k++)
    {
        fill();
        ModifyProp(&g_g[FIRST], g_w, NULL, flags, 0, values[k][0], MAXBODY, values[k][1]);
        look("ModifyProp");
    }
    for (k = 0; k < (WORD)(sizeof(values) / sizeof(values[0])); k++)
    {
        fill();
        NewModifyProp(&g_g[FIRST], g_w, NULL, flags, 0, values[k][0], MAXBODY, values[k][1], 1);
        look("NewModifyProp");
    }
    fill();
    NewModifyProp(&g_g[FIRST], g_w, NULL, flags, 0, 0x2000, MAXBODY, 0x2000, 2);
    look("NewModifyProp of 2");
    fill();
    NewModifyProp(&g_g[FIRST], g_w, NULL, flags, 0, 0x4000, MAXBODY, 0x4000, 0);
    look("NewModifyProp of 0");
    fill();
    NewModifyProp(&g_g[FIRST], g_w, NULL, flags, 0, 0x6000, MAXBODY, 0x4000, -1);
    look("NewModifyProp of all");
    fill();
    ModifyProp(&g_g[FIRST], g_w, NULL, flags ^ FREEHORIZ, 0x4000, 0x6000, 0x4000, 0x4000);
    look("ModifyProp, other flags");
    fill();
    RefreshGList(&g_g[FIRST], g_w, NULL, 0);
    look("RefreshGList of 0");
    RemoveGList(g_w, &g_g[0], GADGETS);
}

/* which flags the gadget keeps: SysInfo's is PROPNEWLOOK, its ModifyProp() is not */
static void flags(void)
{
    static const UWORD before[] = {0, AUTOKNOB | FREEVERT | PROPNEWLOOK, 0xffff & ~KNOBHIT, KNOBHIT | AUTOKNOB | FREEVERT};
    static const UWORD set[] = {0, AUTOKNOB | FREEVERT, FREEHORIZ, PROPNEWLOOK, PROPBORDERLESS, 0x00e0, KNOBHIT, 0xfe00, 0xffff};
    WORD i, k, new;

    g_g[FIRST].NextGadget = NULL;
    AddGList(g_w, &g_g[FIRST], -1, 1, NULL);
    for (new = 0; new < 2; new++)
        for (i = 0; i < (WORD)(sizeof(before) / sizeof(before[0])); i++)
        {
            probe_s(new ? "NewModifyProp" : "ModifyProp"); probe_s(", flags "); probe_hex(before[i], 4); probe_ch(':');
            for (k = 0; k < (WORD)(sizeof(set) / sizeof(set[0])); k++)
            {
                g_pi[FIRST].Flags = before[i];
                if (new)
                    NewModifyProp(&g_g[FIRST], g_w, NULL, set[k], 0, 0x4000, MAXBODY, 0x4000, 1);
                else
                    ModifyProp(&g_g[FIRST], g_w, NULL, set[k], 0, 0x4000, MAXBODY, 0x4000);
                probe_ch(' '); probe_hex(set[k], 4); probe_s("->"); probe_hex(g_pi[FIRST].Flags, 4);
            }
            probe_ch('\n');
        }
    RemoveGList(g_w, &g_g[FIRST], 1);
}

int main(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    if (!IntuitionBase || !GfxBase)
        return 20;
    g_s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 2, SA_Title, "S", TAG_END);
    if (!g_s)
        return 20;
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 12, WA_Width, 140, WA_Height, 80, TAG_END);
    if (!g_w)
        return 20;
    probe_s("gadgets: before, the one, two after it\n");
    run("old look", AUTOKNOB | FREEVERT);
    run("new look", AUTOKNOB | FREEVERT | PROPNEWLOOK);
    run("new look, borderless", AUTOKNOB | FREEVERT | PROPNEWLOOK | PROPBORDERLESS);
    flags();
    CloseWindow(g_w);
    CloseScreen(g_s);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
