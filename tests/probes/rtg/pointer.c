/*
 * Probe: the mouse pointer on a screen of the graphics board.  Its sprite is placed
 * as on a hires screen; the board draws one of its own pixels for each of the
 * pointer's, whatever the resolution (seen on the screen, not here).
 *
 * rdd: profile rtg
 */
#include "../intuition/pointer.h"

int main(void)
{
    struct Screen *scr;
    struct Window *w;
    struct BitMap *bm;
    Object *o;
    WORD i;

    if (!pointer_begin())
        return 20;
    scr = pointer_screen(0x50031000, 8);
    P_NULL("screen", scr);
    if (!scr)
        return 0;
    w = pointer_window(scr, 0, TRUE);
    mouse_to(scr, 200, 200);
    p_sprite("default", 0);
    SetPointer(w, g_a, 16, 16, 0, 0);
    p_sprite("0,0", 1);
    SetPointer(w, g_a, 16, 16, -5, -3);
    p_sprite("-5,-3", 1);
    bm = AllocBitMap(32, 16, 2, BMF_CLEAR, NULL);
    for (i = 0; bm && i < 7; i++)
        if ((o = NewObject(NULL, (UBYTE *)"pointerclass", POINTERA_BitMap, (ULONG)bm, POINTERA_XOffset, -4,
                           POINTERA_YOffset, -3, POINTERA_XResolution, i, TAG_END)))
        {
            P_LONG("resolution", i);
            SetWindowPointer(w, WA_Pointer, (ULONG)o, TAG_END);
            p_sprite(" ", 0);
            ClearPointer(w);
            DisposeObject(o);
        }
    FreeBitMap(bm);
    CloseWindow(w);
    CloseScreen(scr);
    pointer_end();
    return 0;
}
