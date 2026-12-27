/*
 * Probe: what a window hears when ChangeWindowBox() gives it another size:
 * the messages in their order and the damage of its layer when they arrive;
 * damage that the program adds itself before BeginRefresh() (Directory Opus 5
 * adds its title bar and tool bar that way).
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <graphics/gfxmacros.h>
#include <graphics/regions.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/intuition.h>
#include <inline/graphics.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct Library *IntuitionBase;
struct GfxBase *GfxBase;

static struct Screen *scr;
static UWORD pens[] = { (UWORD)~0 };

static void damage(struct Window *w)
{
    struct Region *r = w->WLayer->DamageList;
    struct RegionRectangle *rr;
    LONG area = 0;

    if (!r || !r->RegionRectangle) {
        probe_s(" no damage\n");
        return;
    }
    for (rr = r->RegionRectangle; rr; rr = rr->Next)
        area += (LONG)(rr->bounds.MaxX - rr->bounds.MinX + 1) * (rr->bounds.MaxY - rr->bounds.MinY + 1);
    probe_s(" damage ");
    probe_dec(r->bounds.MinX); probe_ch(' ');
    probe_dec(r->bounds.MinY); probe_ch(' ');
    probe_dec(r->bounds.MaxX); probe_ch(' ');
    probe_dec(r->bounds.MaxY);
    probe_s(" area ");
    probe_dec(area);
    probe_ch('\n');
}

/* the pens of a row of the window */
static void row(struct Window *w, const char *label, WORD y)
{
    WORD x, from = 0, pen = -1;

    probe_s(label);
    for (x = 0; x <= w->Width; x++) {
        WORD p = x < w->Width ? (WORD)ReadPixel(&scr->RastPort, w->LeftEdge + x, w->TopEdge + y) : -1;

        if (p != pen) {
            if (pen >= 0) {
                probe_ch(' ');
                probe_dec(from);
                probe_ch(':');
                probe_dec(pen);
            }
            pen = p;
            from = x;
        }
    }
    probe_ch('\n');
}

static void messages(struct Window *w, BOOL refresh, BOOL add)
{
    struct IntuiMessage *m;
    WORD i;

    for (i = 0; i < 5; i++) {
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            ULONG class = m->Class;

            probe_s("  ");
            probe_s(class == IDCMP_NEWSIZE ? "NEWSIZE" : class == IDCMP_CHANGEWINDOW ? "CHANGEWINDOW" :
                    class == IDCMP_REFRESHWINDOW ? "REFRESHWINDOW" : class == IDCMP_SIZEVERIFY ? "SIZEVERIFY" :
                    "other");
            probe_s(" code ");
            probe_dec(m->Code);
            probe_s(", window ");
            probe_dec(w->Width); probe_ch('x');
            probe_dec(w->Height);
            damage(w);
            ReplyMsg((struct Message *)m);
            if (class == IDCMP_REFRESHWINDOW && refresh) {
                if (add) {
                    struct Rectangle r;

                    r.MinX = w->BorderLeft; r.MinY = w->BorderTop;
                    r.MaxX = w->Width - w->BorderRight - 1; r.MaxY = w->BorderTop + 9;
                    OrRectRegion(w->WLayer->DamageList, &r);
                }
                BeginRefresh(w);
                SetAPen(w->RPort, 3);
                RectFill(w->RPort, w->BorderLeft, w->BorderTop, w->Width - w->BorderRight - 1,
                         w->Height - w->BorderBottom - 1);
                EndRefresh(w, TRUE);
            }
        }
        Delay(1);
    }
}

static void run(const char *name, ULONG refresh, BOOL add, BOOL gzz)
{
    static struct IBox zoom = { 10, 20, 100, 60 };
    struct Window *w;

    P_SECTION(name);
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, 40, WA_Top, 20, WA_Width, 200,
                       WA_Height, 80, WA_Title, (ULONG)"Size", WA_DragBar, TRUE, WA_DepthGadget, TRUE,
                       WA_SizeGadget, TRUE, WA_MinWidth, 50, WA_MinHeight, 40, WA_MaxWidth, -1, WA_MaxHeight, -1,
                       WA_Zoom, (ULONG)&zoom, refresh, TRUE, WA_GimmeZeroZero, gzz,
                       WA_IDCMP, IDCMP_NEWSIZE | IDCMP_CHANGEWINDOW | IDCMP_REFRESHWINDOW, TAG_END);
    if (!w)
        return;
    messages(w, TRUE, FALSE);
    SetAPen(w->RPort, 2);
    RectFill(w->RPort, w->BorderLeft, w->BorderTop, w->Width - w->BorderRight - 1,
             w->Height - w->BorderBottom - 1);
    P_SECTION("larger");
    ChangeWindowBox(w, 20, 10, 300, 100);
    messages(w, TRUE, add);
    row(w, "row 14:", 14);
    row(w, "row 40:", 40);
    row(w, "row 85:", 85);
    P_SECTION("wider, less high");
    ChangeWindowBox(w, 20, 30, 340, 60);
    messages(w, TRUE, add);
    row(w, "row 14:", 14);
    row(w, "row 30:", 30);
    P_SECTION("smaller");
    ChangeWindowBox(w, 20, 30, 150, 50);
    messages(w, TRUE, add);
    row(w, "row 14:", 14);
    P_SECTION("moved");
    ChangeWindowBox(w, 60, 40, 150, 50);
    messages(w, TRUE, add);
    P_SECTION("moved and larger, not refreshed");
    ChangeWindowBox(w, 20, 20, 200, 80);
    messages(w, FALSE, FALSE);
    P_SECTION("larger once more");
    ChangeWindowBox(w, 20, 20, 250, 80);
    messages(w, FALSE, FALSE);
    P_SECTION("moved, not refreshed");
    ChangeWindowBox(w, 30, 20, 250, 80);
    messages(w, FALSE, FALSE);
    P_SECTION("MoveWindow()");
    MoveWindow(w, 10, 0);
    messages(w, FALSE, FALSE);
    P_SECTION("SizeWindow()");
    SizeWindow(w, 10, 0);
    messages(w, TRUE, FALSE);
    P_SECTION("ZipWindow()");
    ZipWindow(w);
    messages(w, TRUE, FALSE);
    P_SECTION("SizeWindow() by nothing");
    SizeWindow(w, 0, 0);
    messages(w, TRUE, FALSE);
    CloseWindow(w);
}

int main(void)
{
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    if (!IntuitionBase || !GfxBase)
        return 0;
    scr = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x8000,
                         SA_Title, (ULONG)"Probe", SA_Pens, (ULONG)pens, TAG_END);
    if (!scr)
        return 0;
    run("smart refresh", WA_SmartRefresh, FALSE, FALSE);
    run("smart refresh, own damage", WA_SmartRefresh, TRUE, FALSE);
    run("simple refresh", WA_SimpleRefresh, FALSE, FALSE);
    run("simple refresh, own damage", WA_SimpleRefresh, TRUE, FALSE);
    run("smart refresh, GimmeZeroZero", WA_SmartRefresh, FALSE, TRUE);
    run("simple refresh, GimmeZeroZero", WA_SimpleRefresh, FALSE, TRUE);
    CloseScreen(scr);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary(IntuitionBase);
    return 0;
}
