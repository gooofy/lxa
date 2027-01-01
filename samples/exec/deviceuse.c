/*
 * DeviceUse: the ways to use a device, with timer.device: DoIO(), SendIO() with WaitIO(),
 * CheckIO() and AbortIO().
 *
 * Returns 10 if a request comes back too early, too late, in the wrong order or with the wrong
 * error.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <exec/errors.h>
#include <exec/io.h>
#include <exec/ports.h>
#include <devices/timer.h>

#include <clib/exec_protos.h>

#include "../check.h"

#define TIMERS 3
#define IO(timer) ((struct IORequest *)(timer))

static struct MsgPort *g_port;
static struct timerequest *g_timer[TIMERS];

static void ask(struct timerequest *timer, ULONG micros)
{
    timer->tr_node.io_Command = TR_ADDREQUEST;
    timer->tr_time.tv_secs = micros / 1000000;
    timer->tr_time.tv_micro = micros % 1000000;
}

/* milliseconds since the first call, by the device's own clock */
static LONG now(void)
{
    static ULONG first;
    struct timerequest clock = *g_timer[0];

    clock.tr_node.io_Command = TR_GETSYSTIME;
    DoIO(IO(&clock));
    if (!first)
        first = clock.tr_time.tv_secs;
    return (clock.tr_time.tv_secs - first) * 1000 + clock.tr_time.tv_micro / 1000;
}

/* `late`: what the program may need itself, and two frames for UNIT_VBLANK */
static void check_time(const char *what, LONG since, LONG wanted)
{
    LONG late = now() - since - wanted;

    printf("%s: %ld ms and %ld\n", what, (long)wanted, (long)late);
    if (late < 0 || late > 100)
        check_text("  in time", "no", "yes");
}

static void wait_for_one(const char *unit)
{
    LONG start = now();

    ask(g_timer[0], 300000);
    check("DoIO", DoIO(IO(g_timer[0])), 0);
    check_time(unit, start, 300);
}

/* sent together, they come back in the order of their times */
static void wait_for_three(void)
{
    static const ULONG micros[TIMERS] = { 250000, 50000, 150000 };
    LONG start = now();
    char order[TIMERS + 1] = "";
    int i, n;

    for (i = 0; i < TIMERS; i++)
    {
        ask(g_timer[i], micros[i]);
        SendIO(IO(g_timer[i]));
    }
    for (n = 0; n < TIMERS; n++)
    {
        struct Message *msg = WaitPort(g_port);

        for (i = 0; i < TIMERS; i++)
            if (msg == &g_timer[i]->tr_node.io_Message)
                break;
        if (i == TIMERS)
            break;
        check("WaitIO", WaitIO(IO(g_timer[i])), 0);     /* takes it from the port */
        order[n] = '1' + i;
    }
    check_text("order of the answers", order, "231");
    check_time("three with SendIO", start, 250);
}

static void look_for_one(void)
{
    struct IORequest *io = IO(g_timer[0]);
    LONG start = now(), looks = 0;

    ask(g_timer[0], 100000);
    SendIO(io);
    check_true("CheckIO: not yet", !CheckIO(io));
    while (!CheckIO(io))
        looks++;
    check_true("it takes a while", looks > 10);
    check("WaitIO", WaitIO(io), 0);
    check_time("one with CheckIO", start, 100);
}

static void stop_one(void)
{
    struct IORequest *io = IO(g_timer[0]);
    LONG start = now();

    ask(g_timer[0], 60000000);
    SendIO(io);
    AbortIO(io);
    check("WaitIO after AbortIO", WaitIO(io), IOERR_ABORTED);
    check_time("a minute that was called off", start, 0);
}

static BOOL use(ULONG unit, const char *name)
{
    int i;

    if (OpenDevice((STRPTR)TIMERNAME, unit, IO(g_timer[0]), 0))
        return FALSE;
    for (i = 1; i < TIMERS; i++)
    {
        g_timer[i]->tr_node.io_Device = g_timer[0]->tr_node.io_Device;
        g_timer[i]->tr_node.io_Unit = g_timer[0]->tr_node.io_Unit;
    }
    printf("-- %s\n", name);
    wait_for_one(name);
    wait_for_three();
    look_for_one();
    stop_one();
    CloseDevice(IO(g_timer[0]));
    return TRUE;
}

int main(void)
{
    BOOL ok;
    int i;

    ok = (g_port = CreateMsgPort()) != NULL;
    for (i = 0; i < TIMERS && ok; i++)
        ok = (g_timer[i] = (struct timerequest *)CreateIORequest(g_port, sizeof(struct timerequest))) != NULL;
    if (!ok || !use(UNIT_MICROHZ, "UNIT_MICROHZ") || !use(UNIT_VBLANK, "UNIT_VBLANK"))
        g_rc = 20;
    for (i = 0; i < TIMERS; i++)
        DeleteIORequest(IO(g_timer[i]));
    DeleteMsgPort(g_port);
    return g_rc;
}
