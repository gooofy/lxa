/*
 * Probe: the menu button while a gadget of strgclass, propgclass, or a subclass of
 * them, is held or active: do the menus come, does the gadget end, what does
 * its target hear, and what the window.  In a window and in a requester.
 */
#include "reqgad.h"
#include <intuition/icclass.h>
#include <utility/tagitem.h>
#include <clib/utility_protos.h>
#include <inline/utility.h>

struct Library *UtilityBase;

static void updates(const char *what)
{
    struct IntuiMessage *m;

    printf("  %s: menus %d", what, menus());
    if (!finish_events())
        printf(" (input waits)");
    while ((m = (struct IntuiMessage *)GetMsg(g_a->UserPort))) {
        if (m->Class == IDCMP_IDCMPUPDATE) {
            const struct TagItem *t = (const struct TagItem *)m->IAddress;

            printf(" UPDATE(%s", m->Qualifier & IEQUALIFIER_REPEAT ? "interim" : "final");
            for (; t && t->ti_Tag != TAG_END; t++)
                if (t->ti_Tag == GA_ID)
                    printf(" id %ld", t->ti_Data);
                else if (t->ti_Tag == PGA_Top)
                    printf(" top %ld", t->ti_Data);
                else if (t->ti_Tag == STRINGA_TextVal)
                    printf(" \"%s\"", (char *)t->ti_Data);
            printf(")");
        } else if (m->Class & (IDCMP_GADGETUP | IDCMP_GADGETDOWN))
            printf(" %s", m->Class == IDCMP_GADGETUP ? "GADGETUP" : "GADGETDOWN");
        else
            printf(" %s(%x)", m->Class == IDCMP_MOUSEBUTTONS ? "MOUSEBUTTONS" : m->Class == IDCMP_MENUPICK ? "MENUPICK" :
                   m->Class == IDCMP_RAWKEY ? "RAWKEY" : m->Class == IDCMP_REQSET ? "REQSET" :
                   m->Class == IDCMP_REQCLEAR ? "REQCLEAR" : m->Class == IDCMP_MOUSEMOVE ? "MOUSEMOVE" : "other", m->Code);
        ReplyMsg((struct Message *)m);
    }
    printf("\n");
}

static void state(const char *what, struct Gadget *g)
{
    updates(what);
    printf("    active %d selected %d\n", (g->Activation & GACT_ACTIVEGADGET) != 0, (g->Flags & GFLG_SELECTED) != 0);
}

static void one(BOOL string, BOOL held, BOOL trap, BOOL in)
{
    struct Gadget *g;

    printf("%s, %s%s%s\n", string ? "strgclass" : "propgclass", held ? "held" : "active", trap ? ", WFLG_RMBTRAP" : "", in ? ", in a requester" : "");
    if (string)
        g = (struct Gadget *)NewObject(NULL, (STRPTR)"strgclass", GA_Left, 20, GA_Top, 30, GA_Width, 80, GA_Height, 10, GA_ID, 5,
                                       GA_RelVerify, TRUE, STRINGA_TextVal, (ULONG)"text", ICA_TARGET, ICTARGET_IDCMP, TAG_END);
    else
        g = (struct Gadget *)NewObject(NULL, (STRPTR)"propgclass", GA_Left, 20, GA_Top, 30, GA_Width, 80, GA_Height, 10, GA_ID, 5,
                                       GA_RelVerify, TRUE, PGA_Freedom, FREEHORIZ, PGA_Total, 20, PGA_Visible, 5, PGA_Top, 0,
                                       ICA_TARGET, ICTARGET_IDCMP, TAG_END);
    if (trap)
        g_a->Flags |= WFLG_RMBTRAP;
    if (in)
        Request(requester(&g_rq, 30, 30, 120, 60, g, 0), g_a);
    else {
        AddGList(g_a, g, -1, 1, NULL);
        RefreshGList(g, g_a, NULL, 1);
    }
    quiet();
    to((in ? 30 : 0) + 26, (in ? 30 : 0) + 35);
    button(IECODE_LBUTTON);
    if (!held)
        button(LUP);
    if (string)
        key(0x20);
    state("so", g);
    down();
    state("menu button", g);
    to((in ? 30 : 0) + 56, (in ? 30 : 0) + 35);
    state("moved", g);
    if (string) {
        key(0x20);
        state("key", g);
    }
    up();
    state("menu button up", g);
    if (string) {
        key(0x20);
        state("key", g);
    }
    if (held) {
        button(LUP);
        state("select button up", g);
    }
    if (in)
        EndRequest(&g_rq, g_a);
    else
        RemoveGList(g_a, g, 1);
    state("removed", g);
    g_a->Flags &= ~WFLG_RMBTRAP;
    quiet();
    DisposeObject(g);
}

int main(void)
{
    WORD i;

    if (!rg_begin())
        return 20;
    ModifyIDCMP(g_a, RG_IDCMP | IDCMP_IDCMPUPDATE);
    SetMenuStrip(g_a, &g_menu);
    for (i = 0; i < 2; i++) {
        one(TRUE, FALSE, FALSE, i);
        one(TRUE, TRUE, FALSE, i);
        one(TRUE, FALSE, TRUE, i);
        one(FALSE, TRUE, FALSE, i);
        one(FALSE, TRUE, TRUE, i);
    }
    ClearMenuStrip(g_a);
    rg_end();
    return 0;
}
