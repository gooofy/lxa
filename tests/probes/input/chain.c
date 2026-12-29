/*
 * Probe: an input handler makes several events of one.  Which of them does a
 * handler behind Intuition see, and which does the window hear of?
 */
#include "../intuition/menusess.h"

#define MARK 0x4000             /* in ie_Qualifier: the left button, which nobody presses here */

struct Seen {
    UBYTE class;
    UWORD code;
};

static struct Seen g_seen[40];
static volatile WORD g_n_seen, g_calls;
static const UBYTE *volatile g_plan;    /* classes, 0 at the end */
static struct InputEvent g_chain[6];

/* a0 = event list */
__attribute__((used)) struct InputEvent *ahead_c(struct InputEvent *events)
{
    const UBYTE *plan = g_plan;
    WORD i;

    if (!events || events->ie_Class != IECLASS_RAWKEY || !plan || (events->ie_Code & IECODE_UP_PREFIX))
        return events;
    g_plan = NULL;
    for (i = 0; plan[i]; i++) {
        g_chain[i] = *events;
        g_chain[i].ie_Class = plan[i];
        g_chain[i].ie_SubClass = 0;
        g_chain[i].ie_Code = plan[i] == IECLASS_RAWMOUSE ? IECODE_NOBUTTON : 0x20 + i;
        g_chain[i].ie_Qualifier = MARK | (plan[i] == IECLASS_RAWMOUSE ? IEQUALIFIER_RELATIVEMOUSE : 0);
        g_chain[i].ie_X = g_chain[i].ie_Y = 0;
        g_chain[i].ie_NextEvent = plan[i + 1] ? &g_chain[i + 1] : NULL;
    }
    return g_chain;
}

__attribute__((used)) struct InputEvent *behind_c(struct InputEvent *events)
{
    struct InputEvent *ie;
    BOOL ours = FALSE;

    for (ie = events; ie; ie = ie->ie_NextEvent)
        if ((ie->ie_Qualifier & MARK) && g_n_seen < 40) {
            ours = TRUE;
            g_seen[g_n_seen].class = ie->ie_Class;
            g_seen[g_n_seen++].code = ie->ie_Code;
        }
    g_calls += ours;
    return events;
}

void ahead(void);
void behind(void);
__asm__("    .text\n    .even\n    .globl _ahead\n_ahead:\n    move.l %a0,-(%sp)\n    jsr _ahead_c\n    addq.l #4,%sp\n    rts\n"
        "    .globl _behind\n_behind:\n    move.l %a0,-(%sp)\n    jsr _behind_c\n    addq.l #4,%sp\n    rts\n");

static struct Interrupt g_ahead, g_behind;

static void handler(UWORD command, struct Interrupt *is, void (*code)(void), BYTE pri)
{
    is->is_Node.ln_Type = NT_INTERRUPT;
    is->is_Node.ln_Pri = pri;
    is->is_Code = code;
    g_req[0]->io_Command = command;
    g_req[0]->io_Data = is;
    DoIO((struct IORequest *)g_req[0]);
}

static void one(const UBYTE *plan)
{
    WORD i;

    printf("made");
    for (i = 0; plan[i]; i++)
        printf(" %d", plan[i]);
    g_n_seen = g_calls = 0;
    g_plan = plan;
    event(IECLASS_RAWKEY, 0x10, 0, 0, 0);
    Delay(5);
    finish_events();
    printf(", behind: %d calls", g_calls);
    for (i = 0; i < g_n_seen; i++)
        printf(" %d/%02x", g_seen[i].class, g_seen[i].code);
    printf("\n");
    messages();
}

int main(void)
{
    static const UBYTE plans[][6] = {
        { IECLASS_TIMER },
        { IECLASS_RAWKEY },
        { IECLASS_TIMER, IECLASS_RAWKEY },
        { IECLASS_RAWKEY, IECLASS_TIMER },
        { IECLASS_RAWKEY, IECLASS_RAWKEY },
        { IECLASS_TIMER, IECLASS_RAWKEY, IECLASS_TIMER, IECLASS_RAWMOUSE, IECLASS_TIMER },
        { IECLASS_RAWMOUSE, IECLASS_RAWMOUSE },
        { IECLASS_EVENT, IECLASS_RAWKEY },
        { IECLASS_GADGETDOWN, IECLASS_RAWKEY, IECLASS_DISKINSERTED },
        { IECLASS_RAWKEY, IECLASS_NEWPREFS, IECLASS_RAWKEY },
        { IECLASS_NULL + 0x13, IECLASS_RAWKEY },
    };
    WORD i;

    if (!setup())
        return 20;
    messages();
    handler(IND_ADDHANDLER, &g_ahead, ahead, 51);
    handler(IND_ADDHANDLER, &g_behind, behind, 49);
    for (i = 0; i < sizeof(plans) / sizeof(plans[0]); i++)
        one(plans[i]);
    handler(IND_REMHANDLER, &g_ahead, ahead, 51);
    handler(IND_REMHANDLER, &g_behind, behind, 49);
    cleanup();
    return 0;
}
