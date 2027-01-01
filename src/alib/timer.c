/*
 * timer.c - DoTimer(), TimeDelay()
 *
 * Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */

#include <devices/timer.h>
#include <exec/io.h>

#include <proto/exec.h>
#include <clib/alib_protos.h>

/* `command` for the timer.device's `unit` with *time, which gets what the device
 * answers.  0, or what went wrong. */
LONG DoTimer(TimeVal_Type *time, LONG unit, LONG command)
{
    struct MsgPort port = {{0}};
    struct timerequest req = {{{{0}}}};
    BYTE signal = AllocSignal(-1);
    LONG error;

    if (signal == -1)
        return -1;
    port.mp_Node.ln_Type = NT_MSGPORT;
    port.mp_Flags = PA_SIGNAL;
    port.mp_SigBit = signal;
    port.mp_SigTask = FindTask(NULL);
    NewList(&port.mp_MsgList);
    req.tr_node.io_Message.mn_Node.ln_Type = NT_MESSAGE;
    req.tr_node.io_Message.mn_ReplyPort = &port;
    req.tr_node.io_Message.mn_Length = sizeof(req);

    error = OpenDevice((CONST_STRPTR)TIMERNAME, unit, &req.tr_node, 0);
    if (!error)
    {
        req.tr_node.io_Command = command;
        req.tr_time = *(struct timeval *)time;
        error = DoIO(&req.tr_node);
        *(struct timeval *)time = req.tr_time;
        CloseDevice(&req.tr_node);
    }
    FreeSignal(signal);
    return error;
}

LONG TimeDelay(LONG unit, ULONG secs, ULONG micros)
{
    struct timeval time;

    time.tv_secs = secs;
    time.tv_micro = micros;
    return DoTimer((TimeVal_Type *)&time, unit, TR_ADDREQUEST);
}
