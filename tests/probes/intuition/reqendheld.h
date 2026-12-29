/*
 * reqendheld.h - for the probes about EndRequest() while the user holds something of the window itself: its close,
 * depth, zoom or sizing gadget, its drag bar, or a gadget of the program (which a
 * requester keeps from being pressed).  For the only requester, the newer and the
 * older one of two: whether the call returns before the release, what the window
 * hears, how the gadget looks, and whether it works afterwards.
 */
#ifndef LXA_REQENDHELD_H
#define LXA_REQENDHELD_H

#include "reqgad.h"

static UBYTE g_buf[20] = "text";
static struct StringInfo g_si = { g_buf, NULL, 0, 20 };
static struct PropInfo g_pi = { AUTOKNOB | FREEHORIZ, 0, 0, 0x4000, 0 };
static struct Image g_im;
static struct Gadget g_ga[4] = {
    { NULL, 10, 100, 40, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 1, NULL },
    { NULL, 60, 100, 40, 12, GFLG_GADGHCOMP, GACT_IMMEDIATE, GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 2, NULL },
    { NULL, 110, 100, 40, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_PROPGADGET, &g_im, NULL, NULL, 0, &g_pi, 3, NULL },
    { NULL, 160, 100, 40, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_STRGADGET, NULL, NULL, NULL, 0, &g_si, 4, NULL },
};
static struct Requester g_r2;
static struct Requester *g_end;
static struct Window *g_ov;

/* from the window's right and bottom edge where negative; type 0: the program's */
static const struct { const char *what; WORD x, y; UWORD type; } things[] = {
    { "close", 8, 5, GTYP_CLOSE },
    { "depth", -10, 5, GTYP_WDEPTH },
    { "zoom", -34, 5, GTYP_WZOOM },
    { "size", -6, -4, GTYP_SIZING },
    { "drag bar", 120, 5, GTYP_WDRAGGING },
    { "boolean", 20, 106, 0 },
    { "boolean without RELVERIFY", 70, 106, 0 },
    { "prop", 115, 106, 0 },
    { "string", 170, 106, 0 },
    { "custom", 220, 106, 0 },
};
static const char *const which[] = { "the only one", "the newer", "the older" };

static void c_end(void) { EndRequest(g_end, g_a); }

static struct Gadget *system_gadget(UWORD type)
{
    struct Gadget *g;

    for (g = g_a->FirstGadget; g; g = g->NextGadget)
        if (type && (g->GadgetType & GTYP_SYSTYPEMASK) == type)
            break;
    return g;
}

/* what the window's borders show, whether it is where it was, and in front */
static void looks(const char *when, struct Gadget *g, ULONG *before)
{
    ULONG now = shown(g_a->LeftEdge, g_a->TopEdge, g_a->Width, 11) + shown(g_a->LeftEdge + g_a->Width - 18, g_a->TopEdge + g_a->Height - 10, 18, 10);

    printf("  %s: selected %d borders %s, %d,%d %dx%d %s\n", when, g ? (g->Flags & GFLG_SELECTED) != 0 : 0, !*before ? "drawn" : now == *before ? "as before" : "differ",
           g_a->LeftEdge, g_a->TopEdge, g_a->Width, g_a->Height, g_s->LayerInfo.top_layer->Window == g_ov ? "behind" : "in front");
    if (!*before)
        *before = now;
}

static void one(WORD i, WORD k)
{
    static struct IBox zoom = { 60, 30, 200, 130 };
    struct Gadget *g, *custom;
    ULONG before = 0;
    WORD x, y, j, n = i > 4;

    printf("%s, EndRequest() of %s\n", things[i].what, which[k]);
    custom = (struct Gadget *)NewObject(NULL, (STRPTR)"buttongclass", GA_ID, 5, GA_Left, 210, GA_Top, 100, GA_Width, 40, GA_Height, 12,
                                        GA_RelVerify, TRUE, GA_Image, NewObject(NULL, (STRPTR)"frameiclass", TAG_END), TAG_END);
    g_a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 40, WA_Top, 40, WA_Width, 300, WA_Height, 130, WA_MinWidth, 100,
                         WA_MinHeight, 60, WA_MaxWidth, 400, WA_MaxHeight, 200, WA_Activate, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE,
                         WA_CloseGadget, TRUE, WA_SizeGadget, TRUE, WA_Zoom, (ULONG)&zoom, WA_IDCMP, RG_IDCMP | IDCMP_CLOSEWINDOW | IDCMP_NEWSIZE, TAG_END);
    for (j = 0; j < 4; j++) {
        g_ga[j].NextGadget = NULL;
        g_ga[j].Flags &= ~GFLG_SELECTED;
        AddGList(g_a, &g_ga[j], -1, 1, NULL);
    }
    AddGList(g_a, custom, -1, 1, NULL);
    RefreshGList(&g_ga[0], g_a, NULL, 5);
    g_ov = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 400, WA_Top, 180, WA_Width, 60, WA_Height, 30, WA_Activate, FALSE, TAG_END);
    WindowToFront(g_a);
    Delay(3);
    if (k)
        Request(requester(&g_r2, 150, 30, 40, 30, NULL, 0), g_a);
    Request(requester(&g_rq, 30, 30, 60, 40, NULL, 0), g_a);
    quiet();
    g_end = k == 2 ? &g_r2 : &g_rq;
    g = n ? (i == 9 ? custom : &g_ga[i - 5]) : system_gadget(things[i].type);
    x = things[i].x + (things[i].x < 0 ? g_a->Width : 0);
    y = things[i].y + (things[i].y < 0 ? g_a->Height : 0);
    looks("before", g, &before);
    to(x, y);
    button(IECODE_LBUTTON);
    printf("  pressed: selected %d\n", g ? (g->Flags & GFLG_SELECTED) != 0 : 0);
    start(c_end);
    printf("  returns %d\n", job_ends(12));
    /* (while lxa and 3.1 show a frame the layers are held) */
    if (g_done && i != 3 && i != 4)
        looks("held", g, &before);
    if (i == 3 || i == 4)
        to(x + 20, y + 10);
    button(LUP);
    printf("  released: returned %d\n", job_ends(12));
    Delay(4);
    told("heard");
    looks("after", g, &before);
    /* once more, with what is left */
    x = things[i].x + (things[i].x < 0 ? g_a->Width : 0);
    y = things[i].y + (things[i].y < 0 ? g_a->Height : 0);
    if (i < 3 || i > 4) {
        to(x, y);
        button(IECODE_LBUTTON);
        button(LUP);
        Delay(4);
        told("again");
        looks("then", g, &before);
    }
    while (g_a->FirstRequest)
        EndRequest(g_a->FirstRequest, g_a);
    CloseWindow(g_ov);
    CloseWindow(g_a);
    DisposeObject(custom);
    g_a = NULL;
    finish_events();
}

static int run(WORD from, WORD to)
{
    WORD i, k;

    if (!setup())
        return 20;
    CloseWindow(g_a);
    CloseWindow(g_b);
    g_a = g_b = NULL;
    for (i = from; i < to; i++)
        for (k = 0; k < 3; k++)
            one(i, k);
    g_a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Width, 50, WA_Height, 20, TAG_END);
    rg_end();
    return 0;
}

#endif
