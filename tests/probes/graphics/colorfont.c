/*
 * Probe (Phase 294): how Text() draws a color font: the color that the pen
 * replaces, the draw modes, what lies between the letters, Mask, planes that
 * the font does not have.  The font is made here: one letter of four columns,
 * two pixels each of the colors 0 to 3, in two rows that are alike.
 */
#include <exec/memory.h>
#include <graphics/gfxmacros.h>
#include <graphics/text.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include "probe.h"

struct Library *GfxBase;

static UWORD planes[2][2] = { { 0x3300, 0x3300 }, { 0x0f00, 0x0f00 } };
static ULONG loc[2] = { 8, 8 };
static struct ColorTextFont font;

static const char *mode_names[] = { "JAM1", "JAM2", "COMPLEMENT", "COMPLEMENT|JAM2",
                                    "INVERSVID", "INVERSVID|JAM2", "INVERSVID|COMPLEMENT", "all" };

static UBYTE pen = 5;

static void draw(struct RastPort *rp, const char *what, UBYTE mask)
{
    int mode, x, back;

    probe_s("-- "); probe_s(what); probe_ch('\n');
    for (mode = 0; mode < 8; mode++)
    {
        probe_s(mode_names[mode]);
        for (back = 0; back < 2; back++)
        {
            rp->Mask = 0xff;
            SetDrMd(rp, JAM1);
            SetAPen(rp, back ? 6 : 0);
            RectFill(rp, 0, 0, 31, 7);
            SetAPen(rp, pen);
            SetBPen(rp, 4);
            SetDrMd(rp, mode);
            rp->Mask = mask;
            Move(rp, 2, 3);
            Text(rp, (STRPTR)"AA", 2);
            probe_ch(' ');
            for (x = 0; x < 28; x++)
                probe_dec(ReadPixel(rp, x, 3));
        }
        probe_ch('\n');
    }
}

int main(void)
{
    struct RastPort rp;
    struct BitMap *bm;
    struct TextFont *tf = &font.ctf_TF;

    if (!(GfxBase = OpenLibrary((STRPTR)"graphics.library", 39)))
        return 20;
    if (!(bm = AllocBitMap(32, 8, 3, BMF_CLEAR, NULL)))
        return 20;
    InitRastPort(&rp);
    rp.BitMap = bm;
    tf->tf_Message.mn_Node.ln_Type = NT_FONT;
    tf->tf_Message.mn_Node.ln_Name = (char *)"probecolor.font";
    tf->tf_YSize = 2;
    tf->tf_Style = FSF_COLORFONT;
    tf->tf_Flags = FPF_DESIGNED;
    tf->tf_XSize = 10;                  /* two pixels to the next letter */
    tf->tf_Baseline = 1;
    tf->tf_BoldSmear = 1;
    tf->tf_LoChar = 'A';
    tf->tf_HiChar = 'A';
    tf->tf_CharData = planes[0];
    tf->tf_Modulo = 2;
    tf->tf_CharLoc = loc;
    font.ctf_Flags = CT_COLORFONT;
    font.ctf_Depth = 2;
    font.ctf_High = 3;
    font.ctf_PlanePick = 3;
    font.ctf_CharData[0] = planes[0];
    font.ctf_CharData[1] = planes[1];
    AddFont(tf);
    SetFont(&rp, tf);

    font.ctf_FgColor = 1;
    draw(&rp, "the pen instead of color 1", 0xff);
    draw(&rp, "only into plane 0", 0x01);
    draw(&rp, "into planes 1 and 2", 0x06);
    font.ctf_FgColor = 3;
    draw(&rp, "the pen instead of color 3", 0xff);
    font.ctf_FgColor = 0;
    draw(&rp, "the pen instead of color 0", 0xff);
    font.ctf_FgColor = 0xff;
    draw(&rp, "no color for the pen", 0xff);
    font.ctf_FgColor = 1;
    font.ctf_PlanePick = 5;
    font.ctf_PlaneOnOff = 0;
    draw(&rp, "PlanePick 5", 0xff);
    font.ctf_PlanePick = 3;
    font.ctf_PlaneOnOff = 4;
    draw(&rp, "PlanePick 3, PlaneOnOff 4", 0xff);
    font.ctf_PlaneOnOff = 0;
    pen = 0;
    draw(&rp, "pen 0", 0xff);
    pen = 7;
    draw(&rp, "pen 7", 0xff);
    pen = 5;
    rp.TxSpacing = -5;
    draw(&rp, "letters that overlap", 0xff);
    rp.TxSpacing = 0;
    SetSoftStyle(&rp, FSF_BOLD, FSF_BOLD);
    draw(&rp, "bold", 0xff);

    RemFont(tf);
    WaitBlit();
    FreeBitMap(bm);
    CloseLibrary(GfxBase);
    return 0;
}
