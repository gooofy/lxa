/*
 * Probe (Task V1): what SetFont() and SetSoftStyle() leave of a RastPort: the style,
 * TxFlags, TxSpacing, pens and mode.  BeckerText II writes its text in bold and then,
 * after SetFont(), the numbers of its ruler.
 */
#include <graphics/gfxbase.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <graphics/rpattr.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include "probe.h"

struct GfxBase *GfxBase = NULL;

static void show(const char *name, struct RastPort *rp)
{
    probe_s(name);
    probe_s(": style "); probe_hex(rp->AlgoStyle, 2);
    probe_s(" flags "); probe_hex(rp->TxFlags, 2);
    probe_s(" spacing "); probe_dec(rp->TxSpacing);
    probe_s(" size "); probe_dec(rp->TxWidth); probe_ch('x'); probe_dec(rp->TxHeight); probe_ch(',');
    probe_dec(rp->TxBaseline);
    probe_s(" pens "); probe_dec(rp->FgPen); probe_ch(','); probe_dec(rp->BgPen);
    probe_s(" mode "); probe_dec(rp->DrawMode);
    probe_s(" at "); probe_dec(rp->cp_x); probe_ch(','); probe_dec(rp->cp_y);
    probe_ch('\n');
}

int main(void)
{
    static struct TextAttr a8 = { (STRPTR)"topaz.font", 8, 0, 0 }, a9 = { (STRPTR)"topaz.font", 9, 0, 0 };
    struct TextFont *f8, *f9, bold;
    struct RastPort rp;

    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    if (!GfxBase)
        return 20;
    f8 = OpenFont(&a8);
    f9 = OpenFont(&a9);
    InitRastPort(&rp);
    SetFont(&rp, f8);
    SetAPen(&rp, 3);
    SetBPen(&rp, 2);
    SetDrMd(&rp, JAM1);
    Move(&rp, 7, 9);
    rp.TxSpacing = 2;
    rp.TxFlags = 0x40;
    show("topaz 8", &rp);
    SetSoftStyle(&rp, FSF_BOLD | FSF_ITALIC, 0xff);
    show("SetSoftStyle() bold, italic", &rp);
    SetFont(&rp, f8);
    show("SetFont() the same", &rp);
    SetSoftStyle(&rp, FSF_BOLD | FSF_UNDERLINED, 0xff);
    SetFont(&rp, f9);
    show("SetFont() topaz 9", &rp);
    /* a font that is bold by itself */
    bold = *f8;
    bold.tf_Style = FSF_BOLD;
    SetFont(&rp, &bold);
    show("SetFont() a bold one", &rp);
    P_HEX("AskSoftStyle()", AskSoftStyle(&rp));
    P_HEX("SetSoftStyle() plain", SetSoftStyle(&rp, 0, 0xff));
    show("then", &rp);
    P_HEX("SetSoftStyle() italic", SetSoftStyle(&rp, FSF_ITALIC, 0xff));
    show("then", &rp);
    SetSoftStyle(&rp, FSF_ITALIC, 0xff);
    SetRPAttrs(&rp, RPTAG_Font, (ULONG)f8, TAG_END);
    show("RPTAG_Font topaz 8", &rp);
    CloseFont(f9);
    CloseFont(f8);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
