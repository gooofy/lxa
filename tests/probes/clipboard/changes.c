/*
 * Probe (Phase 261): what a program learns of a clip that another one puts
 * into clipboard.device, as the host clipboard does on lxa: where the change
 * hooks run and what they may ask, and a clip or a post that comes when the
 * data of a post has been asked for.
 *
 * Left out (hangs AmigaOS 3.1): a hook that reads the clip.
 */
#include <utility/hooks.h>
#include <exec/execbase.h>
#include <string.h>
#include "clipasync.h"

static struct MsgPort *port, *sport;
static UBYTE buf[128];

static const char clipA[] = "FORM\0\0\0\x1c" "FTXTCHRS\0\0\0\x10" "Hello Clipboard!";
#define CLIPA_LEN 36
static const char clipB[] = "FORM\0\0\0\x14" "FTXTCHRS\0\0\0\x08" "Clip two";
#define CLIPB_LEN 28

static void begin(const char *name, ULONG unit)
{
    int i;

    for (i = 0; i < 5; i++) {
        close_job(i);
        if (!open_job(i, port, unit))
            probe_s("  (open failed)\n");
    }
    P_SECTION(name);
    base = cur_id(3, CBD_CURRENTWRITEID);
}

/* --- the hook asks the device itself ---------------------------------------- */

static struct Hook hook;
static volatile struct {
    LONG calls, task_is_writers, forbidden, disabled, clip, readid, writeid, busy;
} seen;

static LONG ask(UWORD cmd)
{
    struct IOClipReq r = *jobs[2].req;
    struct MsgPort *mp = CreateMsgPort();
    LONG result = -99;

    if (mp) {
        r.io_Message.mn_ReplyPort = mp;
        r.io_Message.mn_Node.ln_Type = NT_REPLYMSG;
        r.io_Command = cmd;
        r.io_Flags = 0;
        r.io_ClipID = 0;
        DoIO((struct IORequest *)&r);
        result = r.io_ClipID;
        DeleteMsgPort(mp);
    }
    return result;
}

static ULONG hook_func(register struct Hook *h __asm("a0"),
                       register APTR object __asm("a2"),
                       register struct ClipHookMsg *msg __asm("a1"))
{
    (void)h; (void)object;
    seen.calls++;
    seen.forbidden = SysBase->TDNestCnt;
    seen.disabled = SysBase->IDNestCnt;
    seen.clip = msg->chm_ClipID;
    seen.task_is_writers = strcmp(FindTask(NULL)->tc_Node.ln_Name, "clipprobe-io") == 0;
    seen.busy = jobs[0].busy;
    seen.readid = ask(CBD_CURRENTREADID);
    seen.writeid = ask(CBD_CURRENTWRITEID);
    return 0;
}

static void set_hook(LONG install)
{
    jobs[3].req->io_Data = (STRPTR)&hook;
    jobs[3].req->io_Length = install;
    run(3, CBD_CHANGEHOOK);
}

static void sec_hook(void)
{
    hook.h_Entry = (ULONG (*)())hook_func;

    begin("the hook of a clip", 70);
    set_hook(1);
    setup(0, 0, 0, (APTR)clipA, CLIPA_LEN);
    run(0, CMD_WRITE);
    P_LONG("calls after the write", seen.calls);
    run(0, CMD_UPDATE);
    P_LONG("calls after the update", seen.calls);
    P_BOOL("runs as the task that updates", seen.task_is_writers);
    P_BOOL("before the update returns", seen.busy);
    P_LONG("TDNestCnt", seen.forbidden);
    P_LONG("IDNestCnt", seen.disabled);
    P_ID("chm_ClipID", seen.clip);
    P_ID("CBD_CURRENTREADID in the hook", seen.readid);
    P_ID("CBD_CURRENTWRITEID in the hook", seen.writeid);
    set_hook(0);
}

/* --- a post ------------------------------------------------------------------ */

static void sec_post(void)
{
    struct SatisfyMsg *sm;
    LONG id;

    begin("another clip after the SatisfyMsg of a post", 72);
    setup(0, 0, 0, (APTR)sport, 0);
    run(0, CBD_POST);
    id = jobs[0].req->io_ClipID;
    setup(1, 0, 0, buf, 100);
    start(1, CMD_READ);
    P_BOOL("read done", wait_done(1, 15));
    sm = (struct SatisfyMsg *)GetMsg(sport);
    P_BOOL("SatisfyMsg", sm != NULL);
    if (jobs[1].busy) {
        AbortIO((struct IORequest *)jobs[1].req);
        P_BOOL("read done after AbortIO", wait_done(1, 15));
    }
    setup(4, 0, 0, (APTR)clipA, CLIPA_LEN);
    run(4, CMD_WRITE);
    run(4, CMD_UPDATE);
    show("another program's clip", 4);
    ids("  ids", 3);
    setup(0, id, 0, (APTR)clipB, CLIPB_LEN);
    run(0, CMD_WRITE);
    show("the poster's data", 0);
    if (jobs[0].req->io_Error == 0) {
        run(0, CMD_UPDATE);
        show("  update", 0);
    }
    ids("  ids", 3);
    setup(1, 0, 0, buf, 100);
    run(1, CMD_READ);
    show("read", 1);
    P_BYTES("  data", buf, 36);
    run(1, CMD_READ);
    show("  read on", 1);
    P_BOOL("another SatisfyMsg", GetMsg(sport) != NULL);
}

static void sec_two_posts(void)
{
    struct SatisfyMsg *sm;
    LONG id;

    begin("another post after the SatisfyMsg of a post", 73);
    setup(0, 0, 0, (APTR)sport, 0);
    run(0, CBD_POST);
    id = jobs[0].req->io_ClipID;
    setup(1, 0, 0, buf, 100);
    start(1, CMD_READ);
    P_BOOL("read done", wait_done(1, 15));
    P_BOOL("SatisfyMsg", GetMsg(sport) != NULL);
    if (jobs[1].busy) {
        AbortIO((struct IORequest *)jobs[1].req);
        P_BOOL("read done after AbortIO", wait_done(1, 15));
    }
    setup(2, 0, 0, (APTR)sport, 0);
    start(2, CBD_POST);
    P_BOOL("second post done", wait_done(2, 15));
    show("  post", 2);
    ids("  ids", 3);
    setup(0, id, 0, (APTR)clipA, CLIPA_LEN);
    run(0, CMD_WRITE);
    show("data of the first", 0);
    if (jobs[0].req->io_Error == 0) {
        run(0, CMD_UPDATE);
        show("  update", 0);
    }
    P_BOOL("second post done", wait_done(2, 15));
    show("  post", 2);
    ids("  ids", 3);
    setup(1, 0, 0, buf, 100);
    start(1, CMD_READ);
    P_BOOL("read done", wait_done(1, 15));
    show("  read", 1);
    sm = (struct SatisfyMsg *)GetMsg(sport);
    P_ID("SatisfyMsg for", sm ? sm->sm_ClipID : 0);
    if (jobs[1].busy) {
        setup(0, base + 2, 0, (APTR)clipB, CLIPB_LEN);
        run(0, CMD_WRITE);
        run(0, CMD_UPDATE);
        show("data of the second", 0);
        P_BOOL("read done", wait_done(1, 15));
        show("  read", 1);
    }
    if (!jobs[1].busy) {
        P_BYTES("  data", buf, 36);
        run(1, CMD_READ);
        show("  read on", 1);
    }
}

int main(void)
{
    int i;

    port = CreateMsgPort();
    sport = CreateMsgPort();
    if (!port || !sport)
        return 20;
    sec_post();
    sec_two_posts();
    sec_hook();
    for (i = 0; i < NJOBS; i++)
        close_job(i);
    DeleteMsgPort(sport);
    DeleteMsgPort(port);
    P_SECTION("done");
    return 0;
}
