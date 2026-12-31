/*
 * Probe: SetWindowPointer(), WA_Pointer, WA_BusyPointer and the pointers of
 * pointerclass.  The window's fields say nothing about them.  The bitmap is read
 * when the pointer is set.  The offsets are exact and count the pointer's own
 * pixels, which are as wide as POINTERA_XResolution and YResolution say.
 */
#include "pointer.h"

static struct Window *w;
static struct RastPort g_rp;

static struct BitMap *bitmap(WORD depth, UBYTE pen)
{
    struct BitMap *bm = AllocBitMap(64, 20, depth, BMF_CLEAR, NULL);

    InitRastPort(&g_rp);
    g_rp.BitMap = bm;
    SetAPen(&g_rp, pen);
    RectFill(&g_rp, 0, 0, 63, 19);
    return bm;
}

static WORD g_x = -4;

static Object *object(struct BitMap *bm, WORD words, ULONG xres, ULONG yres)
{
    return NewObject(NULL, (UBYTE *)"pointerclass", POINTERA_BitMap, (ULONG)bm, POINTERA_XOffset, g_x,
                     POINTERA_YOffset, -3, POINTERA_WordWidth, words, POINTERA_XResolution, xres,
                     POINTERA_YResolution, yres, TAG_END);
}

static void resolutions(const char *name, ULONG mode, WORD x, WORD y, struct BitMap *bm)
{
    static const UBYTE res[][2] = { {0,0}, {1,0}, {2,0}, {3,0}, {4,0}, {5,0}, {6,0}, {7,0},
                                    {2,2}, {2,3}, {3,3}, {1,3}, {2,4}, {2,5}, {3,5}, {6,3}, {6,5} };
    struct Screen *scr = pointer_screen(mode, 2);
    Object *o;
    WORD i;

    P_SECTION(name);
    if (!scr)
        return;
    w = pointer_window(scr, 0, TRUE);
    mouse_to(scr, x, y);
    for (i = 0; i < (WORD)(sizeof(res) / sizeof(*res)); i++)
        if ((o = object(bm, 1, res[i][0], res[i][1])))
        {
            probe_dec(res[i][0]);
            probe_ch(',');
            probe_dec(res[i][1]);
            SetWindowPointer(w, WA_Pointer, (ULONG)o, TAG_END);
            p_sprite("", 0);
            ClearPointer(w);
            DisposeObject(o);
        }
    CloseWindow(w);
    CloseScreen(scr);
}

/* offsets that are no whole number of the screen's pixels */
static void parts(const char *name, ULONG mode, WORD x, struct BitMap *bm)
{
    static const WORD offsets[] = { -7, -6, -5, -3, -2, -1, 0, 1, 2, 3, 5, 6, 7 };
    static const ULONG res[] = { POINTERXRESN_35NS, POINTERXRESN_70NS };
    struct Screen *scr = pointer_screen(mode, 2);
    Object *o;
    WORD i, k;

    P_SECTION(name);
    if (!scr)
        return;
    w = pointer_window(scr, 0, TRUE);
    mouse_to(scr, x, 100);
    for (k = 0; k < 2; k++)
        for (i = 0; i < (WORD)(sizeof(offsets) / sizeof(*offsets)); i++)
        {
            g_x = offsets[i];
            if ((o = object(bm, 1, res[k], 0)))
            {
                probe_s(k ? "70 ns, " : "35 ns, ");
                probe_dec(g_x);
                SetWindowPointer(w, WA_Pointer, (ULONG)o, TAG_END);
                p_sprite("", 0);
                ClearPointer(w);
                DisposeObject(o);
            }
        }
    g_x = -4;
    CloseWindow(w);
    CloseScreen(scr);
}

int main(void)
{
    static const WORD words[] = { 0, 1, 2, 3, 4, 5 };
    struct Screen *scr;
    struct Window *b;
    struct BitMap *bm, *one, *three;
    Object *o, *o2;
    WORD i;

    if (!pointer_begin())
        return 20;
    bm = bitmap(2, 1);
    resolutions("lores", LORES_KEY, 100, 100, bm);
    resolutions("hires", HIRES_KEY, 200, 100, bm);
    resolutions("superhires", SUPER_KEY, 400, 100, bm);
    resolutions("lores laced", LORESLACE_KEY, 100, 100, bm);
    resolutions("hires laced", HIRESLACE_KEY, 200, 100, bm);

    parts("lores, other offsets", LORES_KEY, 100, bm);
    parts("hires, other offsets", HIRES_KEY, 200, bm);

    scr = pointer_screen(HIRES_KEY, 2);
    w = pointer_window(scr, 0, TRUE);
    mouse_to(scr, 300, 40);
    P_SECTION("width");
    for (i = 0; i < (WORD)(sizeof(words) / sizeof(*words)); i++)
        if ((o = object(bm, words[i], 0, 0)))
        {
            P_LONG("words", words[i]);
            SetWindowPointer(w, WA_Pointer, (ULONG)o, TAG_END);
            p_sprite(" ", 1);
            ClearPointer(w);
            DisposeObject(o);
        }

    P_SECTION("bitmap");
    o = object(bm, 1, 0, 0);
    SetWindowPointer(w, WA_Pointer, (ULONG)o, TAG_END);
    p_sprite("set", 1);
    SetAPen(&g_rp, 2);
    RectFill(&g_rp, 0, 0, 63, 19);
    p_sprite("changed", 1);
    SetWindowPointer(w, WA_Pointer, (ULONG)o, TAG_END);
    p_sprite("set again", 1);
    one = bitmap(1, 1);
    three = bitmap(3, 7);
    if ((o2 = object(one, 1, 0, 0)))
    {
        SetWindowPointer(w, WA_Pointer, (ULONG)o2, TAG_END);
        p_sprite("one plane", 1);
        ClearPointer(w);
        DisposeObject(o2);
    }
    if ((o2 = object(three, 1, 0, 0)))
    {
        SetWindowPointer(w, WA_Pointer, (ULONG)o2, TAG_END);
        p_sprite("three planes", 1);
        ClearPointer(w);
        DisposeObject(o2);
    }
    if ((o2 = NewObject(NULL, (UBYTE *)"pointerclass", TAG_END)))
    {
        SetWindowPointer(w, WA_Pointer, (ULONG)o2, TAG_END);
        P_LONG("none, height", sprite()->height);
        ClearPointer(w);
        DisposeObject(o2);
    }

    P_SECTION("the window");
    SetPointer(w, g_a, 16, 16, -5, -3);
    SetWindowPointer(w, WA_BusyPointer, TRUE, TAG_END);
    p_shown("busy");
    p_window("busy", w);
    SetWindowPointer(w, WA_Pointer, (ULONG)o, TAG_END);
    P_LONG("object, height", sprite()->height);
    p_window("object", w);
    SetWindowPointer(w, WA_Pointer, (ULONG)o, WA_BusyPointer, TRUE, TAG_END);
    P_LONG("both, height", sprite()->height);
    SetWindowPointer(w, WA_BusyPointer, FALSE, WA_Pointer, (ULONG)o, TAG_END);
    P_LONG("not busy and object, height", sprite()->height);
    SetWindowPointer(w, WA_Pointer, (ULONG)NULL, TAG_END);
    p_shown("NULL");
    p_window("NULL", w);
    SetPointer(w, g_a, 16, 16, -5, -3);
    SetWindowPointer(w, WA_Title, (ULONG)NULL, TAG_END);
    p_shown("another tag");
    p_window("another tag", w);
    SetPointer(w, g_a, 16, 16, -5, -3);
    SetWindowPointerA(w, NULL);
    p_shown("no list");

    P_SECTION("OpenWindowTags");
    b = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Width, 100, WA_Height, 50, WA_Activate, TRUE,
                       WA_BusyPointer, TRUE, TAG_END);
    Delay(5);
    P_STR("busy", !strcmp(shown(), "default") ? "default" : "another");
    P_LONG("height", sprite()->height);
    p_window("busy", b);
    CloseWindow(b);
    b = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Width, 100, WA_Height, 50, WA_Activate, TRUE,
                       WA_Pointer, (ULONG)o, TAG_END);
    Delay(5);
    p_sprite("object", 1);
    p_window("object", b);
    CloseWindow(b);
    Delay(5);
    p_shown("closed");
    CloseWindow(w);
    CloseScreen(scr);
    DisposeObject(o);
    FreeBitMap(bm);
    FreeBitMap(one);
    FreeBitMap(three);
    pointer_end();
    return 0;
}
