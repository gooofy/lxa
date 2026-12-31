/*
 * Probe: SetPointer() and ClearPointer().  What the window says, where the sprite
 * is (an offset of -1 is exact in x, one of 0 is a lores pixel further right), which
 * heights it can have (the lowest 8 bits), and that the display hardware reads the
 * program's own memory: what is changed there shows at once.
 */
#include "pointer.h"

static struct Window *w;

static void set(const char *label, UWORD *image, WORD height, WORD width, WORD x, WORD y)
{
    SetPointer(w, image, height, width, x, y);
    p_sprite(label, 0);
    p_window(label, w);
}

int main(void)
{
    static const struct { const char *name; ULONG id; WORD x, y; } modes[] = {
        { "lores", LORES_KEY, 100, 100 }, { "hires", HIRES_KEY, 200, 100 }, { "superhires", SUPER_KEY, 400, 100 },
        { "hires laced", HIRESLACE_KEY, 200, 200 }, { "lores laced", LORESLACE_KEY, 100, 201 } };
    static const WORD widths[] = { 16, 8, 1, 0, 17, 32 };
    static const WORD heights[] = { 1, 0, 15, 17, 200, 255, 256, 257, 300, 1000, -1, -2 };
    struct Screen *scr;
    UWORD *image;
    WORD i;

    if (!pointer_begin())
        return 20;
    for (i = 0; i < 5; i++)
    {
        P_SECTION(modes[i].name);
        if (!(scr = pointer_screen(modes[i].id, 2)))
            continue;
        w = pointer_window(scr, 0, TRUE);
        mouse_to(scr, modes[i].x, modes[i].y);
        p_sprite("default", 0);
        p_window("default", w);
        set("0,0", g_a, 16, 16, 0, 0);
        set("-1,0", g_a, 16, 16, -1, 0);
        set("-5,-3", g_a, 16, 16, -5, -3);
        set("3,2", g_a, 16, 16, 3, 2);
        set("200,0", g_a, 16, 16, 200, 0);
        mouse_to(scr, modes[i].x + 21, modes[i].y + 10);
        p_sprite("moved", 0);
        ClearPointer(w);
        p_sprite("cleared", 0);
        CloseWindow(w);
        CloseScreen(scr);
    }

    scr = pointer_screen(HIRES_KEY, 2);
    w = pointer_window(scr, 0, TRUE);
    mouse_to(scr, 300, 40);
    P_SECTION("sizes");
    for (i = 0; i < (WORD)(sizeof(widths) / sizeof(*widths)); i++)
    {
        P_LONG("width", widths[i]);
        set(" ", g_a, 4, widths[i], -1, 0);
    }
    if (!(image = AllocMem(4 * 260, MEMF_CHIP | MEMF_CLEAR)))
        return 20;
    for (i = 0; i < (WORD)(sizeof(heights) / sizeof(*heights)); i++)
    {
        P_LONG("height", heights[i]);
        SetPointer(w, image, heights[i], 16, -1, 0);
        p_sprite(" ", 0);
        P_LONG("  PtrHeight", w->PtrHeight);
    }
    ClearPointer(w);
    FreeMem(image, 4 * 260);

    P_SECTION("the image");
    SetPointer(w, g_a, 16, 16, -1, 0);
    p_shown("set");
    P_BOOL("the sprite's data is the program's", sprite()->posctldata == g_a);
    fill(g_a, 0xeeee);
    p_shown("changed");
    fill(g_a, 0xaaaa);
    p_shown("changed back");
    if ((image = AllocMem(sizeof(g_c), MEMF_FAST)))
    {
        memcpy(image, g_c, sizeof(g_c));
        SetPointer(w, image, 16, 16, -1, 0);
        P_BOOL("the same in fast memory", sprite()->posctldata == image);
        p_shown("in fast memory");
    }
    SetPointer(w, NULL, 16, 16, -1, 0);
    p_shown("NULL");
    p_window("NULL", w);
    if (image)
        FreeMem(image, sizeof(g_c));
    CloseWindow(w);
    CloseScreen(scr);
    pointer_end();
    return 0;
}
