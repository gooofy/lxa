/*
 * Probe (Task S19): what becomes of the clips when nobody has clipboard.device
 * open and memory runs out: they are still there when it is opened again.
 *
 * The clip IDs start at 1 again, a clip that was not ended can be read, and
 * change hooks are forgotten.
 *
 * On AmigaOS 3.1 they are the files CLIPS:0 .. of the size of the clip, and the
 * device is expunged.  lxa's device keeps the clips, and so itself, in memory:
 * that is not shown here (measured with an earlier version of this probe).
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <devices/clipboard.h>
#include <utility/hooks.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

#define UNIT 77

static struct MsgPort *g_port;
static struct IOClipReq *g_io;

static void failing_alloc(void)
{
    APTR p = AllocMem(0x7ffffff0, MEMF_ANY);

    if (p)
        FreeMem(p, 0x7ffffff0);
}

static BOOL open_unit(ULONG unit)
{
    LONG err = OpenDevice((STRPTR)"clipboard.device", unit, (struct IORequest *)g_io, 0);

    if (err)
        P_LONG("OpenDevice", err);
    return !err;
}

static LONG cmd(UWORD command)
{
    g_io->io_Command = command;
    return DoIO((struct IORequest *)g_io);
}

static void ids(void)
{
    g_io->io_ClipID = 0;
    cmd(CBD_CURRENTREADID);
    P_LONG("read ID", g_io->io_ClipID);
    g_io->io_ClipID = 0;
    cmd(CBD_CURRENTWRITEID);
    P_LONG("write ID", g_io->io_ClipID);
}

static void write_clip(const char *text)
{
    UBYTE buf[64];
    static const char head[] = "FORM\0\0\0\x14" "FTXTCHRS\0\0\0\x08";
    int i;

    for (i = 0; i < 20; i++)
        buf[i] = head[i];
    for (i = 0; i < 8; i++)
        buf[20 + i] = text[i];
    g_io->io_ClipID = 0;
    g_io->io_Offset = 0;
    g_io->io_Data = (STRPTR)buf;
    g_io->io_Length = 28;
    P_LONG("write", cmd(CMD_WRITE));
    P_LONG("update", cmd(CMD_UPDATE));
}

static void read_clip(void)
{
    static char buf[64];
    int i;

    for (i = 0; i < 64; i++)
        buf[i] = 0;
    g_io->io_ClipID = 0;
    g_io->io_Offset = 0;
    g_io->io_Data = (STRPTR)buf;
    g_io->io_Length = 60;
    P_LONG("read", cmd(CMD_READ));
    P_LONG("io_Actual", g_io->io_Actual);
    P_STR("text", g_io->io_Actual >= 28 ? buf + 20 : "");
    g_io->io_Length = 60;
    cmd(CMD_READ);                  /* the end of the clip */
    P_LONG("then io_Actual", g_io->io_Actual);
}

static void unit(ULONG n, const char *text)
{
    P_SECTION(n ? "unit 77" : "unit 0");
    if (!open_unit(n))
        return;
    write_clip(text);
    CloseDevice((struct IORequest *)g_io);
    if (!open_unit(n))
        return;
    read_clip();
    CloseDevice((struct IORequest *)g_io);
}

static void after(ULONG n)
{
    P_SECTION(n ? "after it: unit 77" : "after it: unit 0");
    if (!open_unit(n))
        return;
    ids();
    read_clip();
    CloseDevice((struct IORequest *)g_io);
}

static LONG g_calls;

static ULONG hook_func(register struct Hook *hook __asm("a0"), register APTR object __asm("a2"),
                       register APTR msg __asm("a1"))
{
    (void)hook; (void)object; (void)msg;
    g_calls++;
    return 0;
}

static struct Hook g_hook = {{NULL, NULL}, (ULONG (*)())hook_func, NULL, NULL};

static void set_hook(LONG on)
{
    g_io->io_Data = (STRPTR)&g_hook;
    g_io->io_Length = on;
    P_LONG(on ? "hook on" : "hook off", cmd(CBD_CHANGEHOOK));
}

int main(void)
{
    g_port = CreateMsgPort();
    g_io = (struct IOClipReq *)CreateIORequest(g_port, sizeof(*g_io));

    unit(0, "Clip one");
    unit(UNIT, "Clip two");
    failing_alloc();
    after(0);
    after(UNIT);

    P_SECTION("written anew");
    if (open_unit(UNIT)) {
        write_clip("Clip new");
        CloseDevice((struct IORequest *)g_io);
    }
    failing_alloc();
    after(UNIT);

    P_SECTION("a clip begun, not ended");
    if (open_unit(UNIT)) {
        g_io->io_ClipID = 0;
        g_io->io_Offset = 0;
        g_io->io_Data = (STRPTR)"FORM\0\0\0\x14" "FTXTCHRS\0\0\0\x08" "Clip bad";
        g_io->io_Length = 28;
        P_LONG("write", cmd(CMD_WRITE));
        CloseDevice((struct IORequest *)g_io);
    }
    failing_alloc();
    after(UNIT);

    P_SECTION("a change hook");
    if (open_unit(UNIT)) {
        set_hook(1);
        write_clip("Clip 5th");
        P_LONG("calls", g_calls);
        CloseDevice((struct IORequest *)g_io);
    }
    failing_alloc();
    if (open_unit(UNIT)) {
        g_calls = 0;
        write_clip("Clip 6th");
        P_LONG("calls after it", g_calls);
        set_hook(0);
        CloseDevice((struct IORequest *)g_io);
    }
    DeleteIORequest((struct IORequest *)g_io);
    DeleteMsgPort(g_port);
    return 0;
}
