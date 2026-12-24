#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <exec/initializers.h>
#include <exec/io.h>
#include <exec/errors.h>
#include <exec/lists.h>
#include <exec/interrupts.h>
#include <exec/memory.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>

#include <devices/inputevent.h>
#include <devices/input.h>
#include <devices/timer.h>

#include <intuition/intuitionbase.h>

#include "util.h"

#define VERSION    40
#define REVISION   3
#define EXDEVNAME  "input"
#define EXDEVVER   " 40.3 (2026/03/10)"

#define QUALIFIER_KEY_MASK (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT | \
                            IEQUALIFIER_CAPSLOCK | IEQUALIFIER_CONTROL | \
                            IEQUALIFIER_LALT | IEQUALIFIER_RALT | \
                            IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND | \
                            IEQUALIFIER_NUMERICPAD)

#define QUALIFIER_MOUSE_MASK (IEQUALIFIER_MIDBUTTON | IEQUALIFIER_RBUTTON | \
                              IEQUALIFIER_LEFTBUTTON)

#define QUALIFIER_STATE_MASK (QUALIFIER_KEY_MASK | QUALIFIER_MOUSE_MASK)

char __aligned _g_input_ExDevName [] = EXDEVNAME ".device";
char __aligned _g_input_ExDevID   [] = EXDEVNAME EXDEVVER;
char __aligned _g_input_Copyright [] = "(C)opyright 2022 by G. Bartsch. Licensed under the MIT License.";

char __aligned _g_input_VERSTRING [] = "\0$VER: " EXDEVNAME EXDEVVER;

extern struct ExecBase *SysBase;

struct InputBase
{
    struct Device  ib_Device;
    BPTR           ib_SegList;
    struct List    ib_HandlerList;
    struct timeval ib_KeyRepeatThreshold;
    struct timeval ib_KeyRepeatPeriod;
    UWORD          ib_ActQualifier;
    UWORD          ib_MousePort;
    UBYTE          ib_MouseType;
    struct timeval ib_NextTimer;    /* when the next IECLASS_TIMER event is due */
    struct List    ib_WriteList;    /* IND_WRITEEVENT requests for the input task */
};

static struct InputBase *g_input_base = NULL;

static void input_init_defaults(struct InputBase *inputbase)
{
    if (!inputbase)
    {
        return;
    }

    NEWLIST(&inputbase->ib_HandlerList);
    NEWLIST(&inputbase->ib_WriteList);
    inputbase->ib_KeyRepeatThreshold.tv_secs = 0;
    inputbase->ib_KeyRepeatThreshold.tv_micro = 500000;
    inputbase->ib_KeyRepeatPeriod.tv_secs = 0;
    inputbase->ib_KeyRepeatPeriod.tv_micro = 40000;
    inputbase->ib_ActQualifier = 0;
    inputbase->ib_MousePort = 0;
    inputbase->ib_MouseType = 0;
    inputbase->ib_NextTimer.tv_secs = 0;
    inputbase->ib_NextTimer.tv_micro = 0;
}

static void input_update_qualifier(struct InputBase *inputbase,
                                   const struct InputEvent *event)
{
    UWORD qualifier_bits;

    if (!inputbase || !event)
    {
        return;
    }

    qualifier_bits = event->ie_Qualifier & QUALIFIER_STATE_MASK;

    switch (event->ie_Class)
    {
        case IECLASS_RAWKEY:
            inputbase->ib_ActQualifier &= ~QUALIFIER_KEY_MASK;
            inputbase->ib_ActQualifier |= qualifier_bits & QUALIFIER_KEY_MASK;
            inputbase->ib_ActQualifier &= ~QUALIFIER_MOUSE_MASK;
            inputbase->ib_ActQualifier |= qualifier_bits & QUALIFIER_MOUSE_MASK;
            break;

        case IECLASS_RAWMOUSE:
        case IECLASS_POINTERPOS:
            inputbase->ib_ActQualifier &= ~QUALIFIER_MOUSE_MASK;
            inputbase->ib_ActQualifier |= qualifier_bits & QUALIFIER_MOUSE_MASK;
            inputbase->ib_ActQualifier &= ~QUALIFIER_KEY_MASK;
            inputbase->ib_ActQualifier |= qualifier_bits & QUALIFIER_KEY_MASK;
            break;

        default:
            inputbase->ib_ActQualifier = qualifier_bits;
            break;
    }
}

/*
 * Call a handler (a0 = events, a1 = is_Data, result in d0).  Handlers run
 * in input.device's task, so registers a handler changes never reach the
 * program that wrote the event (probe input/handlerregs; AMOS's handler
 * changes d4 - Fish WhereK); before that task exists and for AddIEvents()
 * they may run elsewhere: every register but d0/d1/a0/a1 is preserved
 * around the call.
 */
extern struct InputEvent *input_call_handler_regs(APTR code, struct InputEvent *events, APTR data);
asm(
"        .text                                       \n"
"        .even                                       \n"
"        .globl  _input_call_handler_regs            \n"
"_input_call_handler_regs:                           \n"
"        movem.l d2-d7/a2-a6,-(sp)                   \n"
"        move.l  48(sp),a2                           | code \n"
"        move.l  52(sp),a0                           | events \n"
"        move.l  56(sp),a1                           | is_Data \n"
"        jsr     (a2)                                \n"
"        movem.l (sp)+,d2-d7/a2-a6                   \n"
"        rts                                         \n"
);

static struct InputEvent *input_call_handler(struct Interrupt *handler,
                                             struct InputEvent *events)
{
    if (!handler || !handler->is_Code)
    {
        return events;
    }

    return input_call_handler_regs((APTR)handler->is_Code, events, handler->is_Data);
}

static struct InputEvent *input_forward_handlers(struct InputBase *inputbase,
                                                 struct InputEvent *events)
{
    struct Interrupt *handler;

    if (!inputbase)
    {
        return events;
    }

    for (handler = (struct Interrupt *)GETHEAD(&inputbase->ib_HandlerList);
         handler;
         handler = (struct Interrupt *)GETSUCC(handler))
    {
        events = input_call_handler(handler, events);
        if (!events)
        {
            break;
        }
    }

    return events;
}

static BOOL input_handler_is_linked(struct InputBase *inputbase,
                                    struct Interrupt *handler)
{
    struct Node *node;

    if (!inputbase || !handler)
    {
        return FALSE;
    }

    for (node = GETHEAD(&inputbase->ib_HandlerList); node; node = GETSUCC(node))
    {
        if (node == (struct Node *)handler)
        {
            return TRUE;
        }
    }

    return FALSE;
}

static void input_prepare_event(struct InputBase *inputbase,
                                struct InputEvent *event)
{
    if (!inputbase || !event)
    {
        return;
    }

    input_update_qualifier(inputbase, event);
    event->ie_Qualifier = (event->ie_Qualifier & ~QUALIFIER_STATE_MASK) |
                          inputbase->ib_ActQualifier;
    event->ie_NextEvent = NULL;
    U_getSysTime(&event->ie_TimeStamp);
}

extern VOID _intuition_input_device_events(struct InputEvent *iEvent);

static struct InputEvent *input_dispatch_single_event(struct InputBase *inputbase,
                                                      struct InputEvent *event)
{
    if (!inputbase || !event)
    {
        return event;
    }

    input_prepare_event(inputbase, event);
    return input_forward_handlers(inputbase, event);
}

/* IND_WRITEEVENT: an application-written event passes the handler chain
 * and then Intuition's input handler.  It keeps its own qualifier and does
 * not change the device's qualifier state (PeekQualifier() reflects the
 * keyboard and mouse only) - verified on AmigaOS 3.1, Phase 220. */
static LONG input_write_event(struct InputBase *inputbase,
                              struct InputEvent *event)
{
    struct InputEvent *rest;

    if (!inputbase || !event)
    {
        return IOERR_BADADDRESS;
    }

    event->ie_NextEvent = NULL;
    U_getSysTime(&event->ie_TimeStamp);
    rest = input_forward_handlers(inputbase, event);
    if (rest)
    {
        _intuition_input_device_events(rest);
    }
    return 0;
}

/* a keyboard/mouse event: returns what the handler chain left of it (NULL
 * if a handler - e.g. a commodity - swallowed it) */
struct InputEvent *_input_device_dispatch_event(struct InputEvent *event)
{
    if (!g_input_base || !event)
    {
        return event;
    }

    return input_dispatch_single_event(g_input_base, event);
}

/* events that enter the stream like IND_WRITEEVENT ones (commodities'
 * AddIEvents()) */
void _input_device_inject(struct InputEvent *event)
{
    if (g_input_base && event)
    {
        input_write_event(g_input_base, event);
    }
}

/*
 * Called every VBlank: input.device sends an IECLASS_TIMER event through
 * the handler chain ten times a second (AmigaOS 3.1, probe
 * commodities/stream; screen blankers count them).
 */
void _input_device_VBlankHook(void)
{
    struct InputBase *inputbase = g_input_base;
    struct InputEvent timer, *rest, *ie, *head = NULL, *tail = NULL;
    struct timeval now;

    if (!inputbase)
    {
        return;
    }
    /* the VBlank interrupt is not a time base (test harnesses trigger
     * extra ones): ten events per second of system time */
    U_getSysTime(&now);
    if (now.tv_secs < inputbase->ib_NextTimer.tv_secs ||
        (now.tv_secs == inputbase->ib_NextTimer.tv_secs &&
         now.tv_micro < inputbase->ib_NextTimer.tv_micro))
    {
        return;
    }
    inputbase->ib_NextTimer.tv_micro += 100000;
    if (inputbase->ib_NextTimer.tv_micro >= 1000000)
    {
        inputbase->ib_NextTimer.tv_micro -= 1000000;
        inputbase->ib_NextTimer.tv_secs++;
    }
    if (inputbase->ib_NextTimer.tv_secs < now.tv_secs ||
        (inputbase->ib_NextTimer.tv_secs == now.tv_secs &&
         inputbase->ib_NextTimer.tv_micro <= now.tv_micro))
    {
        /* far behind (start-up, a long interrupt): resynchronise */
        inputbase->ib_NextTimer = now;
        inputbase->ib_NextTimer.tv_micro += 100000;
        if (inputbase->ib_NextTimer.tv_micro >= 1000000)
        {
            inputbase->ib_NextTimer.tv_micro -= 1000000;
            inputbase->ib_NextTimer.tv_secs++;
        }
    }
    if (!GETHEAD(&inputbase->ib_HandlerList))
    {
        return;
    }

    timer.ie_NextEvent = NULL;
    timer.ie_Class = IECLASS_TIMER;
    timer.ie_SubClass = 0;
    timer.ie_Code = 0;
    timer.ie_Qualifier = inputbase->ib_ActQualifier;
    timer.ie_X = 0;
    timer.ie_Y = 0;
    timer.ie_TimeStamp = now;

    rest = input_forward_handlers(inputbase, &timer);

    /* events a handler put into the stream go on to Intuition */
    for (ie = rest; ie; ie = ie->ie_NextEvent)
    {
        if (ie == &timer || ie->ie_Class == IECLASS_TIMER)
        {
            continue;
        }
        if (tail)
        {
            tail->ie_NextEvent = ie;
        }
        else
        {
            head = ie;
        }
        tail = ie;
    }
    if (head)
    {
        tail->ie_NextEvent = NULL;
        _intuition_input_device_events(head);
    }
}

/*
 * The input.device task (priority 20, as on AmigaOS 3.1).  Handlers - and
 * Intuition's own event processing, which is a handler at priority 50 on
 * 3.1 - run in this task, not in the VBlank interrupt: commodities' custom
 * objects and other handlers may allocate memory, take semaphores and call
 * libraries (Phase 251).  The level-3 interrupt only signals the task.
 */
#define INPUT_SIGB_VBLANK  16   /* a VBlank: process input, IntuiTicks, timer events */
#define INPUT_SIGB_EVENTS  17   /* process pending input now (WaitTOF, console) */
#define INPUT_SIGB_WRITE   18   /* IND_WRITEEVENT requests are queued */
#define INPUT_SIGB_CONSOLE 19   /* a console unit has input or damage (VBlank) */

extern VOID _console_Service(void);     /* lxa_dev_console.c */

extern VOID _intuition_InputTaskWork(BOOL tick);
extern VOID _intuition_ProcessInputEvents(struct Screen *screen);
extern struct IntuitionBase *IntuitionBase;

static struct Task *g_input_task = NULL;
static UWORD g_input_vblanks;              /* VBlanks since the last IntuiTick */
static volatile BOOL g_input_tick;         /* an IntuiTick is due */

/* an IECLASS_TIMER event is due (and someone listens) */
static BOOL input_timer_due(void)
{
    struct InputBase *inputbase = g_input_base;
    struct timeval now;

    if (!inputbase || !GETHEAD(&inputbase->ib_HandlerList))
        return FALSE;
    U_getSysTime(&now);
    return now.tv_secs > inputbase->ib_NextTimer.tv_secs ||
           (now.tv_secs == inputbase->ib_NextTimer.tv_secs &&
            now.tv_micro >= inputbase->ib_NextTimer.tv_micro);
}

void _input_device_task(void)
{
    struct Task *me = FindTask(NULL);

    AllocSignal(INPUT_SIGB_VBLANK);
    AllocSignal(INPUT_SIGB_EVENTS);
    AllocSignal(INPUT_SIGB_WRITE);
    AllocSignal(INPUT_SIGB_CONSOLE);
    g_input_task = me;

    for (;;)
    {
        ULONG sigs = Wait((1UL << INPUT_SIGB_VBLANK) | (1UL << INPUT_SIGB_EVENTS) |
                          (1UL << INPUT_SIGB_WRITE) | (1UL << INPUT_SIGB_CONSOLE));
        BOOL tick = FALSE;

        if (sigs & (1UL << INPUT_SIGB_WRITE))
        {
            struct IOStdReq *io;

            for (;;)
            {
                Disable();
                io = (struct IOStdReq *)RemHead(&g_input_base->ib_WriteList);
                Enable();
                if (!io)
                    break;
                io->io_Error = input_write_event(g_input_base, (struct InputEvent *)io->io_Data);
                ReplyMsg(&io->io_Message);
            }
        }

        if (sigs & (1UL << INPUT_SIGB_CONSOLE))
            _console_Service();

        if (!(sigs & ((1UL << INPUT_SIGB_VBLANK) | (1UL << INPUT_SIGB_EVENTS))))
            continue;

        if (sigs & (1UL << INPUT_SIGB_VBLANK))
        {
            Disable();
            tick = g_input_tick;
            g_input_tick = FALSE;
            Enable();
        }
        _intuition_InputTaskWork(tick);
        if (sigs & (1UL << INPUT_SIGB_VBLANK))
            _input_device_VBlankHook();
    }
}

/* VBlank interrupt: a console unit has work for the task */
void _input_device_ConsoleSignal(void)
{
    if (g_input_task)
        Signal(g_input_task, 1UL << INPUT_SIGB_CONSOLE);
}

/*
 * The level-3 interrupt.  Like the 3.1 input.device task, which sleeps
 * until the keyboard, gameport or its 10 Hz timer request has something,
 * ours is woken only when there is work: input waiting, an IntuiTick (every
 * 10th VBlank) or an IECLASS_TIMER event due.  Before the task exists
 * (early start-up) the work is done here.
 */
void _input_device_VBlankSignal(void)
{
    BOOL work;

    if (++g_input_vblanks >= 10)
    {
        g_input_vblanks = 0;
        g_input_tick = TRUE;
    }
    work = g_input_tick || emucall0(EMU_CALL_INT_INPUT_PENDING) || input_timer_due();
    if (!work)
        return;
    if (g_input_task)
    {
        Signal(g_input_task, 1UL << INPUT_SIGB_VBLANK);
        return;
    }
    {
        BOOL tick = g_input_tick;

        g_input_tick = FALSE;
        _intuition_InputTaskWork(tick);
        _input_device_VBlankHook();
    }
}

/* deliver pending input now: in the input task, which preempts a caller of
 * lower priority at once */
void _input_device_process_events(void)
{
    /* no screen is fine: a DisplayAlert() waits for its mouse button */
    if (!IntuitionBase)
        return;
    if (!g_input_task || FindTask(NULL) == g_input_task)
        _intuition_ProcessInputEvents(IntuitionBase->FirstScreen);
    else if (emucall0(EMU_CALL_INT_INPUT_PENDING))
        Signal(g_input_task, 1UL << INPUT_SIGB_EVENTS);
}

BOOL _input_device_add_handler(struct Interrupt *handler)
{
    if (!g_input_base || !handler)
    {
        return FALSE;
    }

    if (input_handler_is_linked(g_input_base, handler))
    {
        return TRUE;
    }

    ((struct Node *)handler)->ln_Succ = NULL;
    ((struct Node *)handler)->ln_Pred = NULL;
    Enqueue(&g_input_base->ib_HandlerList, (struct Node *)handler);
    return TRUE;
}

void _input_device_remove_handler(struct Interrupt *handler)
{
    if (!g_input_base || !handler)
    {
        return;
    }

    if (input_handler_is_linked(g_input_base, handler))
    {
        Remove((struct Node *)handler);
        ((struct Node *)handler)->ln_Succ = NULL;
        ((struct Node *)handler)->ln_Pred = NULL;
    }
}

UWORD __g_lxa_input_PeekQualifier(register struct Library *dev __asm("a6"))
{
    struct InputBase *inputbase = (struct InputBase *)dev;

    if (!inputbase)
    {
        return 0;
    }

    return inputbase->ib_ActQualifier;
}

static struct Library * __g_lxa_input_InitDev(register struct Library *dev __asm("d0"),
                                              register BPTR seglist __asm("a0"),
                                              register struct ExecBase *sysb __asm("a6"))
{
    struct InputBase *inputbase = (struct InputBase *)dev;

    (void)sysb;

    inputbase->ib_SegList = seglist;
    input_init_defaults(inputbase);
    g_input_base = inputbase;

    return dev;
}

static void __g_lxa_input_Open(register struct Library *dev __asm("a6"),
                               register struct IORequest *ioreq __asm("a1"),
                               register ULONG unitn __asm("d0"),
                               register ULONG flags __asm("d1"))
{
    (void)unitn;
    (void)flags;

    ioreq->io_Error = 0;
    ioreq->io_Device = (struct Device *)dev;
    ioreq->io_Unit = NULL;

    dev->lib_OpenCnt++;
    dev->lib_Flags &= ~LIBF_DELEXP;
}

static BPTR __g_lxa_input_Close(register struct Library *dev __asm("a6"),
                                register struct IORequest *ioreq __asm("a1"))
{
    (void)ioreq;

    if (dev->lib_OpenCnt > 0)
    {
        dev->lib_OpenCnt--;
    }

    return 0;
}

static BPTR __g_lxa_input_Expunge(register struct Library *dev __asm("a6"))
{
    (void)dev;
    return 0;
}

static BPTR __g_lxa_input_BeginIO(register struct Library *dev __asm("a6"),
                                  register struct IORequest *ioreq __asm("a1"))
{
    struct InputBase *inputbase = (struct InputBase *)dev;
    struct IOStdReq *io = (struct IOStdReq *)ioreq;
    LONG error = 0;

    ioreq->io_Error = 0;
    io->io_Actual = 0;

    switch (ioreq->io_Command)
    {
        case IND_ADDHANDLER:
        {
            struct Interrupt *handler = (struct Interrupt *)io->io_Data;

            if (!handler)
            {
                error = IOERR_BADADDRESS;
                break;
            }

            if (!input_handler_is_linked(inputbase, handler))
            {
                ((struct Node *)handler)->ln_Succ = NULL;
                ((struct Node *)handler)->ln_Pred = NULL;
                Enqueue(&inputbase->ib_HandlerList, (struct Node *)handler);
            }
            break;
        }

        case IND_REMHANDLER:
        {
            struct Interrupt *handler = (struct Interrupt *)io->io_Data;

            if (!handler)
            {
                error = IOERR_BADADDRESS;
                break;
            }

            if (input_handler_is_linked(inputbase, handler))
            {
                Remove((struct Node *)handler);
                ((struct Node *)handler)->ln_Succ = NULL;
                ((struct Node *)handler)->ln_Pred = NULL;
            }
            break;
        }

        /* AmigaOS 3.1 keeps its own normalised copy; the request's timeval
         * is left untouched (verified on the reference, Phase 220). */
        case IND_SETTHRESH:
            inputbase->ib_KeyRepeatThreshold = ((struct timerequest *)ioreq)->tr_time;
            U_normalizeTimeval(&inputbase->ib_KeyRepeatThreshold);
            break;

        case IND_SETPERIOD:
            inputbase->ib_KeyRepeatPeriod = ((struct timerequest *)ioreq)->tr_time;
            U_normalizeTimeval(&inputbase->ib_KeyRepeatPeriod);
            break;

        case IND_SETMPORT:
            if (io->io_Length != 1)
            {
                error = IOERR_BADLENGTH;
                break;
            }
            inputbase->ib_MousePort = io->io_Data ? *((UBYTE *)io->io_Data) : 0;
            break;

        case IND_SETMTYPE:
            if (io->io_Length != 1)
            {
                error = IOERR_BADLENGTH;
                break;
            }
            inputbase->ib_MouseType = io->io_Data ? *((UBYTE *)io->io_Data) : 0;
            break;

        /* A written event reaches the handlers with its own qualifier; it
         * does not change the device's qualifier state (PeekQualifier()
         * reflects the keyboard and mouse only) - verified on AmigaOS 3.1. */
        case IND_WRITEEVENT:
            /* processed by the input task (Phase 251), which preempts a
             * writer of lower priority at once */
            if (g_input_task && FindTask(NULL) != g_input_task && io->io_Data)
            {
                ioreq->io_Flags &= ~IOF_QUICK;
                ioreq->io_Message.mn_Node.ln_Type = NT_MESSAGE;
                Disable();
                AddTail(&inputbase->ib_WriteList, &ioreq->io_Message.mn_Node);
                Enable();
                Signal(g_input_task, 1UL << INPUT_SIGB_WRITE);
                return 0;
            }
            error = input_write_event(inputbase, (struct InputEvent *)io->io_Data);
            break;

        /* IND_ADDEVENT (CMD_NONSTD+15) only exists since V47; this is a
         * V40 input.device, which rejects it like AmigaOS 3.1. */
        default:
            error = IOERR_NOCMD;
            break;
    }

    ioreq->io_Error = error;
    if (!(ioreq->io_Flags & IOF_QUICK))
    {
        ReplyMsg(&ioreq->io_Message);
    }

    return 0;
}

static ULONG __g_lxa_input_AbortIO(register struct Library *dev __asm("a6"),
                                   register struct IORequest *ioreq __asm("a1"))
{
    struct InputBase *inputbase = (struct InputBase *)dev;
    struct Node *node;

    /* a queued IND_WRITEEVENT that the input task has not taken yet */
    Disable();
    for (node = GETHEAD(&inputbase->ib_WriteList); node; node = GETSUCC(node))
    {
        if (node == &ioreq->io_Message.mn_Node)
        {
            Remove(node);
            Enable();
            ioreq->io_Error = IOERR_ABORTED;
            ReplyMsg(&ioreq->io_Message);
            return 0;
        }
    }
    Enable();
    return 0;
}

struct MyDataInit
{
    UWORD ln_Type_Init     ; UWORD ln_Type_Offset     ; UWORD ln_Type_Content     ;
    UBYTE ln_Name_Init     ; UBYTE ln_Name_Offset     ; ULONG ln_Name_Content     ;
    UWORD lib_Flags_Init   ; UWORD lib_Flags_Offset   ; UWORD lib_Flags_Content   ;
    UWORD lib_Version_Init ; UWORD lib_Version_Offset ; UWORD lib_Version_Content ;
    UWORD lib_Revision_Init; UWORD lib_Revision_Offset; UWORD lib_Revision_Content;
    UBYTE lib_IdString_Init; UBYTE lib_IdString_Offset; ULONG lib_IdString_Content;
    ULONG ENDMARK;
};

extern APTR              __g_lxa_input_FuncTab [];
extern struct MyDataInit __g_lxa_input_DataTab;
extern struct InitTable  __g_lxa_input_InitTab;
extern APTR              __g_lxa_input_EndResident;

static struct Resident __aligned ROMTag =
{
    RTC_MATCHWORD,
    &ROMTag,
    &__g_lxa_input_EndResident,
    RTF_AUTOINIT,
    VERSION,
    NT_DEVICE,
    0,
    &_g_input_ExDevName[0],
    &_g_input_ExDevID[0],
    &__g_lxa_input_InitTab
};

APTR __g_lxa_input_EndResident;
struct Resident *__lxa_input_ROMTag = &ROMTag;

struct InitTable __g_lxa_input_InitTab =
{
    (ULONG)sizeof(struct InputBase),
    (APTR *)&__g_lxa_input_FuncTab[0],
    (APTR)&__g_lxa_input_DataTab,
    (APTR)__g_lxa_input_InitDev
};

APTR __g_lxa_input_FuncTab [] =
{
    __g_lxa_input_Open,
    __g_lxa_input_Close,
    __g_lxa_input_Expunge,
    NULL,
    __g_lxa_input_BeginIO,
    __g_lxa_input_AbortIO,
    __g_lxa_input_PeekQualifier,
    (APTR)((LONG)-1)
};

struct MyDataInit __g_lxa_input_DataTab =
{
    /* ln_Type      */ INITBYTE(OFFSET(Node,         ln_Type),      NT_DEVICE),
    /* ln_Name      */ 0x80, (UBYTE)(ULONG)OFFSET(Node,    ln_Name), (ULONG)&_g_input_ExDevName[0],
    /* lib_Flags    */ INITBYTE(OFFSET(Library,      lib_Flags),    LIBF_SUMUSED|LIBF_CHANGED),
    /* lib_Version  */ INITWORD(OFFSET(Library,      lib_Version),  VERSION),
    /* lib_Revision */ INITWORD(OFFSET(Library,      lib_Revision), REVISION),
    /* lib_IdString */ 0x80, (UBYTE)(ULONG)OFFSET(Library, lib_IdString), (ULONG)&_g_input_ExDevID[0],
    (ULONG)0
};
