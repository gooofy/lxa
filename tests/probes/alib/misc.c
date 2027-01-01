/*
 * Probe: amiga.lib FastRand(), RangeRand(), TimeDelay(), DoTimer(), AddTOF(),
 * RemTOF() and waitbeam().
 */
#include <devices/timer.h>
#include <graphics/gfxbase.h>
#include <graphics/graphint.h>
#include <clib/graphics_protos.h>
#include <inline/graphics.h>
#include "alibprobe.h"

extern ULONG RangeSeed;
struct GfxBase *GfxBase = NULL;

static ULONG micros_since(struct timeval *then)
{
    struct timeval now;

    DoTimer((TimeVal_Type *)&now, UNIT_VBLANK, TR_GETSYSTIME);
    return (now.tv_secs - then->tv_secs) * 1000000 + now.tv_micro - then->tv_micro;
}

static volatile ULONG first, second;

static LONG count_first(APTR arg)
{
    (*(ULONG *)arg)++;
    return 1;
}

static LONG count_second(APTR arg)
{
    (*(ULONG *)arg)++;
    return 0;
}

int main(void)
{
    static const ULONG seeds[] = {0, 1, 0x1234, 0x7fffffff, 0x80000000, 0xffffffff, 0x1d872b41};
    static const ULONG ranges[] = {1, 2, 3, 10, 100, 32768, 65535, 65536 + 5};
    struct Isrvstr one = {{0}}, two = {{0}};
    struct timeval start, tv;
    ULONG i, k, v, low, high;
    LONG line, there;

    P_SECTION("FastRand");
    for (i = 0; i < 7; i++) {
        probe_hex(seeds[i], 8);
        P_HEX("", FastRand(seeds[i]));
    }
    for (i = 0, v = 1; i < 1000; i++)
        v = FastRand(v);
    P_HEX("1000 times from 1", v);

    P_SECTION("RangeRand");
    P_HEX("RangeSeed", RangeSeed);
    for (k = 0; k < 8; k++) {
        RangeSeed = 1;
        for (i = 0, low = ~0UL, high = 0; i < 2000; i++) {
            v = RangeRand(ranges[k]);
            low = v < low ? v : low;
            high = v > high ? v : high;
        }
        probe_dec(ranges[k]);
        probe_s(": ");
        probe_dec(low);
        probe_s(" to ");
        probe_dec(high);
        P_HEX(", RangeSeed", RangeSeed);
    }
    RangeSeed = 1;
    for (i = 0, high = 0; i < 2000; i++) {
        v = RangeRand(0);
        high = v > high ? v : high;
    }
    P_BOOL("0 is 65536", high > 60000);

    P_SECTION("TimeDelay, DoTimer");
    tv.tv_secs = tv.tv_micro = 0;
    P_LONG("DoTimer(TR_GETSYSTIME)", DoTimer((TimeVal_Type *)&start, UNIT_VBLANK, TR_GETSYSTIME));
    P_BOOL("a time", start.tv_secs && start.tv_micro < 1000000);
    P_LONG("TimeDelay(UNIT_VBLANK, 0, 300000)", TimeDelay(UNIT_VBLANK, 0, 300000));
    v = micros_since(&start);
    P_BOOL("took that long", v >= 300000 && v < 500000);
    DoTimer((TimeVal_Type *)&start, UNIT_VBLANK, TR_GETSYSTIME);
    P_LONG("TimeDelay(UNIT_MICROHZ, 1, 0)", TimeDelay(UNIT_MICROHZ, 1, 0));
    v = micros_since(&start);
    P_BOOL("took that long", v >= 1000000 && v < 1200000);
    P_BOOL("no such unit: error", TimeDelay(99, 0, 1000));
    tv.tv_micro = 1000;
    P_BOOL("no such unit: error", DoTimer((TimeVal_Type *)&tv, 99, TR_ADDREQUEST));
    P_BOOL("no such command: error", DoTimer((TimeVal_Type *)&tv, UNIT_VBLANK, 99));
    signals_gone();
    P_BOOL("no signal: error", TimeDelay(UNIT_VBLANK, 0, 1000));
    signals_here();
    v = FindTask(NULL)->tc_SigAlloc;
    TimeDelay(UNIT_VBLANK, 0, 1000);
    TimeDelay(99, 0, 1000);
    P_BOOL("signals back", v == FindTask(NULL)->tc_SigAlloc);

    P_SECTION("AddTOF");
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    one.is_Node.ln_Type = two.is_Node.ln_Type = NT_INTERRUPT;
    one.is_Node.ln_Name = two.is_Node.ln_Name = (char *)"alib probe";
    one.is_Node.ln_Pri = 1;
    AddTOF(&one, count_first, (APTR)&first);
    AddTOF(&two, count_second, (APTR)&second);
    P_BOOL("Iptr, ccode, Carg", one.Iptr == &one && one.ccode == count_first && one.Carg == (APTR)&first);
    Delay(10);
    RemTOF(&one);
    RemTOF(&two);
    v = first;
    P_BOOL("called in each frame", first >= 9);     /* more often in the harness of lxa */
    P_BOOL("the next one, too, whatever the first returns", second + 1 >= first && second <= first + 1);
    Delay(5);
    P_BOOL("no more after RemTOF", first == v);

    P_SECTION("waitbeam");
    for (i = 0, there = 0; i < 20; i++) {
        Disable();
        waitbeam(200);
        line = VBeamPos();
        Enable();
        there += line >= 200;
    }
    P_BOOL("the beam is there or below", there >= 18);     /* a new frame may begin in between */
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
