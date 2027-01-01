/*
 * Probe (Task F5): the memory of user copper lists.  UCopperListInit() again with a
 * smaller, the same and a larger number of instructions, the list filled to that number,
 * the blocks behind the first one used again, no memory for a larger list, and who gives
 * a list back: FreeCopList(), FreeVPortCopLists() and CloseScreen().
 *
 * Memory is compared as a difference between two calls: what a struct CopList takes is the
 * system's business.  Where a larger list lies depends on what else is free, so that is not
 * printed.  Nothing is printed inside Forbid(), because Write() would end it.
 */
#include <exec/memory.h>
#include <graphics/copper.h>
#include <graphics/view.h>
#include <hardware/custom.h>
#include <intuition/screens.h>
#include <clib/intuition_protos.h>
#include <inline/intuition.h>
#include "gfxprobe.h"

struct GfxBase *GfxBase;
struct IntuitionBase *IntuitionBase;

/* The header's own call passes a WORD with garbage above it, and 3.1 looks at all 32 bits. */
#define list_init(ucl, n) LP2(0x252, struct CopList *, list_init, struct UCopList *, ucl, a0, \
                              LONG, n, d0, , GRAPHICS_BASE_NAME)

/* ---------------------------------------------------------- what is there */

#define MAX_BLOCKS 4

struct state {
    LONG used;                          /* bytes since start() */
    BOOL result, same;                  /* what the call returned; the buffer of before */
    WORD blocks;
    struct { WORD count, max, ptr; BOOL buffer, current; } block[MAX_BLOCKS];
};

static ULONG free_before;

static void start(void)
{
    free_before = AvailMem(MEMF_ANY);
}

static LONG used(void)
{
    return (LONG)(free_before - AvailMem(MEMF_ANY));
}

static void look(struct state *s, struct UCopList *ucl, struct CopList *result, struct CopIns *before)
{
    struct CopList *cl;

    s->used = used();
    s->result = result != NULL;
    s->same = ucl->FirstCopList && ucl->FirstCopList->CopIns == before;
    s->blocks = 0;
    for (cl = ucl->FirstCopList; cl && s->blocks < MAX_BLOCKS; cl = cl->Next) {
        s->block[s->blocks].count = cl->Count;
        s->block[s->blocks].max = cl->MaxCount;
        s->block[s->blocks].buffer = cl->CopIns != NULL;
        s->block[s->blocks].ptr = (WORD)(cl->CopPtr - cl->CopIns);
        s->block[s->blocks++].current = ucl->CopList == cl;
    }
}

static void p_blocks(const char *label, const struct state *s)
{
    WORD i;

    probe_s(label);
    probe_s(" =");
    for (i = 0; i < s->blocks; i++) {
        probe_s(s->block[i].current ? " *" : " ");
        probe_dec(s->block[i].count);
        probe_ch('/');
        probe_dec(s->block[i].max);
        if (s->block[i].buffer) {
            probe_s(" at ");
            probe_dec(s->block[i].ptr);
        } else
            probe_s(" no buffer");
    }
    probe_s(s->blocks ? "\n" : " none\n");
}

/* ------------------------------------------------------------ instructions */

static WORD written;

/* n instructions, a wait and a move in turn, numbered */
static void add(struct UCopList *ucl, LONG n)
{
    for (; n > 0; n--) {
        written++;
        if (written & 1)
            CWait(ucl, written, 7);
        else
            CMove(ucl, (APTR)0x0180, written);
        CBump(ucl);
    }
}

/* the instructions that are in the list as add() and CEND() wrote them, before the first wrong one */
static LONG right(struct UCopList *ucl, LONG n)
{
    struct CopList *cl = ucl->FirstCopList;
    struct CopIns *ci = cl->CopIns;
    LONG i;

    for (i = 1; i <= n; i++, ci++) {
        if (ci->OpCode == CPRNXTBUF) {
            cl = ci->u3.nxtlist;
            ci = cl->CopIns;
        }
        if (i == n ? ci->OpCode != COPPER_WAIT || ci->u3.u4.u1.VWaitPos != 10000 || ci->u3.u4.u2.HWaitPos != 255
            : i & 1 ? ci->OpCode != COPPER_WAIT || ci->u3.u4.u1.VWaitPos != i || ci->u3.u4.u2.HWaitPos != 7
                    : ci->OpCode != COPPER_MOVE || ci->u3.u4.u1.DestAddr != 0x0180 || ci->u3.u4.u2.DestData != i)
            break;
    }
    return i - 1;
}

/* ------------------------------------------------------------- the sections */

static void again(LONG from, LONG to)
{
    struct UCopList ucl = { NULL, NULL, NULL };
    struct CopList *first;
    struct CopIns *ins;
    struct state s[4];
    LONG n = to > 0 ? to : 0, same_list, is_right = 0, left;

    Forbid();
    start();
    first = list_init(&ucl, from);
    ins = first ? first->CopIns : NULL;
    look(&s[0], &ucl, first, NULL);
    written = 0;
    add(&ucl, from > 2 ? 2 : 0);
    first = list_init(&ucl, to);
    look(&s[1], &ucl, first, ins);
    same_list = first == ucl.FirstCopList;
    if (n) {                            /* exactly as many as were asked for */
        written = 0;
        add(&ucl, n - 1);
        CEND(&ucl);
        look(&s[2], &ucl, NULL, NULL);
        is_right = right(&ucl, n);
    }
    FreeCopList(ucl.FirstCopList);
    left = used();
    Permit();

    probe_s("-- ");
    probe_dec(from);
    probe_s(", then ");
    probe_dec(to);
    probe_ch('\n');
    p_blocks("first", &s[0]);
    P_BOOL("result", s[1].result);
    P_BOOL("result is the first list", same_list);
    p_blocks("again", &s[1]);
    if (from > 0)
        P_LONG("more memory", s[1].used - s[0].used);
    if (to <= from)
        P_BOOL("same buffer", s[1].same);
    if (n) {
        p_blocks("full", &s[2]);
        P_LONG("instructions that are right", is_right);
    }
    P_LONG("memory left", left);
}

/* blocks behind the first one stay, and begin anew when the list gets there again */
static void chain(void)
{
    static const WORD more[] = { 2, 2, 3, 12, 8 };
    struct UCopList ucl = { NULL, NULL, NULL };
    struct state s[9];
    LONG left, i;

    Forbid();
    start();
    written = 0;
    list_init(&ucl, 3);
    add(&ucl, 23);
    look(&s[0], &ucl, NULL, NULL);
    list_init(&ucl, 3);
    look(&s[1], &ucl, NULL, NULL);
    for (i = 0; i < 5; i++) {
        add(&ucl, more[i]);
        look(&s[2 + i], &ucl, NULL, NULL);
    }
    list_init(&ucl, 30);
    look(&s[7], &ucl, NULL, NULL);
    add(&ucl, 32);
    look(&s[8], &ucl, NULL, NULL);
    FreeCopList(ucl.FirstCopList);
    left = used();
    Permit();

    P_SECTION("more than one block");
    p_blocks("3, 23 instructions", &s[0]);
    p_blocks("3 again", &s[1]);
    for (i = 0; i < 5; i++)
        p_blocks("more", &s[2 + i]);
    P_LONG("more memory since 23", s[6].used - s[0].used);
    p_blocks("30", &s[7]);
    p_blocks("32 instructions", &s[8]);
    P_LONG("more memory since 23", s[8].used - s[0].used);
    P_LONG("memory left", left);
}

#define LARGE 32000                     /* instructions; their buffer is larger than KEEP */
#define KEEP 20000

#define MAX_TAKEN 4000
static APTR taken[MAX_TAKEN];
static ULONG taken_size[MAX_TAKEN];

/* every free block of that many bytes and more, until give_back() */
static LONG take(ULONG keep)
{
    LONG n = 0;

    while (n < MAX_TAKEN && (taken_size[n] = AvailMem(MEMF_ANY | MEMF_LARGEST)) >= keep &&
           (taken[n] = AllocMem(taken_size[n], MEMF_ANY)) != NULL)
        n++;
    return n;
}

static void give_back(LONG n)
{
    while (n-- > 0)
        FreeMem(taken[n], taken_size[n]);
}

static void no_memory(void)
{
    struct UCopList ucl = { NULL, NULL, NULL };
    struct CopList *cl;
    struct state s[4];
    LONG n, left;

    Forbid();
    start();
    n = take(KEEP);
    cl = list_init(&ucl, LARGE);
    give_back(n);
    look(&s[0], &ucl, cl, NULL);
    list_init(&ucl, 4);
    written = 0;
    add(&ucl, 6);
    n = take(KEEP);
    cl = list_init(&ucl, LARGE);
    give_back(n);
    look(&s[1], &ucl, cl, NULL);
    cl = list_init(&ucl, 8);
    look(&s[2], &ucl, cl, NULL);
    add(&ucl, 8);
    look(&s[3], &ucl, cl, NULL);
    FreeCopList(ucl.FirstCopList);
    left = used();
    Permit();

    P_SECTION("no memory");
    P_BOOL("first", s[0].result);
    p_blocks("list", &s[0]);
    P_LONG("memory used", s[0].used);
    P_BOOL("larger", s[1].result);
    p_blocks("list", &s[1]);
    P_BOOL("then 8", s[2].result);
    p_blocks("list", &s[2]);
    p_blocks("full", &s[3]);
    P_LONG("memory left", left);
}

/* CBump() gets no memory for the next block.  Where it stands then is not printed: 3.1
 * writes the next instruction behind the end of the full one, lxa into its last place. */
static void no_block(void)
{
    struct UCopList ucl = { NULL, NULL, NULL };
    struct state s;
    LONG n, left;
    BOOL none;

    Forbid();
    start();
    list_init(&ucl, 3);
    written = 0;
    n = take(24);
    add(&ucl, 3);
    none = ucl.FirstCopList->Next == NULL;
    give_back(n);
    add(&ucl, 20);
    look(&s, &ucl, NULL, NULL);
    FreeCopList(ucl.FirstCopList);
    left = used();
    Permit();

    P_SECTION("no memory for another block");
    P_BOOL("all memory taken", n < MAX_TAKEN);
    P_BOOL("no other block", none);
    P_LONG("blocks after 20 more", s.blocks);
    P_LONG("instructions in the last", s.block[s.blocks - 1].count);
    P_LONG("memory left", left);
}

static struct UCopList *new_list(LONG n)
{
    struct UCopList *ucl = AllocMem(sizeof(struct UCopList), MEMF_PUBLIC | MEMF_CLEAR);

    if (ucl && list_init(ucl, n)) {
        written = 0;
        add(ucl, n + 1);
        CEND(ucl);
    }
    return ucl;
}

static void viewport(void)
{
    struct ViewPort vp;
    LONG left;

    InitVPort(&vp);
    Forbid();
    start();
    vp.UCopIns = new_list(5);
    FreeVPortCopLists(&vp);
    left = used();
    Permit();

    P_SECTION("FreeVPortCopLists");
    P_NULL("UCopIns", vp.UCopIns);
    P_LONG("memory left", left);
}

/* CloseScreen() gives the list of the screen's ViewPort back: 200 instructions are 1200 bytes */
static void screen(void)
{
    LONG left = 0, i;

    for (i = 0; i < 2; i++) {           /* the first one may leave something else in memory */
        struct Screen *scr;

        Delay(5);
        start();
        scr = OpenScreenTags(NULL, SA_Depth, 1, SA_Width, 640, SA_Height, 100, TAG_DONE);
        if (!scr)
            return;
        scr->ViewPort.UCopIns = new_list(200);
        CloseScreen(scr);
        Delay(5);
        left = used();
    }
    P_SECTION("CloseScreen");
    P_BOOL("the list is given back", left < 600);
}

int main(void)
{
    static const WORD numbers[][2] = {
        { 4, 2 }, { 4, 4 }, { 4, 8 }, { 10, 1 }, { 10, 9 }, { 20, 17 }, { 2, 3 }, { 2, 20 },
        { 1, 2 }, { 100, 3 }, { 3, 100 }, { 4, 0 }, { 4, -1 }, { 0, 3 }, { -1, 3 },
    };
    WORD i;

    /* An allocation that fails expunges the libraries on disk that nobody has open. They
     * must not go while memory is counted. */
    AllocMem(0x7ffffff0, MEMF_ANY);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    if (!GfxBase || !IntuitionBase)
        return 20;
    for (i = 0; i < (WORD)(sizeof(numbers) / sizeof(numbers[0])); i++)
        again(numbers[i][0], numbers[i][1]);
    chain();
    no_memory();
    no_block();
    viewport();
    screen();
    CloseLibrary((struct Library *)IntuitionBase);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
