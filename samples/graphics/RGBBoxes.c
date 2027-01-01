/*
 * RGBBoxes: for a second an interlaced view of its own, without Intuition: three boxes of
 * red, green and blue light that mix where they lie over each other.
 *
 * Each light has a bitplane, so the number of a color says which lights are in it.
 * Returns 10 if a color is wrong or the view is not the one in use.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <graphics/gfxbase.h>
#include <graphics/gfxmacros.h>
#include <graphics/rastport.h>
#include <graphics/view.h>

#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>

#include "../check.h"

#define WIDTH  320
#define HEIGHT 400
#define LIGHTS 3
#define COLORS (1 << LIGHTS)

struct GfxBase *GfxBase;

static UWORD light_of(int color)
{
    return (color & 1 ? 0xe00 : 0) | (color & 2 ? 0x0d0 : 0) | (color & 4 ? 0x00f : 0);
}

static void draw(struct BitMap *bitmap)
{
    static const WORD corner[LIGHTS][2] = { { 60, 20 }, { 120, 50 }, { 90, 80 } };
    static const struct { WORD x, y, color; } spots[] =
    {
        { 10, 10, 0 }, { 65, 25, 1 }, { 215, 55, 2 }, { 95, 175, 4 }, { 150, 60, 3 }, { 100, 90, 5 }, { 180, 130, 6 },
        { 140, 100, 7 },
    };
    struct RastPort rp;
    int i;

    InitRastPort(&rp);
    rp.BitMap = bitmap;
    SetAPen(&rp, COLORS - 1);
    for (i = 0; i < LIGHTS; i++)
    {
        SetWrMsk(&rp, 1 << i);
        RectFill(&rp, corner[i][0], corner[i][1], corner[i][0] + 99, corner[i][1] + 99);
    }
    for (i = 0; i < (int)(sizeof(spots) / sizeof(spots[0])); i++)
        check("light", ReadPixel(&rp, spots[i].x, spots[i].y), spots[i].color);
}

static void set_colors(struct ViewPort *port)
{
    UWORD table[COLORS];
    int i, right = 0;

    for (i = 0; i < COLORS; i++)
        table[i] = light_of(i);
    LoadRGB4(port, table, COLORS);
    for (i = 0; i < COLORS; i++)
        right += GetRGB4(port->ColorMap, i) == table[i];
    check("colors set", right, COLORS);
}

static void show(struct View *view)
{
    struct View *before = GfxBase->ActiView;
    BOOL shown, back;

    LoadView(view);
    WaitTOF();
    shown = GfxBase->ActiView == view;
    Delay(50);
    LoadView(before);
    WaitTOF();                  /* the chips have left the copper list */
    back = GfxBase->ActiView == before;
    check_true("the view is in use", shown);    /* said where one can read it */
    check_true("the old one is back", back);
}

static void build(struct BitMap *bitmap, struct ColorMap *colors)
{
    ULONG made, merged;
    struct View view;
    struct ViewPort port;
    struct RasInfo raster = { .BitMap = bitmap };

    InitView(&view);
    InitVPort(&port);
    view.ViewPort = &port;
    view.Modes |= LACE;
    port.Modes |= LACE;
    port.RasInfo = &raster;
    port.DWidth = WIDTH;
    port.DHeight = HEIGHT;
    port.ColorMap = colors;

    draw(bitmap);
    set_colors(&port);
    made = MakeVPort(&view, &port);
    merged = made == MVP_OK ? MrgCop(&view) : MCOP_NO_MEM;
    check("MakeVPort", made, MVP_OK);
    check("MrgCop", merged, MCOP_OK);
    check_true("a copper list for each half of the lines", view.LOFCprList && view.SHFCprList);
    if (merged == MCOP_OK && view.LOFCprList && view.SHFCprList)
        show(&view);
    if (view.LOFCprList)
        FreeCprList(view.LOFCprList);
    if (view.SHFCprList)
        FreeCprList(view.SHFCprList);
    FreeVPortCopLists(&port);
}

int main(void)
{
    struct BitMap *bitmap;
    struct ColorMap *colors;

    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    if (!GfxBase)
        return 20;
    bitmap = AllocBitMap(WIDTH, HEIGHT, LIGHTS, BMF_CLEAR | BMF_DISPLAYABLE, NULL);
    colors = GetColorMap(COLORS);
    if (bitmap && colors)
        build(bitmap, colors);
    else
        g_rc = 20;
    if (colors)
        FreeColorMap(colors);
    if (bitmap)
        FreeBitMap(bitmap);
    CloseLibrary((struct Library *)GfxBase);
    printf("finished\n");
    return g_rc;
}
