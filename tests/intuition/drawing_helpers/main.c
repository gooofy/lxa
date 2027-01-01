#include <exec/types.h>
#include <exec/memory.h>

#include <graphics/gfx.h>
#include <graphics/rastport.h>

#include <intuition/intuition.h>
#include <intuition/imageclass.h>
#include <intuition/screens.h>

#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>

#include <inline/dos.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include <inline/intuition.h>

extern struct DosLibrary *DOSBase;
extern struct ExecBase *SysBase;
extern struct GfxBase *GfxBase;
extern struct IntuitionBase *IntuitionBase;

static void print(const char *s)
{
    BPTR out = Output();
    LONG len = 0;
    const char *p = s;

    while (*p++)
        len++;

    Write(out, (CONST APTR)s, len);
}

static void print_pens(struct RastPort *rp, const WORD *xy, int n)
{
    char buf[8];
    int i;
    print("  pens");
    for (i = 0; i < n; i++) {
        LONG v = ReadPixel(rp, xy[2 * i], xy[2 * i + 1]);
        buf[0] = ' ';
        buf[1] = v < 0 ? '-' : '0' + (v % 10);
        buf[2] = 0;
        print(buf);
    }
    print("\n");
}

static const WORD probe3[] = { 60, 20, 61, 21, 67, 20, 72, 22, 75, 25, 76, 26 };
static const WORD probe4[] = { 90, 20, 91, 21, 93, 23, 94, 24 };

static UWORD image_data[] = {
    0xFF00,
    0x8100,
    0x8100,
    0x8100,
    0x8100,
    0x8100,
    0x8100,
    0xFF00
};

static UWORD selected_image_data[] = {
    0xF000,
    0x9000,
    0x9000,
    0xF000
};

static BOOL is_pen(struct RastPort *rp, WORD x, WORD y, UWORD pen)
{
    return ReadPixel(rp, x, y) == pen;
}

/* A step: a light line down and to the right, and below and right of it a dark one back up.
 * The first of the list is drawn first, so the second has the two corners where they meet. */
static int test_borders(struct RastPort *rp, const UWORD *pens)
{
    static WORD down[] = { 0, 0, 0, 9, 30, 9 };
    static WORD up[] = { 0, 0, 26, 0, 26, -7 };
    struct Border dark = { .LeftEdge = 4, .TopEdge = 9, .FrontPen = pens[SHADOWPEN], .DrawMode = JAM1, .Count = 3, .XY = up };
    struct Border light = { .FrontPen = pens[SHINEPEN], .DrawMode = JAM1, .Count = 3, .XY = down, .NextBorder = &dark };
    BOOL first, second, rest;

    print("Test 1: DrawBorder()...\n");
    DrawBorder(rp, &light, 12, 6);
    first = is_pen(rp, 12, 6, pens[SHINEPEN]) && is_pen(rp, 12, 15, pens[SHINEPEN]) && is_pen(rp, 15, 15, pens[SHINEPEN]);
    second = is_pen(rp, 16, 15, pens[SHADOWPEN]) && is_pen(rp, 42, 15, pens[SHADOWPEN]) && is_pen(rp, 42, 8, pens[SHADOWPEN]);
    rest = is_pen(rp, 13, 6, 0) && is_pen(rp, 42, 7, 0) && is_pen(rp, 30, 10, 0) && is_pen(rp, 12, 16, 0);
    print(first ? "  OK: the first border, in the light pen\n" : "  FAIL: the first border is missing or elsewhere\n");
    print(second ? "  OK: the second one, 4 right and 9 down, over the first\n" : "  FAIL: the second border is missing or elsewhere\n");
    print(rest ? "  OK: nothing beside them\n\n" : "  FAIL: something beside them\n\n");
    return !first + !second + !rest;
}

/* A text in the font of the DrawInfo: as wide as IntuiTextLength() says, on its own ground */
static int test_text(struct RastPort *rp, struct DrawInfo *info)
{
    struct RastPort with_font;
    struct TextAttr font;
    struct IntuiText word = { .FrontPen = info->dri_Pens[TEXTPEN], .BackPen = 3, .DrawMode = JAM2,
                              .ITextFont = &font, .IText = (UBYTE *)"Harbor" };
    LONG width, x, y, ink = 0, other = 0;
    BOOL wide, drawn;

    print("Test 2: PrintIText() / IntuiTextLength()...\n");
    InitRastPort(&with_font);
    SetFont(&with_font, info->dri_Font);
    AskFont(&with_font, &font);
    width = IntuiTextLength(&word);
    wide = width == 6 * 8;
    print(wide ? "  OK: six letters of topaz 8 are 48 wide\n" : "  FAIL: IntuiTextLength() is wrong\n");

    PrintIText(rp, &word, 10, 30);
    for (y = 30; y < 38; y++)
        for (x = 10; x < 10 + width; x++)
        {
            LONG pen = ReadPixel(rp, x, y);

            if (pen == word.FrontPen)
                ink++;
            else if (pen != word.BackPen)
                other++;
        }
    drawn = ink > 0 && other == 0 && is_pen(rp, 9, 30, 0) && is_pen(rp, 10 + width, 30, 0) &&
            is_pen(rp, 10, 29, 0) && is_pen(rp, 10, 38, 0);
    print(drawn ? "  OK: PrintIText() fills just that, in its two pens\n\n" : "  FAIL: PrintIText() draws something else\n\n");
    return !wide + !drawn;
}

int main(void)
{
    struct NewScreen ns;
    struct NewWindow nw;
    struct Screen *screen;
    struct Window *window;
    struct DrawInfo *draw_info;
    struct Image image;
    struct Image chain_fill;
    struct Image selected_image;
    int errors = 0;
    UWORD *chip_image;
    UWORD *chip_selected;

    print("Testing Intuition drawing helpers...\n\n");

    /* image data is read by the blitter: it must be in chip memory */
    chip_image = (UWORD *)AllocMem(sizeof(image_data), MEMF_CHIP);
    chip_selected = (UWORD *)AllocMem(sizeof(selected_image_data), MEMF_CHIP);
    if (!chip_image || !chip_selected) {
        print("FAIL: Could not allocate chip memory\n");
        return 20;
    }
    CopyMem(image_data, chip_image, sizeof(image_data));
    CopyMem(selected_image_data, chip_selected, sizeof(selected_image_data));

    ns.LeftEdge = 0;
    ns.TopEdge = 0;
    ns.Width = 320;
    ns.Height = 200;
    ns.Depth = 2;
    ns.DetailPen = 0;
    ns.BlockPen = 1;
    ns.ViewModes = 0;
    ns.Type = CUSTOMSCREEN;
    ns.Font = NULL;
    ns.DefaultTitle = (UBYTE *)"Drawing Helpers";
    ns.Gadgets = NULL;
    ns.CustomBitMap = NULL;

    screen = OpenScreen(&ns);
    if (!screen) {
        print("FAIL: Could not open screen\n");
        return 20;
    }

    nw.LeftEdge = 12;
    nw.TopEdge = 14;
    nw.Width = 180;
    nw.Height = 90;
    nw.DetailPen = 0;
    nw.BlockPen = 1;
    nw.IDCMPFlags = 0;
    nw.Flags = WFLG_BORDERLESS | WFLG_ACTIVATE;
    nw.FirstGadget = NULL;
    nw.CheckMark = NULL;
    nw.Title = NULL;
    nw.Screen = screen;
    nw.BitMap = NULL;
    nw.MinWidth = 0;
    nw.MinHeight = 0;
    nw.MaxWidth = 0;
    nw.MaxHeight = 0;
    nw.Type = CUSTOMSCREEN;

    window = OpenWindow(&nw);
    if (!window) {
        print("FAIL: Could not open window\n");
        CloseScreen(screen);
        return 20;
    }

    draw_info = GetScreenDrawInfo(screen);
    if (!draw_info) {
        print("FAIL: GetScreenDrawInfo() returned NULL\n");
        CloseWindow(window);
        CloseScreen(screen);
        return 20;
    }

    errors += test_borders(window->RPort, draw_info->dri_Pens);
    errors += test_text(window->RPort, draw_info);

    print("Test 3: DrawImage() chain rendering...\n");
    image.LeftEdge = 0;
    image.TopEdge = 0;
    image.Width = 8;
    image.Height = 8;
    image.Depth = 1;
    image.ImageData = chip_image;
    image.PlanePick = 1;
    image.PlaneOnOff = 0;
    image.NextImage = &chain_fill;

    chain_fill.LeftEdge = 12;
    chain_fill.TopEdge = 2;
    chain_fill.Width = 4;
    chain_fill.Height = 4;
    chain_fill.Depth = 1;
    chain_fill.ImageData = NULL;
    chain_fill.PlanePick = 0;
    chain_fill.PlaneOnOff = 2;
    chain_fill.NextImage = NULL;

    DrawImage(window->RPort, &image, 60, 20);
    print_pens(window->RPort, probe3, 6);
    if (ReadPixel(window->RPort, 60, 20) == 1 &&
        ReadPixel(window->RPort, 72, 22) == 2) {
        print("  OK: DrawImage renders linked image chains\n\n");
    } else {
        print("  FAIL: DrawImage did not render the full image chain\n\n");
        errors++;
    }

    print("Test 4: DrawImageState() with a standard image...\n");
    selected_image.LeftEdge = 0;
    selected_image.TopEdge = 0;
    selected_image.Width = 4;
    selected_image.Height = 4;
    selected_image.Depth = 1;
    selected_image.ImageData = chip_selected;
    selected_image.PlanePick = 1;
    selected_image.PlaneOnOff = 0;
    selected_image.NextImage = NULL;

    DrawImageState(window->RPort, &selected_image, 90, 20, IDS_SELECTED, draw_info);
    print_pens(window->RPort, probe4, 4);
    /* AmigaOS 3.1 reference: the state only matters for BOOPSI images; a
     * standard image is drawn as by DrawImage() */
    if (ReadPixel(window->RPort, 90, 20) == 1 &&
        ReadPixel(window->RPort, 91, 21) == 0) {
        print("  OK: DrawImageState draws standard images like DrawImage\n");
    } else {
        print("  FAIL: DrawImageState did not draw the standard image\n");
        errors++;
    }

    print("Test 5: EraseImage()...\n");

    print("READY: before erase\n");
    Delay(50);

    EraseImage(window->RPort, &image, 60, 20);
    print_pens(window->RPort, probe3, 6);
    /* AmigaOS 3.1 reference: the whole NextImage chain is erased */
    if (ReadPixel(window->RPort, 60, 20) == 0 &&
        ReadPixel(window->RPort, 72, 22) == 0) {
        print("  OK: EraseImage clears the image chain\n");
    } else {
        print("  FAIL: EraseImage did not clear the image bounds correctly\n");
        errors++;
    }

    print("READY: after erase\n\n");
    Delay(50);

    FreeScreenDrawInfo(screen, draw_info);
    CloseWindow(window);
    CloseScreen(screen);
    FreeMem(chip_image, sizeof(image_data));
    FreeMem(chip_selected, sizeof(selected_image_data));

    if (errors == 0) {
        print("PASS: drawing_helpers all tests completed\n");
        return 0;
    }

    print("FAIL: drawing_helpers had errors\n");
    return 20;
}
