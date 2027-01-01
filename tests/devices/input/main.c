/*
 * Test for input.device handler ordering, event dispatch, and qualifier state.
 *
 * Validated against AmigaOS 3.1 (Phase 220): both handlers sit above
 * Intuition (pri 50) and the second one swallows every event, so the
 * injected keys and clicks never reach Intuition or the active window.
 * On 3.1, IND_WRITEEVENT passes the event's own qualifier to the handlers
 * but does not change PeekQualifier() (that reflects the real keyboard and
 * mouse), IND_SETTHRESH/IND_SETPERIOD leave the request untouched and
 * IND_ADDEVENT (V47) is an unknown command.
 */

#include <exec/types.h>
#include <exec/io.h>
#include <exec/interrupts.h>
#include <exec/memory.h>
#include <exec/ports.h>
#include <exec/errors.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <devices/timer.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <proto/input.h>
#include <inline/exec.h>
#include <inline/dos.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
struct Device *InputBase;

static UWORD g_first_count = 0;
static UWORD g_second_count = 0;
static UWORD g_first_last_class = 0;
static UWORD g_second_last_class = 0;
static UWORD g_first_last_code = 0;
static UWORD g_second_last_code = 0;
static UWORD g_first_last_qual = 0;
static UWORD g_second_last_qual = 0;
static WORD g_first_last_x = 0;
static WORD g_first_last_y = 0;
static WORD g_second_last_x = 0;
static WORD g_second_last_y = 0;

static void print(const char *s)
{
    BPTR out = Output();
    LONG len = 0;
    const char *p = s;

    while (*p++) len++;
    Write(out, (CONST APTR)s, len);
}

static void print_num(LONG num)
{
    char buf[16];
    int i = 0;
    BOOL neg = FALSE;

    if (num < 0) {
        neg = TRUE;
        num = -num;
    }

    if (num == 0) {
        buf[i++] = '0';
    } else {
        char temp[16];
        int j = 0;
        while (num > 0) {
            temp[j++] = '0' + (num % 10);
            num /= 10;
        }
        if (neg) buf[i++] = '-';
        while (j > 0) {
            buf[i++] = temp[--j];
        }
    }
    buf[i] = '\0';
    print(buf);
}

static void test_ok(const char *msg)
{
    print("OK: ");
    print(msg);
    print("\n");
}

static int errors = 0;

static void test_fail(const char *msg)
{
    errors++;
    print("FAIL: ");
    print(msg);
    print("\n");
}

/* Events written by this test carry TEST_SUBCLASS; anything else in the
 * chain (e.g. the input.device timer events) is passed on untouched. */
#define TEST_SUBCLASS 0x5A

static struct InputEvent *first_handler(register struct InputEvent *events __asm("a0"),
                                        register APTR data __asm("a1"))
{
    struct InputEvent *event;
    UWORD mark = (UWORD)(ULONG)data;

    for (event = events; event; event = event->ie_NextEvent) {
        if (event->ie_SubClass != TEST_SUBCLASS)
            continue;
        g_first_count++;
        g_first_last_class = event->ie_Class;
        g_first_last_code = event->ie_Code;
        g_first_last_qual = event->ie_Qualifier | mark;
        g_first_last_x = event->ie_X;
        g_first_last_y = event->ie_Y;
        event->ie_Qualifier |= mark;
    }

    return events;
}

static struct InputEvent *second_handler(register struct InputEvent *chain __asm("a0"),
                                         register APTR data __asm("a1"))
{
    struct InputEvent *event;
    struct InputEvent *events = chain;
    struct InputEvent **link = &events;
    UWORD mark = (UWORD)(ULONG)data;

    while ((event = *link) != NULL) {
        if (event->ie_SubClass != TEST_SUBCLASS) {
            link = &event->ie_NextEvent;
            continue;
        }
        g_second_count++;
        g_second_last_class = event->ie_Class;
        g_second_last_code = event->ie_Code;
        g_second_last_qual = event->ie_Qualifier | mark;
        g_second_last_x = event->ie_X;
        g_second_last_y = event->ie_Y;
        event->ie_Qualifier |= mark;
        /* swallow the test event: it must not reach Intuition */
        *link = event->ie_NextEvent;
    }

    return events;
}

static void reset_counters(void)
{
    g_first_count = 0;
    g_second_count = 0;
    g_first_last_class = 0;
    g_second_last_class = 0;
    g_first_last_code = 0;
    g_second_last_code = 0;
    g_first_last_qual = 0;
    g_second_last_qual = 0;
    g_first_last_x = 0;
    g_first_last_y = 0;
    g_second_last_x = 0;
    g_second_last_y = 0;
}

int main(void)
{
    struct MsgPort *input_port;
    struct IOStdReq *input_req;
    struct Interrupt first_interrupt;
    struct Interrupt second_interrupt;
    struct InputEvent event;
    struct InputEvent add_events[2];
    struct TimeRequest *time_req;
    UBYTE mouse_value;
    LONG error;

    print("Testing input.device\n");

    input_port = CreateMsgPort();
    if (!input_port) {
        test_fail("CreateMsgPort failed");
        return 1;
    }

    input_req = (struct IOStdReq *)CreateIORequest(input_port, sizeof(struct IOStdReq));
    if (!input_req) {
        test_fail("CreateIORequest failed");
        DeleteMsgPort(input_port);
        return 1;
    }

    error = OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)input_req, 0);
    if (error != 0) {
        test_fail("OpenDevice(input.device) failed");
        DeleteIORequest((struct IORequest *)input_req);
        DeleteMsgPort(input_port);
        return 1;
    }
    InputBase = input_req->io_Device;
    test_ok("input.device opened");

    if (input_req->io_Device == InputBase && InputBase != NULL) {
        test_ok("OpenDevice stored InputBase");
    } else {
        test_fail("OpenDevice did not store InputBase");
        CloseDevice((struct IORequest *)input_req);
        DeleteIORequest((struct IORequest *)input_req);
        DeleteMsgPort(input_port);
        return 1;
    }

    first_interrupt.is_Node.ln_Type = NT_INTERRUPT;
    first_interrupt.is_Node.ln_Pri = 100;
    first_interrupt.is_Node.ln_Name = (STRPTR)"input-first";
    first_interrupt.is_Data = (APTR)0x0100;
    first_interrupt.is_Code = (VOID (*)())first_handler;

    second_interrupt.is_Node.ln_Type = NT_INTERRUPT;
    second_interrupt.is_Node.ln_Pri = 90;
    second_interrupt.is_Node.ln_Name = (STRPTR)"input-second";
    second_interrupt.is_Data = (APTR)0x0200;
    second_interrupt.is_Code = (VOID (*)())second_handler;

    input_req->io_Command = IND_ADDHANDLER;
    input_req->io_Data = &second_interrupt;
    input_req->io_Flags = IOF_QUICK;
    DoIO((struct IORequest *)input_req);
    if (input_req->io_Error == 0) {
        test_ok("IND_ADDHANDLER adds lower priority handler");
    } else {
        test_fail("IND_ADDHANDLER lower priority failed");
        CloseDevice((struct IORequest *)input_req);
        DeleteIORequest((struct IORequest *)input_req);
        DeleteMsgPort(input_port);
        return 1;
    }

    input_req->io_Command = IND_ADDHANDLER;
    input_req->io_Data = &first_interrupt;
    input_req->io_Flags = IOF_QUICK;
    DoIO((struct IORequest *)input_req);
    if (input_req->io_Error == 0) {
        test_ok("IND_ADDHANDLER adds higher priority handler");
    } else {
        test_fail("IND_ADDHANDLER higher priority failed");
        CloseDevice((struct IORequest *)input_req);
        DeleteIORequest((struct IORequest *)input_req);
        DeleteMsgPort(input_port);
        return 1;
    }

    reset_counters();
    event.ie_NextEvent = NULL;
    event.ie_Class = IECLASS_RAWKEY;
    event.ie_SubClass = TEST_SUBCLASS;
    event.ie_Code = 0x20;
    event.ie_Qualifier = IEQUALIFIER_LSHIFT;
    event.ie_X = 12;
    event.ie_Y = 34;

    input_req->io_Command = IND_WRITEEVENT;
    input_req->io_Data = &event;
    input_req->io_Flags = IOF_QUICK;
    DoIO((struct IORequest *)input_req);

    if (input_req->io_Error == 0) {
        test_ok("IND_WRITEEVENT succeeded");
    } else {
        test_fail("IND_WRITEEVENT failed");
    }

    if (g_first_count == 1 && g_second_count == 1) {
        test_ok("Both handlers received rawkey event");
    } else {
        test_fail("Handlers did not receive rawkey event");
    }

    if (g_first_last_class == IECLASS_RAWKEY && g_second_last_class == IECLASS_RAWKEY) {
        test_ok("Rawkey class delivered");
    } else {
        test_fail("Wrong class delivered to handlers");
    }

    if ((g_second_last_qual & 0x0300) == 0x0300) {
        test_ok("Handler chain preserves priority ordering and mutations");
    } else {
        test_fail("Handler ordering/mutation mismatch");
    }

    if (g_first_last_x == 12 && g_first_last_y == 34 && g_second_last_x == 12 && g_second_last_y == 34) {
        test_ok("Event coordinates preserved");
    } else {
        test_fail("Event coordinates mismatch");
    }

    if (PeekQualifier() == 0) {
        test_ok("IND_WRITEEVENT rawkey does not change PeekQualifier");
    } else {
        test_fail("PeekQualifier changed by written rawkey event");
    }

    reset_counters();
    event.ie_Class = IECLASS_RAWKEY;
    event.ie_Code = 0x21;
    event.ie_Qualifier = IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT |
                         IEQUALIFIER_CAPSLOCK | IEQUALIFIER_CONTROL |
                         IEQUALIFIER_LALT | IEQUALIFIER_RALT |
                         IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND |
                         IEQUALIFIER_NUMERICPAD | IEQUALIFIER_REPEAT |
                         IEQUALIFIER_INTERRUPT |
                         IEQUALIFIER_MULTIBROADCAST;
    event.ie_X = 1;
    event.ie_Y = 2;

    input_req->io_Command = IND_WRITEEVENT;
    input_req->io_Data = &event;
    input_req->io_Flags = IOF_QUICK;
    DoIO((struct IORequest *)input_req);

    if (input_req->io_Error == 0) {
        test_ok("IND_WRITEEVENT preserves transient key qualifier bits");
    } else {
        test_fail("IND_WRITEEVENT transient key qualifiers failed");
    }

    if ((g_first_last_qual & (IEQUALIFIER_REPEAT | IEQUALIFIER_INTERRUPT |
                              IEQUALIFIER_MULTIBROADCAST)) ==
        (IEQUALIFIER_REPEAT | IEQUALIFIER_INTERRUPT |
         IEQUALIFIER_MULTIBROADCAST) &&
        (g_second_last_qual & (IEQUALIFIER_REPEAT | IEQUALIFIER_INTERRUPT |
                               IEQUALIFIER_MULTIBROADCAST)) ==
        (IEQUALIFIER_REPEAT | IEQUALIFIER_INTERRUPT |
         IEQUALIFIER_MULTIBROADCAST)) {
        test_ok("Handlers receive transient key qualifier bits");
    } else {
        test_fail("Transient key qualifier bits not delivered");
    }

    if (PeekQualifier() == 0) {
        test_ok("PeekQualifier ignores written key qualifiers");
    } else {
        test_fail("PeekQualifier latched written key qualifiers");
    }

    event.ie_Code = 0x21 | IECODE_UP_PREFIX;
    event.ie_Qualifier = 0;
    input_req->io_Command = IND_WRITEEVENT;
    input_req->io_Data = &event;
    input_req->io_Flags = IOF_QUICK;
    DoIO((struct IORequest *)input_req);

    if (input_req->io_Error == 0 && PeekQualifier() == 0) {
        test_ok("PeekQualifier clears key qualifiers on release snapshot");
    } else {
        test_fail("PeekQualifier did not clear released key qualifiers");
    }

    reset_counters();
    add_events[0].ie_NextEvent = NULL;
    add_events[0].ie_Class = IECLASS_RAWKEY;
    add_events[0].ie_SubClass = TEST_SUBCLASS;
    add_events[0].ie_Code = 0x60;
    add_events[0].ie_Qualifier = IEQUALIFIER_LSHIFT;
    add_events[0].ie_X = 0;
    add_events[0].ie_Y = 0;

    add_events[1].ie_NextEvent = NULL;
    add_events[1].ie_Class = IECLASS_POINTERPOS;
    add_events[1].ie_SubClass = TEST_SUBCLASS;
    add_events[1].ie_Code = 0;
    add_events[1].ie_Qualifier = IEQUALIFIER_LEFTBUTTON;
    add_events[1].ie_X = 77;
    add_events[1].ie_Y = 88;

    input_req->io_Command = IND_ADDEVENT;
    input_req->io_Data = add_events;
    input_req->io_Length = sizeof(add_events);
    input_req->io_Flags = IOF_QUICK;
    DoIO((struct IORequest *)input_req);

    if (input_req->io_Error == IOERR_NOCMD && g_first_count == 0 && g_second_count == 0) {
        test_ok("IND_ADDEVENT (V47) is an unknown command on V40");
    } else {
        test_fail("IND_ADDEVENT was not rejected");
    }

    mouse_value = 1;
    input_req->io_Command = IND_SETMPORT;
    input_req->io_Data = &mouse_value;
    input_req->io_Length = 1;
    input_req->io_Flags = IOF_QUICK;
    DoIO((struct IORequest *)input_req);
    if (input_req->io_Error == 0) {
        test_ok("IND_SETMPORT accepted byte payload");
    } else {
        test_fail("IND_SETMPORT failed");
    }

    mouse_value = 2;
    input_req->io_Command = IND_SETMTYPE;
    input_req->io_Data = &mouse_value;
    input_req->io_Length = 1;
    input_req->io_Flags = IOF_QUICK;
    DoIO((struct IORequest *)input_req);
    if (input_req->io_Error == 0) {
        test_ok("IND_SETMTYPE accepted byte payload");
    } else {
        test_fail("IND_SETMTYPE failed");
    }

    time_req = (struct TimeRequest *)input_req;
    time_req->tr_node.io_Command = IND_SETTHRESH;
    time_req->tr_node.io_Flags = IOF_QUICK;
    time_req->tr_time.tv_secs = 0;
    time_req->tr_time.tv_micro = 1250000;
    DoIO((struct IORequest *)time_req);
    if (time_req->tr_node.io_Error == 0) {
        test_ok("IND_SETTHRESH accepted timeval");
        if (time_req->tr_time.tv_secs == 0 && time_req->tr_time.tv_micro == 1250000) {
            test_ok("IND_SETTHRESH left the request timeval unchanged");
        } else {
            test_fail("IND_SETTHRESH modified the request timeval");
        }
    } else {
        test_fail("IND_SETTHRESH failed");
    }

    time_req->tr_node.io_Command = IND_SETPERIOD;
    time_req->tr_node.io_Flags = IOF_QUICK;
    time_req->tr_time.tv_secs = 0;
    time_req->tr_time.tv_micro = 2030000;
    DoIO((struct IORequest *)time_req);
    if (time_req->tr_node.io_Error == 0) {
        test_ok("IND_SETPERIOD accepted timeval");
        if (time_req->tr_time.tv_secs == 0 && time_req->tr_time.tv_micro == 2030000) {
            test_ok("IND_SETPERIOD left the request timeval unchanged");
        } else {
            test_fail("IND_SETPERIOD modified the request timeval");
        }
    } else {
        test_fail("IND_SETPERIOD failed");
    }

    reset_counters();
    event.ie_Class = IECLASS_RAWMOUSE;
    event.ie_Code = IECODE_LBUTTON;
    event.ie_Qualifier = IEQUALIFIER_LEFTBUTTON;
    event.ie_X = 9;
    event.ie_Y = 11;

    input_req->io_Command = IND_WRITEEVENT;
    input_req->io_Data = &event;
    input_req->io_Flags = IOF_QUICK;
    DoIO((struct IORequest *)input_req);

    if (g_first_count == 1 && g_second_count == 1 &&
        g_second_last_class == IECLASS_RAWMOUSE && g_second_last_code == IECODE_LBUTTON) {
        test_ok("Handlers received rawmouse event");
    } else {
        test_fail("Handlers did not receive rawmouse event");
    }

    if (PeekQualifier() == 0) {
        test_ok("IND_WRITEEVENT mouse button does not change PeekQualifier");
    } else {
        test_fail("PeekQualifier changed by written mouse event");
    }

    event.ie_Code = IECODE_MBUTTON;
    event.ie_Qualifier = IEQUALIFIER_LEFTBUTTON | IEQUALIFIER_RBUTTON |
                         IEQUALIFIER_MIDBUTTON | IEQUALIFIER_REPEAT |
                         IEQUALIFIER_INTERRUPT |
                         IEQUALIFIER_MULTIBROADCAST;

    input_req->io_Command = IND_WRITEEVENT;
    input_req->io_Data = &event;
    input_req->io_Flags = IOF_QUICK;
    DoIO((struct IORequest *)input_req);

    if (input_req->io_Error == 0 &&
        (g_second_last_qual & (IEQUALIFIER_REPEAT | IEQUALIFIER_INTERRUPT |
                               IEQUALIFIER_MULTIBROADCAST)) ==
        (IEQUALIFIER_REPEAT | IEQUALIFIER_INTERRUPT | IEQUALIFIER_MULTIBROADCAST)) {
        test_ok("IND_WRITEEVENT preserves transient mouse qualifier bits");
    } else {
        test_fail("IND_WRITEEVENT transient mouse qualifiers failed");
    }

    if (PeekQualifier() == 0) {
        test_ok("PeekQualifier ignores written mouse qualifiers");
    } else {
        test_fail("PeekQualifier latched written mouse qualifiers");
    }

    event.ie_Code = IECODE_MBUTTON | IECODE_UP_PREFIX;
    event.ie_Qualifier = 0;
    input_req->io_Command = IND_WRITEEVENT;
    input_req->io_Data = &event;
    input_req->io_Flags = IOF_QUICK;
    DoIO((struct IORequest *)input_req);

    event.ie_Code = IECODE_LBUTTON | IECODE_UP_PREFIX;
    DoIO((struct IORequest *)input_req);

    if (input_req->io_Error == 0 && PeekQualifier() == 0) {
        test_ok("PeekQualifier clears mouse qualifiers on release snapshot");
    } else {
        test_fail("PeekQualifier did not clear released mouse qualifiers");
    }

    input_req->io_Command = IND_REMHANDLER;
    input_req->io_Data = &first_interrupt;
    input_req->io_Flags = IOF_QUICK;
    DoIO((struct IORequest *)input_req);
    if (input_req->io_Error == 0) {
        test_ok("IND_REMHANDLER removed first handler");
    } else {
        test_fail("IND_REMHANDLER first handler failed");
    }

    input_req->io_Command = IND_REMHANDLER;
    input_req->io_Data = &second_interrupt;
    input_req->io_Flags = IOF_QUICK;
    DoIO((struct IORequest *)input_req);
    if (input_req->io_Error == 0) {
        test_ok("IND_REMHANDLER removed second handler");
    } else {
        test_fail("IND_REMHANDLER second handler failed");
    }

    /* a harmless event: nobody may act on it once our handlers are gone */
    reset_counters();
    event.ie_Class = IECLASS_NULL;
    event.ie_Code = 0;
    event.ie_Qualifier = 0;
    event.ie_X = 0;
    event.ie_Y = 0;

    input_req->io_Command = IND_WRITEEVENT;
    input_req->io_Data = &event;
    input_req->io_Flags = IOF_QUICK;
    DoIO((struct IORequest *)input_req);

    if (input_req->io_Error == 0 && g_first_count == 0 && g_second_count == 0) {
        test_ok("Removed handlers stop receiving events");
    } else {
        test_fail("Removed handlers still received events");
    }

    CloseDevice((struct IORequest *)input_req);
    DeleteIORequest((struct IORequest *)input_req);
    DeleteMsgPort(input_port);

    if (errors) {
        print("FAIL: input.device had errors\n");
        return 10;
    }
    print("PASS: input.device tests passed\n");
    return 0;
}
