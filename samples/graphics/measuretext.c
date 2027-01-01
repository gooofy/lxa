/*
 * MeasureText: TextLength(), TextExtent() and TextFit() about the same text, in a window.
 *
 * Returns 10 if what they say does not fit together or to the font.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <intuition/intuition.h>

#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>

#include <stdio.h>
#include <string.h>

struct Library *GfxBase, *IntuitionBase;

static const char g_text[] = "How many of these letters have room in one line?";

static int g_rc;

static void check(const char *what, LONG got, LONG want)
{
    printf("%s %ld\n", what, (long)got);
    if (got != want)
    {
        printf("  expected: %ld\n", (long)want);
        g_rc = 10;
    }
}

/* For a font whose letters all have the same width and stay inside it. */
static void measure(struct RastPort *rp, WORD room)
{
    struct TextExtent ext;
    struct TextFont *font = rp->Font;
    LONG len = strlen(g_text), width = len * font->tf_XSize, fits;

    printf("%s %d, %ld letters\n", font->tf_Message.mn_Node.ln_Name, font->tf_YSize, (long)len);
    check("TextLength", TextLength(rp, (STRPTR)g_text, len), width);

    TextExtent(rp, (STRPTR)g_text, len, &ext);
    check("TextExtent: width", ext.te_Width, width);
    check("height", ext.te_Height, font->tf_YSize);
    check("left", ext.te_Extent.MinX, 0);
    check("top", ext.te_Extent.MinY, -font->tf_Baseline);
    check("right", ext.te_Extent.MaxX, width - 1);
    check("bottom", ext.te_Extent.MaxY, font->tf_YSize - 1 - font->tf_Baseline);

    fits = TextFit(rp, (STRPTR)g_text, len, &ext, NULL, 1, room, font->tf_YSize);
    check("TextFit: letters", fits, room / font->tf_XSize);
    check("width", ext.te_Width, fits * font->tf_XSize);
    check("in a line that is too low", TextFit(rp, (STRPTR)g_text, len, &ext, NULL, 1, room, font->tf_YSize - 1), 0);

    Move(rp, 12, 30);
    Text(rp, (STRPTR)g_text, fits);
    check("the pen after Text()", rp->cp_x, 12 + fits * font->tf_XSize);
}

int main(void)
{
    struct Window *win = NULL;

    GfxBase = OpenLibrary((STRPTR)"graphics.library", 37);
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    if (GfxBase && IntuitionBase)
        win = OpenWindowTags(NULL, WA_Width, 260, WA_Height, 60, WA_Title, (ULONG)"Room for 29 and a Half", TAG_END);
    if (win)
    {
        measure(win->RPort, 236);
        CloseWindow(win);
    }
    else
        g_rc = 20;
    if (IntuitionBase)
        CloseLibrary(IntuitionBase);
    if (GfxBase)
        CloseLibrary(GfxBase);
    return g_rc;
}
