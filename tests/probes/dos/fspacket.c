/*
 * Probe (Phase 279): a program that talks to the file system itself.
 * Aegis Sonix reads the directory of its file requester with
 * StandardPackets: PutMsg() to the lock's fl_Task, the answer at a port of
 * its own, the user interface running on meanwhile.  Every packet type
 * needed to read a directory and to read and write files, sent that way:
 * results, error codes and the names in the FileInfoBlock, which a handler
 * fills in as BCPL strings.  In RAM:, whose handler is part of AmigaOS.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static struct MsgPort *reply;       /* private, not the process's own */
static struct MsgPort *handler;
static struct StandardPacket pkts[4];
static LONG res2;

static struct FileInfoBlock *fib;
static struct InfoData *id;

/* BCPL strings of our own */
static ULONG names[4][32];

static LONG bstr(int n, const char *s)
{
    UBYTE *b = (UBYTE *)names[n];
    int i;
    for (i = 0; s[i]; i++)
        b[i + 1] = (UBYTE)s[i];
    b[0] = (UBYTE)i;
    return MKBADDR(b);
}

static void put(int n, LONG type, LONG a1, LONG a2, LONG a3)
{
    struct StandardPacket *sp = &pkts[n];
    sp->sp_Msg.mn_Node.ln_Name = (char *)&sp->sp_Pkt;
    sp->sp_Msg.mn_Node.ln_Type = NT_MESSAGE;
    sp->sp_Msg.mn_Length = sizeof(*sp);
    sp->sp_Msg.mn_ReplyPort = reply;
    sp->sp_Pkt.dp_Link = &sp->sp_Msg;
    sp->sp_Pkt.dp_Port = reply;
    sp->sp_Pkt.dp_Type = type;
    sp->sp_Pkt.dp_Arg1 = a1;
    sp->sp_Pkt.dp_Arg2 = a2;
    sp->sp_Pkt.dp_Arg3 = a3;
    sp->sp_Pkt.dp_Res1 = 0x11111111;
    sp->sp_Pkt.dp_Res2 = 0x22222222;
    PutMsg(handler, &sp->sp_Msg);
}

static struct StandardPacket *get(void)
{
    struct Message *m;
    while (!(m = GetMsg(reply)))
        WaitPort(reply);
    return (struct StandardPacket *)m;
}

static LONG ask(LONG type, LONG a1, LONG a2, LONG a3)
{
    struct StandardPacket *sp;
    put(0, type, a1, a2, a3);
    sp = get();
    res2 = sp->sp_Pkt.dp_Res2;
    return sp->sp_Pkt.dp_Res1;
}

/* a result that is a lock or DOSTRUE, and the error code of a failure */
static void P_RES(const char *label, LONG r)
{
    probe_s(label);
    if (r == DOSTRUE)
        probe_s(" = DOSTRUE");
    else if (r)
        probe_s(" = non-zero");
    else {
        probe_s(" = 0, error ");
        probe_dec(res2);
    }
    probe_ch('\n');
}

static void P_NUM(const char *label, LONG r)
{
    probe_s(label);
    probe_s(" = ");
    probe_dec(r);
    if (r < 0) {
        probe_s(", error ");
        probe_dec(res2);
    }
    probe_ch('\n');
}

static void P_BSTR(const char *label, const char *b)
{
    int i, n = (UBYTE)b[0];
    probe_s(label);
    probe_s(" = ");
    probe_dec(n);
    probe_s(" \"");
    for (i = 1; i <= n && i < 60; i++)
        probe_ch(b[i] >= 32 ? b[i] : '?');
    probe_s("\"\n");
}

static void make(const char *name, const char *text, LONG len)
{
    BPTR f = Open((STRPTR)name, MODE_NEWFILE);
    if (f) {
        Write(f, (APTR)text, len);
        Close(f);
    }
}

static void directory(void)
{
    BPTR root, dir, file, l, d;
    LONG r;
    int n = 0, i;
    char seen[4][32];
    LONG sizes[4], types[4];

    P_SECTION("locks");
    root = ask(ACTION_LOCATE_OBJECT, 0, bstr(0, "RAM:"), SHARED_LOCK);
    P_RES("LOCATE_OBJECT \"RAM:\", no lock", root);
    P_BOOL("its fl_Task is the handler", root && ((struct FileLock *)BADDR(root))->fl_Task == handler);
    dir = ask(ACTION_LOCATE_OBJECT, root, bstr(0, "pktprobe"), SHARED_LOCK);
    P_RES("LOCATE_OBJECT \"pktprobe\" from the root", dir);
    file = ask(ACTION_LOCATE_OBJECT, dir, bstr(0, "alpha"), SHARED_LOCK);
    P_RES("LOCATE_OBJECT \"alpha\" from there", file);
    l = ask(ACTION_LOCATE_OBJECT, 0, bstr(0, "RAM:pktprobe/beta"), SHARED_LOCK);
    P_RES("LOCATE_OBJECT \"RAM:pktprobe/beta\", no lock", l);
    if (l)
        P_RES("FREE_LOCK", ask(ACTION_FREE_LOCK, l, 0, 0));
    l = ask(ACTION_LOCATE_OBJECT, dir, bstr(0, "/pktprobe/sub"), SHARED_LOCK);
    P_RES("LOCATE_OBJECT \"/pktprobe/sub\" from the directory", l);
    if (l)
        ask(ACTION_FREE_LOCK, l, 0, 0);
    l = ask(ACTION_LOCATE_OBJECT, dir, bstr(0, "Any:pktprobe/beta"), SHARED_LOCK);
    P_RES("LOCATE_OBJECT \"Any:pktprobe/beta\" from the directory", l);
    if (l)
        ask(ACTION_FREE_LOCK, l, 0, 0);
    l = ask(ACTION_LOCATE_OBJECT, dir, bstr(0, "Any:beta"), SHARED_LOCK);
    P_RES("LOCATE_OBJECT \"Any:beta\" from the directory", l);
    if (l)
        ask(ACTION_FREE_LOCK, l, 0, 0);
    P_RES("LOCATE_OBJECT, no such file", ask(ACTION_LOCATE_OBJECT, dir, bstr(0, "nothing"), SHARED_LOCK));
    P_RES("LOCATE_OBJECT, no such directory", ask(ACTION_LOCATE_OBJECT, dir, bstr(0, "no/thing"), SHARED_LOCK));
    P_RES("LOCATE_OBJECT exclusive, locked already", ask(ACTION_LOCATE_OBJECT, dir, bstr(0, "alpha"), EXCLUSIVE_LOCK));

    d = ask(ACTION_COPY_DIR, dir, 0, 0);
    P_RES("COPY_DIR", d);
    P_BOOL("a new lock", d != dir);
    P_BOOL("SameLock()", d && SameLock(d, dir) == LOCK_SAME);
    if (d)
        ask(ACTION_FREE_LOCK, d, 0, 0);
    d = ask(ACTION_PARENT, file, 0, 0);
    P_RES("PARENT of the file", d);
    P_BOOL("is the directory", d && SameLock(d, dir) == LOCK_SAME);
    if (d)
        ask(ACTION_FREE_LOCK, d, 0, 0);
    P_RES("PARENT of the root", ask(ACTION_PARENT, root, 0, 0));

    P_SECTION("examine");
    P_RES("EXAMINE_OBJECT file", ask(ACTION_EXAMINE_OBJECT, file, MKBADDR(fib), 0));
    P_BSTR("name", fib->fib_FileName);
    P_BSTR("comment", fib->fib_Comment);
    P_LONG("size", fib->fib_Size);
    P_BOOL("a file", fib->fib_DirEntryType < 0);
    P_RES("EXAMINE_OBJECT root", ask(ACTION_EXAMINE_OBJECT, root, MKBADDR(fib), 0));
    P_BSTR("name", fib->fib_FileName);
    P_LONG("type", fib->fib_DirEntryType);
    P_RES("EXAMINE_OBJECT directory", ask(ACTION_EXAMINE_OBJECT, dir, MKBADDR(fib), 0));
    P_BSTR("name", fib->fib_FileName);
    P_LONG("type", fib->fib_DirEntryType);
    while ((r = ask(ACTION_EXAMINE_NEXT, dir, MKBADDR(fib), 0)) != 0 && n < 4) {
        int k = (UBYTE)fib->fib_FileName[0], j;
        /* the order of a RAM: directory is not a promise: sorted */
        for (j = n; j > 0 && seen[j - 1][0] > fib->fib_FileName[1]; j--) {
            CopyMem(seen[j - 1], seen[j], 32);
            sizes[j] = sizes[j - 1];
            types[j] = types[j - 1];
        }
        for (i = 0; i < k && i < 31; i++)
            seen[j][i] = fib->fib_FileName[i + 1];
        seen[j][i] = 0;
        sizes[j] = fib->fib_Size;
        types[j] = fib->fib_DirEntryType;
        n++;
    }
    P_RES("EXAMINE_NEXT after the last one", r);
    P_LONG("entries", n);
    for (i = 0; i < n; i++) {
        probe_s(seen[i]);
        if (types[i] < 0)
            P_LONG(": file, size", sizes[i]);
        else
            probe_s(": directory\n");
    }

    /* dos.library's own scan, continued by packets and the other way round */
    P_BOOL("Examine()", Examine(dir, fib));
    P_STR("name", fib->fib_FileName);
    n = 0;
    if (ask(ACTION_EXAMINE_NEXT, dir, MKBADDR(fib), 0))
        n++;
    while (ExNext(dir, fib))
        n++;
    P_LONG("EXAMINE_NEXT, then ExNext(): entries", n);

    P_SECTION("volume");
    P_RES("DISK_INFO", ask(ACTION_DISK_INFO, MKBADDR(id), 0, 0));
    P_LONG("id_DiskState", id->id_DiskState);
    P_RES("INFO", ask(ACTION_INFO, root, MKBADDR(id), 0));
    P_LONG("id_DiskState", id->id_DiskState);
    P_BOOL("id_VolumeNode is the lock's volume", root && id->id_VolumeNode == ((struct FileLock *)BADDR(root))->fl_Volume);
    P_RES("IS_FILESYSTEM", ask(ACTION_IS_FILESYSTEM, 0, 0, 0));
    P_RES("an unknown packet", ask(4711, 0, 0, 0));

    P_SECTION("several under way");
    put(0, ACTION_LOCATE_OBJECT, dir, bstr(0, "alpha"), SHARED_LOCK);
    put(1, ACTION_LOCATE_OBJECT, dir, bstr(1, "nothing"), SHARED_LOCK);
    put(2, ACTION_LOCATE_OBJECT, dir, bstr(2, "beta"), SHARED_LOCK);
    put(3, ACTION_COPY_DIR, dir, 0, 0);
    for (i = 0; i < 4; i++) {
        struct StandardPacket *sp = get();
        BPTR k = sp->sp_Pkt.dp_Res1;
        P_LONG("reply to packet", sp - pkts);
        res2 = sp->sp_Pkt.dp_Res2;
        P_RES("  result", k);
        P_BOOL("  dp_Port is the handler's", sp->sp_Pkt.dp_Port == handler);
        P_BOOL("  dp_Link and ln_Name kept", sp->sp_Pkt.dp_Link == &sp->sp_Msg && sp->sp_Msg.mn_Node.ln_Name == (char *)&sp->sp_Pkt);
        if (k)
            UnLock(k);
    }
    P_BOOL("no more replies", GetMsg(reply) == NULL);

    SetIoErr(77);
    ask(ACTION_LOCATE_OBJECT, dir, bstr(0, "nothing"), SHARED_LOCK);
    P_LONG("IoErr() after a packet of one's own", IoErr());

    ask(ACTION_FREE_LOCK, file, 0, 0);
    ask(ACTION_FREE_LOCK, dir, 0, 0);
    ask(ACTION_FREE_LOCK, root, 0, 0);
}

/* Lock 0 is the root of the handler's volume.  Which volume that is is not
 * printed: lxa has one handler for all and takes SYS: (Phase 283). */
static void lock0(void)
{
    LONG r;
    BPTR d;

    P_SECTION("lock 0");
    P_RES("FREE_LOCK", ask(ACTION_FREE_LOCK, 0, 0, 0));
    P_RES("PARENT", ask(ACTION_PARENT, 0, 0, 0));
    d = ask(ACTION_COPY_DIR, 0, 0, 0);
    P_RES("COPY_DIR", d);
    if (d) {
        P_RES("  PARENT of it", ask(ACTION_PARENT, d, 0, 0));
        ask(ACTION_FREE_LOCK, d, 0, 0);
    }
    d = ask(ACTION_LOCATE_OBJECT, 0, bstr(0, ""), SHARED_LOCK);
    P_RES("LOCATE_OBJECT \"\"", d);
    if (d)
        ask(ACTION_FREE_LOCK, d, 0, 0);
    P_RES("LOCATE_OBJECT \"/nothing\"", ask(ACTION_LOCATE_OBJECT, 0, bstr(0, "/nothing"), SHARED_LOCK));
    P_RES("EXAMINE_OBJECT", ask(ACTION_EXAMINE_OBJECT, 0, MKBADDR(fib), 0));
    P_BOOL("  it has a name", fib->fib_FileName[0] > 0);
    P_LONG("  type", fib->fib_DirEntryType);
    P_RES("EXAMINE_NEXT", ask(ACTION_EXAMINE_NEXT, 0, MKBADDR(fib), 0));
    while ((r = ask(ACTION_EXAMINE_NEXT, 0, MKBADDR(fib), 0)) != 0)
        ;
    P_RES("EXAMINE_NEXT after the last one", r);
    id->id_DiskState = 0;
    P_RES("INFO", ask(ACTION_INFO, 0, MKBADDR(id), 0));
    P_LONG("  id_DiskState", id->id_DiskState);
}

/* The boot volume.  (A file's lock with EXAMINE_NEXT: 3.1's disk file system,
 * tried on RAD:, says ERROR_NO_MORE_ENTRIES as here; its RAM handler gives
 * one entry without a name first.) */
static void disk(void)
{
    BPTR root = Lock((STRPTR)"SYS:", SHARED_LOCK), file = Lock((STRPTR)"SYS:C/Dir", SHARED_LOCK);
    struct MsgPort *ram = handler;

    P_SECTION("SYS:");
    handler = ((struct FileLock *)BADDR(root))->fl_Task;
    P_RES("EXAMINE_OBJECT root", ask(ACTION_EXAMINE_OBJECT, root, MKBADDR(fib), 0));
    P_LONG("type", fib->fib_DirEntryType);
    P_BOOL("Examine()", Examine(root, fib));
    P_LONG("type", fib->fib_DirEntryType);
    P_RES("EXAMINE_OBJECT file", ask(ACTION_EXAMINE_OBJECT, file, MKBADDR(fib), 0));
    P_RES("EXAMINE_NEXT file", ask(ACTION_EXAMINE_NEXT, file, MKBADDR(fib), 0));
    P_RES("and again", ask(ACTION_EXAMINE_NEXT, file, MKBADDR(fib), 0));
    UnLock(file);
    UnLock(root);
    handler = ram;
}

static void files(void)
{
    static char buf[32];
    struct FileHandle *fh = (struct FileHandle *)AllocDosObject(DOS_FILEHANDLE, NULL);
    BPTR dir = Lock((STRPTR)"RAM:pktprobe", SHARED_LOCK), b = MKBADDR(fh), l;
    int i;

    P_SECTION("files");
    P_RES("FINDINPUT, no such file", ask(ACTION_FINDINPUT, b, dir, bstr(0, "nothing")));
    P_RES("FINDINPUT of a directory", ask(ACTION_FINDINPUT, b, dir, bstr(0, "sub")));
    P_RES("FINDINPUT", ask(ACTION_FINDINPUT, b, dir, bstr(0, "alpha")));
    P_NUM("READ 5", ask(ACTION_READ, fh->fh_Arg1, (LONG)buf, 5));
    P_STR("data", buf);
    P_NUM("SEEK to 2 from the end", ask(ACTION_SEEK, fh->fh_Arg1, -2, OFFSET_END));
    for (i = 0; i < 32; i++)
        buf[i] = 0;
    P_NUM("READ 20", ask(ACTION_READ, fh->fh_Arg1, (LONG)buf, 20));
    P_STR("data", buf);
    P_NUM("READ at the end", ask(ACTION_READ, fh->fh_Arg1, (LONG)buf, 20));
    P_NUM("SEEK before the beginning", ask(ACTION_SEEK, fh->fh_Arg1, -100, OFFSET_BEGINNING));
    P_NUM("SEEK by 0", ask(ACTION_SEEK, fh->fh_Arg1, 0, OFFSET_CURRENT));
    P_RES("END", ask(ACTION_END, fh->fh_Arg1, 0, 0));

    fh->fh_Arg1 = 0;
    P_RES("FINDOUTPUT", ask(ACTION_FINDOUTPUT, b, dir, bstr(0, "gamma")));
    P_NUM("WRITE 9", ask(ACTION_WRITE, fh->fh_Arg1, (LONG)"new file.", 9));
    l = Lock((STRPTR)"RAM:pktprobe/gamma", SHARED_LOCK);
    res2 = IoErr();
    P_RES("Lock() while it is written", l);
    if (l)
        UnLock(l);
    P_RES("END", ask(ACTION_END, fh->fh_Arg1, 0, 0));

    P_RES("FINDUPDATE", ask(ACTION_FINDUPDATE, b, 0, bstr(0, "RAM:pktprobe/gamma")));
    P_NUM("SEEK to the end", ask(ACTION_SEEK, fh->fh_Arg1, 0, OFFSET_END));

    /* three at once: the handler takes them in turn */
    put(0, ACTION_WRITE, fh->fh_Arg1, (LONG)" More", 5);
    put(1, ACTION_SEEK, fh->fh_Arg1, 4, OFFSET_BEGINNING);
    for (i = 0; i < 32; i++)
        buf[i] = 0;
    put(2, ACTION_READ, fh->fh_Arg1, (LONG)buf, 31);
    for (i = 0; i < 3; i++) {
        struct StandardPacket *sp = get();
        P_LONG("reply to packet", sp - pkts);
        P_LONG("  result", sp->sp_Pkt.dp_Res1);
    }
    P_STR("data", buf);
    P_RES("END", ask(ACTION_END, fh->fh_Arg1, 0, 0));
    FreeDosObject(DOS_FILEHANDLE, fh);
    UnLock(dir);
}

int main(void)
{
    BPTR l;

    reply = CreateMsgPort();
    fib = AllocMem(sizeof(*fib), MEMF_PUBLIC | MEMF_CLEAR);
    id = AllocMem(sizeof(*id), MEMF_PUBLIC | MEMF_CLEAR);
    l = CreateDir((STRPTR)"RAM:pktprobe");
    if (!reply || !fib || !id || !l)
        return 20;
    UnLock(l);
    l = CreateDir((STRPTR)"RAM:pktprobe/sub");
    if (l)
        UnLock(l);
    make("RAM:pktprobe/alpha", "hello world", 11);
    make("RAM:pktprobe/beta", "", 0);
    SetComment((STRPTR)"RAM:pktprobe/alpha", (STRPTR)"a comment");
    l = Lock((STRPTR)"RAM:", SHARED_LOCK);
    handler = ((struct FileLock *)BADDR(l))->fl_Task;
    UnLock(l);

    directory();
    lock0();
    disk();
    files();

    DeleteFile((STRPTR)"RAM:pktprobe/gamma");
    DeleteFile((STRPTR)"RAM:pktprobe/beta");
    DeleteFile((STRPTR)"RAM:pktprobe/alpha");
    DeleteFile((STRPTR)"RAM:pktprobe/sub");
    P_BOOL("nothing is locked any more", DeleteFile((STRPTR)"RAM:pktprobe"));
    FreeMem(id, sizeof(*id));
    FreeMem(fib, sizeof(*fib));
    DeleteMsgPort(reply);
    return 0;
}
