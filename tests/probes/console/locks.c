/*
 * Probe (Phase 281): a program writes to a console unit while it holds locks
 * of layers.library, with damage in the console's window outstanding, and a
 * key arrives for a pending read while another task holds the layer.  Every
 * case runs in a task of its own, so that one that never returns is seen.
 */
#include <dos/dos.h>
#include <dos/dostags.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <clib/dos_protos.h>
#include <clib/layers_protos.h>
#include "conmap.h"
#include <inline/dos.h>
#include <inline/layers.h>

#ifndef LOCKS_FIRST
#define LOCKS_FIRST 0
#endif

extern struct DosLibrary *DOSBase;
struct Library *LayersBase;

static struct Window *w2, *cover;
static struct IOStdReq *input, *rd;
static volatile int running;
static int which;
static BOOL answered;      /* the read, before the lock was given back */
static BPTR confile;

static void drain(void)
{
    struct IntuiMessage *m;

    while ((m = (struct IntuiMessage *)GetMsg(w2->UserPort)))
        ReplyMsg((struct Message *)m);
}

/* a request of its own for the calling task */
static void task_write(const char *s)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq r = *io;

    r.io_Message.mn_ReplyPort = port;
    r.io_Command = CMD_WRITE;
    r.io_Data = (APTR)s;
    r.io_Length = -1;
    DoIO((struct IORequest *)&r);
    DeleteMsgPort(port);
}

static void finish(void)
{
    Forbid();
    running--;
}

static void locker(void)
{
    struct Layer_Info *li = &w2->WScreen->LayerInfo;

    /* the lock is taken at once, before the console has seen the damage */
    CloseWindow(cover);
    switch (which) {
        case 0:
            Delay(3);
            task_write("EEEE");
            break;
        case 1:
            BeginRefresh(w2);
            Delay(3);
            task_write("EEEE");
            EndRefresh(w2, TRUE);
            break;
        case 2:
            LockLayer(0, w->WLayer);
            Delay(3);
            task_write("EEEE");
            UnlockLayer(w->WLayer);
            break;
        case 3:
            LockLayerInfo(li);
            Delay(3);
            task_write("EEEE");
            UnlockLayerInfo(li);
            break;
        case 4:
            BeginRefresh(w2);
            Delay(3);
            Write(confile, (APTR)"refreshing\n", 11);
            EndRefresh(w2, TRUE);
            break;
        case 5:
            LockLayer(0, w->WLayer);
            Delay(12);
            answered = CheckIO((struct IORequest *)rd) != NULL;
            UnlockLayer(w->WLayer);
            break;
        case 6:
            LockLayerInfo(li);
            Delay(12);
            answered = CheckIO((struct IORequest *)rd) != NULL;
            UnlockLayerInfo(li);
            break;
    }
    finish();
}

static void writer(void)
{
    task_write("HHHH");
    finish();
}

static void start(void (*fn)(void))
{
    Forbid();
    running++;
    Permit();
    CreateNewProcTags(NP_Entry, (ULONG)fn, NP_StackSize, 16384, TAG_END);
}

static int run(int n, const char *name)
{
    static struct InputEvent down, up;
    static char got[4];
    int i;

    which = n;
    P_SECTION(name);
    w = NULL;
    confile = 0;
    if (n == 4) {
        confile = Open((STRPTR)"CON:20/20/200/60/Shell", MODE_NEWFILE);
        Write(confile, (APTR)"HEHEHE\n", 7);
    } else {
        w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 60,
                           WA_Title, (ULONG)"C", WA_SimpleRefresh, TRUE, TAG_END);
        if (!w)
            return 0;
        /* a character mapped unit repairs its window.  With the own layer
         * locked that is a deadlock on 3.1 too, so not in these cases. */
        io->io_Data = (APTR)w;
        io->io_Length = sizeof(struct Window);
        if (OpenDevice((STRPTR)"console.device", n == 2 || n == 3 ? CONU_STANDARD : CONU_CHARMAP, (struct IORequest *)io, 0))
            return 0;
        cu = (struct ConUnit *)io->io_Unit;
        con("HEHEHEHE\nHEHEHE\n");
    }
    w2 = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 90, WA_Width, 200, WA_Height, 60,
                        WA_Title, (ULONG)"P", WA_SimpleRefresh, TRUE,
                        WA_IDCMP, IDCMP_REFRESHWINDOW, TAG_END);
    cover = OpenWindowTags(NULL, WA_Left, 10, WA_Top, 15, WA_Width, 260, WA_Height, 150, TAG_END);
    if (w)
        ActivateWindow(w);
    Delay(10);
    drain();
    if (n >= 5) {
        *rd = *io;
        rd->io_Message.mn_ReplyPort = CreateMsgPort();
        rd->io_Command = CMD_READ;
        rd->io_Data = got;
        rd->io_Length = 1;
        got[0] = '-';
        SendIO((struct IORequest *)rd);
    }
    start(locker);
    if (n >= 5) {
        Delay(3);
        start(writer);
        down.ie_Class = up.ie_Class = IECLASS_RAWKEY;
        down.ie_Code = 0x4c;       /* cursor up: CSI A */
        up.ie_Code = 0x4c | IECODE_UP_PREFIX;
        down.ie_NextEvent = &up;
        input->io_Command = IND_WRITEEVENT;
        input->io_Data = &down;
        input->io_Length = sizeof(down);
        SendIO((struct IORequest *)input);
    }

    for (i = 0; i < 100 && (running || (n >= 5 && !(CheckIO((struct IORequest *)rd) &&
                                                   CheckIO((struct IORequest *)input)))); i++)
        Delay(1);
    if (i == 100) {
        probe_s("never returned\n");    /* nothing can be closed any more */
        return 0;
    }
    probe_s("returned");
    if (n >= 5) {
        WaitIO((struct IORequest *)rd);
        WaitIO((struct IORequest *)input);
        DeleteMsgPort(rd->io_Message.mn_ReplyPort);
        ps_kv("read", rd->io_Actual);
        ps_kv("byte", got[0]);
        ps_kv("while locked", answered);
    }
    Delay(10);
    if (w && n != 2 && n != 3)
        con_map();
    probe_ch('\n');
    drain();
    if (confile) {
        Close(confile);
    } else {
        con_close();
        CloseWindow(w);
    }
    CloseWindow(w2);
    return 1;
}

int main(void)
{
    static const char *names[] = {
        "write, no lock", "write between BeginRefresh and EndRefresh of another window",
        "write with the console's layer locked", "write with LayerInfo locked",
        "Write() to CON: between BeginRefresh and EndRefresh of another window",
        "layer locked by another task, write and key", "LayerInfo locked by another task, write and key"
    };
    static const char order[] = { 0, 5, 6, 1, 2, 3, 4 };
    int i;

    if (!cm_init())
        return 20;
    LayersBase = OpenLibrary("layers.library", 37);
    input = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    rd = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (!LayersBase || OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)input, 0))
        return 20;
    for (i = 0; i < 7; i++) {
        /* LOCKS_FIRST: start with this case, to see each one fail by itself */
        if (!run(order[(i + LOCKS_FIRST) % 7], names[(int)order[(i + LOCKS_FIRST) % 7]]))
            return 20;
    }
    CloseDevice((struct IORequest *)input);
    CloseLibrary(LayersBase);
    cm_exit();
    return 0;
}
