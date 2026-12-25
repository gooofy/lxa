/*
 * Probe (Phase 281): programs that move and size a window over the edges of its
 * screen: MoveWindow(), SizeWindow(), ChangeWindowBox(), ZipWindow(). Each line
 * ends with the messages the window got, also when its box did not change.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/modeid.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include "idump.h"

struct Library *IntuitionBase;

static struct Screen *g_s;
static struct Window *g_w;

static void messages(BOOL print)
{
    struct IntuiMessage *msg;

    while ((msg = (struct IntuiMessage *)GetMsg(g_w->UserPort)) != NULL) {
        if (print)
            probe_s(msg->Class == IDCMP_NEWSIZE ? " newsize" :
                    msg->Class == IDCMP_CHANGEWINDOW ? " changewindow" : " other");
        ReplyMsg((struct Message *)msg);
    }
}

static void result(void)
{
    Delay(6);
    ps_box(g_w->LeftEdge, g_w->TopEdge, g_w->Width, g_w->Height);
    ps_box(g_w->WLayer->bounds.MinX, g_w->WLayer->bounds.MinY,
           g_w->WLayer->bounds.MaxX - g_w->WLayer->bounds.MinX + 1,
           g_w->WLayer->bounds.MaxY - g_w->WLayer->bounds.MinY + 1);
    messages(TRUE);
    probe_ch('\n');
}

static void home(void)
{
    ChangeWindowBox(g_w, 100, 60, 300, 80);
    Delay(6);
    messages(FALSE);
}

static void call(const char *name, LONG a, LONG b)
{
    probe_s(name); probe_ch('('); probe_dec(a); probe_s(", "); probe_dec(b); probe_s("):");
}

static void move(WORD dx, WORD dy)
{
    home();
    call("MoveWindow", dx, dy);
    MoveWindow(g_w, dx, dy);
    result();
}

static void size(WORD dx, WORD dy)
{
    home();
    call("SizeWindow", dx, dy);
    SizeWindow(g_w, dx, dy);
    result();
}

static void change(WORD x, WORD y, WORD w, WORD h)
{
    home();
    probe_s("ChangeWindowBox("); probe_dec(x); probe_s(", "); probe_dec(y); probe_s(", ");
    probe_dec(w); probe_s(", "); probe_dec(h); probe_s("):");
    ChangeWindowBox(g_w, x, y, w, h);
    result();
}

static void limits(LONG minw, LONG minh, ULONG maxw, ULONG maxh)
{
    probe_s("WindowLimits("); probe_dec(minw); probe_s(", "); probe_dec(minh); probe_s(", ");
    probe_dec(maxw); probe_s(", "); probe_dec(maxh); probe_s("): ");
    probe_dec(WindowLimits(g_w, minw, minh, maxw, maxh) != FALSE);
    probe_s(" min "); probe_dec(g_w->MinWidth); probe_ch('x'); probe_dec(g_w->MinHeight);
    probe_s(" max "); probe_dec(g_w->MaxWidth); probe_ch('x'); probe_dec(g_w->MaxHeight);
    result();
}

/* Calls that leave the box as it is */
static void unchanged(WORD w, WORD h)
{
    probe_s("at the left edge\n");
    ChangeWindowBox(g_w, 0, 60, 300, 80);
    Delay(6);
    messages(FALSE);
    call(" MoveWindow", -50, 0);
    MoveWindow(g_w, -50, 0);
    result();
    probe_s(" ChangeWindowBox(-50, 60, 300, 80):");
    ChangeWindowBox(g_w, -50, 60, 300, 80);
    result();
    probe_s(" ChangeWindowBox(0, 60, 300, 80):");
    ChangeWindowBox(g_w, 0, 60, 300, 80);
    result();

    probe_s("at the right and bottom edge\n");
    ChangeWindowBox(g_w, w - 300, h - 80, 300, 80);
    Delay(6);
    messages(FALSE);
    call(" SizeWindow", 50, 0);
    SizeWindow(g_w, 50, 0);
    result();
    call(" SizeWindow", 0, 50);
    SizeWindow(g_w, 0, 50);
    result();
    call(" SizeWindow", 0, 0);
    SizeWindow(g_w, 0, 0);
    result();

    probe_s("at the minimum\n");
    ChangeWindowBox(g_w, 100, 60, 80, 30);
    Delay(6);
    messages(FALSE);
    call(" SizeWindow", -10, -10);
    SizeWindow(g_w, -10, -10);
    result();

    /* WindowLimits() never sizes the window and sends nothing */
    home();
    limits(90, 40, 300, 80);
    call(" SizeWindow", 10, 10);
    SizeWindow(g_w, 10, 10);
    result();
    limits(320, 41, 400, 100);
    limits(91, 90, 401, 101);
    limits(92, 42, 200, 102);
    limits(93, 43, 402, 60);
    limits(0, 44, 0, 103);
    limits(94, 0, 403, 0);
    limits(300, 80, 300, 80);
    WindowLimits(g_w, 80, 30, (UWORD)-1, (UWORD)-1);
}

static void zip(WORD x, WORD y, WORD w, WORD h)
{
    WORD zoom[4];

    zoom[0] = x; zoom[1] = y; zoom[2] = w; zoom[3] = h;
    probe_s("ZipWindow() to"); ps_box(x, y, w, h); probe_ch('\n');
    g_w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 100, WA_Top, 60, WA_Width, 300, WA_Height, 80,
                         WA_Title, (ULONG)"W", WA_DragBar, TRUE, WA_SizeGadget, TRUE, WA_MinWidth, 80,
                         WA_MinHeight, 30, WA_MaxWidth, -1, WA_MaxHeight, -1, WA_Zoom, (ULONG)zoom,
                         WA_IDCMP, IDCMP_NEWSIZE | IDCMP_CHANGEWINDOW, TAG_END);
    Delay(6);
    messages(FALSE);
    ZipWindow(g_w);
    probe_s(" there:");
    result();
    MoveWindow(g_w, 500, 0);
    probe_s(" MoveWindow(500, 0):");
    result();
    ZipWindow(g_w);
    probe_s(" back:");
    result();
    CloseWindow(g_w);
}

static void looks(const char *name, WORD w, WORD h)
{
    P_SECTION(name);
    g_s = OpenScreenTags(NULL, SA_DisplayID, HIRES_KEY, SA_Width, w, SA_Height, h, SA_Depth, 2, SA_AutoScroll, TRUE,
                         SA_Title, (ULONG)"S", TAG_END);
    g_w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 100, WA_Top, 60, WA_Width, 300, WA_Height, 80,
                         WA_Title, (ULONG)"W", WA_DragBar, TRUE, WA_SizeGadget, TRUE, WA_MinWidth, 80,
                         WA_MinHeight, 30, WA_MaxWidth, -1, WA_MaxHeight, -1,
                         WA_IDCMP, IDCMP_NEWSIZE | IDCMP_CHANGEWINDOW, TAG_END);
    move(10, 5);
    move(-100, -60);
    move(-101, 0);
    move(-1000, 0);
    move(1000, 0);
    move(0, -61);
    move(0, -1000);
    move(0, 1000);
    move(-1000, -1000);
    move(1000, 1000);
    move(1000, 5);
    move(5, 1000);
    move(0, 0);
    size(100, 20);
    size(1000, 0);
    size(0, 1000);
    size(1000, 1000);
    size(1000, 5);
    size(-1000, -1000);
    change(-10, 60, 300, 80);
    change(100, -10, 300, 80);
    change(w - 299, 60, 300, 80);
    change(1000, 1000, 300, 80);
    change(-1000, -1000, 300, 80);
    change(200, 60, w - 100, 80);
    change(100, 100, 300, h - 50);
    change(100, 60, 1000, 1000);
    change(1000, 60, 200, 80);
    change(-50, -50, 200, 50);
    change(0, 0, w, h);
    change(5, 5, w, h);
    unchanged(w, h);
    CloseWindow(g_w);
    zip(0, 0, 200, 50);
    zip(-20, -20, 200, 50);
    zip(w - 100, h - 20, 200, 50);
    zip(50, 20, 1000, 1000);
    zip(100, 60, 300, 80);
    CloseScreen(g_s);
}

int main(void)
{
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase)
        return 20;
    looks("640x256", 640, 256);
    looks("800x400", 800, 400);
    CloseLibrary(IntuitionBase);
    return 0;
}
