/*
 * Probe: a program's gadget in the title bar, given with WA_Gadgets, added at the end of
 * the list or at its beginning: whether a click presses it or takes the drag bar, in a
 * plain and in a GimmeZeroZero window, with GACT_TOPBORDER and without.
 */
#include "reqgad.h"

static struct Gadget g_bar = { NULL, 100, 1, 30, 8, GFLG_GADGHCOMP, 0, GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 6, NULL };

int main(void)
{
    static const char *const how[] = { "WA_Gadgets", "AddGList() at the end", "AddGList() at the beginning" };
    WORD i, k, n, place;
    struct Gadget *g;

    if (!setup())
        return 20;
    CloseWindow(g_a);
    CloseWindow(g_b);
    g_b = NULL;
    for (k = 0; k < 4; k++)
        for (i = 0; i < 3; i++) {
            g_bar.NextGadget = NULL;
            g_bar.Flags &= ~GFLG_SELECTED;
            g_bar.Activation = GACT_RELVERIFY | (k & 1 ? GACT_TOPBORDER : 0);
            g_bar.GadgetType = GTYP_BOOLGADGET | (k & 2 ? GTYP_GZZGADGET : 0);
            g_a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 40, WA_Top, 40, WA_Width, 300, WA_Height, 130, WA_Activate, TRUE,
                                 WA_DragBar, TRUE, WA_CloseGadget, TRUE, WA_DepthGadget, TRUE, WA_GimmeZeroZero, (k & 2) != 0,
                                 WA_IDCMP, RG_IDCMP, i ? TAG_IGNORE : WA_Gadgets, (ULONG)&g_bar, TAG_END);
            if (i)
                AddGList(g_a, &g_bar, i == 1 ? -1 : 0, 1, NULL);
            Delay(5);
            for (place = -1, n = 0, g = g_a->FirstGadget; g; g = g->NextGadget, n++)
                if (g == &g_bar)
                    place = n;
            quiet();
            printf("%s%s, %s: number %d in the list\n", k & 2 ? "GimmeZeroZero" : "plain", k & 1 ? ", GACT_TOPBORDER" : "", how[i], place);
            move(g_a->LeftEdge + 115, g_a->TopEdge + 5, 0);
            button(IECODE_LBUTTON);
            told("pressed");
            move(g_a->LeftEdge + 140, g_a->TopEdge + 15, IEQUALIFIER_LEFTBUTTON);
            button(LUP);
            told("released");
            printf("  window at %d,%d\n", g_a->LeftEdge, g_a->TopEdge);
            CloseWindow(g_a);
        }
    g_a = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Width, 50, WA_Height, 20, TAG_END);
    rg_end();
    return 0;
}
