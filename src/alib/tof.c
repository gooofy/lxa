/*
 * tof.c - AddTOF(), RemTOF()
 *
 * Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */

#include <exec/interrupts.h>
#include <graphics/graphint.h>
#include <hardware/intbits.h>

#include <proto/exec.h>
#include <clib/alib_protos.h>

extern LONG alib_tof_server();          /* tofserver.s */

/* The first fields of a struct Isrvstr are those of a struct Interrupt. */
VOID AddTOF(struct Isrvstr *i, LONG (*function)(APTR), APTR args)
{
    i->Iptr = i;
    i->code = alib_tof_server;
    i->ccode = function;
    i->Carg = args;
    AddIntServer(INTB_VERTB, (struct Interrupt *)i);
}

VOID RemTOF(struct Isrvstr *i)
{
    RemIntServer(INTB_VERTB, (struct Interrupt *)i);
}
