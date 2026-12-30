/*
 * Test (Task S24): what Text() must not do on lxa, whatever 3.1 does.
 *  - Planes[n] == -1, a plane that is all ones: nothing is written there.  3.1 writes
 *    around address 0 then, so this is no probe.
 *  - The stack it needs, the least of many calls: in some of them another task gets the
 *    CPU, and the registers are on the stack, too.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dostags.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <intuition/intuition.h>
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <inline/dos.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include <inline/intuition.h>

extern struct DosLibrary *DOSBase;
extern struct ExecBase *SysBase;
struct GfxBase *GfxBase = NULL;
struct IntuitionBase *IntuitionBase = NULL;

#define UNUSED_STACK 0x5aa55aa5UL
#define LOW          128            /* long words */

static struct Window *w;
static struct Task *starter;
static volatile UBYTE style;
static volatile LONG used;
static WORD bad;

static void small_stack(void)
{
    struct Task *me = FindTask(NULL);
    ULONG *low = (ULONG *)me->tc_SPLower + 2, *p, here;
    WORD i;

    SetAPen(w->RPort, 1);           /* some planes get the same from both pens */
    SetBPen(w->RPort, 0);
    SetDrMd(w->RPort, JAM2);
    w->RPort->AlgoStyle = style;
    for (i = 0; i < 20; i++) {
        for (p = low; p < &here - 40; p++)
            *p = UNUSED_STACK;
        Move(w->RPort, 5, 20);
        Text(w->RPort, (CONST_STRPTR)"abcdefghijklmnopqrstuvwxyzabcdef", 32);
        for (p = low; *p == UNUSED_STACK; p++)
            ;
        if (!used || (UBYTE *)&here - (UBYTE *)p < used)
            used = (UBYTE *)&here - (UBYTE *)p;
    }
    Forbid();
    Signal(starter, SIGF_SINGLE);
}

static void stack(const char *name, UBYTE with, LONG most)
{
    style = with;
    used = 0;
    SetSignal(0, SIGF_SINGLE);
    if (CreateNewProcTags(NP_Entry, (ULONG)small_stack, NP_StackSize, 8000, NP_Priority, -1, TAG_DONE))
        Wait(SIGF_SINGLE);
    Printf((CONST_STRPTR)"%s: %ld bytes of stack, at most %ld\n", (ULONG)name, used, most);
    if (used == 0 || used > most)
        bad++;
}

static void ones(BYTE a, BYTE b, UBYTE mode)
{
    static UBYTE plane[2][20 * 40];
    static ULONG before[LOW];
    volatile ULONG *low = (volatile ULONG *)0;
    struct BitMap bm;
    struct RastPort rp;
    WORD i, n = 0;

    InitBitMap(&bm, 3, 160, 40);
    bm.Planes[0] = plane[0];
    bm.Planes[1] = (PLANEPTR)-1;
    bm.Planes[2] = plane[1];
    InitRastPort(&rp);
    rp.BitMap = &bm;
    SetFont(&rp, w->WScreen->RastPort.Font);
    SetAPen(&rp, a);
    SetBPen(&rp, b);
    SetDrMd(&rp, mode);
    Disable();
    for (i = 1; i < LOW; i++)
        before[i] = low[i];
    Move(&rp, 0, 6);
    Text(&rp, (CONST_STRPTR)"abcABC", 6);
    RectFill(&rp, 0, 0, 47, 6);
    for (i = 1; i < LOW; i++)
        if (low[i] != before[i]) {
            low[i] = before[i];
            n++;
        }
    Enable();
    if (n) {
        Printf((CONST_STRPTR)"pens %ld and %ld, mode %ld: %ld long words of low memory changed\n", (LONG)a, (LONG)b,
               (LONG)mode, (LONG)n);
        bad++;
    }
}

int main(void)
{
    BYTE a, b;
    UBYTE mode;

    GfxBase = (struct GfxBase *)OpenLibrary((CONST_STRPTR)"graphics.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((CONST_STRPTR)"intuition.library", 39);
    w = OpenWindowTags(NULL, WA_Width, 400, WA_Height, 60, WA_SmartRefresh, TRUE, TAG_DONE);
    if (!w)
        return 20;
    starter = FindTask(NULL);
    for (a = 0; a < 8; a++)
        for (b = 0; b < 8; b++)
            for (mode = 0; mode < 8; mode++)
                ones(a, b, mode);
    stack("plain", FS_NORMAL, 640);
    stack("bold", FSF_BOLD, 576);
    stack("underlined", FSF_UNDERLINED, 576);
    CloseWindow(w);
    Printf((CONST_STRPTR)(bad ? "FAIL\n" : "PASS\n"));
    return bad ? 20 : 0;
}
