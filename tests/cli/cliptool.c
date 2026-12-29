/*
 * What tests/cli/test_clipboard.py talks to: clipboard.device by commands
 * from the standard input, one per line, one line of answer each.
 *
 *   write U HEX    CMD_WRITE of a new clip on unit U     ID error
 *   more U HEX     CMD_WRITE that goes on                ID error
 *   update U       CMD_UPDATE                            ID error
 *   read U N       CMD_READ of a new read                ID error HEX
 *   on U N         CMD_READ that goes on                 ID error HEX
 *   size U         reads a clip to its end               size, sum of its bytes
 *   ids U          CBD_CURRENTREADID, CBD_CURRENTWRITEID
 *   post U         CBD_POST                              ID error
 *   asked          the SatisfyMsg that has come          ID, or none
 *   abort U        AbortIO() of a request held off       ID error
 *   hook U 0|1     CBD_CHANGEHOOK                        ok
 *   called         the hook's calls since the last time  command:ID ...
 *   window         opens a window                        ok
 *   memory         AvailMem(MEMF_LARGEST)
 *   flush          closes the device, lets an allocation fail, and opens it
 *                  again                                 1: it was expunged
 *
 * A request that is held off answers "held", and "done U" asks for it again.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <utility/hooks.h>
#include <devices/clipboard.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include <stdlib.h>
#include <string.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

struct IntuitionBase *IntuitionBase = NULL;
static struct Window *window;

#define UNITS 2
#define MOST  2000

static struct IOClipReq *req[UNITS];
static struct MsgPort *port[UNITS], *posts;
static UBYTE data[UNITS][MOST];
static char line[2 * MOST + 100];
static struct { LONG cmd, id; } calls[20];
static volatile LONG called;

static ULONG hook_func(register struct Hook *hook __asm("a0"), register APTR object __asm("a2"),
                       register struct ClipHookMsg *msg __asm("a1"))
{
    (void)hook; (void)object;
    if (called < 20)
    {
        calls[called].cmd = msg->chm_ChangeCmd;
        calls[called].id = msg->chm_ClipID;
    }
    called++;
    return 0;
}

static struct Hook hook = {{NULL, NULL}, (ULONG (*)())hook_func, NULL, NULL};

static void say(const char *format, LONG a, LONG b)
{
    LONG args[2];

    args[0] = a;
    args[1] = b;
    VPrintf((STRPTR)format, args);
}

/* the request has gone out: its result, when it comes within half a second */
static void answer(int u, BOOL with_data)
{
    int i;

    for (i = 0; i < 25 && !CheckIO((struct IORequest *)req[u]); i++)
        Delay(1);
    if (!CheckIO((struct IORequest *)req[u]))
    {
        say("held\n", 0, 0);
        return;
    }
    WaitIO((struct IORequest *)req[u]);
    say("%ld %ld", req[u]->io_ClipID, req[u]->io_Error);
    if (with_data)
    {
        say(" ", 0, 0);
        for (i = 0; i < req[u]->io_Actual; i++)
            say("%02lx", data[u][i], 0);
    }
    say("\n", 0, 0);
}

static void send(int u, UWORD cmd, LONG length)
{
    req[u]->io_Command = cmd;
    req[u]->io_Data = (STRPTR)data[u];
    req[u]->io_Length = length;
    SendIO((struct IORequest *)req[u]);
}

static LONG from_hex(UBYTE *to, const char *hex)
{
    LONG n = 0;
    char two[3] = "";

    for (; hex[0] && hex[1] && n < MOST; hex += 2)
    {
        two[0] = hex[0];
        two[1] = hex[1];
        to[n++] = strtol(two, NULL, 16);
    }
    return n;
}

static void size(int u)
{
    LONG all = 0, sum = 0, i;

    req[u]->io_ClipID = req[u]->io_Offset = 0;
    do
    {
        req[u]->io_Command = CMD_READ;
        req[u]->io_Data = (STRPTR)data[u];
        req[u]->io_Length = MOST;
        DoIO((struct IORequest *)req[u]);
        for (i = 0; i < req[u]->io_Actual; i++)
            sum += data[u][i];
        all += req[u]->io_Actual;
    } while (req[u]->io_Actual);
    say("%ld %ld\n", all, sum);
}

static BOOL open_units(void)
{
    int u;

    for (u = 0; u < UNITS; u++)
        if (OpenDevice((STRPTR)"clipboard.device", u, (struct IORequest *)req[u], 0) != 0)
            return FALSE;
    return TRUE;
}

static void flush(void)
{
    LONG gone;
    int u;

    for (u = 0; u < UNITS; u++)
        CloseDevice((struct IORequest *)req[u]);
    AllocMem(0x7ffffff0, MEMF_ANY);
    Forbid();
    gone = FindName(&SysBase->DeviceList, (STRPTR)"clipboard.device") == NULL;
    Permit();
    say(open_units() ? "%ld\n" : "no\n", gone, 0);
}

static void obey(char *command)
{
    char *unit = strchr(command, ' '), *rest = NULL;
    static UWORD last;
    int u = 0;

    if (unit)
    {
        *unit++ = 0;
        u = atoi(unit) % UNITS;
        rest = strchr(unit, ' ');
        rest = rest ? rest + 1 : unit + strlen(unit);
    }
    if (strcmp(command, "done") != 0)
        last = CMD_INVALID;
    if (!strcmp(command, "write") || !strcmp(command, "more"))
    {
        if (*command == 'w')
            req[u]->io_ClipID = req[u]->io_Offset = 0;
        send(u, CMD_WRITE, from_hex(data[u], rest));
        answer(u, FALSE);
    }
    else if (!strcmp(command, "update"))
    {
        send(u, CMD_UPDATE, 0);
        answer(u, FALSE);
    }
    else if (!strcmp(command, "read") || !strcmp(command, "on"))
    {
        if (*command == 'r')
            req[u]->io_ClipID = req[u]->io_Offset = 0;
        send(u, last = CMD_READ, atoi(rest) < MOST ? atoi(rest) : MOST);
        answer(u, TRUE);
    }
    else if (!strcmp(command, "done"))
        answer(u, last == CMD_READ);
    else if (!strcmp(command, "abort"))
    {
        AbortIO((struct IORequest *)req[u]);
        answer(u, FALSE);
    }
    else if (!strcmp(command, "size"))
        size(u);
    else if (!strcmp(command, "ids"))
    {
        struct IOClipReq ask = *req[u];     /* the other one keeps its clip ID */
        LONG id;

        ask.io_Command = CBD_CURRENTREADID;
        DoIO((struct IORequest *)&ask);
        id = ask.io_ClipID;
        ask.io_Command = CBD_CURRENTWRITEID;
        DoIO((struct IORequest *)&ask);
        say("%ld %ld\n", id, ask.io_ClipID);
    }
    else if (!strcmp(command, "post"))
    {
        req[u]->io_ClipID = req[u]->io_Offset = 0;
        req[u]->io_Command = CBD_POST;
        req[u]->io_Data = (STRPTR)posts;
        SendIO((struct IORequest *)req[u]);
        answer(u, FALSE);
    }
    else if (!strcmp(command, "asked"))
    {
        struct SatisfyMsg *msg = (struct SatisfyMsg *)GetMsg(posts);

        say(msg ? "%ld\n" : "none\n", msg ? msg->sm_ClipID : 0, 0);
    }
    else if (!strcmp(command, "hook"))
    {
        req[u]->io_Command = CBD_CHANGEHOOK;
        req[u]->io_Data = (STRPTR)&hook;
        req[u]->io_Length = atoi(rest);
        DoIO((struct IORequest *)req[u]);
        say("ok\n", 0, 0);
    }
    else if (!strcmp(command, "called"))
    {
        LONG i, n = called;

        called = 0;
        for (i = 0; i < n && i < 20; i++)
            say(i ? " %ld:%ld" : "%ld:%ld", calls[i].cmd, calls[i].id);
        say("\n", 0, 0);
    }
    else if (!strcmp(command, "window"))
    {
        IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
        window = OpenWindowTags(NULL, WA_Width, 300, WA_Height, 100, WA_Title, (ULONG)"cliptool", TAG_DONE);
        say(window ? "ok\n" : "no\n", 0, 0);
    }
    else if (!strcmp(command, "memory"))
        say("%ld\n", AvailMem(MEMF_LARGEST), 0);
    else if (!strcmp(command, "flush"))
        flush();
    else
        say("?\n", 0, 0);
}

int main(void)
{
    int u;

    posts = CreateMsgPort();
    for (u = 0; u < UNITS; u++)
    {
        port[u] = CreateMsgPort();
        req[u] = (struct IOClipReq *)CreateIORequest(port[u], sizeof(struct IOClipReq));
        if (!req[u])
            return 20;
    }
    if (!open_units())
        return 20;
    for (;;)
    {
        /* other tasks run while this one waits */
        while (!WaitForChar(Input(), 1000000))
            if (CheckSignal(SIGBREAKF_CTRL_C))
                goto end;
        if (!FGets(Input(), (STRPTR)line, sizeof(line)))
            break;
        line[strcspn(line, "\n")] = 0;
        if (!*line)         /* at first the empty command line is there */
            continue;
        obey(line);
        Flush(Output());
    }
end:
    for (u = 0; u < UNITS; u++)
    {
        if (!CheckIO((struct IORequest *)req[u]))
        {
            AbortIO((struct IORequest *)req[u]);
            WaitIO((struct IORequest *)req[u]);
        }
        CloseDevice((struct IORequest *)req[u]);
        DeleteIORequest((struct IORequest *)req[u]);
        DeleteMsgPort(port[u]);
    }
    DeleteMsgPort(posts);
    if (window)
        CloseWindow(window);
    return 0;
}
