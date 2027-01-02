/*
 * Probe (Task S4): the buffer of a file handle - fh_Buf, fh_Pos and fh_End
 * (BCPL programs, Aztec C's make and arp.library find it there, and put a
 * command line into it for the program that they call).
 * - which handles have one, and from when on;
 * - what the calls of dos.library do to the three fields;
 * - who reads a text that a program has put there;
 * - a command's arguments in it, and what is there after the command: with
 *   RunCommand(), System(), Execute() and CreateNewProc();
 * - several processes with arguments in one handle, and commands in commands.
 * Not here: a buffer of the caller's with less than 196 bytes, or one that is
 * not at a longword.  3.1 takes it for one of 196 bytes at a longword and writes
 * outside of it; lxa does not.  Nor these, which tests/dos/sharedhandle has:
 * - output that waits in the handle that is Input() when a command or a process with
 *   arguments starts: 3.1 loses it, lxa writes it first;
 * - Flush() of what is written into the handle while arguments are in it: 3.1 loses
 *   that, too; lxa writes it;
 * - what is in the handle when processes with arguments in it have not ended in the
 *   opposite order in which they started: 3.1 puts a buffer back that has been freed;
 * - a command that closes its Input(): 3.1 hangs;
 * - output or an argument line that comes into the handle while FGetC(), Flush(), Seek(),
 *   SetVBuf(), UnGetC() or FPuts() of another process writes what waited there: 3.1 loses
 *   it each time, lxa does not;
 * - fh_Pos below 0 while output waits: 3.1 writes before the buffer.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/stdio.h>
#include <dos/rdargs.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

#define F  "T:lxaprobe_inputbuf"
#define F2 "T:lxaprobe_inputbuf2"
#define F3 "T:lxaprobe_inputbuf3"
#define TEN "0123456789"
#define FH(fh) ((struct FileHandle *)BADDR(fh))

static void text(const UBYTE *b, LONG n)
{
    LONG i;

    probe_ch('"');
    for (i = 0; i < n; i++)
        if (b[i] == '\n')
            probe_s("\\n");
        else
            probe_ch(b[i] < 32 || b[i] > 126 ? '?' : b[i]);
    probe_ch('"');
}

/* the three fields, and the next characters that have not been read */
static void show(const char *label, BPTR fh)
{
    struct FileHandle *h = FH(fh);

    probe_s(label);
    probe_s(h->fh_Buf ? ": buffer, pos " : ": no buffer, pos ");
    probe_dec(h->fh_Pos);
    probe_s(" end ");
    probe_dec(h->fh_End);
    if (h->fh_Buf && h->fh_Pos >= 0 && h->fh_Pos < h->fh_End) {
        LONG n = h->fh_End - h->fh_Pos;

        probe_ch(' ');
        text((UBYTE *)BADDR(h->fh_Buf) + h->fh_Pos, n < 12 ? n : 12);
    }
    probe_ch('\n');
}

/* the same while it is for output: what waits */
static void showout(const char *label, BPTR fh)
{
    struct FileHandle *h = FH(fh);

    probe_s(label);
    probe_s(h->fh_Buf ? ": buffer, pos " : ": no buffer, pos ");
    probe_dec(h->fh_Pos);
    probe_s(" end ");
    probe_dec(h->fh_End);
    if (h->fh_Buf && h->fh_Pos > 0) {
        probe_ch(' ');
        text((UBYTE *)BADDR(h->fh_Buf), h->fh_Pos < 12 ? h->fh_Pos : 12);
    }
    probe_ch('\n');
}

/* a call's result and IoErr(), which was 77 before */
#define CALL(label, call) do { \
        LONG r_; \
        SetIoErr(77); \
        r_ = (call); \
        probe_s(label); \
        probe_s(" = "); \
        probe_dec(r_); \
        probe_s(", IoErr "); \
        probe_dec(IoErr()); \
        probe_ch('\n'); \
    } while (0)

static void make(const char *s, LONG times)
{
    BPTR fh = Open((STRPTR)F, MODE_NEWFILE);
    LONG n = 0;

    while (s[n])
        n++;
    while (times--)
        Write(fh, (APTR)s, n);
    Close(fh);
}

static void readn(const char *label, BPTR fh, LONG n)
{
    UBYTE b[32];
    LONG r = Read(fh, b, n);

    probe_s(label);
    probe_s(" = ");
    probe_dec(r);
    probe_ch(' ');
    text(b, r > 0 ? r : 0);
    probe_ch('\n');
}

/* what BCPL programs do */
static void put(BPTR fh, const char *s)
{
    struct FileHandle *h = FH(fh);
    UBYTE *b = (UBYTE *)BADDR(h->fh_Buf);
    LONG i;

    for (i = 0; b && s[i]; i++)
        b[i] = s[i];
    h->fh_Pos = 0;
    h->fh_End = i;
}

static void getcs(BPTR fh, LONG n)
{
    while (n--)
        FGetC(fh);
}

static void handles(void)
{
    BPTR fh, l;
    struct FileHandle *h;
    LONG a[1];

    P_SECTION("which handles have a buffer");
    show("Input() of a program without arguments", Input());
    show("Output()", Output());
    fh = Open((STRPTR)F, MODE_OLDFILE);
    show("MODE_OLDFILE", fh);
    Close(fh);
    fh = Open((STRPTR)F2, MODE_NEWFILE);
    show("MODE_NEWFILE", fh);
    Close(fh);
    fh = Open((STRPTR)F2, MODE_READWRITE);
    show("MODE_READWRITE", fh);
    Close(fh);
    l = Lock((STRPTR)F, ACCESS_READ);
    fh = OpenFromLock(l);
    show("OpenFromLock", fh);
    Close(fh);
    h = (struct FileHandle *)AllocDosObject(DOS_FILEHANDLE, NULL);
    show("AllocDosObject", MKBADDR(h));
    FreeDosObject(DOS_FILEHANDLE, h);
    fh = Open((STRPTR)"NIL:", MODE_OLDFILE);
    show("NIL:", fh);
    CALL("FGetC", FGetC(fh));
    show("NIL: after FGetC", fh);
    CALL("FPutC", FPutC(fh, 'x'));
    show("NIL: after FPutC", fh);
    Close(fh);

    P_SECTION("a console writes up to the last line end");
    fh = Open((STRPTR)"CON:0/20/300/100/inputbuf", MODE_OLDFILE);
    show("CON:", fh);
    FPuts(fh, (STRPTR)"a\nbcd");
    showout("FPuts a\\nbcd", fh);
    Flush(fh);
    showout("Flush", fh);
    FWrite(fh, (STRPTR)"a\nb\nc", 1, 5);
    showout("FWrite a\\nb\\nc", fh);
    a[0] = (LONG)"x\ny";
    VFPrintf(fh, (STRPTR)"q\n%s", a);
    showout("VFPrintf q\\nx\\ny", fh);
    FPutC(fh, '\n');
    showout("FPutC \\n", fh);
    SetVBuf(fh, NULL, BUF_FULL, -1);
    FPuts(fh, (STRPTR)"a\nbcd");
    showout("BUF_FULL, FPuts a\\nbcd", fh);
    Close(fh);
}

static void reading(void)
{
    static ULONG own[130];
    UBYTE b[260];
    BPTR fh = Open((STRPTR)F, MODE_OLDFILE);

    P_SECTION("reading");
    readn("Read(5)", fh, 5);
    show("Read", fh);
    CALL("UnGetC(-1)", UnGetC(fh, -1));
    CALL("UnGetC('q')", UnGetC(fh, 'q'));
    show("UnGetC", fh);
    CALL("FGetC", FGetC(fh));
    show("FGetC", fh);
    CALL("UnGetC(-1)", UnGetC(fh, -1));
    show("UnGetC(-1)", fh);
    CALL("UnGetC(-1), no room", UnGetC(fh, -1));
    CALL("UnGetC('q'), no room", UnGetC(fh, 'q'));
    show("UnGetC", fh);
    getcs(fh, 3);
    CALL("UnGetC('q')", UnGetC(fh, 'q'));
    CALL("UnGetC(0x1ff)", UnGetC(fh, 0x1ff));
    CALL("UnGetC(-2)", UnGetC(fh, -2));
    show("UnGetC", fh);
    getcs(fh, 2);
    readn("Read(5)", fh, 5);
    show("Read", fh);
    FGets(fh, (STRPTR)b, 10);
    show("FGets(10)", fh);
    FRead(fh, b, 1, 20);
    show("FRead(20)", fh);
    CALL("Flush", Flush(fh));
    show("Flush", fh);
    CALL("Flush", Flush(fh));
    readn("Read(5)", fh, 5);
    FGetC(fh);
    CALL("Seek(0, CURRENT)", Seek(fh, 0, OFFSET_CURRENT));
    show("Seek", fh);
    FRead(fh, b, 1, 250);
    show("FRead(250)", fh);
    Seek(fh, 0, OFFSET_BEGINNING);
    getcs(fh, 196);
    show("196 FGetC", fh);
    FGetC(fh);
    show("one more", fh);

    P_SECTION("end of file");
    Seek(fh, -2, OFFSET_END);
    getcs(fh, 2);
    show("all read", fh);
    CALL("FGetC", FGetC(fh));
    show("FGetC", fh);
    CALL("UnGetC(-1)", UnGetC(fh, -1));
    show("UnGetC(-1)", fh);
    CALL("UnGetC(-1)", UnGetC(fh, -1));
    CALL("FGetC", FGetC(fh));
    show("FGetC", fh);
    CALL("UnGetC('q')", UnGetC(fh, 'q'));
    show("UnGetC('q')", fh);
    CALL("FGetC", FGetC(fh));
    CALL("FGetC", FGetC(fh));
    CALL("Flush", Flush(fh));
    show("Flush", fh);
    Close(fh);

    P_SECTION("SetVBuf");
    fh = Open((STRPTR)F, MODE_OLDFILE);
    CALL("BUF_FULL, -1", SetVBuf(fh, NULL, BUF_FULL, -1));
    show("-1", fh);
    CALL("type 7", SetVBuf(fh, NULL, 7, 300));
    show("type 7", fh);
    CALL("100", SetVBuf(fh, NULL, BUF_FULL, 100));
    showout("100", fh);
    CALL("204", SetVBuf(fh, NULL, BUF_FULL, 204));
    showout("204", fh);
    CALL("205", SetVBuf(fh, NULL, BUF_FULL, 205));
    showout("205", fh);
    FGetC(fh);
    show("FGetC", fh);
    CALL("205 again", SetVBuf(fh, NULL, BUF_LINE, 205));
    show("205 again", fh);
    FGetC(fh);
    show("FGetC", fh);
    CALL("1000", SetVBuf(fh, NULL, BUF_LINE, 1000));
    showout("1000", fh);
    FGetC(fh);
    show("FGetC", fh);
    CALL("BUF_NONE, -1", SetVBuf(fh, NULL, BUF_NONE, -1));
    show("BUF_NONE", fh);
    FGetC(fh);
    show("FGetC", fh);
    CALL("UnGetC(-1)", UnGetC(fh, -1));
    show("UnGetC(-1)", fh);
    CALL("own buffer, 500", SetVBuf(fh, (STRPTR)own, BUF_FULL, 500));
    P_BOOL("fh_Buf is it", BADDR(FH(fh)->fh_Buf) == own);
    FGetC(fh);
    show("FGetC", fh);
    CALL("300", SetVBuf(fh, NULL, BUF_FULL, 300));
    P_BOOL("fh_Buf is the own one", BADDR(FH(fh)->fh_Buf) == own);
    Close(fh);
}

static void writing(void)
{
    BPTR fh = Open((STRPTR)F2, MODE_NEWFILE);

    P_SECTION("writing");
    FPutC(fh, 'a');
    showout("FPutC", fh);
    FPuts(fh, (STRPTR)"bcd\nef");
    showout("FPuts", fh);
    Write(fh, (APTR)"W", 1);
    showout("Write", fh);
    CALL("Flush", Flush(fh));
    showout("Flush", fh);
    FWrite(fh, (STRPTR)TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN "abcdef", 196, 1);
    showout("FWrite(196)", fh);
    FPutC(fh, 'y');
    showout("FPutC", fh);
    CALL("UnGetC('q')", UnGetC(fh, 'q'));
    show("UnGetC", fh);
    FPutC(fh, 'z');
    Seek(fh, 0, OFFSET_BEGINNING);
    showout("FPutC, Seek", fh);
    CALL("FGetC", FGetC(fh));
    show("FGetC", fh);
    FPutC(fh, 'b');
    showout("FPutC", fh);
    CALL("FGetC", FGetC(fh));
    show("FGetC", fh);
    Close(fh);
    fh = Open((STRPTR)F2, MODE_NEWFILE);
    SetVBuf(fh, NULL, BUF_NONE, -1);
    FPuts(fh, (STRPTR)"abc");
    showout("BUF_NONE, FPuts", fh);
    Close(fh);
}

static void texts(void)
{
    static ULONG own[60];
    UBYTE b[40];
    LONG a[2] = { 0, 0 }, i;
    BPTR fh = Open((STRPTR)F, MODE_OLDFILE), old;
    struct RDArgs *r;

    P_SECTION("a text that the program puts there");
    FGetC(fh);
    put(fh, "hello world\nmore\n");
    show("put", fh);
    readn("Read(5)", fh, 5);
    show("Read", fh);
    CALL("FGetC", FGetC(fh));
    FGets(fh, (STRPTR)b, sizeof(b));
    P_STR("FGets", (char *)b);
    FRead(fh, b, 1, 8);
    probe_s("FRead(8) ");
    text(b, 8);
    probe_ch('\n');
    show("FRead", fh);
    old = SelectInput(fh);
    show("SelectInput", fh);
    put(fh, "a \"b c\"\n");
    for (i = 0; i < 3; i++) {
        P_LONG("ReadItem", ReadItem((STRPTR)b, sizeof(b), NULL));
        P_STR("item", (char *)b);
    }
    show("ReadItem", fh);
    put(fh, "a b\n");
    r = ReadArgs((STRPTR)"A,B", a, NULL);
    P_BOOL("ReadArgs", r);
    if (r) {
        P_STR("A", (char *)a[0]);
        P_STR("B", (char *)a[1]);
        FreeArgs(r);
    }
    show("ReadArgs", fh);
    SelectInput(old);
    Seek(fh, 300, OFFSET_BEGINNING);
    put(fh, "xyz");
    CALL("Seek(0, CURRENT) at 300 with 3 characters", Seek(fh, 0, OFFSET_CURRENT));
    show("Seek", fh);
    Seek(fh, 300, OFFSET_BEGINNING);
    put(fh, "xyz");
    CALL("Flush", Flush(fh));
    CALL("Seek(0, CURRENT)", Seek(fh, 0, OFFSET_CURRENT));
    put(fh, "buf");
    CALL("FGetC after Flush and put", FGetC(fh));
    SetVBuf(fh, NULL, BUF_FULL, 300);
    put(fh, "buf");
    CALL("FGetC after SetVBuf (for output) and put", FGetC(fh));
    getcs(fh, 700);
    put(fh, "eof");
    CALL("FGetC at the end of the file after put", FGetC(fh));
    Close(fh);

    /* they count only when the handle has been read: then they are given back */
    for (i = 0; i < 5; i++) {
        static const char *const what[] = { "nothing read", "one read", "UnGetC(-1)", "SetVBuf", "read before" };

        fh = Open((STRPTR)F, MODE_OLDFILE);
        if (i == 4)
            FGetC(fh);
        if (i == 3)
            SetVBuf(fh, NULL, BUF_FULL, 300);
        else if (i != 4)
            FH(fh)->fh_Buf = MKBADDR(own);
        Seek(fh, 2, OFFSET_BEGINNING);
        put(fh, "abcd");
        probe_s(what[i]);
        probe_ch('\n');
        if (i == 1)
            FGetC(fh);
        if (i == 2)
            UnGetC(fh, -1);
        CALL("Flush at 2", Flush(fh));
        show("Flush", fh);
        readn("Read", fh, 3);
        put(fh, "abcdefgh");
        CALL("Seek(0, CURRENT) at 5", Seek(fh, 0, OFFSET_CURRENT));
        show("Seek", fh);
        Close(fh);
    }

    fh = Open((STRPTR)F, MODE_OLDFILE);
    FH(fh)->fh_Buf = MKBADDR(own);
    put(fh, "in");
    CALL("FGetC, fh_Buf is the program's", FGetC(fh));
    CALL("FGetC", FGetC(fh));
    CALL("FGetC", FGetC(fh));
    show("then", fh);
    Close(fh);
}

static int mode;
static BPTR in;
static struct Task *parent;

static LONG command(void)
{
    static ULONG own[130];
    struct RDArgs *r;
    LONG a[2];
    UBYTE b[40];

    show("  in the command", Input());
    P_BOOL("  it is the caller's handle", Input() == in);
    P_BOOL("  the buffer is GetArgStr()", BADDR(FH(Input())->fh_Buf) == GetArgStr());
    switch (mode) {
    case 'a':
        r = ReadArgs((STRPTR)"A,B", a, NULL);
        P_BOOL("  ReadArgs", r);
        FreeArgs(r);
        break;
    case 'p':
        put(Input(), "a new text\n");
        break;
    case 'f':
        CALL("  Flush", Flush(Input()));
        break;
    case 'g':
        FGets(Input(), (STRPTR)b, sizeof(b));
        P_STR("  FGets", (char *)b);
        CALL("  FGetC", FGetC(Input()));
        break;
    case 'v':
        CALL("  SetVBuf(1000)", SetVBuf(Input(), NULL, BUF_FULL, 1000));
        CALL("  SetVBuf(own buffer, 500)", SetVBuf(Input(), (STRPTR)own, BUF_FULL, 500));
        CALL("  FGetC", FGetC(Input()));
        break;
    case 'r':
        readn("  Read(4)", Input(), 4);
        break;
    case 's':
        Seek(Input(), 0, OFFSET_BEGINNING);
        break;
    }
    show("  at its end", Input());
    return 0;
}

static void run(const char *what, int m, LONG ahead, const char *args)
{
    static ULONG seg[4];
    BPTR old;
    LONG n = 0;

    while (args[n])
        n++;
    probe_s("* ");
    probe_s(what);
    probe_s(", arguments ");
    text((const UBYTE *)args, n < 12 ? n : 12);
    probe_ch('\n');
    seg[0] = 0;                         /* one hunk: jmp command */
    seg[1] = 0x4ef90000 | (ULONG)command >> 16;
    seg[2] = (ULONG)command << 16;
    CacheClearU();
    in = Open((STRPTR)F, MODE_OLDFILE);
    getcs(in, ahead);
    show(" before", in);
    old = SelectInput(in);
    mode = m;
    RunCommand(MKBADDR(seg), 8000, (STRPTR)args, n);
    SelectInput(old);
    show(" after", in);
    CALL(" FGetC", FGetC(in));
    Close(in);
}

static void child(void)
{
    command();
    Forbid();
    Signal(parent, SIGBREAKF_CTRL_F);
}

static void process(const char *args)
{
    probe_s("* CreateNewProc, ");
    P_STR("arguments", args);
    parent = FindTask(NULL);
    mode = 0;
    in = Open((STRPTR)F, MODE_OLDFILE);
    FGetC(in);
    SetSignal(0, SIGBREAKF_CTRL_F);
    if (CreateNewProcTags(NP_Entry, (ULONG)child, NP_Input, in, NP_CloseInput, FALSE, NP_Output, Output(),
                          NP_CloseOutput, FALSE, NP_StackSize, 8000, args ? NP_Arguments : TAG_IGNORE, (ULONG)args,
                          TAG_END))
        Wait(SIGBREAKF_CTRL_F);
    Delay(5);
    show(" after", in);
    CALL(" FGetC", FGetC(in));
    Close(in);
}

static void shells(void)
{
    char line[200];
    LONG n;
    BPTR fh;

    P_SECTION("System() and Execute()");
    GetProgramName((STRPTR)line, 180);
    for (n = 0; line[n]; n++)
        ;
    CopyMem(" x y", line + n, 5);
    make("echo one\n", 1);
    P_LONG("System", SystemTags((STRPTR)line, TAG_END));
    fh = Open((STRPTR)F, MODE_OLDFILE);
    P_LONG("System, SYS_Input", SystemTags((STRPTR)line, SYS_Input, fh, SYS_Output, Output(), TAG_END));
    show("after", fh);
    FGetC(fh);
    P_LONG("System, SYS_Input read from", SystemTags((STRPTR)line, SYS_Input, fh, SYS_Output, Output(), TAG_END));
    show("after", fh);
    Close(fh);
    P_LONG("Execute", Execute((STRPTR)line, 0, Output()));
}

/* what the handle was like at some moments: printing takes time, in which others run */
static struct moment { const char *what; LONG pos, end; UBYTE c[4]; } moments[40];
static LONG nmoments;
static BPTR shared;

static void note(const char *what)
{
    struct FileHandle *h = FH(shared);
    struct moment *m = &moments[nmoments++];
    LONG i;

    m->what = what;
    m->pos = h->fh_Pos;
    m->end = h->fh_End;
    for (i = 0; i < 4; i++)
        m->c[i] = h->fh_Buf ? ((UBYTE *)BADDR(h->fh_Buf))[i] : '-';
}

static void notes(void)
{
    struct moment *m;

    for (m = moments; m < moments + nmoments; m++) {
        probe_s("  ");
        probe_s(m->what);
        probe_s(": pos ");
        probe_dec(m->pos);
        probe_s(" end ");
        probe_dec(m->end);
        probe_ch(' ');
        text(m->c, 4);
        probe_ch('\n');
    }
    nmoments = 0;
}

static void gets1(const char *label)
{
    UBYTE b[40];

    probe_s(label);
    P_STR(" FGets", FGets(shared, (STRPTR)b, 39) ? (char *)b : "NULL");
}

static void start(void (*code)(void), const char *args)
{
    CreateNewProcTags(NP_Entry, (ULONG)code, NP_Input, shared, NP_CloseInput, FALSE, NP_Output, shared,
                      NP_CloseOutput, FALSE, NP_StackSize, 8000, NP_Arguments, (ULONG)args, TAG_END);
}

static void call(LONG (*code)(void), const char *args)
{
    ULONG *seg = (ULONG *)AllocVec(16, MEMF_PUBLIC | MEMF_CLEAR);
    BPTR old = SelectInput(shared);
    LONG n = 0;

    while (args[n])
        n++;
    seg[1] = 0x4ef90000 | (ULONG)code >> 16;
    seg[2] = (ULONG)code << 16;
    CacheClearU();
    RunCommand(MKBADDR(seg), 8000, (STRPTR)args, n);
    SelectInput(old);
    FreeVec(seg);
}

static void p_short(void)
{
    note("the process starts");
    Delay(6);
    note("it ends");
}

static void p_long(void)
{
    note("the longer one starts");
    Delay(30);
    note("it ends");
}

static void p_reads(void)
{
    UBYTE b[40];

    FGets(Input(), (STRPTR)b, 39);
    note("the process has read");
    Delay(6);
    note("it ends");
}

static void p_writes(void)
{
    FPuts(Output(), (STRPTR)"text");
    note("the process has written");
}

static LONG c_writes(void)
{
    FPuts(Input(), (STRPTR)"text");
    note("the command has written");
    return 0;
}

static LONG c_inner(void)
{
    gets1("the inner command");
    return 0;
}

static LONG c_looks(void)
{
    note("the inner command");
    return 0;
}

static LONG c_outer(void)
{
    call(c_inner, "inner args\n");
    note("after an inner command");
    gets1("the outer command");
    call(c_looks, "again\n");
    note("after another one");
    gets1("the outer command");
    return 0;
}

static LONG c_slow(void)
{
    note("the command starts");
    Delay(20);
    note("the process has ended");
    gets1("the command");
    return 0;
}

static LONG c_starts(void)
{
    note("the command starts");
    start(p_short, "left\n");
    note("CreateNewProc");
    return 0;
}

static LONG c_waits(void)
{
    c_starts();
    Delay(20);
    note("the command ends");
    return 0;
}

static LONG c_leaves(void)
{
    c_starts();
    Delay(2);
    note("the command ends");
    return 0;
}

static void reopen(const char *what, const char *name, LONG mode)
{
    probe_s("* ");
    probe_s(what);
    probe_ch('\n');
    shared = Open((STRPTR)name, mode);
    if (mode == MODE_OLDFILE)
        FGetC(shared);
}

static void size(void)
{
    LONG n;

    Close(shared);
    notes();
    shared = Open((STRPTR)F2, MODE_OLDFILE);
    Seek(shared, 0, OFFSET_END);
    n = Seek(shared, 0, OFFSET_CURRENT);
    Close(shared);
    P_LONG("characters in the file", n);
}

/* of its own: those that stay open */
static void copy(void)
{
    BPTR fh = Open((STRPTR)F3, MODE_NEWFILE);
    LONG n;

    for (n = 0; n < 60; n++)
        Write(fh, (APTR)TEN, 10);
    Close(fh);
}

static void several(void)
{
    P_SECTION("several processes and one handle");
    reopen("the line comes when the process starts", F, MODE_OLDFILE);
    note("before");
    start(p_short, "args\n");
    note("CreateNewProc");
    Delay(2);
    note("later");
    Delay(20);
    note("after");
    notes();
    Close(shared);
    reopen("its creator reads on while it is there", F, MODE_OLDFILE);
    start(p_reads, "args\n");
    Delay(3);
    gets1("the creator");
    Delay(20);
    note("after");
    gets1("the creator");
    notes();
    Close(shared);
    reopen("a command in a command", F, MODE_OLDFILE);
    call(c_outer, "outer args\n");
    note("after");
    gets1("the creator");
    notes();
    Close(shared);
    reopen("two processes, the newer one ends first", F, MODE_OLDFILE);
    start(p_long, "one\n");
    Delay(3);
    start(p_short, "two\n");
    Delay(3);
    note("both");
    Delay(12);
    note("one has ended");
    Delay(40);
    note("both have");
    notes();
    gets1("the creator");
    Close(shared);
    reopen("a command starts a process and waits for it", F, MODE_OLDFILE);
    call(c_waits, "command args\n");
    note("after");
    notes();
    gets1("the creator");
    Close(shared);
    reopen("... and does not wait", F3, MODE_OLDFILE);
    call(c_starts, "command args\n");
    note("after");
    Delay(3);
    note("later");
    Delay(20);
    notes();                            /* (and is not closed, on 3.1 its buffer has been freed) */

    P_SECTION("output into a handle with arguments is lost");
    reopen("a process", F2, MODE_NEWFILE);
    start(p_writes, "x\n");
    Delay(10);
    note("after");
    size();
    reopen("a command", F2, MODE_NEWFILE);
    call(c_writes, "x\n");
    note("after");
    size();

    P_SECTION("each takes out its own line only");
    reopen("the command ends first", F3, MODE_OLDFILE);
    call(c_leaves, "command args\n");
    note("after");
    Delay(20);
    notes();                            /* (the same) */
    reopen("the process ends while a command runs", F3, MODE_OLDFILE);
    start(p_short, "args\n");
    Delay(2);
    call(c_slow, "command args\n");
    notes();                            /* (the same) */
}

int main(int argc, char **argv)
{
    if (argc > 1) {                     /* started by shells() */
        show("  its Input()", Input());
        CALL("  FGetC", FGetC(Input()));
        show("  its Input()", Input());
        return 0;
    }
    make(TEN, 60);
    handles();
    reading();
    writing();
    make(TEN, 60);
    texts();
    P_SECTION("RunCommand()");
    run("nothing read", 0, 0, "a b\n");
    run("nothing read", 0, 2, "a b\n");
    run("nothing read", 0, 0, "");
    run("nothing read", 0, 2, "");
    run("ReadArgs", 'a', 2, "a b\n");
    run("FGets and FGetC", 'g', 0, "a b\n");
    run("FGets and FGetC", 'g', 2, "a b\n");
    run("a new text", 'p', 2, "a b\n");
    run("Flush", 'f', 0, "a b\n");
    run("Flush", 'f', 2, "a b\n");
    run("SetVBuf", 'v', 0, "a b\n");
    run("SetVBuf", 'v', 2, "a b\n");
    run("Read", 'r', 2, "a b\n");
    run("Seek", 's', 2, "a b\n");
    run("a long line", 0, 2, TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN TEN "\n");
    P_SECTION("CreateNewProc()");
    process(NULL);
    process("a b\n");
    process("");
    shells();
    make(TEN, 60);
    copy();
    several();
    DeleteFile((STRPTR)F);
    DeleteFile((STRPTR)F2);
    return 0;
}
