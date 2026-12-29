/*
 * DrawEllipse() with the largest radii comes to an end.  Not a probe: AmigaOS 3.1
 * draws for ever with these (what it does with the others: probe
 * graphics/hugeellipse).
 */
#include <exec/types.h>
#include <graphics/rastport.h>
#include <proto/graphics.h>
#include <stdio.h>

int main(void)
{
    static const WORD radii[][2] = {
        { 32767, 0 }, { 0, 32767 }, { 20, 32767 }, { 32767, 20 }, { 20, -32768 }, { -32768, -32768 }
    };
    static UWORD plane[16];
    struct BitMap bm;
    struct RastPort rp;
    int i;

    InitBitMap(&bm, 1, 16, 16);
    bm.Planes[0] = (PLANEPTR)plane;
    InitRastPort(&rp);
    rp.BitMap = &bm;
    SetAPen(&rp, 1);
    for (i = 0; i < 6; i++) {
        DrawEllipse(&rp, 8, 8, radii[i][0], radii[i][1]);
        printf("PASS: %d,%d ends\n", radii[i][0], radii[i][1]);
    }
    printf("PASS: the end\n");
    return 0;
}
