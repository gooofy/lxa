/*
 * Probe: the program changes its window after the user pressed the sizing gadget
 * and before it answers IDCMP_SIZEVERIFY: where the frame is shown, how far the
 * pointer goes and what the window becomes.
 */
#include "menusess.h"

#define BYTES (80L * 256)

static UBYTE *g_before;

static void grab(void)
{
    CopyMem(g_s->RastPort.BitMap->Planes[0], g_before, BYTES);
}

static void frame(const char *what)
{
    UBYTE *now = g_s->RastPort.BitMap->Planes[0];
    WORD x0 = 640, y0 = 256, x1 = -1, y1 = -1, x, y;

    for (y = 0; y < 256; y++)
        for (x = 0; x < 640; x++) {
            LONG at = y * 80L + x / 8;

            if (now[at] == g_before[at])
                x |= 7;
            else if ((now[at] ^ g_before[at]) & (0x80 >> (x & 7))) {
                x0 = x < x0 ? x : x0;
                x1 = x > x1 ? x : x1;
                y0 = y < y0 ? y : y0;
                y1 = y > y1 ? y : y1;
            }
        }
    printf("  %s: ", what);
    if (x1 < 0)
        printf("no frame");
    else
        printf("frame %d,%d %dx%d", x0, y0, x1 - x0 + 1, y1 - y0 + 1);
    printf(", window %d,%d %dx%d, pointer %d,%d\n", g_a->LeftEdge, g_a->TopEdge, g_a->Width, g_a->Height, g_s->MouseX,
           g_s->MouseY);
}

static void nothing(void) { }
static void wider(void) { SizeWindow(g_a, 200, 0); }
static void smaller(void) { SizeWindow(g_a, -50, -20); }
static void moved(void) { MoveWindow(g_a, 50, 30); }
static void boxed(void) { ChangeWindowBox(g_a, 10, 20, 300, 120); }
static void limited(void) { WindowLimits(g_a, 0, 0, 220, 90); }

static void one(const char *what, void (*change)(void), BOOL first)
{
    struct IntuiMessage *m;
    WORD x, y;

    printf("%s, pointer moved %s\n", what, first ? "before" : "after it");
    g_a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 40, WA_Top, 60, WA_Width, 200, WA_Height, 80,
                         WA_MinWidth, 60, WA_MinHeight, 30, WA_MaxWidth, 600, WA_MaxHeight, 180, WA_Activate, TRUE,
                         WA_DragBar, TRUE, WA_SizeGadget, TRUE, WA_IDCMP, IDCMP_SIZEVERIFY, TAG_END);
    Delay(5);
    x = 40 + 200 - 4;
    y = 60 + 80 - 3;
    move(x, y, 0);
    button(IECODE_LBUTTON);
    if (first)
        move(x + 10, y + 5, IEQUALIFIER_LEFTBUTTON);
    Delay(3);
    m = (struct IntuiMessage *)GetMsg(g_a->UserPort);
    printf("  asked %d\n", m && m->Class == IDCMP_SIZEVERIFY);
    change();
    Delay(5);
    grab();
    if (m)
        ReplyMsg((struct Message *)m);
    Delay(5);
    frame("answered");
    move(x + 30, y + 20, IEQUALIFIER_LEFTBUTTON);
    frame("moved by 30,20");
    move(630, 250, IEQUALIFIER_LEFTBUTTON);
    frame("moved to 630,250");
    move(x - 30, y - 20, IEQUALIFIER_LEFTBUTTON);
    frame("moved by -30,-20");
    move(1, 1, IEQUALIFIER_LEFTBUTTON);
    frame("moved to 1,1");
    move(x + 20, y + 10, IEQUALIFIER_LEFTBUTTON);
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    printf("  input goes on %d\n", finish_events());
    Delay(5);
    printf("  released at 20,10: %d,%d %dx%d\n", g_a->LeftEdge, g_a->TopEdge, g_a->Width, g_a->Height);
    CloseWindow(g_a);
}

int main(void)
{
    if (!setup() || !(g_before = AllocVec(BYTES, MEMF_PUBLIC)))
        return 20;
    CloseWindow(g_a);
    CloseWindow(g_b);
#define ONE(c) one(#c, c, FALSE); one(#c, c, TRUE)
    ONE(nothing);
    ONE(wider);
    ONE(smaller);
    ONE(moved);
    ONE(boxed);
    ONE(limited);
    FreeVec(g_before);
    g_b = window(300, 60, FALSE);
    g_a = window(20, 60, TRUE);
    cleanup();
    return 0;
}
