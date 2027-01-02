/*
 * Probe: the copper's interrupt.  A program adds a server to the chain
 * INTB_COPER and writes INTF_COPER to INTREQ in a copper list of its own;
 * ProTracker 4.1 drives its scopes this way.  Counts are over 50 frames and
 * are printed as "how many a frame", timing is not.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/interrupts.h>
#include <exec/memory.h>
#include <graphics/gfxbase.h>
#include <hardware/custom.h>
#include <hardware/dmabits.h>
#include <hardware/intbits.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include "probe.h"

#define CUSTOM ((volatile struct Custom *)0xdff000)
#define FRAMES 50

extern struct ExecBase *SysBase;
struct GfxBase *GfxBase = NULL;

static struct { volatile ULONG hits, in_a_row; } g_seen[2];
static volatile UBYTE g_order_ok = 1;

/* a server returns with Z set, or the chain ends with it: C functions do not */
#define SERVER(name, function) \
    LONG name(void); \
    __asm__("\t.text\n\t.even\n_" #name ":\n\tmove.l a1,-(sp)\n\tjsr _" #function \
            "\n\taddq.l #4,sp\n\tmoveq #0,d0\n\trts\n")

/* Number 0: the copper's, 1: VBlank's.  Two VBlanks in a row are no fault of the
 * copper: lxa_wait_program_exit() triggers some of its own (AGENTS.md 6.15),
 * and whether they fall together with a real one depends on the moment. */
void count_c(ULONG number);
__attribute__((used)) void count_c(ULONG number)
{
    g_seen[number].hits++;
    g_seen[number].in_a_row++;
    if (g_seen[0].in_a_row > 1)
        g_order_ok = 0;
    g_seen[1 - number].in_a_row = 0;
}
SERVER(count_server, count_c);

static LONG soft_hits;
static void soft(void)
{
    soft_hits++;
}
static struct Interrupt g_soft;

void cause_c(void);
__attribute__((used)) void cause_c(void)
{
    Cause(&g_soft);
}
SERVER(cause_server, cause_c);

static void frames(LONG n)
{
    while (n--)
        WaitTOF();
}

static LONG blanks;
void blank_c(void);
__attribute__((used)) void blank_c(void)
{
    blanks++;
}
SERVER(blank_server, blank_c);

/* the hits of 50 frames as hits per frame, and whether none is missing: a copper
 * that interrupts in every second frame only would still round to 1.  Frames are
 * counted as vertical blanks: of two that come close together (see above) WaitTOF()
 * tells once, and the copper runs for each. */
static void per_frame(const char *label)
{
    static struct Interrupt blank;
    LONG n, per, all;

    blank.is_Node.ln_Type = NT_INTERRUPT;
    blank.is_Code = (VOID (*)())blank_server;
    AddIntServer(INTB_VERTB, &blank);
    frames(2);
    Disable();
    g_seen[0].hits = 0;
    blanks = 0;
    Enable();
    frames(FRAMES);
    Disable();
    n = g_seen[0].hits;
    all = blanks;
    Enable();
    RemIntServer(INTB_VERTB, &blank);
    per = (n + all / 2) / all;
    P_LONG(label, per);
    P_LONG("  within 2", n >= per * all - 2 && n <= per * all + 2);
    /* lxa_wait_program_exit() adds about 4 in 50 frames (AGENTS.md 6.15) */
    if (all > FRAMES + 10)
        P_LONG("  vertical blanks too many", all - FRAMES);
    if (n < per * all - 2 || n > per * all + 2) {
        P_LONG("  counted", n);
        P_LONG("  vertical blanks", all);
    }
}

int main(void)
{
    static struct Interrupt copper, vblank, cause;
    UWORD *list;
    struct View *view;

    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    list = AllocMem(64, MEMF_CHIP | MEMF_CLEAR);
    if (!GfxBase || !list)
        return 20;

    copper.is_Node.ln_Type = vblank.is_Node.ln_Type = cause.is_Node.ln_Type = NT_INTERRUPT;
    copper.is_Code = vblank.is_Code = (VOID (*)())count_server;
    copper.is_Data = (APTR)0;
    vblank.is_Data = (APTR)1;
    cause.is_Code = (VOID (*)())cause_server;
    g_soft.is_Node.ln_Type = NT_INTERRUPT;
    g_soft.is_Code = (VOID (*)())soft;

    P_SECTION("the system's own copper list");
    P_LONG("enabled before", CUSTOM->intenar & INTF_COPER ? 1 : 0);
    AddIntServer(INTB_COPER, &copper);
    P_LONG("enabled with a server", CUSTOM->intenar & INTF_COPER ? 1 : 0);
    per_frame("a frame");

    P_SECTION("a list of the program");
    view = GfxBase->ActiView;
    LoadView(NULL);
    frames(2);
    list[0] = 0x6001; list[1] = 0xfffe;                     /* wait for line 0x60 */
    list[2] = 0x009c; list[3] = INTF_SETCLR | INTF_COPER;   /* INTREQ */
    list[4] = 0xffff; list[5] = 0xfffe;
    CUSTOM->cop1lc = (ULONG)list;
    per_frame("a frame");
    AddIntServer(INTB_VERTB, &vblank);
    frames(2);
    g_order_ok = 1;
    frames(FRAMES);
    P_LONG("never two without a VBlank", g_order_ok);
    RemIntServer(INTB_VERTB, &vblank);

    list[4] = 0xa001; list[5] = 0xfffe;
    list[6] = 0x009c; list[7] = INTF_SETCLR | INTF_COPER;
    list[8] = 0xffff; list[9] = 0xfffe;
    per_frame("a frame, asked for on two lines");

    list[2] = 0x009c; list[3] = INTF_COPER;                 /* clears it */
    list[6] = 0x009c; list[7] = INTF_COPER;
    per_frame("a frame, the list clears the request");

    list[3] = INTF_SETCLR | INTF_COPER;
    list[4] = 0xffff; list[5] = 0xfffe;
    CUSTOM->dmacon = DMAF_COPPER;
    per_frame("a frame, copper DMA off");
    CUSTOM->dmacon = DMAF_SETCLR | DMAF_COPPER;

    P_SECTION("a software interrupt from the server");
    AddIntServer(INTB_COPER, &cause);
    frames(2);
    soft_hits = 0;
    frames(FRAMES);
    P_LONG("a frame", (soft_hits + FRAMES / 2) / FRAMES);
    RemIntServer(INTB_COPER, &cause);

    P_SECTION("no server left");
    RemIntServer(INTB_COPER, &copper);
    P_LONG("enabled", CUSTOM->intenar & INTF_COPER ? 1 : 0);
    per_frame("a frame");

    CUSTOM->cop1lc = (ULONG)GfxBase->copinit;
    LoadView(view);
    frames(2);
    FreeMem(list, 64);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
