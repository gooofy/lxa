/*
 * Probe: CloseWindow() while the user holds something of that window (no requester):
 * a gadget of the program or of Intuition: whether it returns before the release.
 */
#include "reqgad.h"

static UBYTE g_buf[20] = "text";
static struct StringInfo g_si = { g_buf, NULL, 0, 20 };
static struct PropInfo g_pi = { AUTOKNOB | FREEHORIZ, 0, 0, 0x4000, 0 };
static struct Image g_im;
static struct Gadget g_ga[4] = {
    { NULL, 10, 80, 40, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 1, NULL },
    { NULL, 60, 80, 40, 12, GFLG_GADGHCOMP, GACT_IMMEDIATE, GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 2, NULL },
    { NULL, 110, 80, 40, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_PROPGADGET, &g_im, NULL, NULL, 0, &g_pi, 3, NULL },
    { NULL, 160, 80, 40, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_STRGADGET, NULL, NULL, NULL, 0, &g_si, 4, NULL },
};
static const struct { const char *what; WORD x, y; } things[] = {
    { "boolean", 20, 86 }, { "boolean without RELVERIFY", 70, 86 }, { "prop", 115, 86 }, { "string", 170, 86 },
    { "close", 8, 5 }, { "depth", -10, 5 }, { "zoom", -34, 5 }, { "size", -6, -4 }, { "drag bar", 120, 5 },
};
static struct Window *g_it;

static void c_end(void) { CloseWindow(g_it); }

int main(void)
{
    static struct IBox zoom = { 60, 30, 200, 130 };
    WORD i, j, x, y;

    if (!setup())
        return 20;
    for (i = 0; i < 9; i++) {
        g_it = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 40, WA_Top, 120, WA_Width, 300, WA_Height, 110, WA_MinWidth, 100,
                              WA_MinHeight, 60, WA_MaxWidth, 400, WA_MaxHeight, 200, WA_Activate, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE,
                              WA_CloseGadget, TRUE, WA_SizeGadget, TRUE, WA_Zoom, (ULONG)&zoom, TAG_END);
        for (j = 0; j < 4; j++) {
            g_ga[j].NextGadget = NULL;
            g_ga[j].Flags &= ~GFLG_SELECTED;
            AddGList(g_it, &g_ga[j], -1, 1, NULL);
        }
        RefreshGList(&g_ga[0], g_it, NULL, 4);
        Delay(5);
        x = 40 + things[i].x + (things[i].x < 0 ? 300 : 0);
        y = 120 + things[i].y + (things[i].y < 0 ? 110 : 0);
        move(x, y, 0);
        button(IECODE_LBUTTON);
        start(c_end);
        printf("%s: returns %d", things[i].what, job_ends(15));
        button(LUP);
        printf(" released: returned %d", job_ends(50));
        printf(" input %d", finish_events());
        printf(" layers free %d\n", layers_free());
    }
    cleanup();
    printf("end\n");
    return 0;
}
