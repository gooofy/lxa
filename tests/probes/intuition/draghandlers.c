/*
 * Probe: what input handlers ahead of Intuition (priority 51) and behind it (49)
 * see of the mouse while the user drags a window further than it can go, and
 * where Intuition says that the pointer is then.
 */
#include "menusess.h"

struct Seen {
    UBYTE class;
    UWORD code, qual;
    WORD x, y, px, py;
};

struct Tap {
    struct Interrupt is;
    volatile WORD n;
    struct Seen seen[20];
};

static struct Tap g_ahead, g_behind;

/* a0 = event list, a1 = is_Data */
__attribute__((used)) struct InputEvent *tap_c(struct InputEvent *events, struct Tap *t)
{
    struct InputEvent *ie;

    for (ie = events; ie; ie = ie->ie_NextEvent)
        if ((ie->ie_Class == IECLASS_RAWMOUSE || ie->ie_Class == IECLASS_POINTERPOS ||
             ie->ie_Class == IECLASS_NEWPOINTERPOS || ie->ie_Class == IECLASS_RAWKEY) && t->n < 20) {
            struct Seen *s = &t->seen[t->n++];

            s->class = ie->ie_Class;
            s->code = ie->ie_Code;
            s->qual = ie->ie_Qualifier & (IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON);
            if (ie->ie_Class != IECLASS_NEWPOINTERPOS) {        /* an address there */
                s->x = ie->ie_X;
                s->y = ie->ie_Y;
            }
            s->px = g_s->MouseX;
            s->py = g_s->MouseY;
        }
    return events;
}

void tap(void);
__asm__("    .text\n    .even\n    .globl _tap\n_tap:\n    move.l %a1,-(%sp)\n    move.l %a0,-(%sp)\n"
        "    jsr _tap_c\n    addq.l #8,%sp\n    rts\n");

static void add(struct Tap *t, BYTE pri)
{
    t->is.is_Node.ln_Type = NT_INTERRUPT;
    t->is.is_Node.ln_Pri = pri;
    t->is.is_Node.ln_Name = (char *)"probe";
    t->is.is_Data = t;
    t->is.is_Code = (void (*)())tap;
}

static void handler(UWORD command, struct Tap *t)
{
    g_req[0]->io_Command = command;
    g_req[0]->io_Data = &t->is;
    DoIO((struct IORequest *)g_req[0]);
}

static void relative(WORD x, WORD y)
{
    event(IECLASS_RAWMOUSE, IECODE_NOBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, x, y);
    Delay(3);
}

static void show(const char *what, struct Tap *t)
{
    WORD i;

    printf("%s\n", what);
    for (i = 0; i < t->n; i++)
        printf("  %d %02x %04x: %d,%d, pointer %d,%d\n", t->seen[i].class, t->seen[i].code, t->seen[i].qual,
               t->seen[i].x, t->seen[i].y, t->seen[i].px, t->seen[i].py);
    t->n = 0;
}

int main(void)
{
    if (!setup())
        return 20;
    add(&g_ahead, 51);
    add(&g_behind, 49);
    handler(IND_ADDHANDLER, &g_ahead);
    handler(IND_ADDHANDLER, &g_behind);
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    event(IECLASS_RAWKEY, 0x20 | IECODE_UP_PREFIX, 0, 0, 0);
    move(40, 62, 0);
    button(IECODE_LBUTTON);
    relative(20, 0);
    relative(-300, -200);
    relative(10, 0);
    relative(300, 0);
    move(1, 1, IEQUALIFIER_LEFTBUTTON);
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    printf("input goes on %d\n", finish_events());
    handler(IND_REMHANDLER, &g_ahead);
    handler(IND_REMHANDLER, &g_behind);
    show("ahead of Intuition", &g_ahead);
    show("behind it", &g_behind);
    printf("window at %d,%d, pointer %d,%d\n", g_a->LeftEdge, g_a->TopEdge, g_s->MouseX, g_s->MouseY);
    cleanup();
    return 0;
}
