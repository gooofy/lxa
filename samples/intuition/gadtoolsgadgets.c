/*
 * GadToolsGadgets: a radio with three texts, a button and a slider of gadtools.library, in a
 * window that can be sized.  The underlined letter of each name is its key; with Shift, T
 * turns the tone down instead of up.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <intuition/gadgetclass.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <libraries/gadtools.h>

#include <clib/exec_protos.h>
#include <clib/gadtools_protos.h>
#include <clib/intuition_protos.h>

#include <stdio.h>

struct Library *GadToolsBase, *IntuitionBase;

#define LOWEST  0
#define HIGHEST 30
#define MIDDLE  15

static LONG g_tone = 7;

enum { STATION, PROGRAM, SPEAKER, MIDDLE_BUTTON, TONE, ROWS };

static struct Gadget *g_gadgets[ROWS];

static struct TagItem g_station[] = { { GTST_String, (ULONG)"Radio Lyngby" }, { GT_Underscore, '_' }, { TAG_END } };
static struct TagItem g_program[] = { { GTST_String, (ULONG)"Weather at sea" }, { GT_Underscore, '_' }, { TAG_END } };
static struct TagItem g_speaker[] = { { GTST_String, (ULONG)"Inger" }, { GT_Underscore, '_' }, { TAG_END } };
static struct TagItem g_button[] = { { GT_Underscore, '_' }, { TAG_END } };
static struct TagItem g_slider[] = {
    { GTSL_Min, LOWEST }, { GTSL_Max, HIGHEST }, { GTSL_Level, 7 },
    { GTSL_LevelFormat, (ULONG)"%2ld" }, { GTSL_MaxLevelLen, 2 }, { GTSL_LevelPlace, PLACETEXT_RIGHT },
    { GA_RelVerify, TRUE }, { GT_Underscore, '_' }, { TAG_END }
};

/* from top to bottom; the gadget's number is its place here */
static const struct
{
    ULONG kind;
    WORD width, height;
    char *name;
    ULONG flags;
    struct TagItem *tags;
} g_rows[ROWS] = {
    { STRING_KIND, 210, 14, "_Station", PLACETEXT_LEFT, g_station },
    { STRING_KIND, 210, 14, "_Program", PLACETEXT_LEFT, g_program },
    { STRING_KIND, 210, 14, "Sp_eaker", PLACETEXT_LEFT, g_speaker },
    { BUTTON_KIND, 90, 13, "_Middle", PLACETEXT_IN, g_button },
    { SLIDER_KIND, 180, 11, "_Tone", PLACETEXT_LEFT | NG_HIGHLABEL, g_slider },
};

static BOOL make_gadgets(struct Window *win, struct Gadget **list, APTR visual)
{
    struct NewGadget place = { .ng_TextAttr = win->WScreen->Font, .ng_VisualInfo = visual };
    struct Gadget *last = CreateContext(list);
    int i;

    place.ng_LeftEdge = win->BorderLeft + 96;
    place.ng_TopEdge = win->BorderTop + 8;
    for (i = 0; i < ROWS; i++)
    {
        place.ng_Width = g_rows[i].width;
        place.ng_Height = g_rows[i].height;
        place.ng_GadgetText = (STRPTR)g_rows[i].name;
        place.ng_GadgetID = i;
        place.ng_Flags = g_rows[i].flags;
        g_gadgets[i] = last = CreateGadgetA(g_rows[i].kind, last, &place, g_rows[i].tags);
        place.ng_TopEdge += g_rows[i].height + 5;
    }
    return last != NULL;
}

static void set_tone(struct Window *win, LONG tone, const char *by)
{
    if (tone < LOWEST || tone > HIGHEST)
        return;
    g_tone = tone;
    GT_SetGadgetAttrs(g_gadgets[TONE], win, NULL, GTSL_Level, tone, TAG_END);
    printf("tone %ld, by %s\n", (long)tone, by);
}

static void key(struct Window *win, UWORD letter)
{
    static const char keys[] = "spe";
    int i;

    if (letter == 't' || letter == 'T')
        set_tone(win, g_tone + (letter == 't' ? 1 : -1), "key");
    else if (letter == 'm')
        set_tone(win, MIDDLE, "key");
    for (i = 0; keys[i]; i++)
        if (letter == keys[i])
            printf("text %d by key: %s\n", i, ActivateGadget(g_gadgets[i], win, NULL) ? "active" : "not now");
}

static void gadget_used(struct Window *win, struct Gadget *gadget, UWORD code)
{
    if (gadget->GadgetID == TONE)
    {
        if ((WORD)code != g_tone)       /* GadTools says it at the end once more */
            printf("tone %d, by slider\n", (WORD)code);
        g_tone = (WORD)code;
    }
    else if (gadget->GadgetID == MIDDLE_BUTTON)
        set_tone(win, MIDDLE, "button");
    else
        printf("text %d: %s\n", gadget->GadgetID, ((struct StringInfo *)gadget->SpecialInfo)->Buffer);
}

static void watch(struct Window *win)
{
    struct IntuiMessage *msg;
    BOOL end = FALSE;

    while (!end)
    {
        WaitPort(win->UserPort);
        while ((msg = GT_GetIMsg(win->UserPort)))
        {
            struct IntuiMessage got = *msg;

            GT_ReplyIMsg(msg);
            if (got.Class == IDCMP_CLOSEWINDOW)
                end = TRUE;
            else if (got.Class == IDCMP_VANILLAKEY)
                key(win, got.Code);
            else if (got.Class == IDCMP_GADGETUP || got.Class == IDCMP_MOUSEMOVE)
                gadget_used(win, got.IAddress, got.Code);
            else if (got.Class == IDCMP_REFRESHWINDOW)
            {
                GT_BeginRefresh(win);
                GT_EndRefresh(win, TRUE);
            }
        }
    }
    printf("close\n");
}

int main(void)
{
    struct Window *win = NULL;
    struct Gadget *list = NULL;
    APTR visual = NULL;
    int rc = 20;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 37);
    if (IntuitionBase && GadToolsBase)
        win = OpenWindowTags(NULL, WA_Title, (ULONG)"Radio", WA_Width, 392, WA_InnerHeight, 128,
                             WA_MinWidth, 120, WA_MinHeight, 60,
                             WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_SizeGadget, TRUE,
                             WA_Activate, TRUE, WA_SimpleRefresh, TRUE,
                             WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | IDCMP_VANILLAKEY |
                                       STRINGIDCMP | BUTTONIDCMP | SLIDERIDCMP,
                             TAG_END);
    if (win)
    {
        visual = GetVisualInfo(win->WScreen, TAG_END);
        if (visual && make_gadgets(win, &list, visual))
        {
            AddGList(win, list, (UWORD)~0, -1, NULL);
            RefreshGList(list, win, NULL, -1);
            GT_RefreshWindow(win, NULL);
            printf("ready\n");
            watch(win);
            rc = 0;
        }
        CloseWindow(win);
        FreeGadgets(list);
        if (visual)
            FreeVisualInfo(visual);
    }
    if (GadToolsBase)
        CloseLibrary(GadToolsBase);
    if (IntuitionBase)
        CloseLibrary(IntuitionBase);
    return rc;
}
