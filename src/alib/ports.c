/*
 * ports.c - CreatePort(), DeletePort()
 *
 * Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */

#include <exec/memory.h>
#include <exec/ports.h>

#include <proto/exec.h>
#include <clib/alib_protos.h>

struct MsgPort *CreatePort(CONST_STRPTR name, LONG pri)
{
    BYTE signal = AllocSignal(-1);
    struct MsgPort *port;

    if (signal == -1)
        return NULL;
    port = AllocMem(sizeof(*port), MEMF_PUBLIC | MEMF_CLEAR);
    if (!port)
    {
        FreeSignal(signal);
        return NULL;
    }
    port->mp_Node.ln_Type = NT_MSGPORT;
    port->mp_Node.ln_Name = (char *)name;
    port->mp_Node.ln_Pri = pri;
    port->mp_Flags = PA_SIGNAL;
    port->mp_SigBit = signal;
    port->mp_SigTask = FindTask(NULL);
    NewList(&port->mp_MsgList);
    if (name)
        AddPort(port);
    return port;
}

VOID DeletePort(struct MsgPort *port)
{
    if (!port)
        return;
    if (port->mp_Node.ln_Name)
        RemPort(port);
    FreeSignal(port->mp_SigBit);
    FreeMem(port, sizeof(*port));
}
