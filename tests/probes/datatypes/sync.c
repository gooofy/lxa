/*
 * Probe: the notifications of a layout as a target in the same program gets them, in
 * the task that sends them: what it can read from the object then, and whether the
 * object draws when the target sends it GM_RENDER at once, as MultiView does.
 */
#include <exec/memory.h>
#include <exec/semaphores.h>
#include <intuition/icclass.h>
#include <utility/hooks.h>
#include "dtprobe.h"

struct Library *UtilityBase;

#define MAX_NOTES 24
struct note {
    LONG sync, busy, title, top, data, tags;    /* -1: tag not there */
    LONG own_task, flags, nest, gi_window, gi_requester, upd_flags, layoutproc, render, pixel,
         old_vert, old_horiz, after_vert, after_horiz;
    char task[20];
};
static struct note notes[MAX_NOTES];
static volatile LONG count;
static struct DTSpecialInfo at_sync;            /* and the gadget, when DTA_Sync came last */
static struct Gadget gadget_at_sync;
static struct Task *me;
static struct Window *win;
static Object *pic;
static BOOL draw;
static ULONG only;          /* but this one tag of the last notification */
static BOOL back;           /* the target sends the object its own notifications, as scrollers
                             * do that are its target and have it as theirs: MultiView's model */

static LONG tagdata(struct TagItem *list, ULONG tag)
{
    for (; list && list->ti_Tag != TAG_DONE; list++)
        if (list->ti_Tag == tag)
            return list->ti_Data;
    return -1;
}

ULONG __attribute__((used)) target(Class *cl, Object *o, Msg msg)
{
    if (msg->MethodID == OM_UPDATE && count < MAX_NOTES) {
        struct opUpdate *u = (struct opUpdate *)msg;
        struct DTSpecialInfo *si = (struct DTSpecialInfo *)((struct Gadget *)pic)->SpecialInfo;
        struct note *n = &notes[count];
        struct TagItem *t;
        ULONG value = 99;
        char *from = FindTask(NULL)->tc_Node.ln_Name;
        LONG i;

        n->sync = tagdata(u->opu_AttrList, DTA_Sync);
        n->busy = tagdata(u->opu_AttrList, DTA_Busy);
        n->title = tagdata(u->opu_AttrList, DTA_Title) != -1;
        n->top = tagdata(u->opu_AttrList, DTA_TopVert);
        n->data = tagdata(u->opu_AttrList, DTA_Data);
        if (n->data == (LONG)pic)
            n->data = 1;
        else if (n->data != -1 && n->data)
            n->data = 2;
        n->tags = 0;
        for (t = u->opu_AttrList; t && t->ti_Tag != TAG_DONE; t++)
            n->tags++;
        for (i = 0; i < 19 && from && from[i]; i++)
            n->task[i] = from[i];
        n->own_task = FindTask(NULL) == me;
        n->flags = si->si_Flags;
        n->nest = si->si_Lock.ss_NestCount;
        n->gi_window = u->opu_GInfo ? u->opu_GInfo->gi_Window == win : -1;
        n->gi_requester = u->opu_GInfo ? u->opu_GInfo->gi_Requester != NULL : -1;
        n->upd_flags = u->opu_Flags;
        n->old_vert = si->si_OTopVert;
        n->old_horiz = si->si_OTopHoriz;
        n->layoutproc = GetAttr(DTA_LayoutProc, pic, &value) ? value != 0 : -1;
        if (n->sync == 1) {
            at_sync = *si;
            gadget_at_sync = *(struct Gadget *)pic;
        }
        n->render = n->pixel = -1;
        if (draw && u->opu_GInfo && n->sync == 1) {
            struct RastPort *rp = ObtainGIRPort(u->opu_GInfo);
            if (rp) {
                struct gpRender r;
                r.MethodID = GM_RENDER;
                r.gpr_GInfo = u->opu_GInfo;
                r.gpr_RPort = rp;
                r.gpr_Redraw = GREDRAW_REDRAW;
                SetAPen(rp, 2);
                RectFill(rp, 12, 16, 12, 16);
                n->render = method(pic, (Msg)&r);
                n->pixel = ReadPixel(rp, 12, 16);
                ReleaseGIRPort(rp);
            }
        }
        if (back && !only)
            method(pic, msg);
        else if (back && n->sync == 1) {
            struct TagItem one[2];
            struct opUpdate mine = *u;

            one[0].ti_Tag = only;
            one[0].ti_Data = tagdata(u->opu_AttrList, only);
            one[1].ti_Tag = TAG_DONE;
            mine.opu_AttrList = one;
            method(pic, (Msg)&mine);
        }
        n->after_vert = si->si_OTopVert;
        n->after_horiz = si->si_OTopHoriz;
        count++;
        return 0;
    }
    {
        struct Hook *super = (struct Hook *)cl->cl_Super;
        return CallHookPkt(super, o, msg);
    }
}

asm("   .text\n   .even\n_target_entry:\n"
    "   move.l a1,-(sp)\n   move.l a2,-(sp)\n   move.l a0,-(sp)\n   jsr _target\n   lea 12(sp),sp\n   rts\n");
extern ULONG target_entry(void);

static void show(const char *what)
{
    LONG i;

    Delay(25);
    P_SECTION(what);
    P_LONG("notifications", count);
    for (i = 0; i < count; i++) {
        struct note *n = &notes[i];

        P_LONG("number", i + 1);
        P_STR("  task", n->own_task ? "the program's" : n->task);
        P_LONG("  tags", n->tags);
        P_LONG("  DTA_Sync", n->sync);
        P_LONG("  DTA_Busy", n->busy);
        P_LONG("  DTA_Title is there", n->title);
        P_LONG("  DTA_TopVert", n->top);
        P_LONG("  DTA_Data (1: the object)", n->data);
        P_HEX("  opu_Flags", n->upd_flags);
        P_LONG("  GadgetInfo of the window", n->gi_window);
        P_LONG("  with a requester", n->gi_requester);
        P_HEX("  si_Flags", n->flags);
        P_LONG("  si_Lock nested", n->nest);
        P_LONG("  DTA_LayoutProc", n->layoutproc);
        P_LONG("  OTopVert", n->old_vert);
        P_LONG("  OTopHoriz", n->old_horiz);
        P_LONG("  GM_RENDER", n->render);
        P_LONG("  OTopVert then", n->after_vert);
        P_LONG("  OTopHoriz then", n->after_horiz);
        P_LONG("  the picture is there", n->pixel == -1 ? -1 : n->pixel != 2);
    }
    if (at_sync.si_Flags) {
        struct Gadget *g = &gadget_at_sync;

        P_LONG("the object at DTA_Sync: TopVert", at_sync.si_TopVert);
        P_LONG("  VisVert", at_sync.si_VisVert);
        P_LONG("  TotVert", at_sync.si_TotVert);
        P_LONG("  OTopVert", at_sync.si_OTopVert);
        P_LONG("  VertUnit", at_sync.si_VertUnit);
        P_LONG("  TopHoriz", at_sync.si_TopHoriz);
        P_LONG("  VisHoriz", at_sync.si_VisHoriz);
        P_LONG("  TotHoriz", at_sync.si_TotHoriz);
        P_LONG("  OTopHoriz", at_sync.si_OTopHoriz);
        P_LONG("  HorizUnit", at_sync.si_HorizUnit);
        P_BYTES("  LeftEdge to Height", &g->LeftEdge, 8);
        P_HEX("  Flags", g->Flags);
        P_HEX("  Activation", g->Activation);
        P_HEX("  GadgetType", g->GadgetType);
        P_NULL("  GadgetRender", g->GadgetRender);
        P_NULL("  SelectRender", g->SelectRender);
        P_NULL("  GadgetText", g->GadgetText);
        P_BOOL("  MutualExclude is set", g->MutualExclude != 0);
        P_LONG("  GadgetID", g->GadgetID);
        P_NULL("  UserData", g->UserData);
        at_sync.si_Flags = 0;
    }
    for (i = 0; i < (LONG)sizeof(notes); i++)
        ((UBYTE *)notes)[i] = 0;
    count = 0;
}

static void tops(const char *what)
{
    struct DTSpecialInfo *si = (struct DTSpecialInfo *)((struct Gadget *)pic)->SpecialInfo;

    P_SECTION(what);
    P_LONG("TopVert", si->si_TopVert);
    P_LONG("  before", si->si_OTopVert);
    P_LONG("TopHoriz", si->si_TopHoriz);
    P_LONG("  before", si->si_OTopHoriz);
}

static ULONG set2(ULONG tag1, ULONG data1, ULONG tag2, ULONG data2)
{
    struct TagItem t[3];

    t[0].ti_Tag = tag1; t[0].ti_Data = data1;
    t[1].ti_Tag = tag2; t[1].ti_Data = data2;
    t[2].ti_Tag = TAG_DONE;
    return SetDTAttrsA(pic, win, NULL, t);
}

/* a picture that is laid out and not drawn: which attributes make it draw */
static void first_drawing(Object *tell)
{
    static const struct { const char *name; ULONG tag; LONG data; BOOL back, update; } c[] = {
        { "nothing", TAG_IGNORE, 0, FALSE }, { "GA_ID", GA_ID, 7, FALSE },
        { "DTA_TopVert 0", DTA_TopVert, 0, FALSE }, { "DTA_TopHoriz 0", DTA_TopHoriz, 0, FALSE },
        { "DTA_TopVert 1", DTA_TopVert, 1, FALSE }, { "DTA_Sync", DTA_Sync, TRUE, FALSE },
        { "DTA_VisibleVert 16", DTA_VisibleVert, 16, FALSE },
        { "DTA_VisibleVert 15", DTA_VisibleVert, 15, FALSE },
        { "DTA_TotalVert 24", DTA_TotalVert, 24, FALSE },
        { "DTA_VisibleHoriz 30", DTA_VisibleHoriz, 30, FALSE },
        { "DTA_TotalHoriz 40", DTA_TotalHoriz, 40, FALSE },
        { "DTA_VertUnit 1", DTA_VertUnit, 1, FALSE },
        { "DTA_HorizUnit 1", DTA_HorizUnit, 1, FALSE },
        { "DTA_NominalVert 24", DTA_NominalVert, 24, FALSE },
        { "OM_UPDATE: DTA_VisibleVert 16", DTA_VisibleVert, 16, FALSE, TRUE },
        { "OM_UPDATE: nothing", TAG_IGNORE, 0, FALSE, TRUE }, { "OM_UPDATE: GA_ID", GA_ID, 7, FALSE, TRUE },
        { "OM_UPDATE: DTA_TopVert 0", DTA_TopVert, 0, FALSE, TRUE },
        { "OM_UPDATE: DTA_TopVert 1", DTA_TopVert, 1, FALSE, TRUE },
        { "OM_UPDATE: DTA_Sync", DTA_Sync, TRUE, FALSE, TRUE },
        { "OM_UPDATE: DTA_Sync FALSE", DTA_Sync, FALSE, FALSE, TRUE },
        { "OM_UPDATE: DTA_Busy FALSE", DTA_Busy, FALSE, FALSE, TRUE },
        { "the notifications come back", 0, 0, TRUE },
        { "of the last one GA_ID", 0, GA_ID, TRUE }, { "DTA_Data", 0, DTA_Data, TRUE },
        { "DTA_TopVert", 0, DTA_TopVert, TRUE }, { "DTA_VisibleVert", 0, DTA_VisibleVert, TRUE },
        { "DTA_TotalVert", 0, DTA_TotalVert, TRUE }, { "DTA_TopHoriz", 0, DTA_TopHoriz, TRUE },
        { "DTA_VisibleHoriz", 0, DTA_VisibleHoriz, TRUE }, { "DTA_TotalHoriz", 0, DTA_TotalHoriz, TRUE },
        { "DTA_Sync", 0, DTA_Sync, TRUE }, { "DTA_Busy", 0, DTA_Busy, TRUE } };
    LONG i, on;
    ULONG r;

    for (i = 0; i < (LONG)(sizeof(c) / sizeof(c[0])); i++) {
        struct TagItem t[] = { { GA_Left, 10 }, { GA_Top, 14 }, { GA_Width, 30 }, { GA_Height, 16 },
            { ICA_TARGET, (ULONG)tell }, { TAG_DONE, 0 } };
        struct DTSpecialInfo *si;

        P_SECTION(c[i].name);
        make_ilbm("T:sync.ilbm", F_PLAIN | F_PACKED | F_TEXTS);
        if (!(pic = load("T:sync.ilbm", GA_ID, 7)))
            continue;
        si = (struct DTSpecialInfo *)((struct Gadget *)pic)->SpecialInfo;
        SetDTAttrsA(pic, NULL, NULL, t);
        SetAPen(win->RPort, 2);
        RectFill(win->RPort, 10, 14, 39, 29);
        back = c[i].back;
        only = back ? c[i].data : 0;
        AddDTObject(win, NULL, pic, -1);
        Delay(25);
        back = FALSE;
        for (on = 0; on < 2; on++) {
            if (c[i].tag) {
                struct TagItem one[] = { { c[i].tag, c[i].data }, { TAG_DONE, 0 } };
                struct opUpdate u;

                u.MethodID = OM_UPDATE;
                u.opu_AttrList = one;
                u.opu_GInfo = NULL;     /* DoDTMethodA() fills it in */
                u.opu_Flags = 0;
                r = c[i].update ? DoDTMethodA(pic, win, NULL, (Msg)&u) : SetDTAttrsA(pic, win, NULL, one);
                P_LONG("result", r);
            }
            P_LONG("drawn", ReadPixel(win->RPort, 12, 16) != 2);
            P_LONG("  OTopVert", si->si_OTopVert);
            P_LONG("  OTopHoriz", si->si_OTopHoriz);
            RectFill(win->RPort, 10, 14, 39, 29);
        }
        RemoveDTObject(win, pic);
        if (c[i].tag) {
            struct TagItem one[] = { { c[i].tag, c[i].data }, { TAG_DONE, 0 } };

            P_LONG("result without a window", SetDTAttrsA(pic, NULL, NULL, one));
        }
        DisposeDTObject(pic);
        count = 0;
    }
}

int main(void)
{
    struct gpLayout gpl;
    Class *cl;
    Object *tell;
    LONG i;

    me = FindTask(NULL);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    DataTypesBase = OpenLibrary((STRPTR)"datatypes.library", 39);
    UtilityBase = OpenLibrary((STRPTR)"utility.library", 37);
    if (!GfxBase || !IntuitionBase || !DataTypesBase || !UtilityBase)
        return 20;
    cl = MakeClass(NULL, (STRPTR)"modelclass", NULL, 0, 0);
    if (!cl)
        return 20;
    cl->cl_Dispatcher.h_Entry = (HOOKFUNC)target_entry;
    tell = NewObjectA(cl, NULL, NULL);
    {
        struct TagItem wt[] = { { WA_Left, 0 }, { WA_Top, 12 }, { WA_Width, 90 }, { WA_Height, 60 },
            { WA_Title, (ULONG)"P" }, { WA_SimpleRefresh, TRUE }, { TAG_DONE, 0 } };
        win = OpenWindowTagList(NULL, wt);
    }
    make_ilbm("T:sync.ilbm", F_PLAIN | F_PACKED | F_TEXTS);
    if (!tell || !win || !(pic = load("T:sync.ilbm", GA_ID, 7)))
        return 20;
    tops("loaded");
    {
        struct TagItem t[] = { { GA_Left, 10 }, { GA_Top, 14 }, { GA_Width, 30 }, { GA_Height, 16 },
            { ICA_TARGET, (ULONG)tell }, { TAG_DONE, 0 } };
        SetDTAttrsA(pic, NULL, NULL, t);
    }
    AddDTObject(win, NULL, pic, -1);
    show("AddDTObject");

    draw = TRUE;
    set2(GA_Width, 32, TAG_IGNORE, 0);
    gpl.MethodID = GM_LAYOUT;
    gpl.gpl_GInfo = NULL;
    gpl.gpl_Initial = FALSE;
    P_LONG("GM_LAYOUT", DoDTMethodA(pic, win, NULL, (Msg)&gpl));
    show("a layout, drawn at DTA_Sync");

    gpl.gpl_Initial = TRUE;
    P_LONG("GM_LAYOUT", DoDTMethodA(pic, win, NULL, (Msg)&gpl));
    show("the same with gpl_Initial");

    /* the second one comes while the process of the first has not begun */
    Forbid();
    DoDTMethodA(pic, win, NULL, (Msg)&gpl);
    gpl.gpl_Initial = FALSE;
    DoDTMethodA(pic, win, NULL, (Msg)&gpl);
    Permit();
    show("two layouts at once");

    for (i = 0; i < 2; i++) {
        gpl.MethodID = DTM_ASYNCLAYOUT;
        gpl.gpl_GInfo = NULL;
        gpl.gpl_Initial = i;
        DoDTMethodA(pic, win, NULL, (Msg)&gpl);
        show(i ? "DTM_ASYNCLAYOUT of the program, gpl_Initial" : "DTM_ASYNCLAYOUT of the program");
    }

    tops("before scrolling");
    set2(DTA_TopVert, 2, TAG_IGNORE, 0);
    tops("TopVert 2");
    set2(DTA_TopVert, 4, DTA_TopHoriz, 3);
    tops("TopVert 4, TopHoriz 3");
    set2(DTA_TopVert, 4, TAG_IGNORE, 0);
    tops("TopVert 4 again");
    set2(DTA_TopVert, 1000, TAG_IGNORE, 0);
    tops("TopVert 1000");
    RefreshDTObjectA(pic, win, NULL, NULL);
    tops("RefreshDTObjects");
    gpl.MethodID = DTM_PROCLAYOUT;
    gpl.gpl_GInfo = NULL;
    gpl.gpl_Initial = TRUE;
    DoDTMethodA(pic, win, NULL, (Msg)&gpl);
    tops("DTM_PROCLAYOUT");
    RefreshDTObjectA(pic, win, NULL, NULL);
    tops("RefreshDTObjects");
    gpl.MethodID = DTM_ASYNCLAYOUT;
    gpl.gpl_GInfo = NULL;
    DoDTMethodA(pic, win, NULL, (Msg)&gpl);
    tops("DTM_ASYNCLAYOUT");
    show("scrolled");

    i = RemoveDTObject(win, pic);
    P_BOOL("RemoveDTObject", i >= 0);
    show("removed");
    {
        struct TagItem ti[] = { { DTA_TopVert, 1 }, { TAG_DONE, 0 } };

        SetDTAttrsA(pic, NULL, NULL, ti);
        tops("TopVert 1 without a window");
        ti[0].ti_Data = 3;
        SetDTAttrsA(pic, NULL, NULL, ti);
        tops("TopVert 3 without a window");
    }

    DisposeDTObject(pic);
    draw = FALSE;
    first_drawing(tell);
    DisposeObject(tell);
    FreeClass(cl);
    CloseWindow(win);
    DeleteFile((STRPTR)"T:sync.ilbm");
    CloseLibrary(UtilityBase);
    CloseLibrary(DataTypesBase);
    CloseLibrary((struct Library *)IntuitionBase);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
