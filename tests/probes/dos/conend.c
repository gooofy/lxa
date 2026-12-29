/*
 * Probe (Task S12d): the end of the input of a CON: window.  Its close gadget
 * and Ctrl-\ end a Read(): what does a program get that waits, that reads
 * later, that typed a part of a line before, and in raw mode?  What becomes of
 * an end that nobody has read when the window goes to raw mode, or when its
 * console gets a CMD_CLEAR?
 */
#include <intuition/intuition.h>
#include "conkeys.h"
#include <clib/intuition_protos.h>
#include <inline/intuition.h>

struct Library *IntuitionBase;
static BPTR con;
static struct Window *win;
static struct { LONG result, err; UBYTE buf[64]; volatile LONG done; } r;

#define KEY_BACKSLASH 0x0d

static void event(UBYTE class, UBYTE sub, UWORD code, UWORD qual, APTR addr)
{
    struct MsgPort *port = CreatePort(NULL, 0);
    struct IOStdReq *io = port ? (struct IOStdReq *)CreateExtIO(port, sizeof(*io)) : NULL;
    struct InputEvent ev;

    if (io && !OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0)) {
        ev.ie_NextEvent = NULL;
        ev.ie_Class = class;
        ev.ie_SubClass = sub;
        ev.ie_Code = code;
        ev.ie_Qualifier = qual;
        ev.ie_EventAddress = addr;
        io->io_Command = IND_WRITEEVENT;
        io->io_Data = &ev;
        io->io_Length = sizeof(ev);
        DoIO((struct IORequest *)io);
        CloseDevice((struct IORequest *)io);
    }
    if (io)
        DeleteExtIO((struct IORequest *)io);
    if (port)
        DeletePort(port);
}

static void click_close(void)
{
    struct IEPointerPixel pp;

    pp.iepp_Screen = win->WScreen;
    pp.iepp_Position.X = win->LeftEdge + 8;
    pp.iepp_Position.Y = win->TopEdge + 5;
    event(IECLASS_NEWPOINTERPOS, IESUBCLASS_PIXEL, IECODE_NOBUTTON, 0, &pp);
    Delay(3);
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON, NULL);
    Delay(3);
    event(IECLASS_RAWMOUSE, 0, IECODE_LBUTTON | IECODE_UP_PREFIX, IEQUALIFIER_RELATIVEMOUSE, NULL);
    Delay(10);
}

static void ctrl_backslash(void)
{
    event(IECLASS_RAWKEY, 0, KEY_BACKSLASH, IEQUALIFIER_CONTROL, NULL);
    event(IECLASS_RAWKEY, 0, KEY_BACKSLASH | IECODE_UP_PREFIX, IEQUALIFIER_CONTROL, NULL);
    Delay(5);
}

static void reader(void)
{
    r.result = Read(con, r.buf, sizeof(r.buf));
    r.err = IoErr();
    Forbid();
    r.done = 1;
}

static void start(void)
{
    r.done = 0;
    CreateNewProcTags(NP_Entry, (ULONG)reader, NP_Name, (ULONG)"reader", NP_StackSize, 8192, TAG_END);
    Delay(5);
}

/* is the read answered?  If not, Return ends it */
static void show(const char *what)
{
    probe_s("  ");
    probe_s(what);
    probe_ch(':');
    if (!r.done) {
        probe_s(" waits; with Return");
        type_key(KEY_RETURN, 1, 0, 0);
        while (!r.done)
            Delay(1);
    }
    probe_ch(' ');
    probe_dec(r.result);
    probe_s(r.err ? " error" : "");
    probe_ch(',');
    show_bytes(r.buf, r.result);
}

static void now(const char *what)
{
    start();
    show(what);
}

static void ready(const char *what)
{
    probe_s("  ");
    probe_s(what);
    probe_s(WaitForChar(con, 20000) ? ": something to read\n" : ": nothing to read\n");
}

/* CMD_CLEAR for the console.device unit of the window */
static void clear(struct IOStdReq *unit)
{
    struct MsgPort *port = CreatePort(NULL, 0);
    struct IOStdReq io = *unit;

    io.io_Message.mn_ReplyPort = port;
    io.io_Command = CMD_CLEAR;
    io.io_Flags = 0;
    DoIO((struct IORequest *)&io);
    P_LONG("  CMD_CLEAR", io.io_Error);
    DeletePort(port);
}

/* an end is pending: with nothing typed, or behind a line, or behind half a one */
static void pending(void (*end)(void), struct IOStdReq *unit)
{
    static const char *const typed[] = {"nothing", "a, Return", "a"};
    int i, how;

    for (how = 0; how < 3; how++)
        for (i = 0; i < 3; i++) {
            probe_s(how == 0 ? "  CMD_CLEAR after " : how == 1 ? "  raw mode after " : "  raw and cooked mode after ");
            probe_s(typed[i]);
            probe_s(" and the end\n");
            if (i)
                type_key(KEY_A, 1, 0, 0);
            if (i == 1)
                type_key(KEY_RETURN, 1, 0, 0);
            end();
            if (how == 0) {
                ready("before");
                clear(unit);
            }
            else {
                SetMode(con, 1);
                if (how == 1) {
                    while (WaitForChar(con, 20000)) {
                        r.result = Read(con, r.buf, sizeof(r.buf));
                        probe_s("  raw read ");
                        probe_dec(r.result);
                        probe_ch(',');
                        show_bytes(r.buf, r.result);
                        if (r.result <= 0)
                            break;
                    }
                    ready("raw, then");
                }
                SetMode(con, 0);
            }
            ready("cooked");
            now("first read");
            while (WaitForChar(con, 20000))
                now("another");
        }
}

static void all(const char *title, void (*end)(void))
{
    P_SECTION(title);
    start();
    end();
    show("a read that waits");
    now("the next read");

    end();
    ready("before a read");
    now("a read afterwards");
    ready("then");

    start();
    type_key(KEY_A, 2, 0, 0);
    end();
    show("aa and then the end, a read waits");
    now("the next read");

    type_key(KEY_A, 1, 0, 0);
    end();
    type_key(KEY_B, 1, 0, 0);
    type_key(KEY_RETURN, 1, 0, 0);
    now("a, end, b, Return: first read");
    if (WaitForChar(con, 20000))
        now("second");
    if (WaitForChar(con, 20000))
        now("third");

    type_key(KEY_A, 1, 0, 0);
    type_key(KEY_RETURN, 1, 0, 0);
    end();
    end();
    now("a, Return, end, end: first read");
    if (WaitForChar(con, 20000))
        now("second");
    if (WaitForChar(con, 20000))
        now("third");
    if (WaitForChar(con, 20000))
        now("fourth");

    probe_s("  raw mode, before a read:");
    SetMode(con, 1);
    end();
    if (WaitForChar(con, 20000)) {
        LONG n = Read(con, r.buf, sizeof(r.buf)), i, fields = 0;

        for (i = 0; i < n && fields < 6; i++)   /* then the time */
            fields += r.buf[i] == ';';
        show_bytes(r.buf, i);
    } else
        probe_s(" nothing to read\n");
    SetMode(con, 0);
    ready("in cooked mode again");
}

int main(void)
{
    struct InfoData *id = AllocVec(sizeof(*id), MEMF_PUBLIC | MEMF_CLEAR);
    struct IOStdReq *unit;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    con = Open((STRPTR)"CON:20/20/500/120/conend/CLOSE", MODE_NEWFILE);
    if (!IntuitionBase || !id || !con)
        return 20;
    DoPkt(((struct FileHandle *)BADDR(con))->fh_Type, ACTION_DISK_INFO, MKBADDR(id), 0, 0, 0, 0);
    win = (struct Window *)id->id_VolumeNode;
    unit = (struct IOStdReq *)id->id_InUse;
    all("close gadget", click_close);
    all("Ctrl-\\", ctrl_backslash);
    P_SECTION("an end that nobody has read, close gadget");
    pending(click_close, unit);
    P_SECTION("half a line, then raw mode");
    type_key(KEY_A, 1, 0, 0);
    SetMode(con, 1);
    ready("raw");
    type_key(KEY_B, 1, 0, 0);
    Delay(5);
    r.result = Read(con, r.buf, sizeof(r.buf));
    probe_s("  then b:");
    show_bytes(r.buf, r.result);
    SetMode(con, 0);
    P_SECTION("an end that nobody has read, Ctrl-\\");
    pending(ctrl_backslash, unit);
    Close(con);
    FreeVec(id);

    P_SECTION("the message of a window of one's own");
    win = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 60, WA_CloseGadget, TRUE,
                         WA_IDCMP, IDCMP_CLOSEWINDOW, TAG_END);
    if (win) {
        struct IntuiMessage *m;

        Delay(10);
        click_close();
        while ((m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
            P_HEX("  Class", m->Class);
            P_HEX("  Code", m->Code);
            P_HEX("  Qualifier", m->Qualifier);
            ReplyMsg((struct Message *)m);
        }
        CloseWindow(win);
    }
    CloseLibrary(IntuitionBase);
    return 0;
}
