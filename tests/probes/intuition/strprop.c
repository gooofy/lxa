/*
 * Probe (Phase 281): a string gadget with a proportional font: it has no whole
 * character cells, and its box can be narrower than the character under the
 * cursor.  The font is the window's, called proportional for the moment.
 */
#include <exec/memory.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <string.h>
#include "idump.h"

struct Library *IntuitionBase;
struct Library *GfxBase;

static struct Window *w;

static void show(WORD width, UWORD act, const char *text, BOOL activate)
{
    static struct Gadget g;
    static struct StringInfo si;
    static UBYTE buf[64], undo[64];
    struct RastPort *rp = w->RPort;
    WORD x, y, x0 = 999, x1 = -99, y0 = 99, y1 = -99, t0 = 999, t1 = -99;

    memset(&g, 0, sizeof(g));
    memset(&si, 0, sizeof(si));
    strcpy((char *)buf, text);
    si.Buffer = buf;
    si.UndoBuffer = undo;
    si.MaxChars = sizeof(buf);
    g.LeftEdge = 24;
    g.TopEdge = 30;
    g.Width = width;
    g.Height = 11;
    g.Activation = GACT_RELVERIFY | act;
    g.GadgetType = GTYP_STRGADGET;
    g.SpecialInfo = &si;

    SetAPen(rp, 3);
    SetDrMd(rp, JAM2);
    RectFill(rp, 8, 20, 120, 50);
    AddGList(w, &g, -1, 1, NULL);
    RefreshGList(&g, w, NULL, 1);
    if (activate) {
        ActivateGadget(&g, w, NULL);
        Delay(5);
    }
    for (y = -8; y < 18; y++)
        for (x = -14; x < 90; x++) {
            LONG p = ReadPixel(rp, 24 + x, 30 + y);

            if (p != 3) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
                if (p != 0) {
                    if (x < t0) t0 = x;
                    if (x > t1) t1 = x;
                }
            }
        }
    probe_s(activate ? "active " : "");
    probe_s(act & GACT_STRINGCENTER ? "center " : act & GACT_STRINGRIGHT ? "right " : "left ");
    probe_dec(width);
    ps_kv("chars", strlen(text));
    ps_kv("cleared", x0);
    ps_kv("..", x1);
    ps_kv("rows", y0);
    ps_kv("..", y1);
    ps_kv("text", t0);
    ps_kv("..", t1);
    ps_kv("DispCount", si.DispCount);
    ps_kv("DispPos", si.DispPos);
    ps_kv("CLeft", si.CLeft);
    ps_kv("CTop", si.CTop);
    probe_ch('\n');
    RemoveGList(w, &g, 1);
}

int main(void)
{
    static const WORD widths[] = { 5, 8, 33 };
    static const char *const text[] = { "", "HHH", "HHHHHHHH" };
    int i, t, k;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 37);
    w = OpenWindowTags(NULL, WA_Left, 0, WA_Top, 20, WA_Width, 240, WA_Height, 70,
                       WA_Title, (ULONG)"S", WA_Activate, TRUE, WA_IDCMP, IDCMP_GADGETUP, TAG_END);
    if (!w)
        return 20;
    Delay(10);
    for (k = 0; k < 2; k++)
        for (t = 0; t < 3; t++)
            for (i = 0; i < 3; i++) {
                w->RPort->Font->tf_Flags |= FPF_PROPORTIONAL;
                show(widths[i], 0, text[t], k);
                w->RPort->Font->tf_Flags &= ~FPF_PROPORTIONAL;
            }
    CloseWindow(w);
    return 0;
}
