/*
 * Two processes use one file handle, and one of them sleeps in Read() or Write() with the
 * handle's buffer while the other writes, seeks, reads, sets a buffer, ends, or has its
 * argument line put in or taken out: nothing is written into memory that has been freed,
 * and no output, no line that was typed and no argument line is lost.  And values in fh_Pos and fh_End that are none:
 * dos.library stays within its own buffers.
 * Not a probe: AmigaOS 3.1 writes into freed memory or hangs in most of these cases,
 * and where a call writes first what waits it loses what the others put there meanwhile
 * (what is stable there is in the probe dos/inputbuf).
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <dos/stdio.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/layers.h>
#include <stdio.h>
#include <string.h>

#define F       "T:sharedhandle"
#define FH(fh)  ((struct FileHandle *)BADDR(fh))
#define BLOCKS  200
#define BLOCK   196
#define PATTERN 0x20    /* a blank: nothing is seen where it is printed */

struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;
struct Library *LayersBase = NULL;

static int errors;
static BPTR con;
static struct IOStdReq *input;
static UBYTE *block[BLOCKS];

static void check(const char *what, long got, long want)
{
    printf("  %s: %ld%s\n", what, got, got == want ? "" : "  ERROR");
    if (got != want) {
        printf("  expected %ld\n", want);
        errors++;
    }
}

static void check_text(const char *what, const char *got, const char *want)
{
    BOOL same = !strcmp(got, want);

    printf("  %s: \"%.60s\"%s\n", what, got, same ? "" : "  ERROR");
    if (!same) {
        printf("  expected \"%s\"\n", want);
        errors++;
    }
}

/* memory that has just been freed has other owners now */
static void fill(void)
{
    int i;

    for (i = 0; i < BLOCKS; i++)
        if ((block[i] = (UBYTE *)AllocVec(BLOCK + (i & 1) * 8, MEMF_PUBLIC)))
            memset(block[i], PATTERN, BLOCK);
}

static void check_blocks(void)
{
    int i, k, bad = 0;

    for (i = 0; i < BLOCKS; i++) {
        for (k = 0; block[i] && k < BLOCK; k++)
            if (block[i][k] != PATTERN) {
                bad++;
                break;
            }
        FreeVec(block[i]);
    }
    check("blocks of mine with something else in them", bad, 0);
}

static void key(UWORD code)
{
    struct InputEvent ie;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = IECLASS_RAWKEY;
    ie.ie_Code = code;
    input->io_Command = IND_WRITEEVENT;
    input->io_Data = &ie;
    input->io_Length = sizeof(ie);
    DoIO((struct IORequest *)input);
}

/* a line of letters of the keyboard's middle row */
static void type(const char *s)
{
    for (; *s; s++) {
        UWORD code = *s == 'a' ? 0x20 : *s == 's' ? 0x21 : *s == 'd' ? 0x22 : *s == 'f' ? 0x23 : 0x44;

        key(code);
        key(code | IECODE_UP_PREFIX);
        Delay(1);
    }
    Delay(5);
}

static void start(void (*code)(void), const char *args)
{
    if (!CreateNewProcTags(NP_Entry, (ULONG)code, NP_StackSize, 8000, args ? NP_Input : TAG_IGNORE, con,
                           args ? NP_CloseInput : TAG_IGNORE, FALSE, args ? NP_Arguments : TAG_IGNORE, (ULONG)args,
                           TAG_END)) {
        printf("no process\n");
        errors++;
    }
}

static BOOL open_con(const char *name)
{
    con = Open((STRPTR)name, MODE_OLDFILE);
    if (con)
        Delay(5);
    check("the console is open", con != 0, TRUE);
    return con != 0;
}

static struct Window *find(const char *title)
{
    struct Window *w;
    ULONG lock = LockIBase(0);

    for (w = IntuitionBase->ActiveScreen->FirstWindow; w; w = w->NextWindow)
        if (w->Title && !strcmp((char *)w->Title, title))
            break;
    UnlockIBase(lock);
    return w;
}

static ULONG picture(struct Window *w)
{
    ULONG sum = 0;
    WORD x, y;

    for (y = w->BorderTop; y < w->BorderTop + 40; y++)
        for (x = w->BorderLeft; x < w->BorderLeft + 120; x++)
            sum = sum * 31 + (ReadPixel(w->RPort, x, y) == 1);
    return sum;
}

/* what a console looks like when nothing but this is written */
static ULONG picture_of(const char *text)
{
    BPTR fh = Open((STRPTR)"CON:0/20/300/80/sharedhandle right", MODE_OLDFILE);
    struct Window *w;
    ULONG sum = 0;

    Delay(5);
    if (fh) {
        Write(fh, (APTR)text, strlen(text));
        Delay(5);
        w = find("sharedhandle right");
        sum = w ? picture(w) : 0;
        Close(fh);
    }
    check("there is a picture to compare with", sum != 0, TRUE);
    return sum;
}

/* characters in the handle that have not been read */
static LONG unread(void)
{
    LONG pos = FH(con)->fh_Pos, end = FH(con)->fh_End;

    return pos >= 0 && pos < end ? end - pos : 0;
}

/* FGets() of several readers, and what they got */
static char line[3][40];
static volatile int next_reader, readers_done;

static void reader(void)
{
    int n;

    Forbid();
    n = next_reader++;
    Permit();
    if (!FGets(con, (STRPTR)line[n], 39))
        strcpy(line[n], "NULL");
    Forbid();
    readers_done++;
}

static void readers(int n)
{
    memset(line, 0, sizeof(line));
    next_reader = readers_done = 0;
    while (n--)
        start(reader, NULL);
    Delay(5);
}

static void wait_readers(int n)
{
    int i;

    for (i = 0; i < 100 && readers_done < n; i++)
        Delay(1);
    check("readers that have a line", readers_done, n);
}

/* --- a reader sleeps --- */

/* its argument line is read, and it lives on for a while */
static void child_reads(void)
{
    while (FGetC(Input()) != '\n')
        ;
    Delay(20);
}

static void child_waits(void)
{
    Delay(20);
}

static char childs_line[40];
static void child_gets(void)
{
    FGets(Input(), (STRPTR)childs_line, 39);
    Delay(20);
}

static void nothing(void)
{
}

static void taken_out(void)
{
    printf("a reader sleeps, and the process ends whose argument line was in the buffer\n");
    start(child_reads, "args\n");
    Delay(5);
    readers(1);
    Delay(30);
    fill();
    type("asd\n");
    wait_readers(1);
    check_blocks();
    check_text("it has", line[0], "asd\n");
}

static void put_in(void (*child)(void), int wait)
{
    printf("a reader sleeps, and an argument line comes; a line is typed %s the process's end\n",
           wait ? "after" : "before");
    readers(1);
    childs_line[0] = 0;
    start(child, "args\n");
    Delay(5);
    if (wait)
        Delay(40);
    fill();
    type("asdf\n");
    wait_readers(1);
    check_blocks();
    if (child == child_waits && !wait) {
        /* whoever reads the handle gets the argument line while it is there; what was
         * typed comes behind it, also when it has gone meanwhile */
        check_text("the reader has", line[0], "args\n");
        Delay(40);
        FGets(con, (STRPTR)line[0], 39);
        check_text("after that", line[0], "asdf\n");
        return;
    }
    check_text("the reader has", line[0], "asdf\n");
    Delay(40);
    if (child == child_gets)
        check_text("the process has", childs_line, "args\n");
}

static void two_readers(void)
{
    printf("two readers sleep\n");
    readers(2);
    type("asd\n");
    type("fff\n");
    wait_readers(2);
    check("both lines are there", (!strcmp(line[0], "asd\n") && !strcmp(line[1], "fff\n")) ||
                                  (!strcmp(line[1], "asd\n") && !strcmp(line[0], "fff\n")), TRUE);
}

static void other_writes(void)
{
    ULONG want;
    struct Window *w;

    printf("a reader sleeps, and another one writes\n");
    want = picture_of("waitsa line\nasd\nwaits");
    if (!open_con("CON:0/20/300/80/sharedhandle"))
        return;
    w = find("sharedhandle");
    readers(1);
    FPuts(con, (STRPTR)"waits");
    FPuts(con, (STRPTR)"a line\nwaits");
    type("asd\n");
    wait_readers(1);
    check_text("it has", line[0], "asd\n");
    check("the window is right", w && picture(w) == want, TRUE);
    Close(con);
}

/* the argument line, the line that comes behind it, and a part of the next one */
static void child_reads_on(void)
{
    Delay(25);
    FGets(Input(), (STRPTR)childs_line, 39);
    FGetC(Input());
}

static void late_lines(void)
{
    char b[40];
    int i;

    printf("a typed line comes behind the arguments, and the process reads a part of the next one\n");
    readers(1);
    start(child_reads_on, "args\n");
    Delay(3);
    type("asd\n");
    wait_readers(1);
    check_text("the reader has", line[0], "args\n");
    Delay(30);
    type("asdfasdf\n");
    Delay(10);
    check_text("the process has", childs_line, "asd\n");
    check("the rest went with the process", unread(), 0);

    printf("two typed lines come behind the arguments\n");
    readers(2);
    start(child_waits, "one\ntwo\n");
    Delay(3);
    type("a\n");
    type("f\n");
    wait_readers(2);
    check("they have the arguments", (!strcmp(line[0], "one\n") && !strcmp(line[1], "two\n")) ||
                                     (!strcmp(line[1], "one\n") && !strcmp(line[0], "two\n")), TRUE);
    Delay(30);
    for (i = 0; i < 2; i++) {
        strcpy(b, "nothing");
        if (unread())
            FGets(con, (STRPTR)b, 39);
        check_text("after that", b, i ? "f\n" : "a\n");
    }
}

static void other_sets(void)
{
    static ULONG own[130];
    int i;

    for (i = 0; i < 6; i++) {
        static const char *const what[] = { "Flush()", "Seek()", "SetVBuf(1000)", "SetVBuf(own buffer)", "UnGetC(-1)", "SetVBuf(300)" };

        printf("a reader sleeps, and another one calls %s\n", what[i]);
        readers(1);
        switch (i) {
        case 0: Flush(con); break;
        case 1: Seek(con, 0, OFFSET_BEGINNING); break;
        case 2: SetVBuf(con, NULL, BUF_LINE, 1000); break;
        case 3: SetVBuf(con, (STRPTR)own, BUF_LINE, 500); break;
        case 4: UnGetC(con, -1); break;
        case 5: SetVBuf(con, NULL, BUF_LINE, 300); break;
        }
        fill();
        type("asd\n");
        wait_readers(1);
        check_blocks();
        check_text("it has", line[0], "asd\n");
    }
}

/* --- a writer sleeps --- */

static volatile int written;

static void writer(void)
{
    FPuts(con, (STRPTR)"sdfsdf\n");
    Forbid();
    written++;
}

#define WRITES 5
static void writes(void)
{
    static const char *const what[WRITES] = { "the process ends whose argument line was there", "an argument line comes",
                                              "SetVBuf(1000)", "another one writes", "another one reads" };
    ULONG want[WRITES] = { 0 }, got;
    struct Window *w;
    int i;

    want[0] = want[1] = want[2] = want[4] = picture_of("sdfsdf\n");
    want[3] = picture_of("sdfsdf\nasd\n");
    for (i = 0; i < WRITES; i++) {
        printf("a writer sleeps, and %s\n", what[i]);
        if (!open_con("CON:0/20/300/80/sharedhandle"))
            return;
        w = find("sharedhandle");
        if (!w) {
            check("its window", 0, 1);
            return;
        }
        if (i == 0) {
            start(child_reads, "args\n");
            Delay(5);
        }
        written = 0;
        LockLayerRom(w->WLayer);
        start(writer, NULL);
        Delay(5);
        check("it has written", written, 0);
        if (i == 0)
            Delay(30);
        else if (i == 1)
            start(child_waits, "args\n");
        else if (i == 2)
            SetVBuf(con, NULL, BUF_LINE, 1000);
        else if (i == 3)
            FPuts(con, (STRPTR)"asd");
        else
            readers(1);
        Delay(5);
        fill();
        UnlockLayerRom(w->WLayer);
        Delay(20);
        check("it has written", written, 1);
        if (i == 3)
            FPutC(con, '\n');
        if (i == 4) {
            got = picture(w);
            type("asd\n");
            wait_readers(1);
            check_text("the reader has", line[0], "asd\n");
        } else {
            Delay(5);
            got = picture(w);
        }
        check("the window is right", got == want[i], TRUE);
        check_blocks();
        Delay(30);
        Close(con);
    }
}

/* --- a call writes first what waits in the handle, and sleeps --- */

static volatile int which, returned;
static volatile LONG result;

/* one character of its line at once, the others later */
static void child_gets_late(void)
{
    childs_line[0] = FGetC(Input());
    Delay(20);
    FGets(Input(), (STRPTR)childs_line + 1, 38);
    Delay(5);
}

static void caller(void)
{
    LONG r = 0;

    switch (which) {
    case 0: r = FGetC(con); break;
    case 1: r = Flush(con); break;
    case 2: r = Seek(con, 0, OFFSET_BEGINNING); break;
    case 3: r = SetVBuf(con, NULL, BUF_LINE, -1); break;
    case 4: r = SetVBuf(con, NULL, BUF_LINE, 1000); break;
    case 5: r = UnGetC(con, 's'); break;
    case 6: r = FPuts(con, (STRPTR)"s\nf"); break;
    }
    Forbid();
    result = r;
    returned++;
}

#define CALLS 7
static void waiting_output(void)
{
    static const char *const what[CALLS] = { "FGetC()", "Flush()", "Seek()", "SetVBuf(-1)", "SetVBuf(1000)", "UnGetC()",
                                             "FPuts() of two lines" };
    static const char *const texts[4] = { "ss", "ssddd", "sss\nf", "sss\ndddf" };
    ULONG want[4];
    struct Window *w;
    int i, args;

    for (i = 0; i < 4; i++)
        want[i] = picture_of(texts[i]);
    for (i = 0; i < CALLS * 2; i++) {
        which = i / 2;
        args = i & 1;
        printf("%s writes what waits, and %s\n", what[which],
               args ? "an argument line comes" : "another one writes");
        if (!open_con("CON:0/20/300/80/sharedhandle"))
            return;
        w = find("sharedhandle");
        if (!w) {
            check("its window", 0, 1);
            return;
        }
        FPuts(con, (STRPTR)"ss");
        returned = 0;
        memset(childs_line, 0, sizeof(childs_line));
        LockLayerRom(w->WLayer);
        start(caller, NULL);
        Delay(5);
        check("it is back", returned, 0);
        if (args)
            start(child_gets_late, "args\n");
        else
            FPuts(con, (STRPTR)"ddd");
        Delay(3);
        UnlockLayerRom(w->WLayer);
        Delay(10);
        check("it is back", returned, which || args);
        if (args) {
            Delay(20);
            if (!childs_line[1])
                type("fff\n");          /* or the process never ends */
            /* FGetC() reads what is in the handle now */
            check_text("the process has", childs_line, which ? "args\n" : "ags\n");
            if (!which)
                check("FGetC()", result, 'r');
            Delay(20);
        }
        if (which)
            Flush(con);                 /* FGetC() itself writes it */
        Delay(5);
        check("the window is right", picture(w) == want[(which == 6) * 2 + !args], TRUE);
        if (!returned) {
            type("a\n");
            check("it is back", returned, 1);
        }
        Close(con);
    }
}

/* --- argument lines and output, in a file --- */

static void file(const char *want)
{
    static char b[400];
    BPTR fh = Open((STRPTR)F, MODE_OLDFILE);
    LONG n = Read(fh, b, 399), size;

    Seek(fh, 0, OFFSET_END);
    size = Seek(fh, 0, OFFSET_CURRENT);
    Close(fh);
    b[n > 0 ? n : 0] = 0;
    check("its size", size, strlen(want));
    check_text("the file", b, want);
}

static LONG run(LONG (*code)(void), const char *args)
{
    static ULONG seg[4];
    BPTR old = SelectInput(con);
    LONG r;

    seg[0] = 0;                         /* one hunk: jmp code */
    seg[1] = 0x4ef90000 | (ULONG)code >> 16;
    seg[2] = (ULONG)code << 16;
    CacheClearU();
    r = RunCommand(MKBADDR(seg), 8000, (STRPTR)args, strlen(args));
    SelectInput(old);
    return r;
}

static LONG closes(void)
{
    FPuts(Input(), (STRPTR)"the command's");
    Close(Input());
    SelectInput(0);
    return 0;
}

static LONG slow_gets(void)
{
    Delay(40);
    FGets(Input(), (STRPTR)childs_line, 39);
    return 0;
}

static void args_out_of_order(void)
{
    char b[40];
    int i;

    printf("a process with arguments ends while a command runs\n");
    con = Open((STRPTR)F, MODE_NEWFILE);
    for (i = 0; i < 20; i++)
        FPuts(con, (STRPTR)"0123456789\n");
    Close(con);
    con = Open((STRPTR)F, MODE_OLDFILE);
    FGetC(con);
    start(child_waits, "args\n");
    run(slow_gets, "the command's\n");
    check_text("the command reads", childs_line, "the command's\n");
    FGets(con, (STRPTR)b, 39);
    check_text("its creator reads", b, "123456789\n");

    printf("two processes with arguments, the older one ends last\n");
    start(child_waits, "one\n");
    Delay(2);
    start(nothing, "two\n");
    Delay(30);
    FGets(con, (STRPTR)b, 39);
    check_text("their creator reads", b, "0123456789\n");

    printf("... and first\n");
    start(child_waits, "one\n");
    Delay(10);
    start(child_waits, "two\n");
    Delay(15);
    FGets(con, (STRPTR)b, 39);
    check_text("the newer one's", b, "two\n");
    Delay(20);
    fill();
    FGets(con, (STRPTR)b, 39);
    check_text("their creator reads", b, "0123456789\n");
    check_blocks();
    Close(con);

    printf("output waits, and a command closes its Input()\n");
    con = Open((STRPTR)F, MODE_NEWFILE);
    FPuts(con, (STRPTR)"waits, ");
    run(closes, "x\n");
    file("waits, the command's");
}

/* --- values that are none --- */

static void odd(void)
{
    static char b[2000];
    BPTR fh;
    LONG i;
    ULONG before = AvailMem(MEMF_ANY);

    printf("odd values in fh_Pos and fh_End\n");
    for (i = 0; i < 6; i++) {
        static const LONG pos[] = { -1, -1, -3, -2000000000, 100000, 2000000000 };
        static const LONG end[] = { -1, 196, 5, 2000000000, 100000, -2000000000 };

        fh = Open((STRPTR)F, MODE_NEWFILE);
        FPutC(fh, 'a');
        FH(fh)->fh_Pos = pos[i];
        FH(fh)->fh_End = end[i];
        printf("  %ld, %ld\n", (long)pos[i], (long)end[i]);
        FPutC(fh, 'b');
        Close(fh);
        if (pos[i] < 0)
            file("b");
        else {
            /* the whole buffer waits, whatever is in it */
            fh = Open((STRPTR)F, MODE_OLDFILE);
            check("FRead", FRead(fh, b, 1, 2000), 197);
            check("the last character", b[196], 'b');
            Close(fh);
        }
    }

    fh = Open((STRPTR)F, MODE_NEWFILE);
    memset(b, 'x', 1000);
    Write(fh, b, 1000);
    Close(fh);
    fh = Open((STRPTR)F, MODE_OLDFILE);
    FGetC(fh);
    FH(fh)->fh_End = 100000;
    check("FRead with a large fh_End", FRead(fh, b, 1, 2000), 999);
    Seek(fh, 0, OFFSET_BEGINNING);
    FGetC(fh);
    FH(fh)->fh_Pos = 300001;
    FH(fh)->fh_End = 300002;
    check("UnGetC behind the buffer", UnGetC(fh, 'q'), 0);
    check("FGetC", FGetC(fh), 'x');
    Seek(fh, 0, OFFSET_BEGINNING);
    FGetC(fh);
    FH(fh)->fh_End = 2000000000;
    check("Seek with a large fh_End", Seek(fh, 0, OFFSET_CURRENT), 1);
    Close(fh);

    fh = Open((STRPTR)F, MODE_NEWFILE);
    Close(fh);
    fh = Open((STRPTR)F, MODE_OLDFILE);
    check("FGetC of an empty file", FGetC(fh), -1);
    check("UnGetC", UnGetC(fh, 'q'), 0);
    Close(fh);
    check("memory lost", before - AvailMem(MEMF_ANY), 0);
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();

    setvbuf(stdout, NULL, _IONBF, 0);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    LayersBase = OpenLibrary((STRPTR)"layers.library", 37);
    input = (struct IOStdReq *)CreateIORequest(port, sizeof(*input));
    if (!IntuitionBase || !GfxBase || !LayersBase || !input ||
        OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)input, 0)) {
        printf("cannot start\n");
        return 20;
    }

    odd();
    args_out_of_order();
    if (open_con("CON:0/20/400/100/sharedhandle reads")) {
        taken_out();
        put_in(child_waits, 0);
        put_in(child_waits, 1);
        put_in(child_gets, 0);
        two_readers();
        late_lines();
        other_sets();
        Close(con);
    }
    other_writes();
    writes();
    waiting_output();
    DeleteFile((STRPTR)F);

    CloseDevice((struct IORequest *)input);
    DeleteIORequest((struct IORequest *)input);
    DeleteMsgPort(port);
    CloseLibrary(LayersBase);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    if (errors) {
        printf("%d errors\n", errors);
        return 10;
    }
    printf("PASS\n");
    return 0;
}
