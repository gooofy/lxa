/*
 * Lissajous curves in a window.  A click shows the next one.
 *
 *     dcc curves.c -lm
 *     curves
 */

#include <math.h>
#include <stdio.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>

#define STEPS 240       /* lines of a curve */
#define LAST  6         /* the last curve is 6 : 7 */

static struct NewWindow new_window = {
    40, 20, 420, 200, 0, 1,
    IDCMP_CLOSEWINDOW | IDCMP_MOUSEBUTTONS,
    WFLG_CLOSEGADGET | WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SMART_REFRESH,
    NULL, NULL, NULL, NULL, NULL, 0, 0, 0, 0, WBENCHSCREEN
};

static void draw(struct Window *w, int a)
{
    static char title[40];
    struct RastPort *rp = w->RPort;
    int left = w->BorderLeft, top = w->BorderTop;
    int right = w->Width - w->BorderRight - 1, bottom = w->Height - w->BorderBottom - 1;
    double turn = 2 * M_PI / STEPS;
    int i, x, y;

    sprintf(title, "Curve %d : %d", a, a + 1);
    SetWindowTitles(w, title, (UBYTE *)-1);
    SetAPen(rp, 0);
    RectFill(rp, left, top, right, bottom);
    SetAPen(rp, 1);
    for (i = 0; i <= STEPS; i++) {
        x = (left + right) / 2 + (int)(0.46 * (right - left) * sin(a * i * turn));
        y = (top + bottom) / 2 - (int)(0.46 * (bottom - top) * cos((a + 1) * i * turn));
        if (i == 0)
            Move(rp, x, y);
        else
            Draw(rp, x, y);
    }
}

int main(void)
{
    struct Window *window = OpenWindow(&new_window);
    struct IntuiMessage *message;
    int curve = 1, open = 1;

    if (!window) {
        puts("The window cannot be opened.");
        return 20;
    }
    draw(window, curve);
    while (open) {
        WaitPort(window->UserPort);
        while (message = (struct IntuiMessage *)GetMsg(window->UserPort)) {
            if (message->Class == IDCMP_CLOSEWINDOW)
                open = 0;
            else if (message->Code == SELECTDOWN) {
                curve = curve % LAST + 1;
                draw(window, curve);
            }
            ReplyMsg((struct Message *)message);
        }
    }
    CloseWindow(window);
    return 0;
}
