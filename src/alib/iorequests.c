/*
 * iorequests.c - CreateExtIO(), DeleteExtIO(), CreateStdIO(), DeleteStdIO()
 *
 * Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */

#include <exec/io.h>
#include <exec/memory.h>

#include <proto/exec.h>
#include <clib/alib_protos.h>

struct IORequest *CreateExtIO(CONST struct MsgPort *port, LONG size)
{
    struct IORequest *req;

    if (!port)
        return NULL;
    req = AllocMem(size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!req)
        return NULL;
    req->io_Message.mn_Node.ln_Type = NT_MESSAGE;
    req->io_Message.mn_ReplyPort = (struct MsgPort *)port;
    req->io_Message.mn_Length = size;       /* for DeleteExtIO() */
    return req;
}

VOID DeleteExtIO(struct IORequest *req)
{
    if (req)
        FreeMem(req, req->io_Message.mn_Length);
}

struct IOStdReq *CreateStdIO(CONST struct MsgPort *port)
{
    return (struct IOStdReq *)CreateExtIO(port, sizeof(struct IOStdReq));
}

VOID DeleteStdIO(struct IOStdReq *req)
{
    DeleteExtIO((struct IORequest *)req);
}
