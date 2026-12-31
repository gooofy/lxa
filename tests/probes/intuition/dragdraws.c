/*
 * Probe: an input handler draws while the frame of a dragged window is shown, or
 * menus are: it runs in the task that holds the layers and does not wait.  What
 * is left on the screen afterwards, compared with the same call without them?
 * rdd: original look (prints numbers of text and gadget pixels)
 * rdd: the look is in [1-9]\d* bits
 */
#include "menusess.h"

#define PLANE (80L * 256)

static UBYTE *g_was;
static void (*volatile g_call)(void);
static volatile WORD g_called;

/* a0 = event list: calls with the press of a key, and takes it */
__attribute__((used)) struct InputEvent *tap_c(struct InputEvent *events)
{
    if (events && events->ie_Class == IECLASS_RAWKEY && g_call) {
        if (!(events->ie_Code & IECODE_UP_PREFIX)) {
            g_call();
            g_called++;
        }
        return NULL;
    }
    return events;
}

void tap(void);
__asm__("    .text\n    .even\n    .globl _tap\n_tap:\n    move.l %a0,-(%sp)\n    jsr _tap_c\n    addq.l #4,%sp\n    rts\n");

static void grab(void)
{
    WaitBlit();
    CopyMem(g_s->RastPort.BitMap->Planes[0], g_was, PLANE);
    CopyMem(g_s->RastPort.BitMap->Planes[1], g_was + PLANE, PLANE);
}

static void left(const char *what)
{
    WORD x0 = 640, y0 = 256, x1 = -1, y1 = -1, x, y, p;
    LONG n = 0;

    WaitBlit();
    for (p = 0; p < 2; p++)
        for (y = 0; y < 256; y++)
            for (x = 0; x < 640; x++) {
                LONG at = y * 80L + x / 8;
                UBYTE d = g_s->RastPort.BitMap->Planes[p][at] ^ g_was[p * PLANE + at];

                if (!d)
                    x |= 7;
                else if (d & (0x80 >> (x & 7))) {
                    n++;
                    x0 = x < x0 ? x : x0;
                    x1 = x > x1 ? x : x1;
                    y0 = y < y0 ? y : y0;
                    y1 = y > y1 ? y : y1;
                }
            }
    if (!n)
        printf("  %s: nothing differs\n", what);
    else
        printf("  %s: %ld bits differ in %d,%d to %d,%d\n", what, n, x0, y0, x1, y1);
}

static void h_nothing(void) { }
static void h_screentitle(void) { SetWindowTitles(g_a, (STRPTR)-1, (STRPTR)"another title of the screen that is long"); }
static void h_title(void) { SetWindowTitles(g_b, (STRPTR)"another title", (STRPTR)-1); }
static void h_show(void) { ShowTitle(g_s, TRUE); }
static void h_shownew(void) { g_s->Title = (UBYTE *)"a new title, put there"; ShowTitle(g_s, TRUE); }
static void h_hide(void) { ShowTitle(g_s, FALSE); }
static void h_fill(void) { SetAPen(g_b->RPort, 2); RectFill(g_b->RPort, 20, 20, 150, 60); }
static void h_beep(void) { DisplayBeep(g_s); }

static void key(void)
{
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    Delay(3);
}

static void before(void)
{
    SetWindowTitles(g_a, (STRPTR)-1, (STRPTR)"screen");
    SetWindowTitles(g_b, (STRPTR)"other", (STRPTR)-1);
    SetAPen(g_b->RPort, 0);
    RectFill(g_b->RPort, 20, 20, 150, 60);
    Delay(3);
}

static void one(const char *what, void (*call)(void), BOOL menus)
{
    WORD x = g_a->LeftEdge + 60, y = g_a->TopEdge + 3, n = g_called;

    printf("%s%s\n", what, menus ? ", menus" : ", a frame");
    before();
    g_call = call;
    key();
    finish_events();
    Delay(20);
    grab();
    g_call = NULL;
    before();
    g_call = call;
    if (menus) {
        move(20, 4, 0);
        down();
        key();
        move(30, 15, IEQUALIFIER_RBUTTON);
        move(30, 100, IEQUALIFIER_RBUTTON);
        up();
        move(x, y, 0);
    } else {
        move(x, y, 0);
        button(IECODE_LBUTTON);
        move(x + 100, y - 14, IEQUALIFIER_LEFTBUTTON);
        key();
        left("while the frame is shown");
        move(x + 110, y - 15, IEQUALIFIER_LEFTBUTTON);
        move(x, y, IEQUALIFIER_LEFTBUTTON);
        button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    }
    printf("  input goes on %d, called %d\n", finish_events(), g_called - n);
    Delay(20);
    left("after it");
    g_call = NULL;
}

int main(void)
{
    static struct Interrupt is;

    if (!setup() || !(g_was = AllocVec(2 * PLANE, MEMF_PUBLIC)))
        return 20;
    MoveWindow(g_a, 0, -40);
    MoveWindow(g_b, -120, -40);
    Delay(5);
    is.is_Node.ln_Type = NT_INTERRUPT;
    is.is_Node.ln_Pri = 51;
    is.is_Code = (void (*)())tap;
    g_req[0]->io_Command = IND_ADDHANDLER;
    g_req[0]->io_Data = &is;
    DoIO((struct IORequest *)g_req[0]);
#define ONE(c) one(#c, c, FALSE); one(#c, c, TRUE)
    ONE(h_nothing);
    ONE(h_screentitle);
    ONE(h_title);
    ONE(h_show);
    ONE(h_shownew);
    ONE(h_hide);
    ShowTitle(g_s, TRUE);
    ONE(h_fill);
    ONE(h_beep);
    g_req[0]->io_Command = IND_REMHANDLER;
    g_req[0]->io_Data = &is;
    DoIO((struct IORequest *)g_req[0]);
    FreeVec(g_was);
    cleanup();
    return 0;
}
