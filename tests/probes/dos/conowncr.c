/*
 * Probe (Task S12e): what Return is for a program that reads the console.device
 * unit of a CON: window itself, in cooked and in raw mode, before and after the
 * CON: handler has a Read() of its own there; and who gets a report.
 */
#include <intuition/intuition.h>
#include "conkeys.h"

static BPTR con;
static struct IOStdReq *own;
static UBYTE buf[64];
static struct { LONG result; UBYTE buf[64]; volatile LONG done; } r;

static LONG own_length = sizeof(buf);

static void own_start(void)
{
    own->io_Command = CMD_READ;
    own->io_Flags = 0;
    own->io_Data = (APTR)buf;
    own->io_Length = own_length;
    own->io_Actual = 0;
    SendIO((struct IORequest *)own);
    Delay(3);
}

/* what the own reads got, one after the other; the last one is taken back */
static void own_show(void)
{
    LONG n;

    probe_s("  own read:");
    for (n = 0; n < 8 && CheckIO((struct IORequest *)own); n++) {
        WaitIO((struct IORequest *)own);
        if (n)
            probe_s("     again:");
        show_bytes(buf, own->io_Actual);
        own_start();
    }
    if (!n)
        probe_s(" waits\n");
    AbortIO((struct IORequest *)own);
    WaitIO((struct IORequest *)own);
}

static void reader(void)
{
    r.result = Read(con, r.buf, sizeof(r.buf));
    Forbid();
    r.done = 1;
}

/* Read() until there is nothing left; a line that is not ended gets its Return */
static void rest(void)
{
    LONG n;

    while (WaitForChar(con, 20000)) {
        n = Read(con, r.buf, sizeof(r.buf));
        probe_s("  Read():");
        show_bytes(r.buf, n);
    }
    probe_s("  then with Return:");
    type_key(KEY_RETURN, 1, 0, 0);
    if (WaitForChar(con, 20000)) {
        n = Read(con, r.buf, sizeof(r.buf));
        show_bytes(r.buf, n);
    } else
        probe_s(" nothing to read\n");
}

static void keys(void)
{
    type_key(KEY_A, 1, 0, 0);
    type_key(KEY_RETURN, 1, 0, 0);
    type_key(KEY_B, 1, 0, 0);
    type_key(KEY_RETURN, 1, 0, 0);
}

static void all(const char *mode)
{
    P_SECTION(mode);
    probe_s(" own read waits, then a, Return, b, Return\n");
    own_start();
    keys();
    own_show();
    rest();

    probe_s(" a, Return, b, Return, then the own read\n");
    keys();
    own_start();
    own_show();
    rest();

    probe_s(" Read() waits, then the own read, then a, Return, b, Return\n");
    r.done = 0;
    CreateNewProcTags(NP_Entry, (ULONG)reader, NP_Name, (ULONG)"reader", NP_StackSize, 8192, TAG_END);
    Delay(5);
    own_start();
    keys();
    own_show();
    if (!r.done) {
        probe_s("  Read() waits; with Return\n");
        type_key(KEY_RETURN, 1, 0, 0);
        while (!r.done)
            Delay(1);
    }
    probe_s("  the Read() that waited:");
    show_bytes(r.buf, r.result);
    rest();
}

static void reports(void)
{
    P_SECTION("reports, raw mode");
    probe_s(" own read waits, then two reports\n");
    own_start();
    Write(con, (APTR)"\2336n", 3);
    Write(con, (APTR)"\2336n", 3);
    Delay(3);
    own_show();
    rest();

    probe_s(" own reads of 2 bytes, then a report, a, b, another report\n");
    own_length = 2;
    own_start();
    Write(con, (APTR)"\2336n", 3);
    type_key(KEY_A, 1, 0, 0);
    type_key(KEY_B, 1, 0, 0);
    own_show();
    own_start();
    type_key(KEY_A, 1, 0, 0);
    Write(con, (APTR)"\2336n", 3);
    Delay(3);
    own_show();
    rest();
}

int main(void)
{
    struct InfoData *id = AllocVec(sizeof(*id), MEMF_PUBLIC | MEMF_CLEAR);
    struct MsgPort *port = CreatePort(NULL, 0);

    con = Open((STRPTR)"CON:20/20/500/120/conowncr", MODE_NEWFILE);
    own = (struct IOStdReq *)CreateExtIO(port, sizeof(*own));
    if (!id || !port || !own || !con)
        return 20;
    DoPkt(((struct FileHandle *)BADDR(con))->fh_Type, ACTION_DISK_INFO, MKBADDR(id), 0, 0, 0, 0);
    own->io_Device = ((struct IOStdReq *)id->id_InUse)->io_Device;
    own->io_Unit = ((struct IOStdReq *)id->id_InUse)->io_Unit;

    all("cooked mode");
    SetMode(con, 1);
    all("raw mode");
    reports();
    SetMode(con, 0);

    Close(con);
    DeleteExtIO((struct IORequest *)own);
    DeletePort(port);
    FreeVec(id);
    return 0;
}
