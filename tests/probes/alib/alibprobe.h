/*
 * alibprobe.h - for the probes of src/alib, lxa's own functions of amiga.lib
 *
 * The probes are linked with them, so 3.1 and lxa run the same functions; what
 * the functions make of 3.1's answers is the expected output.
 */
#ifndef ALIBPROBE_H
#define ALIBPROBE_H

#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/tasks.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <inline/dos.h>
#include <inline/exec.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

/* Write() waits, and then other tasks run in the middle of a Forbid(): what the
 * probe prints between all_from_here() and all_back() is written at the end. */
static char held_text[8000];
static LONG held_length, holding;

static void write_or_hold(BPTR file, const void *text, LONG length)
{
    const char *p = text;

    if (!holding)
        Write(file, (APTR)text, length);
    else
        while (length-- && held_length < (LONG)sizeof(held_text))
            held_text[held_length++] = *p++;
}

#undef Write
#define Write(file, text, length) write_or_hold(file, text, length)
#include "probe.h"

/* -- is everything given back? ------------------------------------------------ */

static ULONG memory_before, signals_before;

/* No other task runs until all_back(), so nobody else changes the memory. */
static void all_from_here(void)
{
    Forbid();
    holding = 1;
    signals_before = FindTask(NULL)->tc_SigAlloc;
    memory_before = AvailMem(MEMF_ANY);
}

static void all_back(const char *label)
{
    ULONG memory = AvailMem(MEMF_ANY), signals = FindTask(NULL)->tc_SigAlloc;

    Permit();
    holding = 0;
    Write(Output(), held_text, held_length);
    held_length = 0;
    probe_s(label);
    probe_s(memory == memory_before ? ": memory back" : ": MEMORY LOST");
    probe_s(signals == signals_before ? ", signals back\n" : ", SIGNALS LOST\n");
}

/* -- no memory, no signals ---------------------------------------------------- */

static APTR no_memory(void)
{
    return NULL;
}

/* AllocMem() fails from here on, for everybody: only under Forbid() */
static APTR real_allocmem;

static void memory_gone(void)
{
    real_allocmem = SetFunction((struct Library *)SysBase, -198, (APTR)no_memory);
}

static void memory_here(void)
{
    SetFunction((struct Library *)SysBase, -198, real_allocmem);
}

static ULONG taken;

static void signals_gone(void)
{
    BYTE s;

    for (taken = 0; (s = AllocSignal(-1)) != -1; taken |= 1UL << s)
        ;
}

static void signals_here(void)
{
    int s;

    for (s = 0; s < 32; s++)
        if (taken & (1UL << s))
            FreeSignal(s);
}

/* -- registers ---------------------------------------------------------------- */

/* Calls function(a, b, c, d) with known values in D2-D7 and A2-A6; `changed` has
 * a bit for each register that is another one afterwards (bit 0: D2, 6: A2). */
ULONG kept_call(APTR function, ULONG a, ULONG b, ULONG c, ULONG d);
extern ULONG changed;

__asm__("       .text\n"
        "       .even\n"
        "       .globl  _kept_call\n"
        "_kept_call:\n"
        "       movem.l d2-d7/a2-a6,-(sp)\n"
        "       move.l  48(sp),a0\n"
        "       move.l  64(sp),-(sp)\n"
        "       move.l  64(sp),-(sp)\n"
        "       move.l  64(sp),-(sp)\n"
        "       move.l  64(sp),-(sp)\n"
        "       movem.l kept_values,d2-d7/a2-a6\n"
        "       jsr     (a0)\n"
        "       lea     16(sp),sp\n"
        "       movem.l d2-d7/a2-a6,-(sp)\n"
        "       moveq   #0,d1\n"
        "       moveq   #10,d2\n"
        "       lea     44(sp),a0\n"
        "       lea     kept_values+44,a1\n"
        "1:     add.l   d1,d1\n"
        "       move.l  -(a0),d3\n"
        "       cmp.l   -(a1),d3\n"
        "       beq.s   2f\n"
        "       addq.l  #1,d1\n"
        "2:     dbra    d2,1b\n"
        "       move.l  d1,_changed\n"
        "       lea     44(sp),sp\n"
        "       movem.l (sp)+,d2-d7/a2-a6\n"
        "       rts\n"
        "       .even\n"
        "kept_values:\n"
        "       .long   0xd2d2d2d2,0xd3d3d3d3,0xd4d4d4d4,0xd5d5d5d5,0xd6d6d6d6,0xd7d7d7d7\n"
        "       .long   0xa2a2a2a2,0xa3a3a3a3,0xa4a4a4a4,0xa5a5a5a5,0xa6a6a6a6\n"
        "       .globl  _changed\n"
        "_changed:\n"
        "       .long   0\n");

static void kept(const char *label)
{
    probe_s(label);
    if (changed) {
        probe_s(": registers changed ");
        probe_hex(changed, 3);
        probe_ch('\n');
    } else
        probe_s(": registers kept\n");
}

#endif
