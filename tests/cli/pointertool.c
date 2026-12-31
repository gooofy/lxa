/*
 * What tests/cli/test_pointer.py and tests/drivers/pointer_gtest.cpp talk to: mouse
 * pointers of a window, by commands from the standard input, one per line, or by the
 * arguments, one after the other with half a second before each and at the end.  The answer is the
 * command itself.
 *
 *   own      SetPointer(): pen 1, with pen 3 in the middle, the hot spot at 8,8
 *   data     that image is written anew: pen 2
 *   object   pointerclass: 32 x 20 pixels as wide as those of a hires screen, pen 1, 2, 3
 *   far<n>   a pointerclass object with the offsets n, n, set 50 times with another image,
 *            one frame after the other
 *   busy, default, hide
 *   null, odd, tall, wild   SetPointer() with addresses and a height that are wrong
 *   registers               WA_Pointer with something that is no object: the CIAs
 *   colors   17 to 19 of the window's screen become red, green and blue
 *   second   a second window, the active one, with a pointer of pen 2
 *   first    the first one is active again
 *   gone     the second one is closed, and its image overwritten
 *   lores, laced, super   a screen in that mode, in front
 *   back     it is behind;  close  it is closed
 *   board    a screen of the graphics board with 256 colors, or board16, with a window: the
 *            commands are for that one from now on
 *   beside   a process of its own that waits for 30 seconds
 *   crash    a program error
 *   debug    a function for a breakpoint, debug_here()
 *   leave    the program ends, its window and its image stay
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <graphics/modeid.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/pointerclass.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>

struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;

#define ROWS 16
#define WORDS (2 * (ROWS + 2))

static UWORD __chip g_own[WORDS], __chip g_second[WORDS];
static struct Window *g_window, *g_other;
static struct Screen *g_screen;
static struct BitMap *g_bitmap;
static Object *g_object, *g_far;
static struct BitMap *g_far_bitmap;

static void fill(UWORD *image, UWORD plane0, UWORD plane1)
{
    WORD i;

    for (i = 0; i < ROWS; i++)
    {
        image[2 + 2 * i] = plane0;
        image[3 + 2 * i] = plane1;
    }
}

static Object *object(void)
{
    struct RastPort rp;

    if (g_object)
        return g_object;
    if (!(g_bitmap = AllocBitMap(32, 20, 2, BMF_CLEAR, NULL)))
        return NULL;
    InitRastPort(&rp);
    rp.BitMap = g_bitmap;
    SetAPen(&rp, 1);
    RectFill(&rp, 0, 0, 7, 19);
    SetAPen(&rp, 2);
    RectFill(&rp, 8, 0, 15, 19);
    SetAPen(&rp, 3);
    RectFill(&rp, 16, 0, 31, 19);
    return g_object = NewObject(NULL, (UBYTE *)"pointerclass", POINTERA_BitMap, (ULONG)g_bitmap, POINTERA_WordWidth, 2,
                                POINTERA_XOffset, -4, POINTERA_YOffset, -2,
                                POINTERA_XResolution, POINTERXRESN_HIRES, TAG_END);
}

static BOOL far_away(LONG offset)
{
    Object *old = g_far;
    struct RastPort rp;
    WORD i;

    if (!g_far_bitmap && !(g_far_bitmap = AllocBitMap(16, 16, 2, BMF_CLEAR, NULL)))
        return FALSE;
    g_far = NewObject(NULL, (UBYTE *)"pointerclass", POINTERA_BitMap, (ULONG)g_far_bitmap,
                      POINTERA_XOffset, offset, POINTERA_YOffset, offset, TAG_END);
    if (!g_far)
        return FALSE;
    InitRastPort(&rp);
    rp.BitMap = g_far_bitmap;
    for (i = 0; i < 50; i++)
    {
        SetAPen(&rp, 1 + (i & 1));
        RectFill(&rp, 0, 0, 15, 15);
        SetWindowPointer(g_window, WA_Pointer, (ULONG)g_far, TAG_END);
        Delay(1);
    }
    if (old)
        DisposeObject(old);
    return TRUE;
}

static void open_screen(ULONG mode)
{
    g_screen = OpenScreenTags(NULL, SA_DisplayID, mode, SA_Depth, 2, SA_Title, (ULONG)"Pointers", TAG_END);
}

static void activate(struct Window *window)
{
    ActivateWindow(window);
    Delay(3);
}

void __attribute__((noinline)) debug_here(void)
{
    __asm volatile ("nop");
}

static BOOL obey(const char *what)
{
    LONG n;
    WORD i;

    if (!strcmp(what, "own"))
    {
        fill(g_own, 0xffff, 0x03c0);
        SetPointer(g_window, g_own, ROWS, 16, -9, -8);
    }
    else if (!strcmp(what, "data"))
        fill(g_own, 0, 0xffff);
    else if (!strcmp(what, "object"))
        SetWindowPointer(g_window, WA_Pointer, (ULONG)object(), TAG_END);
    else if (!strncmp(what, "far", 3) && StrToLong((STRPTR)what + 3, &n) > 0)
        return far_away(n);
    else if (!strcmp(what, "busy"))
        SetWindowPointer(g_window, WA_BusyPointer, TRUE, TAG_END);
    else if (!strcmp(what, "default"))
        ClearPointer(g_window);
    else if (!strcmp(what, "hide"))
        SetPointer(g_window, g_own, 0, 0, 0, 0);
    else if (!strcmp(what, "null"))
        SetPointer(g_window, NULL, ROWS, 16, 0, 0);
    else if (!strcmp(what, "odd"))
        SetPointer(g_window, (UWORD *)((ULONG)g_own | 1), ROWS, 16, -9, -8);
    else if (!strcmp(what, "tall"))
        SetPointer(g_window, (UWORD *)0x00fffff0, 32000, 16, 0, 0);
    else if (!strcmp(what, "wild"))
        SetPointer(g_window, (UWORD *)0x00dfeff0, 255, 16, 0, 0);
    else if (!strcmp(what, "registers"))
        SetWindowPointer(g_window, WA_Pointer, 0x00bfd000, TAG_END);
    else if (!strcmp(what, "colors"))
        for (i = 0; i < 3; i++)
            SetRGB32(&g_window->WScreen->ViewPort, 17 + i, i == 0 ? ~0UL : 0, i == 1 ? ~0UL : 0, i == 2 ? ~0UL : 0);
    else if (!strcmp(what, "second"))
    {
        g_other = OpenWindowTags(NULL, WA_Left, 330, WA_Top, 100, WA_Width, 200, WA_Height, 60, WA_Activate, TRUE, TAG_END);
        if (!g_other)
            return FALSE;
        fill(g_second, 0, 0xffff);
        SetPointer(g_other, g_second, ROWS, 16, -1, 0);
        activate(g_other);
    }
    else if (!strcmp(what, "first"))
        activate(g_window);
    else if (!strcmp(what, "gone"))
    {
        CloseWindow(g_other);
        g_other = NULL;
        fill(g_second, 0xffff, 0xffff);
        Delay(3);
    }
    else if (!strcmp(what, "lores"))
        open_screen(LORES_KEY);
    else if (!strcmp(what, "laced"))
        open_screen(HIRESLACE_KEY);
    else if (!strcmp(what, "super"))
        open_screen(SUPER_KEY);
    else if (!strcmp(what, "back"))
        ScreenToBack(g_screen);
    else if (!strcmp(what, "close"))
    {
        CloseScreen(g_screen);
        g_screen = NULL;
    }
    else if (!strcmp(what, "board") || !strcmp(what, "board16"))
    {
        g_screen = OpenScreenTags(NULL, SA_DisplayID, what[5] ? 0x50031100 : 0x50031000, SA_Depth, what[5] ? 16 : 8,
                                  SA_Title, (ULONG)"Pointers", TAG_END);
        g_other = g_screen ? g_window : NULL;
        if (!g_other || !(g_window = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_screen, WA_Left, 20, WA_Top, 60,
                                                    WA_Width, 300, WA_Height, 100, WA_Activate, TRUE, TAG_END)))
            return FALSE;
        Delay(5);
    }
    else if (!strcmp(what, "beside"))
        return !SystemTags((STRPTR)"Wait 30", SYS_Asynch, TRUE, SYS_Input, Open((STRPTR)"NIL:", MODE_OLDFILE),
                           SYS_Output, Open((STRPTR)"NIL:", MODE_NEWFILE), TAG_END);
    else if (!strcmp(what, "debug"))
        debug_here();
    else if (!strcmp(what, "crash"))
        __asm volatile ("moveq #1,d0; divu.w #0,d0" : : : "d0", "cc");
    else
        return FALSE;
    return TRUE;
}

static void answer(const char *what)
{
    PutStr(obey(what) ? (STRPTR)what : (STRPTR)"failed");
    PutStr((STRPTR)"\n");
    Flush(Output());
}

int main(int argc, char **argv)
{
    static char line[80];
    WORD i;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    if (!IntuitionBase || !GfxBase)
        return 20;
    g_window = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 60, WA_Width, 300, WA_Height, 100, WA_Activate, TRUE,
                              WA_Title, (ULONG)"Pointers", WA_DragBar, TRUE, TAG_END);
    if (!g_window)
        return 20;
    Delay(5);
    PutStr((STRPTR)"ready\n");
    Flush(Output());
    if (argc > 1)
    {
        for (i = 1; i < argc; i++)
        {
            Delay(25);
            answer(argv[i]);
        }
        Delay(25);
    }
    else
        for (;;)
        {
            /* lxa's other tasks run while this one waits */
            while (!WaitForChar(Input(), 200000))
                if (CheckSignal(SIGBREAKF_CTRL_C))
                    goto end;
            if (!FGets(Input(), (STRPTR)line, sizeof(line)))
                break;
            line[strcspn(line, "\n")] = 0;
            if (!strcmp(line, "leave"))
                return 0;
            if (*line)
                answer(line);
        }
end:
    if (g_other)
        CloseWindow(g_other);
    CloseWindow(g_window);
    if (g_screen)
        CloseScreen(g_screen);
    if (g_object)
        DisposeObject(g_object);
    if (g_far)
        DisposeObject(g_far);
    if (g_bitmap)
        FreeBitMap(g_bitmap);
    if (g_far_bitmap)
        FreeBitMap(g_far_bitmap);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
