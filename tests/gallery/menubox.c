/*
 * GalleryMenuBox - drop-downs and sub-menus whose items the program placed
 * itself (Phase 281): the box around items that start to the right of, below,
 * left of and above their origin, and boxes that do not fit on the screen.
 */

#include "gallery.h"

#define N(a) ((WORD)(sizeof(a) / sizeof((a)[0])))

struct place { const char *text; WORD left, top, width; const struct place *sub; WORD nsub; };

/* sub-menus: where the items start relative to their parent item */
static const struct place right[] = { { "Right 1", 90, 0, 70 }, { "Right 2", 90, 10, 70 } };
static const struct place below[] = { { "Below 1", 40, 7, 70 }, { "Below 2", 40, 17, 70 } };
static const struct place minus[] = { { "Minus 1", -20, -6, 70 }, { "Minus 2", -20, 4, 70 } };
static const struct place mixed[] = { { "Mixed 1", 110, -10, 70 }, { "Mixed 2", 80, 5, 60 } };
static const struct place wide[] = { { "Out at the right", 60, 0, 140 }, { "of the screen", 60, 10, 140 } };
static const struct place far[] = { { "Beyond", 200, 0, 70 } };
static const struct place deep[] = { { "Deep 1", 60, 0, 70 }, { "Deep 2", 60, 10, 70 }, { "Deep 3", 60, 20, 70 },
                                     { "Deep 4", 60, 30, 70 } };

/* ... beside, below, above and left of it without touching it */
static const struct place beside[] = { { "Beside", 130, 0, 70 } };
static const struct place under[] = { { "Under", 30, 35, 70 } };
static const struct place above[] = { { "Above", 30, -45, 70 } };
static const struct place before[] = { { "Before", -90, 0, 60 } };

static const struct place subs[] = {
    { "To the right", 0, 0, 120, right, N(right) },
    { "Below", 0, 10, 120, below, N(below) },
    { "Mixed", 0, 20, 120, mixed, N(mixed) }
};
static const struct place shifted[] = { { "Shifted 1", 12, 6, 90 }, { "Shifted 2", 12, 16, 90 } };
static const struct place left[] = { { "To the left", -16, 0, 100 }, { "Minus", -16, 10, 100, minus, N(minus) } };
static const struct place apart[] = {
    { "Beside", 40, 60, 80, beside, N(beside) },
    { "Under", 40, 70, 80, under, N(under) },
    { "Above", 40, 80, 80, above, N(above) },
    { "Before", 40, 90, 80, before, N(before) }
};
static const struct place little[] = { { "Little", 3, 2, 90 } };
static const struct place edge[] = {
    { "Wide", 0, 0, 80, wide, N(wide) },
    { "Far", 0, 10, 80, far, N(far) },
    { "Deep", 0, 200, 80, deep, N(deep) }
};
static const struct place over[] = { { "This item is wide", 0, 0, 150 } };

static const struct { const char *title; WORD left, width; const struct place *items; WORD n; } strip[] = {
    { "Subs", 0, 50, subs, N(subs) },
    { "Shifted", 60, 70, shifted, N(shifted) },
    { "Left", 140, 60, left, N(left) },
    { "Apart", 230, 60, apart, N(apart) },
    { "Little", 310, 60, little, N(little) },
    { "Edge", 460, 50, edge, N(edge) },
    { "Over", 540, 50, over, N(over) }
};

static struct Menu menus[N(strip)];
static struct MenuItem pool[40];
static struct IntuiText texts[40];
static WORD used;

static struct MenuItem *chain(const struct place *p, WORD n)
{
    struct MenuItem *first = NULL, **link = &first;
    WORD i;

    for (i = 0; i < n; i++, p++)
    {
        struct MenuItem *item = &pool[used];
        struct IntuiText *text = &texts[used++];

        text->FrontPen = 1;
        text->DrawMode = JAM1;
        text->LeftEdge = text->TopEdge = 1;
        text->IText = (UBYTE *)p->text;
        item->LeftEdge = p->left;
        item->TopEdge = p->top;
        item->Width = p->width;
        item->Height = 10;
        item->Flags = ITEMTEXT | ITEMENABLED | HIGHCOMP;
        item->ItemFill = (APTR)text;
        *link = item;
        link = &item->NextItem;
        if (p->sub)
            item->SubItem = chain(p->sub, p->nsub);
    }
    return first;
}

static UWORD pens[] = { (UWORD)~0 };

int main(void)
{
    struct Screen *scr;
    struct Window *win;
    struct IntuiMessage *msg;
    BOOL done = FALSE;
    WORD i;

    if (!gallery_open_libs())
        return 20;
    scr = OpenScreenTags(NULL, SA_LikeWorkbench, TRUE, SA_Pens, (ULONG)pens, SA_Title, (ULONG)"Menu boxes",
                         SA_Depth, 2, TAG_END);
    if (!scr)
        return 10;
    for (i = 0; i < N(strip); i++)
    {
        menus[i].NextMenu = i + 1 < N(strip) ? &menus[i + 1] : NULL;
        menus[i].LeftEdge = strip[i].left;
        menus[i].Width = strip[i].width;
        menus[i].Height = 10;
        menus[i].Flags = MENUENABLED;
        menus[i].MenuName = (BYTE *)strip[i].title;
        menus[i].FirstItem = chain(strip[i].items, strip[i].n);
    }
    win = OpenWindowTags(NULL, WA_Left, 200, WA_Top, 150, WA_Width, 200, WA_Height, 60,
                         WA_Title, (ULONG)"Menu Boxes", WA_CustomScreen, (ULONG)scr, WA_DragBar, TRUE,
                         WA_CloseGadget, TRUE, WA_Activate, TRUE, WA_NewLookMenus, TRUE,
                         WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_MENUPICK, TAG_END);
    if (!win)
        return 10;
    SetMenuStrip(win, menus);
    while (!done)
    {
        WaitPort(win->UserPort);
        while ((msg = (struct IntuiMessage *)GetMsg(win->UserPort)))
        {
            if (msg->Class == IDCMP_CLOSEWINDOW)
                done = TRUE;
            else if (msg->Class == IDCMP_MENUPICK)
            {
                printf("picked %04x\n", msg->Code);
                fflush(stdout);
            }
            ReplyMsg((struct Message *)msg);
        }
    }
    ClearMenuStrip(win);
    CloseWindow(win);
    CloseScreen(scr);
    gallery_close_libs();
    return 0;
}
