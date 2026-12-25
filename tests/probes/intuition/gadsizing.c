/*
 * Probe (Phase 281): which gadgets Intuition draws when a window is sized or
 * loses the focus, by where they are and what else the window has.  The window
 * is filled with pen 3 before each step; two pixels of every gadget follow:
 * one on its image (2: drawn, it is selected and complemented) and one beside
 * it (0: complemented once, or where one was).  A gadget of an own class shows r for each
 * GM_RENDER.  "flags": Activation (hex) once the window is open.
 * The damage of one step is still there in the next
 * unless the window is refreshed.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/alib_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static struct Screen *g_s;
static struct Window *g_w;
static struct IClass *g_cl;

static UWORD __chip g_bits[] = {0xf000, 0xf000, 0xf000, 0xf000};
static struct Image g_image = {1, 1, 4, 4, 1, g_bits, 1, 0, NULL};

#define MAX 8
#define NEW_TITLE 999
#define OWN 1           /* an object of an own class */
#define NORMAL 2        /* not selected: its image is 1 when drawn, only where it is damaged */
struct spec { const char *name; WORD x, y, w, h; UWORD flags, activation, kind; };
static struct Gadget g_g[MAX], *g_p[MAX];
static WORD g_renders[MAX];

static ULONG dispatch(register struct IClass *cl __asm("a0"), register Object *obj __asm("a2"),
                      register Msg msg __asm("a1"))
{
    typedef ULONG (*Entry)(register struct IClass *cl __asm("a0"), register Object *obj __asm("a2"),
                           register Msg msg __asm("a1"));

    if (msg->MethodID == GM_RENDER)
    {
        g_renders[((struct Gadget *)obj)->GadgetID]++;
        return 0;
    }
    return ((Entry)cl->cl_Super->cl_Dispatcher.h_Entry)(cl->cl_Super, obj, msg);
}

static UBYTE pen(WORD x, WORD y)
{
    struct BitMap *bm = g_s->RastPort.BitMap;
    LONG at = (LONG)y * bm->BytesPerRow + (x >> 3);
    UBYTE bit = 0x80 >> (x & 7);

    return (bm->Planes[0][at] & bit ? 1 : 0) | (bm->Planes[1][at] & bit ? 2 : 0);
}

static void step(const char *name, const struct spec *s, WORD n, WORD dx, WORD dy)
{
    struct RastPort own = *g_w->RPort;
    struct Window *o = NULL;
    WORD i, k;

    WaitBlit();
    SetAPen(&own, 3);
    SetDrMd(&own, JAM1);
    RectFill(&own, 0, 0, g_w->Width - 1, g_w->Height - 1);
    for (i = 0; i < n; i++)
        g_renders[i] = 0;
    if (dx == NEW_TITLE)
        SetWindowTitles(g_w, "Title", (UBYTE *)-1);
    else if (dx || dy)
        SizeWindow(g_w, dx, dy);
    else
        o = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 300, WA_Top, 180, WA_Width, 20, WA_Height, 20,
                           WA_Borderless, TRUE, WA_Activate, TRUE, TAG_END);
    Delay(6);
    WaitBlit();
    probe_s("  "); probe_s(name); probe_ch(':');
    for (i = 0; i < n; i++)
    {
        struct Gadget *g = g_p[i];

        probe_ch(' ');
        if (s[i].kind == OWN)
        {
            probe_ch(g_renders[i] ? 'r' : '-');
            for (k = 1; k < g_renders[i]; k++)
                probe_ch('r');
            continue;
        }
        {
            WORD x = g_w->LeftEdge + g->LeftEdge + (g->Flags & GFLG_RELRIGHT ? g_w->Width - 1 : 0);
            WORD y = g_w->TopEdge + g->TopEdge + (g->Flags & GFLG_RELBOTTOM ? g_w->Height - 1 : 0);

            probe_dec(pen(x + 2, y + 2));
            probe_dec(pen(x + 7, y + 6));
        }
    }
    probe_ch('\n');
    if (o)
    {
        CloseWindow(o);
        ActivateWindow(g_w);
        Delay(4);
    }
}

static void run(const char *name, const struct spec *s, WORD n, BOOL bottom)
{
    WORD i;

    probe_s(name); probe_ch(':');
    for (i = 0; i < n; i++)
    {
        probe_s(i ? ", " : " ");
        probe_s(s[i].name);
        if (s[i].kind == OWN)
        {
            g_p[i] = (struct Gadget *)NewObject(g_cl, NULL,
                s[i].flags & GFLG_RELRIGHT ? GA_RelRight : GA_Left, (LONG)s[i].x,
                s[i].flags & GFLG_RELBOTTOM ? GA_RelBottom : GA_Top, (LONG)s[i].y,
                s[i].flags & GFLG_RELWIDTH ? GA_RelWidth : GA_Width, (LONG)s[i].w,
                s[i].flags & GFLG_RELHEIGHT ? GA_RelHeight : GA_Height, (LONG)s[i].h,
                GA_RelSpecial, (s[i].flags & GFLG_RELSPECIAL) != 0, GA_ID, i, TAG_END);
        }
        else
        {
            struct Gadget *g = g_p[i] = &g_g[i];

            memset(g, 0, sizeof(*g));
            g->LeftEdge = s[i].x;
            g->TopEdge = s[i].y;
            g->Width = s[i].w;
            g->Height = s[i].h;
            g->Flags = GFLG_GADGHCOMP | GFLG_GADGIMAGE | (s[i].kind == NORMAL ? 0 : GFLG_SELECTED) | s[i].flags;
            g->Activation = GACT_TOGGLESELECT | GACT_RELVERIFY | s[i].activation;
            g->GadgetType = GTYP_BOOLGADGET;
            g->GadgetRender = &g_image;
        }
        if (i)
            g_p[i - 1]->NextGadget = g_p[i];
    }
    probe_ch('\n');
    g_w = OpenWindowTags(NULL, WA_CustomScreen, g_s, WA_Left, 0, WA_Top, 12, WA_Width, 220, WA_Height, 110,
                         WA_MinWidth, 100, WA_MinHeight, 60, WA_MaxWidth, 300, WA_MaxHeight, 180,
                         WA_SizeGadget, TRUE, WA_SizeBBottom, bottom, WA_SizeBRight, !bottom, WA_DragBar, TRUE, WA_Activate, TRUE, WA_SmartRefresh, TRUE,
                         WA_Gadgets, g_p[0], TAG_END);
    Delay(4);
    probe_s("  borders "); probe_dec(g_w->BorderLeft); probe_ch(' '); probe_dec(g_w->BorderTop); probe_ch(' ');
    probe_dec(g_w->BorderRight); probe_ch(' '); probe_dec(g_w->BorderBottom);
    probe_s(", flags:");
    for (i = 0; i < n; i++)
    {
        probe_ch(' ');
        probe_hex(g_p[i]->Activation, 4);
    }
    probe_ch('\n');
    step("inactive", s, n, 0, 0);
    step("wider", s, n, 24, 0);
    step("narrower", s, n, -48, 0);
    step("inactive", s, n, 0, 0);
    step("wider", s, n, 24, 0);
    step("higher", s, n, 0, 10);
    step("lower", s, n, 0, -10);
    BeginRefresh(g_w);
    EndRefresh(g_w, TRUE);
    step("higher, refreshed before", s, n, 0, 10);
    BeginRefresh(g_w);
    EndRefresh(g_w, TRUE);
    step("lower, refreshed before", s, n, 0, -10);
    step("new title", s, n, NEW_TITLE, 0);
    CloseWindow(g_w);
    for (i = 0; i < n; i++)
        if (s[i].kind == OWN)
            DisposeObject((Object *)g_p[i]);
}

#define RUN(name, s) run(name, s, sizeof(s) / sizeof(s[0]), s == g_bottom)
#define RELATIVE {"relwidth", 30, 15, -150, 9, GFLG_RELWIDTH}, {"relright", -50, 15, 12, 9, GFLG_RELRIGHT}, \
                 {"relheight", 30, 50, 12, -70, GFLG_RELHEIGHT}, {"relbottom", 60, -30, 12, 9, GFLG_RELBOTTOM}

static const struct spec g_rel[] = {{"plain", 100, 50, 12, 9}, RELATIVE};
static const struct spec g_special[] = {{"plain", 100, 50, 12, 9}, RELATIVE, {"relspecial", 130, 50, 12, 9, GFLG_RELSPECIAL}};
static const struct spec g_ownspecial[] = {{"own plain", 100, 50, 12, 9, 0, 0, OWN}, RELATIVE,
                                           {"own relspecial", 130, 50, 12, 9, GFLG_RELSPECIAL, 0, OWN}};
static const struct spec g_owninside[] = {{"own plain", 10, 20, 20, 9, 0, 0, OWN},
                                          {"own over all", 4, 11, -22, -21, GFLG_RELWIDTH | GFLG_RELHEIGHT, 0, OWN},
                                          {"own plain after it", 40, 20, 20, 9, 0, 0, OWN}};
static const struct spec g_inside[] = {{"plain", 10, 20, 20, 9, 0, 0, NORMAL},
                                       {"over all", 4, 11, -22, -21, GFLG_RELWIDTH | GFLG_RELHEIGHT, 0, NORMAL},
                                       {"plain after it", 40, 20, 20, 9, 0, 0, NORMAL}};
static const struct spec g_partly[] = {{"over its left end", 24, 20, 12, 9, 0, 0, NORMAL}, {"over its right end", 125, 20, 20, 9, 0, 0, NORMAL},
                                       {"inside", 60, 18, 12, 9, 0, 0, NORMAL},
                                       {"relwidth", 30, 15, -90, 20, GFLG_RELWIDTH, 0, NORMAL},
                                       {"where a relright one was", 150, 60, 14, 9, 0, 0, NORMAL}, {"where it goes", 176, 60, 12, 9, 0, 0, NORMAL},
                                       {"relright", -70, 58, 14, 14, GFLG_RELRIGHT, 0, NORMAL}};
/* the borders are 4, 11, 13 and 11 wide: only the image is in the border, or only the rest */
static const struct spec g_border[] = {{"image in the left", 0, 20, 12, 9}, {"rest in the right", 202, 20, 12, 9},
                                       {"image in the right", 206, 34, 12, 9}, {"rest in the bottom one", 60, 94, 12, 9},
                                       {"image in the bottom one", 80, 98, 12, 9}, {"image in the title bar", 60, 7, 12, 9},
                                       {"in the title bar", 80, 1, 12, 9}};
/* 4, 11, 4 and 11 */
static const struct spec g_bottom[] = {{"rest in the bottom border", 60, 94, 12, 9}, {"image in it", 80, 100, 12, 7},
                                       {"relbottom in it", 120, -8, 12, 7, GFLG_RELBOTTOM}};
static const struct spec g_later[] = {{"rest in the right border when narrower", 178, 20, 12, 9},
                                      {"image in it when narrower", 183, 34, 12, 9},
                                      {"relright in it", -12, 48, 11, 9, GFLG_RELRIGHT},
                                      {"relright partly in it", -20, 60, 12, 9, GFLG_RELRIGHT},
                                      {"in the bottom border when lower", 40, 90, 12, 9}};

int main(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    if (!IntuitionBase || !GfxBase || !(g_cl = MakeClass(NULL, "gadgetclass", NULL, 0, 0)))
        return 20;
    g_cl->cl_Dispatcher.h_Entry = (ULONG (*)())dispatch;
    g_s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 2, SA_Title, "S", TAG_END);
    RUN("relative", g_rel);
    RUN("with a relspecial one", g_special);
    RUN("own classes and relspecial", g_ownspecial);
    RUN("own classes, one over all", g_owninside);
    RUN("one over all", g_inside);
    RUN("overlapping", g_partly);
    RUN("at the borders", g_border);
    RUN("at borders that move", g_later);
    RUN("at a high bottom border", g_bottom);
    CloseScreen(g_s);
    FreeClass(g_cl);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
