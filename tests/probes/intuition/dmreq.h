/*
 * dmreq.h - for the probes about SetDMRequest(): a requester, and what the
 * window hears.
 */
#ifndef LXA_DMREQ_H
#define LXA_DMREQ_H

#include "menusess.h"

static struct Requester g_dm;
static struct Gadget g_gad = { NULL, 5, 5, 20, 10, GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_ENDGADGET,
                               GTYP_REQGADGET | GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 1, NULL };

static struct Requester *init(struct Requester *r, UWORD flags)
{
    InitRequester(r);
    r->LeftEdge = 30;
    r->TopEdge = 30;
    r->Width = 60;
    r->Height = 25;
    r->Flags = flags;
    r->BackFill = 1;
    r->ReqGadget = &g_gad;
    return r;
}

static void heard(void)
{
    struct IntuiMessage *m;

    while ((m = (struct IntuiMessage *)GetMsg(g_a->UserPort))) {
        printf("  %s %04x\n", m->Class == IDCMP_MENUPICK ? "MENUPICK" : m->Class == IDCMP_MOUSEBUTTONS ? "MOUSEBUTTONS" :
               m->Class == IDCMP_REQSET ? "REQSET" : m->Class == IDCMP_REQCLEAR ? "REQCLEAR" :
               m->Class == IDCMP_REQVERIFY ? "REQVERIFY" : m->Class == IDCMP_MENUVERIFY ? "MENUVERIFY" :
               m->Class == IDCMP_GADGETUP ? "GADGETUP" : m->Class == IDCMP_RAWKEY ? "RAWKEY" : "other", m->Code);
        ReplyMsg((struct Message *)m);
    }
}

#endif
