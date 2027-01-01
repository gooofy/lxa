/*
 * DeviceUse: the ways to use a device, with timer.device: SendIO() with WaitIO(), AbortIO(),
 * CheckIO() and DoIO().
 *
 * Returns 10 if a request comes back too early, much too late, in the wrong order or with the
 * wrong error.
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

#define TIMERS 4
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

/* A request must not be early.  How late the answer is seen depends on what else runs: two
 * programs of the same priority that never wait make it 0.1 s already.  So the limit is far
 * beyond what a busy Amiga needs, and only finds a device that counts wrong. */
static void check_time(const char *what, LONG since, LONG wanted)
{
    LONG late = now() - since - wanted;

    printf("%s: %ld ms and %ld\n", what, (long)wanted, (long)late);
    if (late < 0 || late > 20000)
        check_text("  in time", "no", "yes");
}

/* Sent together, they come back in the order of their times, and first the one that is called
 * off.  Nobody else runs while they are sent: a break there would change the order. */
static void several(void)
{
    static const ULONG micros[TIMERS] = { 250000, 50000, 60000000, 150000 };
    LONG start = now();
    char order[TIMERS + 1] = "";
    int i, n;

    Forbid();
    for (i = 0; i < TIMERS; i++)
    {
        ask(g_timer[i], micros[i]);
        SendIO(IO(g_timer[i]));
    }
    AbortIO(IO(g_timer[2]));
    Permit();
    for (n = 0; n < TIMERS; n++)
    {
        struct Message *msg = WaitPort(g_port);

        for (i = 0; i < TIMERS - 1; i++)
            if (msg == &g_timer[i]->tr_node.io_Message)
                break;
        check("WaitIO", WaitIO(IO(g_timer[i])), i == 2 ? IOERR_ABORTED : 0);    /* takes it from the port */
        order[n] = '1' + i;
    }
    check_text("order of the answers", order, "3241");
    check_time("the last of them", start, 250);
}

static void look_for_one(void)
{
    struct IORequest *io = IO(g_timer[0]);
    LONG start = now();
    BOOL early;

    ask(g_timer[0], 100000);
    Forbid();
    SendIO(io);
    early = CheckIO(io) != NULL;
    Permit();
    while (!CheckIO(io))
        ;
    check_true("CheckIO: not at once", !early);
    check("WaitIO", WaitIO(io), 0);
    check_time("found with CheckIO", start, 100);
}

static void wait_for_one(void)
{
    LONG start = now();

    ask(g_timer[0], 300000);
    check("DoIO", DoIO(IO(g_timer[0])), 0);
    check_time("one with DoIO", start, 300);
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
    several();
    look_for_one();
    wait_for_one();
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
