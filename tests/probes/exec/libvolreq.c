/*
 * Probe (Phase 281): OpenLibrary() of a name on a volume that is not there.
 * As for Lock() (probe dos/volreq) AmigaOS 3.1 asks for the volume, unless
 * the opener's pr_WindowPtr is -1; for a plain task it asks too.  The
 * requester belongs to ramlib, the process that loads libraries.  The probe
 * answers with Cancel; it is asked once, and the opener's IoErr() stays.
 * OpenDevice() does the same (Task S19).
 */
#include <exec/types.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/intuitionbase.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include "probe.h"
#include "subtask.h"

struct IntuitionBase *IntuitionBase;

static volatile LONG done;
static LONG opened, err;
static BOOL g_device;

static void opener(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    BOOL isProcess = me->pr_Task.tc_Node.ln_Type == NT_PROCESS;

    if (isProcess)
        SetIoErr(1234);
    if (g_device) {
        static struct IOStdReq io;

        opened = OpenDevice((STRPTR)"lxanovol:lxaprobe.device", 0, (struct IORequest *)&io, 0) == 0;
        err = isProcess ? IoErr() : 0;
        if (opened)
            CloseDevice((struct IORequest *)&io);
    } else {
        struct Library *l = OpenLibrary((STRPTR)"lxanovol:lxaprobe.library", 0);

        err = isProcess ? IoErr() : 0;
        opened = l != NULL;
        if (l)
            CloseLibrary(l);
    }
    Forbid();                       /* until the task is gone */
    done = 1;
}

static struct Window *find_req(struct Window *before[], int nbefore)
{
    struct Screen *s = LockPubScreen((STRPTR)"Workbench");
    struct Window *w, *found = NULL;
    int i;

    if (!s)
        return NULL;
    Forbid();
    for (w = s->FirstWindow; w && !found; w = w->NextWindow) {
        for (i = 0; i < nbefore; i++)
            if (before[i] == w)
                break;
        if (i == nbefore)
            found = w;
    }
    Permit();
    UnlockPubScreen(NULL, s);
    return found;
}

/* a GADGETUP message for the gadget with ID 0 */
static void cancel(struct Window *w)
{
    static struct IntuiMessage im;
    struct Gadget *g;

    for (g = w->FirstGadget; g; g = g->NextGadget)
        if (!(g->GadgetType & GTYP_SYSGADGET) && (g->Activation & GACT_RELVERIFY) && g->GadgetID == 0)
            break;
    if (!g || !w->UserPort)
        return;
    im.ExecMessage.mn_ReplyPort = CreateMsgPort();
    im.ExecMessage.mn_Length = sizeof(im);
    im.Class = IDCMP_GADGETUP;
    im.IAddress = g;
    im.IDCMPWindow = w;
    PutMsg(w->UserPort, &im.ExecMessage);
}

static void run(const char *title, struct Window *before[], int n)
{
    struct Window *w;
    int i, asked = 0;

    P_SECTION(title);
    for (;;) {
        w = NULL;
        for (i = 0; i < 100 && !done && !(w = find_req(before, n)); i++)
            Delay(2);
        if (!w || asked == 3)
            break;
        Delay(25);                  /* the requester is complete */
        asked++;
        P_STR("requester", w->Title ? (const char *)w->Title : "(none)");
        P_STR("its task", ((struct Task *)w->UserPort->mp_SigTask)->tc_Node.ln_Name);
        cancel(w);
        for (i = 0; i < 100 && !done && find_req(before, n) == w; i++)
            Delay(2);
    }
    P_LONG("requesters", asked);
    P_BOOL("the opener is back", done);
    if (done) {
        P_BOOL("opened", opened);
        P_LONG("IoErr", err);
    }
}

int main(void)
{
    struct Window *before[32], *w;
    struct Screen *s;
    struct Task *t;
    int n = 0, i;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 36);
    if (!IntuitionBase)
        return 20;
    s = LockPubScreen((STRPTR)"Workbench");
    if (s) {
        Forbid();
        for (w = s->FirstWindow; w && n < 32; w = w->NextWindow)
            before[n++] = w;
        Permit();
        UnlockPubScreen(NULL, s);
    }
    for (i = 0; i < 4; i++) {
        done = 0;
        if (i == 2) {
            P_SECTION("devices");
            g_device = TRUE;
        }
        CreateNewProcTags(NP_Entry, (ULONG)opener, NP_Name, (ULONG)"opener", NP_WindowPtr, i & 1 ? -1 : 0, TAG_DONE);
        run(i & 1 ? "pr_WindowPtr -1" : "pr_WindowPtr 0", before, n);
    }
    for (i = 0; i < 2; i++) {
        g_device = i;
        done = 0;
        t = start_task("opener", opener, 0);
        run(i ? "a task, a device" : "a task", before, n);
        if (done)
            free_task(t);
    }
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
