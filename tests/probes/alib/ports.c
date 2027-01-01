/*
 * Probe: amiga.lib NewList(), CreatePort(), DeletePort(), CreateExtIO(),
 * CreateStdIO(), DeleteExtIO(), DeleteStdIO() and BeginIO(): what is in the
 * structures, public ports and their priority, no signal and no memory left.
 */
#include <exec/io.h>
#include <devices/timer.h>
#include "alibprobe.h"

static void show_port(const char *label, struct MsgPort *port)
{
    P_SECTION(label);
    P_NULL("port", port);
    if (!port)
        return;
    P_LONG("type", port->mp_Node.ln_Type);
    P_STR("name", port->mp_Node.ln_Name);
    P_LONG("pri", port->mp_Node.ln_Pri);
    P_LONG("flags", port->mp_Flags);
    P_BOOL("signal allocated", FindTask(NULL)->tc_SigAlloc & ~signals_before & (1UL << port->mp_SigBit));
    P_BOOL("task is this one", port->mp_SigTask == FindTask(NULL));
    P_BOOL("list empty", port->mp_MsgList.lh_TailPred == (struct Node *)&port->mp_MsgList &&
           port->mp_MsgList.lh_Head == (struct Node *)&port->mp_MsgList.lh_Tail && !port->mp_MsgList.lh_Tail);
    if (port->mp_Node.ln_Name)
        P_BOOL("FindPort", FindPort((STRPTR)port->mp_Node.ln_Name) == port);
}

static void show_request(const char *label, struct IORequest *req, struct MsgPort *port)
{
    UBYTE *p = (UBYTE *)(&req->io_Message + 1);
    LONG others = 0;

    P_SECTION(label);
    P_NULL("request", req);
    if (!req)
        return;
    P_BOOL("reply port", req->io_Message.mn_ReplyPort == port);
    P_LONG("length", req->io_Message.mn_Length);
    P_STR("name", req->io_Message.mn_Node.ln_Name);
    while (p < (UBYTE *)req + req->io_Message.mn_Length)
        others += *p++ != 0;
    P_LONG("bytes that are not 0 behind the message", others);
}

int main(void)
{
    static struct { struct List list; ULONG behind; } l = {{(APTR)1, (APTR)2, (APTR)3, 4, 5}, 6};
    struct MsgPort *port, *low, *high, *none;
    struct IORequest *req;
    struct timerequest *tr;
    struct Node *n;

    P_SECTION("NewList");
    NewList(&l.list);
    P_BOOL("empty", l.list.lh_Head == (struct Node *)&l.list.lh_Tail && !l.list.lh_Tail &&
           l.list.lh_TailPred == (struct Node *)&l.list.lh_Head);
    P_LONG("type", l.list.lh_Type);
    P_LONG("pad", l.list.l_pad);
    P_LONG("behind", l.behind);

    all_from_here();
    port = CreatePort(NULL, 0);
    show_port("CreatePort(NULL, 0)", port);
    DeletePort(port);
    all_back("port without a name");

    all_from_here();
    low = CreatePort((STRPTR)"alib probe low", -128);
    high = CreatePort((STRPTR)"alib probe high", 127);
    show_port("CreatePort(name, -128)", low);
    show_port("CreatePort(name, 127)", high);
    for (n = SysBase->PortList.lh_Head; n->ln_Succ && n != &low->mp_Node && n != &high->mp_Node; n = n->ln_Succ)
        ;
    P_BOOL("the one with the higher priority comes first", n == &high->mp_Node);
    DeletePort(low);
    DeletePort(high);
    P_NULL("FindPort after DeletePort", FindPort((STRPTR)"alib probe low"));
    P_NULL("FindPort after DeletePort", FindPort((STRPTR)"alib probe high"));
    all_back("public ports");

    all_from_here();
    port = CreatePort((STRPTR)"", 0);
    show_port("CreatePort(\"\", 0)", port);
    DeletePort(port);
    all_back("port with an empty name");

    P_SECTION("nothing left");
    all_from_here();
    signals_gone();
    P_NULL("CreatePort without a signal", CreatePort((STRPTR)"alib probe", 0));
    P_NULL("FindPort", FindPort((STRPTR)"alib probe"));
    signals_here();
    all_back("no signal");
    all_from_here();
    memory_gone();
    port = CreatePort((STRPTR)"alib probe", 0);
    memory_here();
    P_NULL("CreatePort without memory", port);
    P_NULL("FindPort", FindPort((STRPTR)"alib probe"));
    all_back("no memory");

    all_from_here();
    port = CreatePort(NULL, 0);
    req = CreateExtIO(port, sizeof(struct timerequest));
    show_request("CreateExtIO(port, sizeof(struct timerequest))", req, port);
    DeleteExtIO(req);
    req = (struct IORequest *)CreateStdIO(port);
    show_request("CreateStdIO(port)", req, port);
    DeleteStdIO((struct IOStdReq *)req);
    P_SECTION("no request");
    P_NULL("CreateExtIO(NULL, 48)", CreateExtIO(NULL, 48));
    P_NULL("CreateStdIO(NULL)", CreateStdIO(NULL));
    memory_gone();
    req = CreateExtIO(port, 48);
    none = (struct MsgPort *)CreateStdIO(port);
    memory_here();
    P_NULL("CreateExtIO without memory", req);
    P_NULL("CreateStdIO without memory", none);
    DeleteExtIO(NULL);
    DeleteStdIO(NULL);
    DeletePort(port);
    all_back("requests");

    P_SECTION("BeginIO");
    port = CreatePort(NULL, 0);
    tr = (struct timerequest *)CreateExtIO(port, sizeof(*tr));
    P_LONG("OpenDevice", OpenDevice((STRPTR)"timer.device", UNIT_VBLANK, &tr->tr_node, 0));
    tr->tr_node.io_Command = TR_GETSYSTIME;
    tr->tr_node.io_Flags = IOF_QUICK;
    kept_call((APTR)BeginIO, (ULONG)tr, 0, 0, 0);
    kept("BeginIO");
    P_BOOL("quick", tr->tr_node.io_Flags & IOF_QUICK);
    P_LONG("error", tr->tr_node.io_Error);
    tr->tr_node.io_Command = TR_ADDREQUEST;
    tr->tr_node.io_Flags = 0;
    tr->tr_time.tv_secs = 0;
    tr->tr_time.tv_micro = 100000;
    BeginIO(&tr->tr_node);
    P_NULL("CheckIO at once", CheckIO(&tr->tr_node));
    P_LONG("WaitIO", WaitIO(&tr->tr_node));
    CloseDevice(&tr->tr_node);
    DeleteExtIO(&tr->tr_node);
    DeletePort(port);
    return 0;
}
