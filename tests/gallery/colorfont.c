/*
 * GalleryColorFont - text in a color font (Phase 294).
 *
 * The font is made here: A, B and C, 14x12, in two planes: color 1 is the
 * outline, 2 the upper and 3 the lower half inside.  Color 1 is also
 * ctf_FgColor, which Text() draws in the pen of the RastPort.
 */

#include "gallery.h"

#define WIDTH  14
#define HEIGHT 12
#define GLYPHS 4                        /* one for the characters it does not have */
#define MODULO 8

static const UWORD rows[GLYPHS][HEIGHT] = {     /* bit 13 is the left edge */
    { 0x07f8, 0x0ffc, 0x1ffe, 0x1e1e, 0x1e1e, 0x1ffe, 0x1ffe, 0x1ffe, 0x1e1e, 0x1e1e, 0x1e1e, 0x1e1e },
    { 0x1ff8, 0x1ffc, 0x1ffe, 0x1e1e, 0x1e3e, 0x1ffc, 0x1ffc, 0x1e3e, 0x1e1e, 0x1ffe, 0x1ffc, 0x1ff8 },
    { 0x07f8, 0x0ffc, 0x1ffe, 0x1e1e, 0x1e00, 0x1e00, 0x1e00, 0x1e00, 0x1e1e, 0x1ffe, 0x0ffc, 0x07f8 },
    { 0x1ffe, 0x1ffe, 0x1ffe, 0x1ffe, 0x1ffe, 0x1ffe, 0x1ffe, 0x1ffe, 0x1ffe, 0x1ffe, 0x1ffe, 0x1ffe },
};

static UWORD colors[4] = { 0xaaa, 0x000, 0xe60, 0x06c };
static struct ColorFontColors font_colors = { 0, 4, colors };
static struct ColorTextFont font;
static ULONG where[GLYPHS];

static BOOL solid(int g, int x, int y)
{
    return x >= 0 && x < WIDTH && y >= 0 && y < HEIGHT && (rows[g][y] >> (WIDTH - 1 - x) & 1);
}

static void make_font(UBYTE *planes)
{
    struct TextFont *tf = &font.ctf_TF;
    int g, x, y;

    for (g = 0; g < GLYPHS; g++)
    {
        where[g] = (ULONG)(g * WIDTH) << 16 | WIDTH;
        for (y = 0; y < HEIGHT; y++)
            for (x = 0; x < WIDTH; x++)
            {
                int bit = g * WIDTH + x, color = 0, p;

                if (solid(g, x, y))
                    color = !solid(g, x - 1, y) || !solid(g, x + 1, y) || !solid(g, x, y - 1) || !solid(g, x, y + 1)
                                ? 1 : y < HEIGHT / 2 ? 2 : 3;
                for (p = 0; p < 2; p++)
                    if (color >> p & 1)
                        planes[(p * HEIGHT + y) * MODULO + bit / 8] |= 0x80 >> (bit & 7);
            }
    }
    tf->tf_Message.mn_Node.ln_Type = NT_FONT;
    tf->tf_Message.mn_Node.ln_Name = (char *)"gallerycolor.font";
    tf->tf_YSize = HEIGHT;
    tf->tf_Style = FSF_COLORFONT;
    tf->tf_Flags = FPF_DESIGNED;
    tf->tf_XSize = WIDTH;
    tf->tf_Baseline = HEIGHT - 2;
    tf->tf_BoldSmear = 1;
    tf->tf_LoChar = 'A';
    tf->tf_HiChar = 'C';
    tf->tf_CharData = planes;
    tf->tf_Modulo = MODULO;
    tf->tf_CharLoc = where;
    font.ctf_Flags = CT_COLORFONT;
    font.ctf_Depth = 2;
    font.ctf_FgColor = 1;
    font.ctf_Low = 0;
    font.ctf_High = 3;
    font.ctf_PlanePick = 3;
    font.ctf_PlaneOnOff = 0;
    font.ctf_ColorFontColors = &font_colors;
    font.ctf_CharData[0] = planes;
    font.ctf_CharData[1] = planes + MODULO * HEIGHT;
    AddFont(tf);
}

static void line(struct Window *win, WORD x, WORD y, UBYTE pen, UBYTE back, UBYTE mode, const char *text)
{
    struct RastPort *rp = win->RPort;

    SetAPen(rp, pen);
    SetBPen(rp, back);
    SetDrMd(rp, mode);
    Move(rp, x, y + rp->TxBaseline);
    Text(rp, (STRPTR)text, strlen(text));
}

int main(void)
{
    UBYTE *planes;
    struct Window *win;
    struct TextFont *normal;

    if (!gallery_open_libs())
        return 20;
    if (!(planes = AllocMem(2 * MODULO * HEIGHT, MEMF_CHIP | MEMF_CLEAR)))
        return 20;
    make_font(planes);
    win = OpenWindowTags(NULL,
        WA_Left, 30, WA_Top, 20, WA_Width, 220, WA_Height, 130,
        WA_Title, (ULONG)"Color Font",
        WA_DragBar, TRUE, WA_CloseGadget, TRUE, WA_DepthGadget, TRUE, WA_Activate, TRUE,
        WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW,
        TAG_END);
    if (!win)
        return 10;
    normal = win->RPort->Font;
    SetFont(win->RPort, &font.ctf_TF);
    line(win, 12, 16, 1, 0, JAM1, "ABCABC?");
    line(win, 12, 32, 2, 0, JAM1, "ABC");       /* the outline in pen 2 */
    line(win, 72, 32, 1, 3, JAM2, "ABC");
    line(win, 13, 48, 1, 0, JAM1, "ABC");       /* begins at an odd place */
    win->RPort->TxSpacing = 3;
    line(win, 72, 48, 1, 0, JAM1, "ABC");
    win->RPort->TxSpacing = 0;
    line(win, 12, 64, 1, 0, JAM1, "ABCABCABCABCABCABC");       /* longer than the window */
    line(win, 12, 80, 1, 0, JAM1, "A");
    SetFont(win->RPort, normal);
    line(win, 30, 82, 1, 0, JAM1, "and topaz beside it");
    line(win, 12, 98, 1, 0, JAM1, "ABC in topaz");
    gallery_add_window(win);

    gallery_wait();

    gallery_close_windows();
    RemFont(&font.ctf_TF);
    FreeMem(planes, 2 * MODULO * HEIGHT);
    gallery_close_libs();
    return 0;
}
