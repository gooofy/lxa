/*
 * Probe: string gadgets in a requester: the cursor after a click, typing, Tab, Return, a
 * click on another gadget, beside all of them in the requester, and on the window beside
 * it; an integer gadget; the menu button; ActivateGadget() with and without
 * the requester; EndRequest() while one is active.
 */
#include "reqgad.h"

static UBYTE g_b1[24], g_b2[24], g_b3[24], g_u[24];
static struct StringInfo g_s1 = { g_b1, g_u, 0, 20 }, g_s2 = { g_b2, NULL, 0, 20 }, g_s3 = { g_b3, g_u, 0, 20 };
static struct Gadget g_num = { NULL, 20, 40, 60, 10, GFLG_GADGHCOMP | GFLG_TABCYCLE, GACT_RELVERIFY | GACT_LONGINT, GTYP_REQGADGET | GTYP_STRGADGET,
                               NULL, NULL, NULL, 0, &g_s3, 3, NULL };
static struct Gadget g_two = { &g_num, 20, 25, 60, 10, GFLG_GADGHCOMP | GFLG_TABCYCLE, GACT_RELVERIFY | GACT_IMMEDIATE, GTYP_REQGADGET | GTYP_STRGADGET,
                               NULL, NULL, NULL, 0, &g_s2, 2, NULL };
static struct Gadget g_one = { &g_two, 20, 10, 60, 10, GFLG_GADGHCOMP | GFLG_TABCYCLE, GACT_RELVERIFY | GACT_IMMEDIATE | GACT_FOLLOWMOUSE, GTYP_REQGADGET | GTYP_STRGADGET,
                               NULL, NULL, NULL, 0, &g_s1, 1, NULL };
static struct Gadget g_yes = { &g_one, 90, 10, 20, 10, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_REQGADGET | GTYP_BOOLGADGET,
                               NULL, NULL, NULL, 0, NULL, 9, NULL };

/* the cursor's columns: the row under the letters is pen 0 but for it */
static void cursor(const struct Gadget *g)
{
    WORD x, a = -1, b = -1, y = 40 + 30 + g->TopEdge + 7;

    WaitBlit();
    for (x = 0; x < g->Width; x++)
        if (ReadPixel(&g_s->RastPort, 40 + 30 + 20 + x, y) == 3) {
            if (a < 0)
                a = x;
            b = x;
        }
    printf(" %d-%d", a, b);
}

static void state(const char *what)
{
    told(what);
    printf("    \"%s\" %d %d%d, \"%s\" %d %d%d, \"%s\" %ld %d %d%d cursors", g_b1, g_s1.BufferPos, (g_one.Flags & GFLG_SELECTED) != 0,
           (g_one.Activation & GACT_ACTIVEGADGET) != 0, g_b2, g_s2.BufferPos, (g_two.Flags & GFLG_SELECTED) != 0,
           (g_two.Activation & GACT_ACTIVEGADGET) != 0, g_b3, g_s3.LongInt,
           g_s3.BufferPos, (g_num.Flags & GFLG_SELECTED) != 0, (g_num.Activation & GACT_ACTIVEGADGET) != 0);
    cursor(&g_one);
    cursor(&g_two);
    cursor(&g_num);
    printf("\n");
}

static void fresh(const char *what, UWORD flags)
{
    printf("%s\n", what);
    strcpy((char *)g_b1, "abcdef");
    strcpy((char *)g_b2, "xyz");
    strcpy((char *)g_b3, "42");
    g_s1.BufferPos = g_s2.BufferPos = g_s3.BufferPos = 0;
    g_s3.LongInt = 42;
    to(200, 130);
    Request(requester(&g_rq, 30, 30, 120, 60, &g_yes, flags), g_a);
    quiet();
}

static void click(const char *what, WORD x, WORD y)
{
    char t[60];

    to(x, y);
    button(IECODE_LBUTTON);
    sprintf(t, "%s, press", what);
    state(t);
    button(LUP);
    sprintf(t, "%s, release", what);
    state(t);
}

static void over(void)
{
    if (g_a->FirstRequest)
        EndRequest(&g_rq, g_a);
    state("end");
    key(0x20);
    told("key");
    if (!finish_events())
        printf("input hangs\n");
}

int main(void)
{
    WORD i;

    if (!rg_begin())
        return 20;
    for (i = 0; i < 2; i++) {
        fresh(i ? "NOISYREQ" : "ordinary", i ? NOISYREQ : 0);
        state("shown");
        click("third letter", 30 + 20 + 20, 30 + 14);

        key(0x20);
        state("key a");
        click("behind the text", 30 + 20 + 55, 30 + 14);
        key(0x21);
        state("key s");
        key(0x42);
        state("Tab");
        key(0x20);
        key(0x42);
        state("a, Tab");
        key(0x02);
        key(0x20);
        state("2, a in the number");
        key(0x44);
        state("Return");
        key(0x20);
        state("key without an active one");
        click("the number", 30 + 20 + 12, 30 + 44);
        click("the boolean one", 30 + 95, 30 + 14);
        key(0x20);
        state("key");
        click("the second", 30 + 20 + 12, 30 + 29);
        click("beside all in the requester", 30 + 100, 30 + 45);
        key(0x20);
        state("key");
        click("the second", 30 + 20 + 12, 30 + 29);
        click("the window beside it", 200, 100);
        key(0x20);
        state("key");
        click("the second", 30 + 20 + 12, 30 + 29);
        down();
        state("menu button");
        up();
        state("menu button up");
        over();
    }
    fresh("ActivateGadget()", 0);
    printf("  without the requester %ld\n", ActivateGadget(&g_one, g_a, NULL));
    state("so");
    key(0x20);
    state("key");
    printf("  with it %ld\n", ActivateGadget(&g_one, g_a, &g_rq));
    state("so");
    key(0x20);
    state("key");
    printf("  the second %ld\n", ActivateGadget(&g_two, g_a, &g_rq));
    state("so");
    key(0x44);
    state("Return");
    printf("  the second %ld\n", ActivateGadget(&g_two, g_a, &g_rq));
    over();
    printf("  requester not shown %ld\n", ActivateGadget(&g_two, g_a, &g_rq));
    state("so");
    key(0x20);
    state("key");
    for (i = 0; i < 4; i++) {
        static const char *how[] = { "Return", "Tab", "a click beside it", "the menu button" };

        g_two.Activation |= GACT_ENDGADGET;
        printf("GACT_ENDGADGET, %s\n", how[i]);
        fresh("  shown", 0);
        click("the second", 30 + 20 + 12, 30 + 29);
        if (i == 0)
            key(0x44);
        else if (i == 1)
            key(0x42);
        else if (i == 2)
            click("beside", 30 + 100, 30 + 45);
        else {
            down();
            up();
        }
        state(how[i]);
        printf("  requester %d\n", g_a->FirstRequest != NULL);
        g_two.Activation &= ~GACT_ENDGADGET;
        over();
    }
    rg_end();
    return 0;
}
