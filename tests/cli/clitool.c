/*
 * What tests/cli/test_cli.py runs in lxa: one small deed per run, named by
 * the first argument.
 */
#include <exec/types.h>
#include <devices/clipboard.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <devices/timer.h>
#include <utility/hooks.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <exec/interrupts.h>
#include <hardware/cia.h>
#include <hardware/intbits.h>
#include <libraries/commodities.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <intuition/intuition.h>
#include <clib/intuition_protos.h>
#include <inline/intuition.h>
#include <graphics/gfxbase.h>
#include <clib/graphics_protos.h>
#include <inline/graphics.h>
#include <clib/commodities_protos.h>
#include <inline/commodities.h>
#include <stdlib.h>
#include <string.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;
struct Library *CxBase = NULL;

static void say(const char *s)
{
    Write(Output(), (APTR)s, strlen(s));
}

static BOOL name_of(BPTR lock, char *name, LONG size)
{
    BOOL ok = lock && NameFromLock(lock, (STRPTR)name, size);

    say(ok ? name : "?");
    say("\n");
    return ok;
}

/* the names of the current directory and of PROGDIR:, and whether a file
 * made from the first one is found again */
static int names(const char *file)
{
    char name[256];
    BPTR lock, fh = 0;
    struct Process *me = (struct Process *)FindTask(NULL);

    if (name_of(me->pr_CurrentDir, name, sizeof(name)) && AddPart((STRPTR)name, (STRPTR)file, sizeof(name)))
        fh = Open((STRPTR)name, MODE_OLDFILE);
    say(fh ? "found\n" : "not found\n");
    if (fh)
        Close(fh);
    lock = Lock((STRPTR)"PROGDIR:", SHARED_LOCK);
    if (name_of(lock, name, sizeof(name)) && AddPart((STRPTR)name, (STRPTR)"clitool", sizeof(name)))
        fh = Open((STRPTR)name, MODE_OLDFILE);
    else
        fh = 0;
    say(fh ? "found\n" : "not found\n");
    if (fh)
        Close(fh);
    UnLock(lock);
    return 0;
}

#define SHOW(call) do { LONG r_; SetIoErr(0); r_ = (LONG)(call); show(#call, r_, IoErr()); } while (0)

static void show(const char *what, LONG result, LONG err)
{
    LONG a[3];

    a[0] = (LONG)what;
    a[1] = result;
    a[2] = err;
    VPrintf((STRPTR)"%s = %ld %ld\n", a);
}

/* buffered output to a full disk */
static int full(const char *file)
{
    static char big[2000];
    LONG a = 7;
    BPTR f = Open((STRPTR)file, MODE_NEWFILE);

    if (!f)
        return 20;
    memset(big, 'x', sizeof(big) - 1);
    SHOW(Write(f, big, 10));
    SHOW(FPutC(f, 'x'));
    SHOW(Flush(f));
    SHOW(Flush(f));
    SHOW(FPuts(f, (STRPTR)"abc\n"));
    SHOW(Flush(f));
    SHOW(FWrite(f, big, 1, 10));
    SHOW(Flush(f));
    SHOW(FWrite(f, big, 1, 1999));
    SHOW(Flush(f));
    SHOW(FPuts(f, (STRPTR)big));
    SHOW(Flush(f));
    SHOW(VFPrintf(f, (STRPTR)"%ld\n", &a));
    SHOW(Close(f));
    return 0;
}

static void wait_for_ever(void)
{
    Wait(0);
}

static void crash(void)
{
    __asm volatile ("moveq #1,d0; divu.w #0,d0" : : : "d0", "cc");
}

/* an interrupt server that signals its task after two seconds */
static struct Task *s_task;
static LONG s_frames;

static LONG frame(void)
{
    if (++s_frames == 100)
        Signal(s_task, SIGBREAKF_CTRL_F);
    return 0;
}

/* the interrupt of a CIA timer that does (1.6 seconds) */
static void cia_vector(APTR resource, LONG bit, struct Interrupt *interrupt, BOOL add)
{
    register APTR a6 __asm("a6") = resource;
    register LONG d0 __asm("d0") = bit;
    register struct Interrupt *a1 __asm("a1") = interrupt;

    if (add)
        __asm volatile ("jsr -6(a6)" : "+r"(d0), "+r"(a1) : "r"(a6) : "d1", "a0", "cc", "memory");
    else
        __asm volatile ("jsr -12(a6)" : "+r"(d0), "+r"(a1) : "r"(a6) : "d1", "a0", "cc", "memory");
}

static void cia_timer(void)
{
    if (++s_frames == 25)
        Signal(s_task, SIGBREAKF_CTRL_F);
}

/* an input handler that does (1.8 seconds) */
static struct InputEvent *input_handler(register struct InputEvent *events __asm("a0"))
{
    struct InputEvent *e;

    for (e = events; e; e = e->ie_NextEvent)
        if (e->ie_Class == IECLASS_TIMER && ++s_frames == 15)
            Signal(s_task, SIGBREAKF_CTRL_F);
    return events;
}

/* a software interrupt that sends a timer request again, and signals its task
 * after three seconds */
static struct MsgPort s_port;
static struct timerequest s_timer;

static void next_tenth(void)
{
    static LONG tenths;

    GetMsg(&s_port);
    if (++tenths == 30)
        Signal(s_task, SIGBREAKF_CTRL_F);
    else
    {
        s_timer.tr_time.tv_secs = 0;
        s_timer.tr_time.tv_micro = 100000;
        SendIO((struct IORequest *)&s_timer);
    }
}

/* a task that crashes; the server it has added goes on */
static struct Interrupt s_server;

static LONG no_frame(void)
{
    return 0;
}

static void crash_with_server(void)
{
    s_server.is_Node.ln_Type = NT_INTERRUPT;
    s_server.is_Node.ln_Name = (char *)"helper";
    s_server.is_Code = (void (*)())no_frame;
    AddIntServer(INTB_VERTB, &s_server);
    crash();
}

/* a change hook of clipboard.device */
static ULONG clip_changed(void)
{
    Signal(s_task, SIGBREAKF_CTRL_F);
    return 0;
}

static BPTR s_out;

static void helper(void)
{
    Delay(75);
    Write(s_out, (APTR)"helper\n", 7);
}

static void opens_library(void)
{
    struct Library *lib = OpenLibrary((STRPTR)"own.library", 0);

    if (lib)
        CloseLibrary(lib);
}

#define WILD ((STRPTR)0x70000000)       /* no memory there */

static void without_a_name_opens_library(void)
{
    FindTask(NULL)->tc_Node.ln_Name = (char *)WILD;
    opens_library();
}

static void got(BOOL ok, const char *what)
{
    if (ok) {
        say(what);
        say("\n");
    }
}

/* every call of dos.library that takes a name, on a path: which succeed? */
static void reach(const char *path)
{
    struct DateStamp ds = {5000, 0, 0};
    char buf[256];
    BPTR l;

    got((l = Lock((STRPTR)path, SHARED_LOCK)) != 0, "Lock");
    if (l)
        UnLock(l);
    for (LONG mode = MODE_READWRITE; mode <= MODE_NEWFILE; mode++) {
        got((l = Open((STRPTR)path, mode)) != 0, "Open");
        if (l)
            Close(l);
    }
    got((l = CreateDir((STRPTR)path)) != 0, "CreateDir");
    if (l)
        UnLock(l);
    got((l = LoadSeg((STRPTR)path)) != 0, "LoadSeg");
    got(GetVar((STRPTR)path, (STRPTR)buf, sizeof(buf), GVF_GLOBAL_ONLY) >= 0, "GetVar");
    SetVar((STRPTR)path, (STRPTR)"x", -1, GVF_GLOBAL_ONLY);     /* 3.1 says TRUE to any name */
    got(SetProtection((STRPTR)path, FIBF_WRITE), "SetProtection");
    got(SetComment((STRPTR)path, (STRPTR)"mine"), "SetComment");
    got(SetFileDate((STRPTR)path, &ds), "SetFileDate");
    got(Rename((STRPTR)"T:mine", (STRPTR)path), "Rename to");
    got(Rename((STRPTR)path, (STRPTR)"T:yours"), "Rename from");
    l = Lock((STRPTR)"T:mine", SHARED_LOCK);
    got(MakeLink((STRPTR)path, l, LINK_HARD), "MakeLink hard");
    UnLock(l);
    got(MakeLink((STRPTR)path, (LONG)"T:mine", LINK_SOFT), "MakeLink soft");
    if (MakeLink((STRPTR)"T:link", (LONG)path, LINK_SOFT)) {    /* text only: it may lead nowhere */
        got((l = Open((STRPTR)"T:link", MODE_READWRITE)) != 0, "Open link");
        if (l)
            Close(l);
        DeleteFile((STRPTR)"T:link");
    }
    if (AssignPath((STRPTR)"REACH", (STRPTR)path)) {
        got((l = Lock((STRPTR)"REACH:", SHARED_LOCK)) != 0, "AssignPath");
        if (l)
            UnLock(l);
        AssignLock((STRPTR)"REACH", 0);
    }
    got(DeleteFile((STRPTR)path), "DeleteFile");
}

/* from an open file upwards, and a name from there */
static void climb(const char *file, const char *name)
{
    char buf[256];
    BPTR fh = Open((STRPTR)file, MODE_OLDFILE), l = fh ? ParentOfFH(fh) : 0, next, f;

    got(fh && NameFromFH(fh, (STRPTR)buf, sizeof(buf)), buf);
    while (l) {
        BPTR old = CurrentDir(l);

        got(NameFromLock(l, (STRPTR)buf, sizeof(buf)), buf);
        f = Open((STRPTR)name, MODE_OLDFILE);
        got(f != 0, "Open");
        if (f)
            Close(f);
        CurrentDir(old);
        next = ParentDir(l);
        UnLock(l);
        l = next;
    }
    if (fh)
        Close(fh);
}

/* One operation after the other, each named by a letter and followed by its
 * names; what comes of each is printed. */
static void operations(int argc, char **argv)
{
    char buf[256];

    for (int i = 0; i + 1 < argc; ) {
        char op[2] = {argv[i][0], 0};
        STRPTR a = (STRPTR)argv[i + 1], b = (STRPTR)(i + 2 < argc ? argv[i + 2] : "");
        LONG ok = 0, err, n = 0;
        BPTR l = 0;

        i += strchr("rsha", op[0]) ? 3 : 2;
        SetIoErr(0);
        switch (op[0]) {
            case 'r': ok = Rename(a, b); break;
            case 'd': ok = DeleteFile(a); break;
            case 's': ok = MakeLink(a, (LONG)b, LINK_SOFT); break;
            case 'a': ok = AssignLock(a, Lock(b, SHARED_LOCK)); break;
            case 'm': ok = l = CreateDir(a); break;
            case 'l': ok = l = Lock(a, SHARED_LOCK); break;
            case 'h': ok = (l = Lock(b, SHARED_LOCK)) && MakeLink(a, l, LINK_HARD); break;
            case 'o': ok = l = Open(a, MODE_OLDFILE); break;
            case 'n': ok = l = Open(a, MODE_NEWFILE); break;
        }
        err = IoErr();
        say(op);
        say(" ");
        if (!ok) {
            VPrintf((STRPTR)"%ld", &err);
            Flush(Output());
        } else if (op[0] == 'l')
            say(NameFromLock(l, (STRPTR)buf, sizeof(buf)) ? buf : "?");
        else if (op[0] == 'o') {
            n = Read(l, buf, sizeof(buf));
            Write(Output(), buf, n > 0 && buf[n - 1] == '\n' ? n - 1 : n);
        } else {
            if (op[0] == 'n')
                Write(l, (APTR)"new\n", 4);
            say("ok");
        }
        say("\n");
        if (op[0] == 'o' || op[0] == 'n')
            Close(l);
        else
            UnLock(l);
    }
}

static struct DosList *assign_named(const char *name)
{
    struct DosList *dl = LockDosList(LDF_READ | LDF_ASSIGNS);

    dl = FindDosEntry(dl, (STRPTR)name, LDF_ASSIGNS);
    UnLockDosList(LDF_READ | LDF_ASSIGNS);
    return dl;
}

static void say_name(struct DosList *dl)
{
    UBYTE *b = dl ? (UBYTE *)BADDR(dl->dol_Name) : NULL;

    if (b)
        Write(Output(), b + 1, b[0] < 40 ? b[0] : 40);
    say(b ? "\n" : "none\n");
}

/* what the list of devices, volumes and assigns does while it changes */
static void doslist(const char *how)
{
    struct DosList *dl, *list;
    BPTR lock, taken[400];
    char path[80];
    int i, n, right = 0, wrong = 0;

    AssignLock((STRPTR)"FIRST", Lock((STRPTR)"SYS:", SHARED_LOCK));
    if (!strcmp(how, "ports")) {        /* each device has the handler of its files */
        list = LockDosList(LDF_READ | LDF_DEVICES);
        for (dl = list; (dl = NextDosEntry(dl, LDF_DEVICES)); ) {
            char name[40];
            UBYTE *b = (UBYTE *)BADDR(dl->dol_Name);

            CopyMem(b + 1, name, b[0]);
            strcpy(name + b[0], ":");
            if (!strcmp(name, "DF0:") || !strcmp(name, "DF1:"))
                continue;
            lock = Lock((STRPTR)name, SHARED_LOCK);
            if (lock && ((struct FileLock *)BADDR(lock))->fl_Task == dl->dol_Task)
                right++;
            else
                wrong++;
            UnLock(lock);
        }
        UnLockDosList(LDF_READ | LDF_DEVICES);
        say(right > 16 && !wrong ? "right\n" : wrong ? "wrong\n" : "few\n");
    }
    else if (!strcmp(how, "nested")) {  /* an entry in use while the list is locked once more */
        list = LockDosList(LDF_READ | LDF_ASSIGNS);
        dl = FindDosEntry(list, (STRPTR)"FIRST", LDF_ASSIGNS);
        AssignLock((STRPTR)"FIRST", Lock((STRPTR)"RAM:", SHARED_LOCK));
        assign_named("FIRST");
        name_of(dl->dol_Lock, path, sizeof(path));
        UnLockDosList(LDF_READ | LDF_ASSIGNS);
    }
    else if (!strcmp(how, "removed")) { /* what a program has taken out is its own */
        dl = assign_named("FIRST");
        say(RemDosEntry(dl) ? "removed\n" : "still there\n");
        AssignLock((STRPTR)"SECOND", Lock((STRPTR)"RAM:", SHARED_LOCK));
        say_name(assign_named("SECOND"));
        say_name(dl);
        FreeDosEntry(dl);
        say(AllocMem(100000, MEMF_ANY) ? "memory\n" : "no memory\n");
    }
    else if (!strcmp(how, "full")) {    /* no lock to be had while the list is made */
        assign_named("FIRST");
        lock = Lock((STRPTR)"RAM:", SHARED_LOCK);
        for (n = 0; n < 400 && (taken[n] = Lock((STRPTR)"SYS:", SHARED_LOCK)); n++)
            ;
        AssignLock((STRPTR)"SECOND", lock);
        taken[n++] = Lock((STRPTR)"SYS:", SHARED_LOCK);
        dl = assign_named("SECOND");
        say(dl && dl->dol_Lock ? "lock\n" : "no lock\n");
        for (i = 0; i < n; i++)
            UnLock(taken[i]);
        dl = assign_named("SECOND");
        say(dl && dl->dol_Lock ? "lock\n" : "no lock\n");
    }
}

static struct Task *g_starter;

static LONG over(register LONG code __asm("d0"), register LONG data __asm("d1"))
{
    (void)data;
    Signal(g_starter, SIGBREAKF_CTRL_F);
    return code;
}

/* commands with every way to leave out their input or output; what they and the
 * program say comes in this order, and the program's own input is not touched */
static int streams(void)
{
    static const struct { const char *say; Tag in, out; } way[] = {
        { "no tag", TAG_IGNORE, TAG_IGNORE }, { "output 0", TAG_IGNORE, SYS_Output },
        { "input 0", SYS_Input, TAG_IGNORE }, { "both 0", SYS_Input, SYS_Output } };
    char line[80];
    LONG i, asynch;

    g_starter = FindTask(NULL);
    FPuts(Output(), (STRPTR)"start\n");         /* perhaps still in the buffer */
    for (asynch = 0; asynch < 2; asynch++)
        for (i = 0; i < 4; i++)
        {
            strcpy(line, asynch ? "Echo \"asynchronous, " : "Echo \"");
            strcat(line, way[i].say);
            strcat(line, "\"");
            if (SystemTags((STRPTR)line, way[i].in, 0, way[i].out, 0, SYS_Asynch, asynch, NP_ExitCode, (ULONG)over, TAG_DONE))
                return 20;
            Wait(SIGBREAKF_CTRL_F);
        }
    Execute((STRPTR)"Echo Execute", 0, 0);
    Execute((STRPTR)"clitool copy", 0, 0);      /* reads NIL: */
    SystemTags((STRPTR)"clitool copy", SYS_Input, 0, SYS_Output, 0, TAG_DONE);
    FPuts(Output(), (STRPTR)"ready\n");
    Flush(Output());
    FGets(Input(), (STRPTR)line, sizeof(line));     /* the arguments are there first (probe dos/cmdline) */
    if (!FGets(Input(), (STRPTR)line, sizeof(line)))
        return 20;
    FPuts(Output(), (STRPTR)line);
    return 0;
}

/* what a program sees of lxa's artwork: free memory, where the fonts are, the A of
 * topaz 8, and a sum of the pixels of a window with its gadgets */
static int look(void)
{
    struct TextFont *font;
    struct Window *w;
    LONG a[5];
    WORD size, x, y;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    w = OpenWindowTags(NULL, WA_Width, 200, WA_Height, 50, WA_Title, (ULONG)"A", WA_CloseGadget, TRUE, WA_DepthGadget, TRUE,
                       WA_SizeGadget, TRUE, WA_DragBar, TRUE, TAG_DONE);
    if (!w)
        return 20;
    a[0] = AvailMem(MEMF_ANY);
    a[1] = AvailMem(MEMF_CHIP);
    VPrintf((STRPTR)"memory %ld %ld\n", a);
    for (size = 8; size < 10; size++)
    {
        struct TextAttr ta = { (STRPTR)"topaz.font", size, 0, FPF_ROMFONT };

        if (!(font = OpenFont(&ta)))
            return 20;
        a[0] = (LONG)font;
        a[1] = (LONG)font->tf_CharData;
        a[2] = (LONG)font->tf_CharLoc;
        a[3] = font->tf_Modulo;
        a[4] = font->tf_Baseline;
        VPrintf((STRPTR)"topaz %lx %lx %lx modulo %ld baseline %ld\n", a);
        if (size == 8)
        {
            ULONG at = ((ULONG *)font->tf_CharLoc)['A' - font->tf_LoChar] >> 19;

            PutStr((STRPTR)"A");
            for (y = 0; y < 8; y++)
            {
                a[0] = ((UBYTE *)font->tf_CharData)[at + y * font->tf_Modulo];
                VPrintf((STRPTR)" %02lx", a);
            }
            PutStr((STRPTR)"\n");
        }
        CloseFont(font);
    }
    a[0] = 0;
    for (y = 0; y < w->Height; y++)
        for (x = 0; x < w->Width; x++)
            a[0] = a[0] * 31 + ReadPixel(w->RPort, x, y);
    VPrintf((STRPTR)"window %lx\n", a);
    CloseWindow(w);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}

int main(int argc, char **argv)
{
    const char *deed = argc > 1 ? argv[1] : "", *arg = argc > 2 ? argv[2] : "";
    static UBYTE buf[512];
    LONG n;

    if (!strcmp(deed, "rc"))
        return atoi(arg);
    if (!strcmp(deed, "look"))
        return look();
    if (!strcmp(deed, "names"))
        return names(arg);
    if (!strcmp(deed, "reach")) {
        BPTR fh = Open((STRPTR)"T:mine", MODE_NEWFILE), old;

        if (!fh)
            return 20;
        Close(fh);
        for (int i = 2; i < argc; i++)
            reach(argv[i]);
        old = CurrentDir(0);
        for (int i = 2; i < argc; i++)
            reach(argv[i]);
        CurrentDir(old);
        return DeleteFile((STRPTR)"T:mine") ? 0 : 20;
    }
    if (!strcmp(deed, "ops")) {
        operations(argc - 2, argv + 2);
        return 0;
    }
    if (!strcmp(deed, "doslist")) {
        doslist(arg);
        return 0;
    }
    if (!strcmp(deed, "climb") && argc > 3) {
        climb(argv[2], argv[3]);
        return 0;
    }
    if (!strcmp(deed, "bytes"))                 /* every byte there is */
    {
        for (n = 0; n < 256; n++)
            buf[n] = n;
        return Write(Output(), buf, 256) == 256 ? 0 : 20;
    }
    if (!strcmp(deed, "copy"))                  /* input to output */
    {
        while ((n = Read(Input(), buf, sizeof(buf))) > 0)
            if (Write(Output(), buf, n) != n)
                return 10;
        return n ? 20 : 0;
    }
    if (!strcmp(deed, "streams"))
        return streams();
    if (!strcmp(deed, "console"))               /* past a redirection */
    {
        BPTR fh = Open((STRPTR)"*", MODE_OLDFILE);

        if (!fh)
            return 20;
        say("output\n");
        Write(fh, (APTR)"console\n", 8);
        Close(fh);
        return 0;
    }
    if (!strcmp(deed, "interactive"))
    {
        say(IsInteractive(Input()) ? "input yes\n" : "input no\n");
        say(IsInteractive(Output()) ? "output yes\n" : "output no\n");
        return 0;
    }
    if (!strcmp(deed, "run"))                   /* the current directory of a child */
        return SystemTagList((STRPTR)arg, NULL);
    if (!strcmp(deed, "crash"))
    {
        crash();
        return 0;
    }
    if (!strcmp(deed, "crash-beside-helper"))   /* the other way round */
    {
        static struct TagItem tags[] = {{NP_Entry, (ULONG)helper}, {NP_Name, (ULONG)"helper"}, {TAG_DONE, 0}};

        s_out = Output();
        if (!CreateNewProc(tags))
            return 20;
        crash();
    }
    if (!strcmp(deed, "waiting-task"))          /* this one ends, its task waits for ever */
    {
        struct Task *task = AllocMem(sizeof(*task) + 2048, MEMF_PUBLIC | MEMF_CLEAR);

        if (!task)
            return 20;
        task->tc_Node.ln_Type = NT_TASK;
        task->tc_Node.ln_Name = (char *)"helper";
        task->tc_SPLower = task + 1;
        task->tc_SPUpper = task->tc_SPReg = (UBYTE *)(task + 1) + 2048;
        AddTask(task, wait_for_ever, NULL);
        return 7;
    }
    /* Waits for an interrupt of a CIA timer or for an input handler, then says
     * so.  "crashed": beside a task that has crashed; "gone": and in vain. */
    if (!strcmp(deed, "cia") || !strcmp(deed, "handler"))
    {
        static struct TagItem tags[] = {{NP_Entry, (ULONG)crash}, {NP_Name, (ULONG)"helper"}, {TAG_DONE, 0}};
        static struct Interrupt interrupt;
        volatile struct CIA *ciab = (volatile struct CIA *)0xbfd000;
        APTR resource = OpenResource((STRPTR)"ciab.resource");
        struct IOStdReq *io = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(*io));
        BOOL cia = !strcmp(deed, "cia");

        s_task = FindTask(NULL);
        interrupt.is_Node.ln_Type = NT_INTERRUPT;
        interrupt.is_Node.ln_Name = (char *)"clitool";
        interrupt.is_Node.ln_Pri = 60;
        interrupt.is_Code = cia ? (void (*)())cia_timer : (void (*)())input_handler;
        if (!resource || !io || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0) != 0)
            return 20;
        io->io_Data = &interrupt;
        if (cia)
        {
            cia_vector(resource, CIAICRB_TA, &interrupt, TRUE);
            ciab->ciatalo = 0xff;
            ciab->ciatahi = 0xb0;
            ciab->ciacra = (ciab->ciacra & CIACRAF_SPMODE) | CIACRAF_LOAD | CIACRAF_START;
        }
        else
        {
            io->io_Command = IND_ADDHANDLER;
            DoIO((struct IORequest *)io);
        }
        if (strcmp(arg, "gone") && *arg && !CreateNewProc(tags))
            return 20;
        if (strcmp(arg, "gone"))
            Wait(SIGBREAKF_CTRL_F);
        if (cia)
            cia_vector(resource, CIAICRB_TA, &interrupt, FALSE);
        else
        {
            io->io_Command = IND_REMHANDLER;
            DoIO((struct IORequest *)io);
        }
        if (!strcmp(arg, "gone") && CreateNewProc(tags))
            Wait(SIGBREAKF_CTRL_F);
        CloseDevice((struct IORequest *)io);
        say("woken\n");
        return 7;
    }
    if (!strcmp(deed, "hotkey"))                /* a commodity, up to its hotkey; "screen": it has the
                                                 * user look at the Workbench */
    {
        struct NewBroker nb = {NB_VERSION, "clitool", "clitool", "clitool", 0, 0, 0, NULL, 0};
        struct Screen *s = NULL;
        CxObj *broker, *key;

        CxBase = OpenLibrary((STRPTR)"commodities.library", 37);
        nb.nb_Port = CreateMsgPort();
        broker = CxBase ? CxBroker(&nb, NULL) : NULL;
        if (!broker)
            return 20;
        key = CxFilter((STRPTR)"rawkey f5");
        AttachCxObj(key, CxSender(nb.nb_Port, 1));
        AttachCxObj(broker, key);
        ActivateCxObj(broker, TRUE);
        if (*arg)
        {
            IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
            s = LockPubScreen(NULL);
        }
        say("ready\n");
        WaitPort(nb.nb_Port);
        say("hotkey\n");
        if (s)
            UnlockPubScreen(NULL, s);
        DeleteCxObjAll(broker);
        CloseLibrary(CxBase);
        return 0;
    }
    /* One task crashes, or asks for own.library; this one goes on.  "cli": it
     * has a CLI; "command": and a command name that is not its creator's;
     * "wild": and a task name that is nowhere. */
    if (!strcmp(deed, "crashed-helper") || !strcmp(deed, "library-helper"))
    {
        static struct TagItem tags[] = {{NP_Entry, 0}, {NP_Name, (ULONG)"helper"}, {TAG_IGNORE, TRUE},
                                        {TAG_IGNORE, (ULONG)"command"}, {TAG_DONE, 0}};

        tags[0].ti_Data = (ULONG)(*deed == 'c' ? crash : opens_library);
        if (*arg)
            tags[2].ti_Tag = NP_Cli;
        if (!strcmp(arg, "command"))
            tags[3].ti_Tag = NP_CommandName;
        if (!strcmp(arg, "wild"))
            tags[0].ti_Data = (ULONG)without_a_name_opens_library;
        if (!CreateNewProc(tags))
            return 20;
        Delay(100);
        return *deed == 'c' ? 7 : 10;
    }
    if (!strcmp(deed, "wild-names"))
    {
        static struct timerequest tr;
        static struct DateStamp ds;

        switch (arg[0])
        {
            case 'o': Close(Open(WILD, MODE_OLDFILE)); break;
            case 'l': UnLock(Lock(WILD, SHARED_LOCK)); break;
            case 'c': UnLock(CreateDir(WILD)); break;
            case 'd': DeleteFile(WILD); break;
            case 'r': Rename(WILD, WILD); break;
            case 'p': SetProtection(WILD, 0); break;
            case 'n': SetComment((STRPTR)"clitool", WILD); break;
            case 't': SetFileDate(WILD, &ds); break;
            case 's': UnLoadSeg(LoadSeg(WILD)); break;
            case 'L': CloseLibrary(OpenLibrary(WILD, 0)); break;
            case 'D': OpenDevice(WILD, 0, (struct IORequest *)&tr, 0); break;
        }
        return 7;
    }
    if (!strcmp(deed, "crashed-helper-window")) /* the user can still close the window */
    {
        static struct TagItem tags[] = {{NP_Entry, (ULONG)crash}, {NP_Name, (ULONG)"helper"}, {TAG_DONE, 0}};
        struct Window *w;

        IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
        w = OpenWindowTags(NULL, WA_Width, 200, WA_Height, 80, WA_IDCMP, IDCMP_CLOSEWINDOW, TAG_DONE);
        if (!w || !CreateNewProc(tags))
            return 20;
        Wait(1L << w->UserPort->mp_SigBit | SIGBREAKF_CTRL_C);
        CloseWindow(w);
        CloseLibrary((struct Library *)IntuitionBase);
        return 7;
    }
    if (!strcmp(deed, "crashed-helper-server")) /* an interrupt will wake this one */
    {
        static struct TagItem tags[] = {{NP_Entry, (ULONG)crash}, {NP_Name, (ULONG)"helper"}, {TAG_DONE, 0}};
        static struct Interrupt server;

        s_task = FindTask(NULL);
        server.is_Node.ln_Type = NT_INTERRUPT;
        server.is_Node.ln_Name = (char *)"clitool";
        server.is_Code = (void (*)())frame;
        AddIntServer(INTB_VERTB, &server);
        if (CreateNewProc(tags))
            Wait(SIGBREAKF_CTRL_F);
        RemIntServer(INTB_VERTB, &server);
        return 7;
    }
    if (!strcmp(deed, "crashed-helper-timer"))  /* a software interrupt will */
    {
        static struct TagItem tags[] = {{NP_Entry, (ULONG)crash}, {NP_Name, (ULONG)"helper"}, {TAG_DONE, 0}};
        static struct Interrupt soft;

        s_task = FindTask(NULL);
        soft.is_Node.ln_Type = NT_INTERRUPT;
        soft.is_Code = (void (*)())next_tenth;
        s_port.mp_Node.ln_Type = NT_MSGPORT;
        s_port.mp_Flags = PA_SOFTINT;
        s_port.mp_SoftInt = &soft;
        s_port.mp_MsgList.lh_Head = (struct Node *)&s_port.mp_MsgList.lh_Tail;
        s_port.mp_MsgList.lh_TailPred = (struct Node *)&s_port.mp_MsgList.lh_Head;
        s_timer.tr_node.io_Message.mn_ReplyPort = &s_port;
        s_timer.tr_node.io_Message.mn_Length = sizeof(s_timer);
        if (OpenDevice((STRPTR)"timer.device", UNIT_MICROHZ, (struct IORequest *)&s_timer, 0) != 0)
            return 20;
        s_timer.tr_node.io_Command = TR_ADDREQUEST;
        s_timer.tr_time.tv_micro = 100000;
        SendIO((struct IORequest *)&s_timer);
        if (!CreateNewProc(tags))
            return 20;
        Wait(SIGBREAKF_CTRL_F);
        CloseDevice((struct IORequest *)&s_timer);
        return 7;
    }
    if (!strcmp(deed, "crashed-helpers-server"))    /* nobody will wake this one */
    {
        static struct TagItem tags[] = {{NP_Entry, (ULONG)crash_with_server}, {NP_Name, (ULONG)"helper"},
                                        {TAG_DONE, 0}};

        if (CreateNewProc(tags))
            Wait(SIGBREAKF_CTRL_F);
        return 7;
    }
    if (!strcmp(deed, "crashed-helper-hook"))   /* a clip of the host may wake this one */
    {
        static struct TagItem tags[] = {{NP_Entry, (ULONG)crash}, {NP_Name, (ULONG)"helper"}, {TAG_DONE, 0}};
        static struct Hook hook = {{NULL, NULL}, (ULONG (*)())clip_changed, NULL, NULL};
        struct IOClipReq *req = (struct IOClipReq *)CreateIORequest(CreateMsgPort(), sizeof(*req));

        s_task = FindTask(NULL);
        if (!req || OpenDevice((STRPTR)"clipboard.device", 0, (struct IORequest *)req, 0) != 0)
            return 20;
        req->io_Command = CBD_CHANGEHOOK;
        req->io_Data = (STRPTR)&hook;
        req->io_Length = 1;
        DoIO((struct IORequest *)req);
        if (CreateNewProc(tags))
            Wait(SIGBREAKF_CTRL_F);
        return 7;
    }
    if (!strcmp(deed, "waitforchar"))           /* a helper says something meanwhile */
    {
        static struct TagItem tags[] = {{NP_Entry, (ULONG)helper}, {NP_Name, (ULONG)"helper"}, {TAG_DONE, 0}};

        s_out = Output();
        if (!CreateNewProc(tags))
            return 20;
        say(WaitForChar(Input(), atoi(arg)) ? "input\n" : "nothing\n");
        Delay(100);
        return 0;
    }
    if (!strcmp(deed, "nowhere"))               /* where there is no memory */
    {
        __asm volatile ("move.b 0xfffffff0.l,d0; move.b d0,0xfffffff0.l" : : : "d0", "cc");
        say("hi\n");
        return 0;
    }
    if (!strcmp(deed, "alert"))
    {
        Alert(strtoul(arg, NULL, 16));
        return 0;
    }
    if (!strcmp(deed, "library"))               /* open one, of a version, return the code given */
    {
        struct Library *lib = OpenLibrary((STRPTR)arg, argc > 4 ? atoi(argv[4]) : 0);

        if (lib)
            CloseLibrary(lib);
        return lib ? 0 : atoi(argv[3]);
    }
    if (!strcmp(deed, "libraries"))             /* <code> then names, name=version, wait:ticks, say:text, crash: */
    {
        for (LONG i = 3; i < argc; i++) {
            char *version = argv[i];
            struct Library *lib;

            if (!strncmp(argv[i], "wait:", 5)) {
                Delay(atoi(argv[i] + 5));
                continue;
            }
            if (!strncmp(argv[i], "say:", 4)) {
                PutStr((STRPTR)argv[i] + 4);
                PutStr((STRPTR)"\n");
                Flush(Output());
                continue;
            }
            if (!strcmp(argv[i], "crash:"))
                crash();
            while (*version && *version != '=')
                version++;
            if (*version)
                *version++ = 0;
            lib = OpenLibrary((STRPTR)argv[i], atoi(version));
            if (lib)
                CloseLibrary(lib);
        }
        return atoi(arg);
    }
    if (!strcmp(deed, "device"))                /* open one, return the code given */
    {
        struct MsgPort *port = CreateMsgPort();
        struct IORequest *io = CreateIORequest(port, 256);
        LONG failed = OpenDevice((STRPTR)arg, 0, io, 0);

        if (!failed)
            CloseDevice(io);
        DeleteIORequest(io);
        DeleteMsgPort(port);
        return failed ? atoi(argv[3]) : 0;
    }
    if (!strcmp(deed, "id"))                    /* what serves as a process ID; stays until the input ends */
    {
        VPrintf((STRPTR)"%ld", &((LONG[]){(LONG)&n}));
        VPrintf((STRPTR)" %ld\n", &((LONG[]){(LONG)FindTask(NULL)}));
        Flush(Output());
        while (FGetC(Input()) != -1)
            ;
        return 0;
    }
    if (!strcmp(deed, "stack"))                 /* told, and is it really there? */
    {
        struct Process *me = (struct Process *)FindTask(NULL);
        ULONG told = ((struct CommandLineInterface *)BADDR(me->pr_CLI))->cli_DefaultStack * 4;
        LONG below = (LONG)((char *)&n - (char *)me->pr_Task.tc_SPLower);

        VPrintf((STRPTR)"%ld %s\n", &((LONG[]){(LONG)told, (LONG)(below > atoi(arg) - 4096 ? "yes" : "no")}));
        return 0;
    }
    if (!strcmp(deed, "full"))
        return full(arg);
    if (!strcmp(deed, "window-stays")) {        /* it is there after the program has ended */
        BPTR con = Open("CON:0/0/400/100/stays/WAIT", MODE_NEWFILE);

        if (!con)
            return 20;
        FPuts(con, "the last output\n");
        Close(con);
        say("ready\n");
        return 3;
    }
    if (!strcmp(deed, "window-closed")) {       /* the program closes the console's window itself */
        BPTR con = Open("CON:0/0/400/100/closed/WAIT", MODE_NEWFILE);
        struct InfoData *info = (struct InfoData *)AllocVec(sizeof(*info), MEMF_PUBLIC | MEMF_CLEAR);

        IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
        if (!con || !info || !IntuitionBase)
            return 20;
        DoPkt(((struct FileHandle *)BADDR(con))->fh_Type, ACTION_DISK_INFO, MKBADDR(info), 0, 0, 0, 0);
        CloseWindow((struct Window *)info->id_VolumeNode);
        CloseLibrary((struct Library *)IntuitionBase);
        FreeVec(info);
        Close(con);
        say("ready\n");
        return 3;
    }
    if (!strcmp(deed, "broken")) {              /* has a break come already? */
        LONG broken = (SetSignal(0, 0) & SIGBREAKF_CTRL_C) != 0;

        VPrintf((STRPTR)"broken: %ld\n", &broken);
        return broken;
    }
    if (!strcmp(deed, "wait"))                  /* a well-behaved program */
    {
        say("ready\n");
        Wait(SIGBREAKF_CTRL_C);
        say("break\n");
        return 5;
    }
    if (!strcmp(deed, "swallow"))               /* takes every break and goes on */
    {
        say("ready\n");
        for (;;)
        {
            Wait(SIGBREAKF_CTRL_C);
            say("break\n");
        }
    }
    if (!strcmp(deed, "deaf"))                  /* never looks at the signal */
    {
        say("ready\n");
        for (;;)
            Delay(5);
    }
    if (!strcmp(deed, "keys"))                  /* "ready", then "code qualifier" of the keys, up to
                                                 * the Esc key */
    {
        struct Window *w;
        struct IntuiMessage *msg;
        ULONG key[2] = {0, 0};

        IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
        w = OpenWindowTags(NULL, WA_Width, 300, WA_Height, 100, WA_Title, (ULONG)"keys", WA_Activate, TRUE,
                           WA_IDCMP, IDCMP_RAWKEY, TAG_DONE);
        if (!w)
            return 20;
        PutStr((STRPTR)"ready\n");
        while (key[0] != (0x45 | IECODE_UP_PREFIX))
        {
            WaitPort(w->UserPort);
            while ((msg = (struct IntuiMessage *)GetMsg(w->UserPort)))
            {
                key[0] = msg->Code;
                key[1] = msg->Qualifier & 0xff;     /* the qualifier keys */
                ReplyMsg((struct Message *)msg);
                VFPrintf(Output(), (STRPTR)"%02lx %02lx\n", key);
            }
        }
        CloseWindow(w);
        CloseLibrary((struct Library *)IntuitionBase);
        return 0;
    }
    if (!strcmp(deed, "moving"))                /* "ready"; after Ctrl-C another picture in each
                                                 * frame, and a number every tenth; then "last",
                                                 * all of it in pen 3, up to the next Ctrl-C */
    {
        struct Window *w;
        LONG n = 0;

        IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
        GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
        w = OpenWindowTags(NULL, WA_Width, 300, WA_Height, 100, WA_Title, (ULONG)"moving", WA_Activate, TRUE,
                           TAG_DONE);
        if (!w)
            return 20;
        PutStr((STRPTR)"ready\n");
        Wait(SIGBREAKF_CTRL_C);
        while (n < 100)
        {
            WaitTOF();
            SetAPen(w->RPort, 1 + (n & 1));
            RectFill(w->RPort, 20, 20, 279, 89);
            if (++n % 10 == 0)
                VFPrintf(Output(), (STRPTR)"%ld\n", &n);
        }
        SetAPen(w->RPort, 3);
        RectFill(w->RPort, 20, 20, 279, 89);
        PutStr((STRPTR)"last\n");
        Wait(SIGBREAKF_CTRL_C);
        CloseWindow(w);
        CloseLibrary((struct Library *)GfxBase);
        CloseLibrary((struct Library *)IntuitionBase);
        return 0;
    }
    if (!strcmp(deed, "screen"))                /* one of its own, up to Ctrl-C */
    {
        struct Screen *s;

        IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
        s = OpenScreenTags(NULL, SA_Depth, 2, SA_Title, (ULONG)"screen", TAG_DONE);
        if (!s)
            return 20;
        PutStr((STRPTR)"ready\n");
        Wait(SIGBREAKF_CTRL_C);
        CloseScreen(s);
        CloseLibrary((struct Library *)IntuitionBase);
        return 0;
    }
    if (!strcmp(deed, "moving2") || !strcmp(deed, "polling2"))
                                                /* "ready"; in each frame another picture in two
                                                 * windows, up to Ctrl-C; a line for each 50.
                                                 * "polling2" never waits: it asks for the time */
    {
        struct DateStamp now;
        LONG tick = -1;
        struct Window *w[2];
        ULONG chance = 1;
        LONG n = 0;
        WORD i;

        IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
        GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
        for (i = 0; i < 2; i++)
            if (!(w[i] = OpenWindowTags(NULL, WA_Width, 200, WA_Height, 60, WA_Top, i ? 20 : 130, TAG_DONE)))
                return 20;
        PutStr((STRPTR)"ready\n");
        while (!(SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C))
        {
            if (deed[0] == 'm')
                WaitTOF();
            else
            {
                do
                    DateStamp(&now);
                while (now.ds_Tick == tick);
                tick = now.ds_Tick;
            }
            chance = chance * 1103515245 + 12345;       /* no rhythm that every second picture hides */
            for (i = 0; i < 2; i++)
            {
                SetAPen(w[i]->RPort, 1 + (chance >> 16) % 3);
                RectFill(w[i]->RPort, 20, 20, 179, 49);
            }
            if (++n % 50 == 0)
                Printf((STRPTR)"%ld\n", n);
        }
        CloseWindow(w[1]);
        CloseWindow(w[0]);
        CloseLibrary((struct Library *)GfxBase);
        CloseLibrary((struct Library *)IntuitionBase);
        return 0;
    }
    if (!strcmp(deed, "ticks"))                 /* 30 IntuiTicks, or as many as come in some
                                                 * 10 s, and how far the clock went meanwhile */
    {
        struct Window *w;
        struct IntuiMessage *msg;
        ULONG from, to, micros;
        LONG a[2] = {0, 0};
        WORD i;

        IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
        w = OpenWindowTags(NULL, WA_Width, 300, WA_Height, 100, WA_Title, (ULONG)"ticks", WA_Activate, TRUE,
                           WA_IDCMP, IDCMP_INTUITICKS, TAG_DONE);
        if (!w)
            return 20;
        CurrentTime(&from, &micros);
        for (i = 0; i < 250 && a[0] < 30; i++)
        {
            Delay(1);
            while ((msg = (struct IntuiMessage *)GetMsg(w->UserPort)))
            {
                a[0]++;
                ReplyMsg((struct Message *)msg);
            }
        }
        CurrentTime(&to, &micros);
        a[1] = to - from;
        VFPrintf(Output(), (STRPTR)"%ld ticks, %ld s\n", a);
        CloseWindow(w);
        CloseLibrary((struct Library *)IntuitionBase);
        return 0;
    }
    if (!strcmp(deed, "busy"))                  /* ... and lets nobody else run */
    {
        say("ready\n");
        Disable();
        for (;;)
            ;
    }
    if (!strcmp(deed, "twice"))                 /* adds its input handler twice */
    {
        struct IOStdReq *io = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(*io));
        LONG i;

        if (!io || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0))
            return 20;
        s_server.is_Node.ln_Name = (char *)"clitool twice";
        s_server.is_Code = (VOID (*)())input_handler;
        for (i = 0; i < 3; i++)
        {
            io->io_Command = i < 2 ? IND_ADDHANDLER : IND_REMHANDLER;
            io->io_Data = &s_server;
            DoIO((struct IORequest *)io);
            Delay(10);
        }
        CloseDevice((struct IORequest *)io);
        say("alive\n");
        return 0;
    }
    say("clitool: which deed?\n");
    return 20;
}
