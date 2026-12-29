/*
 * Probe: a program updates its GadTools gadgets while the user drags a window off
 * them: Intuition repairs the damage in its own task between the program's calls, and
 * no frame may be missing afterwards.  Each kind of gadget is once the first that the
 * program updates.  Only the frames are compared: a text drawn anew at that moment may
 * lose some pixels on 3.1, too.
 */
#include "../intuition/menusess.h"
#include <libraries/gadtools.h>
#include <clib/gadtools_protos.h>
#include <inline/gadtools.h>

struct Library *GadToolsBase = NULL;

#define KINDS 6
#define DRAGS 8

static const char *const names[KINDS] = { "slider with a level", "slider", "number", "text", "scroller", "listview" };
static struct Window *g_g;
static struct Gadget *g_list, *g_gad[KINDS];
static volatile BOOL g_quit;
static volatile WORD g_pause;       /* 1: asked for, 2: it pauses */
static volatile WORD g_first;
static struct TextAttr g_ta = { (STRPTR)"topaz.font", 8, 0, 0 };
static struct List g_lines;
static struct Node g_node[12];

static void update(WORD k, LONG i)
{
    struct Gadget *g = g_gad[k];

    if (k < 2)
        GT_SetGadgetAttrs(g, g_g, NULL, GTSL_Level, i % 17, TAG_END);
    else if (k == 2)
        GT_SetGadgetAttrs(g, g_g, NULL, GTNM_Number, i % 1000, TAG_END);
    else if (k == 3)
        GT_SetGadgetAttrs(g, g_g, NULL, GTTX_Text, (ULONG)(i & 1 ? "one" : "two"), TAG_END);
    else if (k == 4)
        GT_SetGadgetAttrs(g, g_g, NULL, GTSC_Top, i % 9, TAG_END);
    else
        GT_SetGadgetAttrs(g, g_g, NULL, GTLV_Top, i % 9, TAG_END);
}

static void updater(void)
{
    struct IntuiMessage *m;
    struct MsgPort *p = CreateMsgPort();
    LONG i = 0;
    WORD k;

    g_g->UserPort = p;
    ModifyIDCMP(g_g, IDCMP_REFRESHWINDOW);
    while (!g_quit) {
        while ((m = GT_GetIMsg(p))) {
            ULONG c = m->Class;

            GT_ReplyIMsg(m);
            if (c == IDCMP_REFRESHWINDOW) {
                GT_BeginRefresh(g_g);
                GT_EndRefresh(g_g, TRUE);
            }
        }
        if (g_pause == 1)
            g_pause = 2;
        if (g_pause) {
            Delay(1);
            continue;
        }
        i++;
        /* the first one and two more, so that the calls come close together */
        for (k = 0; k < 3; k++)
            update((g_first + k) % KINDS, i);
        if (i % 3 == 0)
            Delay(1);
    }
    while ((m = GT_GetIMsg(p)))
        GT_ReplyIMsg(m);
    g_g->UserPort = NULL;
    ModifyIDCMP(g_g, 0);
    DeleteMsgPort(p);
}

/* the pens along the edge of the box that the gadget was asked for */
static void frame(WORD k, UBYTE *pens)
{
    static const WORD tops[KINDS] = { 14, 28, 42, 56, 70, 84 };
    WORD l = 60, t = tops[k], w = 120, h = k == 5 ? 36 : 12, i, n = 0;

    memset(pens, 0, 320);
    WaitBlit();
    for (i = 0; i < w; i++) {
        pens[n++] = ReadPixel(&g_s->RastPort, g_g->LeftEdge + l + i, g_g->TopEdge + t);
        pens[n++] = ReadPixel(&g_s->RastPort, g_g->LeftEdge + l + i, g_g->TopEdge + t + h - 1);
    }
    for (i = 0; i < h; i++) {
        pens[n++] = ReadPixel(&g_s->RastPort, g_g->LeftEdge + l, g_g->TopEdge + t + i);
        pens[n++] = ReadPixel(&g_s->RastPort, g_g->LeftEdge + l + w - 1, g_g->TopEdge + t + i);
    }
}

int main(void)
{
    static UBYTE good[KINDS][320], now[320];
    struct NewGadget ng;
    struct Gadget *c;
    struct Window *o;
    APTR vi;
    WORD k, d, moved, bad[KINDS], i;

    if (!setup())
        return 20;
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    vi = GetVisualInfoA(g_s, NULL);
    NewList(&g_lines);
    for (i = 0; i < 12; i++) {
        g_node[i].ln_Name = (char *)(i & 1 ? "odd" : "even");
        AddTail(&g_lines, &g_node[i]);
    }
    c = CreateContext(&g_list);
    memset(&ng, 0, sizeof(ng));
    ng.ng_VisualInfo = vi;
    ng.ng_TextAttr = &g_ta;
    ng.ng_LeftEdge = 60;
    ng.ng_Width = 120;
    ng.ng_Height = 12;
    ng.ng_TopEdge = 14;
    g_gad[0] = c = CreateGadget(SLIDER_KIND, c, &ng, GTSL_Max, 16, GTSL_LevelFormat, (ULONG)"%2ld", GTSL_MaxLevelLen, 2, TAG_END);
    ng.ng_TopEdge = 28;
    g_gad[1] = c = CreateGadget(SLIDER_KIND, c, &ng, GTSL_Max, 16, TAG_END);
    ng.ng_TopEdge = 42;
    g_gad[2] = c = CreateGadget(NUMBER_KIND, c, &ng, GTNM_Border, TRUE, GTNM_Number, 5, TAG_END);
    ng.ng_TopEdge = 56;
    g_gad[3] = c = CreateGadget(TEXT_KIND, c, &ng, GTTX_Border, TRUE, GTTX_Text, (ULONG)"zero", TAG_END);
    ng.ng_TopEdge = 70;
    g_gad[4] = c = CreateGadget(SCROLLER_KIND, c, &ng, GTSC_Total, 12, GTSC_Visible, 3, TAG_END);
    ng.ng_TopEdge = 84;
    ng.ng_Height = 36;
    g_gad[5] = c = CreateGadget(LISTVIEW_KIND, c, &ng, GTLV_Labels, (ULONG)&g_lines, TAG_END);
    g_g = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 20, WA_Top, 100, WA_Width, 240, WA_Height, 130,
                         WA_SimpleRefresh, TRUE, WA_Gadgets, (ULONG)g_list, WA_DragBar, TRUE, TAG_END);
    GT_RefreshWindow(g_g, NULL);
    Delay(3);
    for (k = 0; k < KINDS; k++)
        frame(k, good[k]);
    start(updater);
    for (g_first = 0; g_first < KINDS; g_first++) {
        moved = 0;
        for (k = 0; k < KINDS; k++)
            bad[k] = 0;
        for (d = 0; d < DRAGS; d++) {
            o = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 70, WA_Top, 105, WA_Width, 110, WA_Height, 120,
                               WA_DragBar, TRUE, WA_Title, (ULONG)"over", WA_Activate, TRUE, TAG_END);
            Delay(3);
            move(120, 108, 0);
            button(IECODE_LBUTTON);
            move(400, 108, IEQUALIFIER_LEFTBUTTON);
            Delay(2 + d % 3);
            button(IECODE_LBUTTON | IECODE_UP_PREFIX);
            Delay(8);
            finish_events();
            g_pause = 1;
            while (g_pause != 2)
                Delay(1);
            Delay(2);
            moved += o->LeftEdge != 70;
            for (k = 0; k < KINDS; k++) {
                frame(k, now);
                bad[k] += memcmp(now, good[k], sizeof(now)) != 0;
            }
            RefreshGList(g_list, g_g, NULL, -1);
            GT_RefreshWindow(g_g, NULL);
            CloseWindow(o);
            g_pause = 0;
        }
        printf("%s first: %d drags, frames missing", names[g_first], moved);
        for (k = 0; k < KINDS; k++)
            printf(" %d", bad[k]);
        printf("\n");
    }
    g_quit = TRUE;
    printf("ends %d\n", job_ends(100));
    finish_events();
    CloseWindow(g_g);
    FreeGadgets(g_list);
    FreeVisualInfo(vi);
    CloseLibrary(GadToolsBase);
    cleanup();
    return 0;
}
