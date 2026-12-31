/*
 * Probe: the default pointer and its colors in the preferences.  SetPrefs() changes
 * what GetPrefs() says, the colors of the Workbench screen and those of new screens,
 * not the pointer.  A file ENV:Sys/pointer.prefs does: C:IPrefs hands it to Intuition.
 * Then SetPrefs() changes the colors no more.  All programs after this one would have
 * these preferences, hence, for a machine of its own:
 * rdd: before the agent
 */
#include <dos/dostags.h>
#include "pointer.h"

static void colors(const char *label, struct Screen *scr)
{
    static const WORD pens[] = { 0, 1, 2, 3, 17, 18, 19 };
    WORD i;

    probe_s(label);
    probe_s(" =");
    for (i = 0; i < 7; i++)
    {
        probe_ch(' ');
        probe_hex(GetRGB4(scr->ViewPort.ColorMap, pens[i]), 3);
    }
    probe_ch('\n');
}

static UBYTE *g_put;
static void put(ULONG value, WORD bytes)
{
    while (bytes--)
        *g_put++ = value >> (8 * bytes);
}

/* 32 x 20 pixels, as the editor of AmigaOS 3.1 writes it: `a` in the first plane */
static void put_pointer(WORD which, WORD xres, WORD x, WORD y, UWORD a)
{
    WORD i;

    put(0x504e5452, 4);         /* PNTR */
    put(32 + 9 + 160 + 1, 4);
    for (i = 0; i < 4; i++)
        put(0, 4);
    put(which, 2);
    put(xres, 2);
    put(32, 2);
    put(20, 2);
    put(2, 2);
    put(0, 2);
    put(x, 2);
    put(y, 2);
    put(0x112233, 3);
    put(0x445566, 3);
    put(0x778899, 3);
    for (i = 0; i < 40; i++)
        put(a, 2);
    for (i = 0; i < 40; i++)
        put(0x1234, 2);
    put(0, 1);
}

static void write_prefs(void)
{
    static UBYTE file[600];
    BPTR f;

    g_put = file;
    put(0x464f524d, 4);         /* FORM PREF PRHD */
    put(4 + 14 + 2 * 210, 4);
    put(0x50524546, 4);
    put(0x50524844, 4);
    put(6, 4);
    put(0, 4);
    put(0, 2);
    put_pointer(0, POINTERXRESN_HIRES, -3, -2, 0xaaaa);
    put_pointer(1, POINTERXRESN_LORES, -5, 0, 0xbbbb);
    if ((f = Open((STRPTR)"ENV:Sys/pointer.prefs", MODE_NEWFILE)))
    {
        P_BOOL("written", Write(f, file, g_put - file) == g_put - file);
        Close(f);
    }
    /* on AmigaOS IPrefs runs already and watches the file: a second one says so and fails */
    f = Open((STRPTR)"NIL:", MODE_NEWFILE);
    SystemTags((STRPTR)"C:IPrefs", SYS_Output, f, NP_StackSize, 16384, TAG_END);
    Close(f);
    Delay(100);
}

int main(void)
{
    struct Preferences p, q;
    struct Screen *scr, *wb, *s2;
    struct Window *w;
    BPTR lock;
    WORD i;

    if (!pointer_begin())
        return 20;
    scr = pointer_screen(HIRES_KEY, 2);
    w = pointer_window(scr, 0, TRUE);
    wb = LockPubScreen((UBYTE *)"Workbench");
    if (!w || !wb)
        return 20;
    mouse_to(scr, 300, 40);

    P_SECTION("SetPrefs");
    p = g_prefs;
    for (i = 2; i < 34; i++)
        p.PointerMatrix[i] = 0xcccc;
    p.XOffset = -4;
    p.YOffset = -5;
    p.color0 = 0x0abc;
    p.color1 = 0x0123;
    p.color2 = 0x0def;
    p.color3 = 0x0456;
    p.color17 = 0x0789;
    p.color18 = 0x0fed;
    p.color19 = 0x0cba;
    colors("Workbench before", wb);
    SetPrefs(&p, sizeof(p), TRUE);
    Delay(5);
    p_shown("the pointer");
    p_sprite("the pointer", 0);
    GetPrefs(&q, sizeof(q));
    P_HEX("GetPrefs, matrix", q.PointerMatrix[2]);
    P_LONG("offset", q.XOffset);
    P_HEX("color 17", q.color17);
    colors("Workbench", wb);
    colors("a screen that is open", scr);
    s2 = pointer_screen(HIRES_KEY, 2);
    colors("a new one", s2);
    CloseScreen(s2);
    ActivateWindow(w);
    Delay(5);
    ClearPointer(w);
    p_shown("cleared");
    SetPrefs(&g_prefs, sizeof(g_prefs), FALSE);
    colors("Workbench as before", wb);

    P_SECTION("pointer.prefs");
    if ((lock = CreateDir((STRPTR)"ENV:Sys")))
        UnLock(lock);
    write_prefs();
    p_sprite("default", 1);
    colors("Workbench", wb);
    colors("a screen that is open", scr);
    s2 = pointer_screen(HIRES_KEY, 2);
    colors("a new one", s2);
    CloseScreen(s2);
    ActivateWindow(w);
    Delay(5);
    SetWindowPointer(w, WA_BusyPointer, TRUE, TAG_END);
    p_sprite("busy", 1);
    GetPrefs(&q, sizeof(q));
    P_BOOL("GetPrefs, the matrix is as before", !memcmp(q.PointerMatrix, g_prefs.PointerMatrix, sizeof(q.PointerMatrix)));
    P_LONG("offset", q.XOffset);
    P_HEX("color 17", q.color17);
    SetPrefs(&p, sizeof(p), FALSE);
    colors("SetPrefs then, Workbench", wb);
    ClearPointer(w);
    p_sprite("the pointer", 0);

    UnlockPubScreen(NULL, wb);
    CloseWindow(w);
    CloseScreen(scr);
    DeleteFile((STRPTR)"ENV:Sys/pointer.prefs");
    pointer_end();
    return 0;
}
