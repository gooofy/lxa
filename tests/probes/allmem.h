/*
 * For the probes exec/allmem* (Phase 292): a program that takes all the memory
 * there is, down to small blocks, and fills it.  Interrupts, the timer, other tasks, input, windows
 * and functions that need memory go on meanwhile.  Nobody may write into the
 * blocks (lxa's supervisor stack was in memory that AllocMem() gave away), what
 * needs memory fails, and in the end it is all back.
 *
 * To look at all of it takes 3.1 as long as a probe may run.  So the probes look at
 * one long in eight (an interrupt puts more than that on the stack), one round per
 * probe; tests/exec/allmemory looks at every one, on lxa.
 */
#ifndef ALLMEM_H
#define ALLMEM_H

#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <clib/alib_protos.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/graphics.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
extern struct IntuitionBase *IntuitionBase;
extern struct GfxBase *GfxBase;

struct block { struct block *next; ULONG size; };
#ifndef ALLMEM_STEP
#define ALLMEM_STEP 8                   /* longs */
#endif
#define PAGE 256                        /* longs; the pattern of all blocks */

static ULONG page[PAGE];

static struct block *blocks;
static struct IOStdReq *input_io;
static volatile ULONG counted, stop;

static void take(ULONG min, ULONG flags)
{
    struct block *b;
    ULONG size;

    for (size = 0x4000000; size >= min; size >>= 1)
        while ((b = AllocMem(size, flags)) != NULL) {
            b->next = blocks;
            b->size = size;
            blocks = b;
        }
}

static void fill(void)
{
    struct block *b;
    ULONG done;

    for (done = 0; done < PAGE; done++)
        page[done] = 0x5a3c01fe + done * 0x01010101;
    for (b = blocks; b; b = b->next)
        for (done = sizeof(*b); done < b->size; done += sizeof(page))
            CopyMemQuick(page, (UBYTE *)b + done, b->size - done < sizeof(page) ? b->size - done : sizeof(page));
}

/* the number of blocks that somebody has written into; -1: even into their links */
static LONG damaged(void)
{
    struct block *b;
    ULONG i, n, *p;
    LONG bad = 0;

    for (b = blocks; b; b = b->next) {
        if (TypeOfMem(b) == 0 || ((ULONG)b & 7) || b->size < 8 || b->size > 0x4000000 || (b->size & (b->size - 1)))
            return -1;
        p = (ULONG *)(b + 1);
        n = (b->size - sizeof(*b)) / 4;
        for (i = 0; i < n && p[i] == page[i % PAGE]; i += ALLMEM_STEP)
            ;
        if (i < n)
            bad++;
    }
    return bad;
}

static void give(void)
{
    struct block *b;

    while ((b = blocks) != NULL) {
        blocks = b->next;
        FreeMem(b, b->size);
    }
}

static void counter(void)
{
    while (!stop) {
        counted++;
        Delay(1);
    }
    stop = 2;
}

static void event(UBYTE class, UWORD code, WORD x, WORD y)
{
    static struct InputEvent ie;

    ie.ie_NextEvent = NULL;
    ie.ie_Class = class;
    ie.ie_Code = code;
    ie.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE;
    ie.ie_X = x;
    ie.ie_Y = y;
    input_io->io_Command = IND_WRITEEVENT;
    input_io->io_Data = &ie;
    input_io->io_Length = sizeof(ie);
    DoIO((struct IORequest *)input_io);
}

static struct NewWindow nw = {
    20, 30, 200, 80, 0, 1, IDCMP_REFRESHWINDOW,
    WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET | WFLG_SIMPLE_REFRESH, NULL, NULL, (UBYTE *)"below", NULL, NULL, 50, 30, -1, -1, WBENCHSCREEN
};

static struct Window *open_window(WORD x, WORD y, const char *title)
{
    nw.LeftEdge = x;
    nw.TopEdge = y;
    nw.Title = (UBYTE *)title;
    return OpenWindow(&nw);
}

/* the pointer moves, a key is released, windows are moved and refreshed */
static void disturb(struct Window *w, struct Window *over)
{
    int i;

    for (i = 0; i < 8; i++)
        event(IECLASS_RAWMOUSE, IECODE_NOBUTTON, i & 1 ? 9 : -9, 3);
    event(IECLASS_RAWKEY, 0x45 | IECODE_UP_PREFIX, 0, 0);
    Delay(5);
    WindowToBack(over);
    WindowToFront(over);
    MoveWindow(w, 8, 4);
    Delay(10);
    BeginRefresh(w);
    RectFill(w->RPort, 10, 15, 100, 60);
    EndRefresh(w, TRUE);
    RefreshWindowFrame(w);
    MoveWindow(w, -8, -4);
    Delay(10);
}

static void take_round(const char *what, ULONG min, ULONG flags, struct Window *w, struct Window *over)
{
    static struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"all memory", (UBYTE *)"text", (UBYTE *)"OK" };
    ULONG before = AvailMem(MEMF_ANY), chip = AvailMem(MEMF_CHIP), n, i;
    struct Window *third;
    BPTR seg;
    LONG rc;

    P_SECTION(what);
    take(min, flags);
    fill();
    P_LONG("largest block left < min", AvailMem(flags | MEMF_LARGEST) < min);

    n = counted;
    Delay(10);
    P_BOOL("another process runs", counted - n > 3);
    disturb(w, over);
    P_LONG("damaged after input and moved windows", damaged());
    if (flags == MEMF_ANY) {
        SetIoErr(0);
        P_NULL("AllocMem()", AllocMem(min, MEMF_ANY));
        P_NULL("AllocVec()", AllocVec(100, MEMF_CLEAR));
        SetIoErr(0);
        seg = LoadSeg((STRPTR)"C:Dir");
        rc = IoErr();
        P_NULL("LoadSeg()", (APTR)seg);
        P_LONG(" IoErr()", rc);
        SetIoErr(0);
        seg = Open((STRPTR)"S:Startup-Sequence", MODE_OLDFILE);
        rc = IoErr();
        P_NULL("Open()", (APTR)seg);
        P_LONG(" IoErr()", rc);
        for (i = 0; i < 5; i++) {
            SetIoErr(0);
            rc = SystemTags((STRPTR)"Echo", SYS_Asynch, i & 1, TAG_DONE);
            n = IoErr();
            P_LONG("System()", rc);
            P_LONG(" IoErr()", n);
        }
        third = open_window(60, 90, "third");
        P_NULL("OpenWindow()", third);
        if (third)
            CloseWindow(third);
        third = BuildEasyRequestArgs(w, &es, 0, NULL);
        P_LONG("BuildEasyRequestArgs()", (ULONG)third > 1 ? 2 : (LONG)third);
        if ((ULONG)third > 1)
            FreeSysRequest(third);
        P_LONG("damaged after them", damaged());
    }
    give();
    Delay(2);
    P_BOOL("the memory is back", AvailMem(MEMF_ANY) + 1024 > before);
    P_BOOL("the chip memory is back", AvailMem(MEMF_CHIP) + 1024 > chip);
}

static int allmem(void (*rounds)(struct Window *w, struct Window *over))
{
    struct MsgPort *port = CreateMsgPort();
    struct Window *w, *over;

    input_io = (struct IOStdReq *)CreateIORequest(port, sizeof(*input_io));
    if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)input_io, 0))
        return 20;
    w = open_window(20, 30, "below");
    over = open_window(60, 50, "above");
    if (!w || !over || !CreateNewProcTags(NP_Entry, (ULONG)counter, NP_Name, (ULONG)"counter", TAG_DONE))
        return 20;
    Delay(10);

    rounds(w, over);

    stop = 1;
    while (stop != 2)
        Delay(1);
    Delay(5);
    CloseWindow(over);
    CloseWindow(w);
    CloseDevice((struct IORequest *)input_io);
    DeleteIORequest((struct IORequest *)input_io);
    DeleteMsgPort(port);
    return 0;
}

#endif
