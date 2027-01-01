/*
 * SimpleGTGadget: an order for coffee: a number, a cycle gadget, a check box and a button
 * of gadtools.library, which the window has from the start.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <libraries/gadtools.h>

#include <clib/exec_protos.h>
#include <clib/gadtools_protos.h>
#include <clib/intuition_protos.h>

#include <stdio.h>

struct Library *GadToolsBase, *IntuitionBase;

enum { GRAMS = 11, ROAST, GROUND, BUY };

static STRPTR g_roasts[] = { (STRPTR)"light", (STRPTR)"medium", (STRPTR)"dark", (STRPTR)"black", NULL };

static struct
{
    LONG grams, roast, ground;
} g_order = { 250, 0, FALSE };

/* The heights follow the font, the widths are for letters 8 wide; GadTools gives a check box
 * its own size.  Each call gives the last gadget and gets the new one; after a failure all
 * of them give NULL. */
static struct Gadget *make_gadgets(struct Gadget **list, struct Screen *scr, APTR visual)
{
    WORD font = scr->Font->ta_YSize;
    struct NewGadget place = { .ng_TextAttr = scr->Font, .ng_VisualInfo = visual, .ng_LeftEdge = 70 };
    struct Gadget *last = CreateContext(list);

    place.ng_TopEdge = scr->WBorTop + font + 1 + 7;     /* below the title bar */
    place.ng_Width = 76;
    place.ng_Height = font + 6;
    place.ng_GadgetText = (STRPTR)"Grams";
    place.ng_GadgetID = GRAMS;
    last = CreateGadget(INTEGER_KIND, last, &place, GTIN_Number, g_order.grams, GTIN_MaxChars, 5, TAG_END);

    place.ng_TopEdge += font + 11;
    place.ng_Width = 130;
    place.ng_Height = font + 7;
    place.ng_GadgetText = (STRPTR)"Roast";
    place.ng_GadgetID = ROAST;
    last = CreateGadget(CYCLE_KIND, last, &place, GTCY_Labels, (ULONG)g_roasts, TAG_END);

    place.ng_TopEdge += font + 12;
    place.ng_GadgetText = (STRPTR)"as powder";
    place.ng_GadgetID = GROUND;
    place.ng_Flags = PLACETEXT_RIGHT;
    last = CreateGadget(CHECKBOX_KIND, last, &place, GTCB_Checked, g_order.ground, TAG_END);

    place.ng_LeftEdge = 148;
    place.ng_TopEdge += font + 10;
    place.ng_Width = 84;
    place.ng_Height = font + 8;
    place.ng_GadgetText = (STRPTR)"Buy";
    place.ng_GadgetID = BUY;
    place.ng_Flags = PLACETEXT_IN;
    return CreateGadget(BUTTON_KIND, last, &place, TAG_END);
}

static void changed(struct Gadget *gadget, UWORD code)
{
    switch (gadget->GadgetID)
    {
        case GRAMS:
            g_order.grams = ((struct StringInfo *)gadget->SpecialInfo)->LongInt;
            printf("grams: %ld\n", (long)g_order.grams);
            break;
        case ROAST:
            g_order.roast = code;
            printf("roast: %s\n", g_roasts[code]);
            break;
        case GROUND:
            g_order.ground = (gadget->Flags & GFLG_SELECTED) != 0;
            printf("powder: %s\n", g_order.ground ? "yes" : "no");
            break;
        case BUY:
            printf("bought: %ld g, %s, %s\n", (long)g_order.grams, g_roasts[g_order.roast], g_order.ground ? "powder" : "beans");
            break;
    }
}

static void watch(struct Window *win)
{
    struct IntuiMessage *msg;
    struct Gadget *gadget;
    ULONG class = 0;
    UWORD code;

    while (class != IDCMP_CLOSEWINDOW)
    {
        WaitPort(win->UserPort);
        while (class != IDCMP_CLOSEWINDOW && (msg = GT_GetIMsg(win->UserPort)))
        {
            class = msg->Class;
            code = msg->Code;
            gadget = msg->IAddress;
            GT_ReplyIMsg(msg);
            if (class == IDCMP_GADGETUP)
                changed(gadget, code);
            else if (class == IDCMP_REFRESHWINDOW)
            {
                GT_BeginRefresh(win);
                GT_EndRefresh(win, TRUE);
            }
        }
    }
}

int main(void)
{
    struct Screen *scr = NULL;
    struct Window *win = NULL;
    struct Gadget *list = NULL;
    APTR visual = NULL;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 37);
    if (IntuitionBase && GadToolsBase)
        scr = LockPubScreen(NULL);
    if (scr)
        visual = GetVisualInfo(scr, TAG_END);
    if (visual && make_gadgets(&list, scr, visual))
        win = OpenWindowTags(NULL, WA_PubScreen, (ULONG)scr, WA_Title, (ULONG)"Coffee",
                             WA_Width, 250, WA_InnerHeight, 56 + 4 * scr->Font->ta_YSize, WA_Gadgets, (ULONG)list,
                             WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_Activate, TRUE,
                             WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | CYCLEIDCMP | INTEGERIDCMP |
                                       CHECKBOXIDCMP | BUTTONIDCMP,
                             TAG_END);
    if (win)
    {
        GT_RefreshWindow(win, NULL);
        watch(win);
        CloseWindow(win);
    }
    FreeGadgets(list);
    if (visual)
        FreeVisualInfo(visual);
    if (scr)
        UnlockPubScreen(NULL, scr);
    if (GadToolsBase)
        CloseLibrary(GadToolsBase);
    if (IntuitionBase)
        CloseLibrary(IntuitionBase);
    return win ? 0 : 20;
}
