/*
 * Probe: two tasks draw GadTools gadgets at once, each its own window's: neither
 * leaves anything out because the other one draws, too.  (The second has the higher
 * priority and wakes up every frame, so it draws in the midst of the first's lists.)
 */
#include "../intuition/menusess.h"
#include <libraries/gadtools.h>
#include <clib/gadtools_protos.h>
#include <inline/gadtools.h>

struct Library *GadToolsBase = NULL;

static struct Window *g_w[2];
static struct Gadget *g_list[2], *g_gad[2][8];
static volatile BOOL g_quit;
static volatile LONG g_drawn;
static struct TextAttr g_ta = { (STRPTR)"topaz.font", 8, 0, 0 };
static struct List g_lines;
static struct Node g_node[12];

static void other(void)
{
    SetTaskPri(FindTask(NULL), 6);
    while (!g_quit) {
        g_drawn++;
        GT_SetGadgetAttrs(g_gad[1][3], g_w[1], NULL, GTSL_Level, g_drawn % 17, TAG_END);
        RefreshGList(g_gad[1][2], g_w[1], NULL, 1);
        Delay(1);
    }
}

static void make(WORD n, APTR vi)
{
    struct NewGadget ng;
    struct Gadget *c = CreateContext(&g_list[n]);
    WORD i;

    memset(&ng, 0, sizeof(ng));
    ng.ng_VisualInfo = vi;
    ng.ng_TextAttr = &g_ta;
    for (i = 0; i < 8; i++) {
        ng.ng_LeftEdge = 40 + (i & 1) * 130;
        ng.ng_TopEdge = 14 + (i >> 1) * 26;
        ng.ng_Width = 100;
        ng.ng_Height = 24;
        if (i % 4 == 0 || i % 4 == 2)
            c = CreateGadget(LISTVIEW_KIND, c, &ng, GTLV_Labels, (ULONG)&g_lines, TAG_END);
        else if (i % 4 == 1)
            c = CreateGadget(NUMBER_KIND, c, &ng, GTNM_Border, TRUE, GTNM_Number, 5, TAG_END);
        else
            c = CreateGadget(SLIDER_KIND, c, &ng, GTSL_Max, 16, GTSL_LevelFormat, (ULONG)"%2ld", GTSL_MaxLevelLen, 2, TAG_END);
        g_gad[n][i] = c;
    }
    g_w[n] = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, n * 320, WA_Top, 100, WA_Width, 300, WA_Height, 125,
                            WA_Gadgets, (ULONG)g_list[n], TAG_END);
    GT_RefreshWindow(g_w[n], NULL);
}

static ULONG sum(void)
{
    ULONG s = 0;
    WORD x, y;

    WaitBlit();
    for (y = 14; y < 120; y += 2)
        for (x = 10; x < 290; x += 3)
            s = s * 33 + ReadPixel(&g_s->RastPort, g_w[0]->LeftEdge + x, g_w[0]->TopEdge + y);
    return s;
}

static void draw(BOOL all)
{
    SetAPen(g_w[0]->RPort, 0);
    RectFill(g_w[0]->RPort, 5, 12, 294, 122);
    RefreshGList(g_list[0], g_w[0], NULL, -1);
    if (all)
        GT_RefreshWindow(g_w[0], NULL);
}

int main(void)
{
    APTR vi;
    ULONG good[2];
    WORD i, bad[2] = { 0, 0 };

    if (!setup())
        return 20;
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 39);
    vi = GetVisualInfoA(g_s, NULL);
    NewList(&g_lines);
    for (i = 0; i < 12; i++) {
        g_node[i].ln_Name = (char *)(i & 1 ? "odd" : "even");
        AddTail(&g_lines, &g_node[i]);
    }
    make(0, vi);
    make(1, vi);
    Delay(3);
    draw(FALSE);
    good[0] = sum();
    draw(TRUE);
    good[1] = sum();
    start(other);
    for (i = 0; i < 40; i++) {
        draw(i & 1);
        bad[i & 1] += sum() != good[i & 1];
    }
    printf("incomplete: RefreshGList() %d, GT_RefreshWindow() too %d of 20, the other one drew meanwhile %d\n", bad[0], bad[1], g_drawn > 20);
    g_quit = TRUE;
    printf("ends %d\n", job_ends(100));
    for (i = 0; i < 2; i++) {
        CloseWindow(g_w[i]);
        FreeGadgets(g_list[i]);
    }
    FreeVisualInfo(vi);
    CloseLibrary(GadToolsBase);
    cleanup();
    return 0;
}
