/*
 * lxa clipboard.device implementation
 *
 * Provides clipboard (copy/paste) services for AmigaOS applications.
 * Clips are kept in memory, one clipboard per unit; any unit number can
 * be opened (as on AmigaOS 3.1, where unit N is stored in CLIPS:N).
 *
 * The clip ID and hold-off rules follow AmigaOS 3.1 as observed on the
 * reference machine (tests/probes/clipboard/clipboard.c, Phase 222f):
 *
 *  - Every unit has a read ID (the last ID handed out) and a write ID
 *    (the ID of the last clip written or posted), both 1 for a new unit.
 *    CMD_WRITE or CBD_POST with io_ClipID 0, and CMD_UPDATE without a
 *    write, take the next ID (read ID + 1) at once, even when they then
 *    have to wait.
 *  - A request whose io_ClipID is below the write ID is obsolete
 *    (CBERR_OBSOLETEID).
 *  - A read that starts with io_ClipID 0 counts as an unfinished read;
 *    any read that reaches the end of the clip (io_ClipID becomes -1)
 *    ends one.  While the count is not zero, the first CMD_WRITE of a new
 *    clip, a CMD_UPDATE without a write and CBD_POST are held off.
 *  - While a clip is being written (first CMD_WRITE until CMD_UPDATE),
 *    reads that are not obsolete and posts are held off.  A read of a
 *    pending post sends the SatisfyMsg and waits for the clip, which counts
 *    as being written from then on: a write of whatever clip ID belongs to it
 *    (probe clipboard/changes).
 *  - A clip is 8 + the big-endian long at offset 4 bytes long (the IFF
 *    chunk size, no padding); bytes beyond the stored data read as zeros.
 *
 * On AmigaOS 3.1 a held request blocks inside BeginIO(); here it is
 * queued (not replied) until it can be served, and AbortIO() ends it.
 *
 * Unit 0 shares its clip with the host's clipboard (Phase 261, the host's
 * side is src/lxa/lxa_clip.c), which behaves like one more program:
 *
 *  - An Amiga program's clip goes to the host with its CMD_UPDATE.
 *  - A new clip of the host is written, and the change hooks called, when a
 *    program asks for the current clip: CMD_READ with io_ClipID 0,
 *    CBD_CURRENTREADID, CBD_CURRENTWRITEID.  While there are change hooks a
 *    process of the device asks.  Unfinished reads, a write in progress and
 *    held requests hold it off.
 *  - The host cannot ask for the data of a post when it needs it, so the
 *    SatisfyMsg is sent at once.  Other than after a read, nobody waits, and
 *    a later clip or post still takes the place of the post.
 */

#include <exec/execbase.h>
#include <exec/resident.h>
#include <exec/initializers.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <exec/errors.h>
#include <exec/lists.h>
#include <utility/hooks.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/utility_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/utility.h>

#include <devices/clipboard.h>

#include "util.h"

/* Clipboard device commands are defined in devices/clipboard.h */

#define VERSION    37
#define REVISION   1
#define EXDEVNAME  "clipboard"
#define EXDEVVER   " 37.1 (2025/02/02)"

char __aligned _g_clipboard_ExDevName [] = EXDEVNAME ".device";
char __aligned _g_clipboard_ExDevID   [] = EXDEVNAME EXDEVVER;
char __aligned _g_clipboard_Copyright [] = "(C)opyright 2025 by G. Bartsch. Licensed under the MIT License.";

char __aligned _g_clipboard_VERSTRING [] = "\0$VER: " EXDEVNAME EXDEVVER;

struct ExecBase *SysBase = NULL;
struct UtilityBase *UtilityBase = NULL;
struct DosLibrary *DOSBase = NULL;

/* Maximum stored clip size */
#define MAX_CLIP_SIZE (1024UL * 1024UL)

/* private io_Flags bit: the read started with io_ClipID 0 (counts as a reader) */
#define CLIPF_COUNTED 0x40

/* Clipboard unit structure - one clipboard per unit */
struct ClipboardUnit {
    struct ClipboardUnitPartial cu_Partial;   /* cu_Node links the unit list */
    UBYTE  *cu_Data;                /* committed clip */
    ULONG   cu_DataSize;
    ULONG   cu_DataAllocated;
    UBYTE  *cu_WriteData;           /* clip being written */
    ULONG   cu_WriteSize;
    ULONG   cu_WriteAllocated;
    LONG    cu_ReadID;              /* last ID handed out */
    LONG    cu_WriteID;             /* ID of the last write / post */
    LONG    cu_Readers;             /* unfinished reads (may go negative, as on 3.1) */
    BOOL    cu_Writing;             /* a write is in progress */
    struct List cu_ChangeHooks;
    BOOL    cu_PostActive;
    LONG    cu_PostID;
    struct MsgPort *cu_SatisfyPort;
    struct SatisfyMsg *cu_SatisfyMsg;   /* of the port cu_SatisfyMsgPort */
    struct MsgPort *cu_SatisfyMsgPort;
    BOOL    cu_SatisfySent;
    BOOL    cu_Awaited;             /* cu_Writing, but only a reader waits for the post's data */
    struct List cu_Held;            /* requests waiting (not yet replied) */
};

struct ClipboardHookNode {
    struct Node chn_Node;
    struct Hook *chn_Hook;
};

/* Clipboard device base */
struct ClipboardBase {
    struct Device  cb_Device;
    BPTR           cb_SegList;
    struct List    cb_Units;
    struct Task   *cb_Watcher;      /* clipboard_watch_host() */
};

/* result of serving a request */
#define CLIP_DONE 0
#define CLIP_HOLD 1

static void clipboard_free_hooks(struct ClipboardUnit *clip_unit)
{
    struct ClipboardHookNode *node;
    struct ClipboardHookNode *next;

    node = (struct ClipboardHookNode *)clip_unit->cu_ChangeHooks.lh_Head;
    while (node && node->chn_Node.ln_Succ)
    {
        next = (struct ClipboardHookNode *)node->chn_Node.ln_Succ;
        Remove(&node->chn_Node);
        FreeMem(node, sizeof(*node));
        node = next;
    }
}

static void clipboard_free_unit(struct ClipboardUnit *clip_unit)
{
    if (clip_unit->cu_Data)
        FreeMem(clip_unit->cu_Data, clip_unit->cu_DataAllocated);
    if (clip_unit->cu_WriteData)
        FreeMem(clip_unit->cu_WriteData, clip_unit->cu_WriteAllocated);
    clipboard_free_hooks(clip_unit);
    FreeMem(clip_unit, sizeof(*clip_unit));
}

static struct ClipboardUnit *clipboard_get_unit(struct ClipboardBase *clipbase, ULONG unit)
{
    struct ClipboardUnit *clip_unit;

    for (clip_unit = (struct ClipboardUnit *)clipbase->cb_Units.lh_Head;
         clip_unit->cu_Partial.cu_Node.ln_Succ;
         clip_unit = (struct ClipboardUnit *)clip_unit->cu_Partial.cu_Node.ln_Succ)
    {
        if (clip_unit->cu_Partial.cu_UnitNum == unit)
            return clip_unit;
    }

    clip_unit = (struct ClipboardUnit *)AllocMem(sizeof(*clip_unit), MEMF_CLEAR | MEMF_PUBLIC);
    if (!clip_unit)
        return NULL;

    clip_unit->cu_Partial.cu_Node.ln_Type = NT_UNKNOWN;
    clip_unit->cu_Partial.cu_UnitNum = unit;
    /* a new unit reports clip ID 1 for reading and writing; the first
     * write gets ID 2 (AmigaOS 3.1) */
    clip_unit->cu_ReadID = 1;
    clip_unit->cu_WriteID = 1;
    NEWLIST(&clip_unit->cu_ChangeHooks);
    NEWLIST(&clip_unit->cu_Held);
    AddTail(&clipbase->cb_Units, &clip_unit->cu_Partial.cu_Node);

    return clip_unit;
}

static LONG clipboard_reserve_buffer(UBYTE **buffer,
                                     ULONG *allocated,
                                     ULONG required)
{
    UBYTE *newbuf;
    ULONG newsize;

    if (required <= *allocated)
        return 0;

    newsize = (required + 4095UL) & ~4095UL;
    newbuf = (UBYTE *)AllocMem(newsize, MEMF_PUBLIC | MEMF_CLEAR);
    if (!newbuf)
        return IOERR_NOCMD;

    if (*buffer && *allocated)
    {
        CopyMem(*buffer, newbuf, *allocated);
        FreeMem(*buffer, *allocated);
    }

    *buffer = newbuf;
    *allocated = newsize;
    return 0;
}

static struct ClipboardHookNode *clipboard_find_hook(struct ClipboardUnit *clip_unit,
                                                     struct Hook *hook)
{
    struct ClipboardHookNode *node;

    node = (struct ClipboardHookNode *)clip_unit->cu_ChangeHooks.lh_Head;
    while (node && node->chn_Node.ln_Succ)
    {
        if (node->chn_Hook == hook)
            return node;
        node = (struct ClipboardHookNode *)node->chn_Node.ln_Succ;
    }

    return NULL;
}

static void clipboard_notify_changehooks(struct ClipboardUnit *clip_unit,
                                         LONG change_cmd,
                                         LONG clip_id)
{
    struct ClipboardHookNode *node;
    struct ClipboardHookNode *next;
    struct ClipHookMsg msg;

    msg.chm_Type = 0;
    msg.chm_ChangeCmd = change_cmd;
    msg.chm_ClipID = clip_id;

    node = (struct ClipboardHookNode *)clip_unit->cu_ChangeHooks.lh_Head;
    while (node && node->chn_Node.ln_Succ)
    {
        next = (struct ClipboardHookNode *)node->chn_Node.ln_Succ;
        if (node->chn_Hook)
            CallHookPkt(node->chn_Hook, &clip_unit->cu_Partial, &msg);
        node = next;
    }
}

/* ask the poster for its data; FALSE: there is no memory for that */
static BOOL clipboard_send_satisfy(struct ClipboardUnit *clip_unit)
{
    struct MsgPort *port = clip_unit->cu_SatisfyPort;
    struct SatisfyMsg *msg = clip_unit->cu_SatisfyMsg;
    struct Node *n;

    if (clip_unit->cu_SatisfySent || !port)
        return TRUE;

    /* The message is not replied, and the poster may not have looked at the
     * last one yet: that one is brought up to date.  Another port gets a
     * message of its own; the one before stays with its receiver. */
    if (!msg || clip_unit->cu_SatisfyMsgPort != port)
    {
        msg = (struct SatisfyMsg *)AllocMem(sizeof(*msg), MEMF_PUBLIC | MEMF_CLEAR);
        if (!msg)
            return FALSE;
        clip_unit->cu_SatisfyMsg = msg;
        clip_unit->cu_SatisfyMsgPort = port;
    }
    Disable();
    n = port->mp_MsgList.lh_Head;
    while (n->ln_Succ && n != &msg->sm_Msg.mn_Node)
        n = n->ln_Succ;
    if (n->ln_Succ)
        Remove(n);
    Enable();

    /* 3.1 sends the message with mn_Length 0 and no reply port */
    msg->sm_Unit = (UWORD)clip_unit->cu_Partial.cu_UnitNum;
    msg->sm_ClipID = clip_unit->cu_PostID;
    PutMsg(port, &msg->sm_Msg);
    clip_unit->cu_SatisfySent = TRUE;
    /* 3.1 calls the change hooks (CBD_POST) when it asks for the data */
    clipboard_notify_changehooks(clip_unit, CBD_POST, clip_unit->cu_PostID);
    return TRUE;
}

static void clipboard_reply_request(struct IORequest *ioreq)
{
    ioreq->io_Flags &= ~CLIPF_COUNTED;
    if (!(ioreq->io_Flags & IOF_QUICK))
        ReplyMsg(&ioreq->io_Message);
}

/* The readable size of the committed clip: 8 + the long at offset 4. */
static ULONG clipboard_clip_size(struct ClipboardUnit *clip_unit)
{
    UBYTE h[8];
    ULONG len;
    ULONG i;

    if (clip_unit->cu_DataSize == 0)
        return 0;

    for (i = 0; i < 8; i++)
        h[i] = i < clip_unit->cu_DataSize ? clip_unit->cu_Data[i] : 0;

    len = ((ULONG)h[4] << 24) | ((ULONG)h[5] << 16) | ((ULONG)h[6] << 8) | (ULONG)h[7];
    if (len > 0x7ffffff0UL)
        len = 0x7ffffff0UL;
    return len + 8;
}

/* start a new clip (the first write) - or tell that it must wait */
static LONG clipboard_begin_write(struct ClipboardUnit *clip_unit, struct IOClipReq *clipreq)
{
    if (clipreq->io_ClipID < clip_unit->cu_WriteID)
    {
        clipreq->io_Actual = 0;
        clipreq->io_Error = CBERR_OBSOLETEID;
        return CLIP_DONE;
    }

    if (clip_unit->cu_Readers != 0)
        return CLIP_HOLD;

    clip_unit->cu_Writing = TRUE;
    clip_unit->cu_WriteID = clipreq->io_ClipID;
    clip_unit->cu_WriteSize = 0;
    return -1;      /* go ahead */
}

static void clipboard_commit(struct ClipboardUnit *clip_unit)
{
    UBYTE *old = clip_unit->cu_Data;
    ULONG old_alloc = clip_unit->cu_DataAllocated;

    clip_unit->cu_Data = clip_unit->cu_WriteData;
    clip_unit->cu_DataSize = clip_unit->cu_WriteSize;
    clip_unit->cu_DataAllocated = clip_unit->cu_WriteAllocated;
    clip_unit->cu_WriteData = old;
    clip_unit->cu_WriteAllocated = old_alloc;
    clip_unit->cu_WriteSize = 0;
    clip_unit->cu_Writing = FALSE;
    clip_unit->cu_Awaited = FALSE;

    /* the post is satisfied (or superseded) */
    if (clip_unit->cu_PostActive && clip_unit->cu_WriteID >= clip_unit->cu_PostID)
    {
        clip_unit->cu_PostActive = FALSE;
        clip_unit->cu_SatisfyPort = NULL;
        clip_unit->cu_SatisfySent = FALSE;
    }

    clipboard_notify_changehooks(clip_unit, CMD_UPDATE, clip_unit->cu_WriteID);
}

static LONG clipboard_read(struct ClipboardUnit *clip_unit, struct IOClipReq *clipreq)
{
    ULONG offset;
    ULONG size;
    ULONG toread;

    if (clipreq->io_ClipID < clip_unit->cu_WriteID)
    {
        clipreq->io_Actual = 0;
        clipreq->io_Error = CBERR_OBSOLETEID;
        return CLIP_DONE;
    }

    if (clip_unit->cu_Writing)
        return CLIP_HOLD;

    if (clip_unit->cu_PostActive && clipreq->io_ClipID >= clip_unit->cu_PostID)
    {
        if (!clipboard_send_satisfy(clip_unit))
        {
            clipreq->io_Actual = 0;
            clipreq->io_Error = IOERR_NOCMD;
            return CLIP_DONE;
        }
        clip_unit->cu_Writing = TRUE;
        clip_unit->cu_Awaited = TRUE;
        clip_unit->cu_WriteSize = 0;
        return CLIP_HOLD;
    }

    if (clipreq->io_Flags & CLIPF_COUNTED)
    {
        clipreq->io_Flags &= ~CLIPF_COUNTED;
        clip_unit->cu_Readers++;
    }

    size = clipboard_clip_size(clip_unit);
    offset = clipreq->io_Offset;
    if (offset >= size)
    {
        /* past the end: this read is finished */
        clipreq->io_Actual = 0;
        clipreq->io_ClipID = -1;
        clip_unit->cu_Readers--;
        return CLIP_DONE;
    }

    toread = size - offset;
    if (clipreq->io_Length < toread)
        toread = clipreq->io_Length;

    if (toread > 0 && clipreq->io_Data)
    {
        ULONG stored = 0;

        if (offset < clip_unit->cu_DataSize)
        {
            stored = clip_unit->cu_DataSize - offset;
            if (stored > toread)
                stored = toread;
            CopyMem(clip_unit->cu_Data + offset, clipreq->io_Data, stored);
        }
        if (stored < toread)
            memset((UBYTE *)clipreq->io_Data + stored, 0, toread - stored);
    }

    clipreq->io_Actual = toread;
    clipreq->io_Offset = offset + toread;
    return CLIP_DONE;
}

static LONG clipboard_write(struct ClipboardUnit *clip_unit, struct IOClipReq *clipreq)
{
    ULONG offset = clipreq->io_Offset;
    ULONG length = clipreq->io_Length;
    ULONG required;
    LONG error;

    if (!clip_unit->cu_Writing)
    {
        LONG r = clipboard_begin_write(clip_unit, clipreq);
        if (r != -1)
            return r;
    }

    clip_unit->cu_Awaited = FALSE;
    clipreq->io_Actual = 0;
    required = offset + length;
    if (required > MAX_CLIP_SIZE || required < offset)
    {
        clipreq->io_Error = IOERR_BADLENGTH;
        return CLIP_DONE;
    }

    error = clipboard_reserve_buffer(&clip_unit->cu_WriteData,
                                     &clip_unit->cu_WriteAllocated,
                                     required);
    if (error != 0)
    {
        clipreq->io_Error = error;
        return CLIP_DONE;
    }

    /* a gap beyond the current end reads as zeros */
    if (offset > clip_unit->cu_WriteSize)
        memset(clip_unit->cu_WriteData + clip_unit->cu_WriteSize, 0,
               offset - clip_unit->cu_WriteSize);

    if (length > 0 && clipreq->io_Data)
        CopyMem(clipreq->io_Data, clip_unit->cu_WriteData + offset, length);
    else if (length > 0)
        memset(clip_unit->cu_WriteData + offset, 0, length);

    if (required > clip_unit->cu_WriteSize)
        clip_unit->cu_WriteSize = required;

    clipreq->io_Actual = length;
    clipreq->io_Offset = offset + length;
    return CLIP_DONE;
}

static LONG clipboard_update(struct ClipboardUnit *clip_unit, struct IOClipReq *clipreq)
{
    if (!clip_unit->cu_Writing)
    {
        /* CMD_UPDATE without a write: an empty clip */
        LONG r = clipboard_begin_write(clip_unit, clipreq);
        if (r != -1)
            return r;
    }

    if (clip_unit->cu_Partial.cu_UnitNum == PRIMARY_CLIP)
        emucall2(EMU_CALL_CLIP_PUT, (ULONG)clip_unit->cu_WriteData, clip_unit->cu_WriteSize);
    clipboard_commit(clip_unit);
    return CLIP_DONE;
}

static LONG clipboard_post(struct ClipboardUnit *clip_unit, struct IOClipReq *clipreq)
{
    if (clip_unit->cu_Readers != 0 || clip_unit->cu_Writing)
        return CLIP_HOLD;

    clip_unit->cu_PostActive = TRUE;
    clip_unit->cu_PostID = clipreq->io_ClipID;
    clip_unit->cu_WriteID = clipreq->io_ClipID;
    clip_unit->cu_SatisfyPort = (struct MsgPort *)clipreq->io_Data;
    clip_unit->cu_SatisfySent = FALSE;

    clipboard_notify_changehooks(clip_unit, CBD_POST, clipreq->io_ClipID);
    if (clip_unit->cu_Partial.cu_UnitNum == PRIMARY_CLIP && emucall0(EMU_CALL_CLIP_ENABLED))
    {
        emucall2(EMU_CALL_CLIP_PUT, 0, 0);
        clipboard_send_satisfy(clip_unit);
    }
    return CLIP_DONE;
}

/* A program wants to know the current clip: is there a new one of the host's? */
static void clipboard_take_host(struct ClipboardUnit *clip_unit)
{
    ULONG size;

    if (clip_unit->cu_Partial.cu_UnitNum != PRIMARY_CLIP)
        return;

    Forbid();
    /* a negative count (see above) is no read in progress; a post whose data
     * has not come, and nobody waits for it any more, is no write */
    if ((!clip_unit->cu_Writing || clip_unit->cu_Awaited) && clip_unit->cu_Readers <= 0 &&
        IsListEmpty(&clip_unit->cu_Held) &&
        (size = emucall0(EMU_CALL_CLIP_CHECK)) != 0)
    {
        if (clipboard_reserve_buffer(&clip_unit->cu_WriteData, &clip_unit->cu_WriteAllocated, size) != 0)
            emucall1(EMU_CALL_CLIP_TAKE, 0);    /* no memory: the last clip stays */
        else
        {
            emucall1(EMU_CALL_CLIP_TAKE, (ULONG)clip_unit->cu_WriteData);
            clip_unit->cu_WriteSize = size;
            clip_unit->cu_WriteID = ++clip_unit->cu_ReadID;
            clipboard_commit(clip_unit);
        }
    }
    Permit();
}

/*
 * The process "clipboard.device": as long as unit 0 has change hooks, it looks
 * for new clips of the host ten times a second.  (On 3.1 a hook runs in the
 * process that has written the clip.)
 */
static void clipboard_watch_host(void)
{
    struct ClipboardBase *clipbase = (struct ClipboardBase *)FindTask(NULL)->tc_UserData;

    for (;;)
    {
        struct ClipboardUnit *clip_unit;
        BOOL hooks = FALSE;

        Forbid();
        for (clip_unit = (struct ClipboardUnit *)clipbase->cb_Units.lh_Head;
             clip_unit->cu_Partial.cu_Node.ln_Succ;
             clip_unit = (struct ClipboardUnit *)clip_unit->cu_Partial.cu_Node.ln_Succ)
        {
            if (clip_unit->cu_Partial.cu_UnitNum == PRIMARY_CLIP && !IsListEmpty(&clip_unit->cu_ChangeHooks))
            {
                hooks = TRUE;
                clipboard_take_host(clip_unit);
                break;
            }
        }
        Permit();
        if (hooks)
            Delay(5);
        else
            Wait(SIGBREAKF_CTRL_F);
    }
}

/* unit 0 has a change hook */
static void clipboard_start_watcher(struct ClipboardBase *clipbase)
{
    if (!emucall0(EMU_CALL_CLIP_ENABLED))
        return;
    Forbid();
    if (!clipbase->cb_Watcher)
    {
        clipbase->cb_Watcher = (struct Task *)CreateNewProcTags(
            NP_Entry, (ULONG)clipboard_watch_host, NP_Name, (ULONG)_g_clipboard_ExDevName,
            NP_StackSize, 8192, NP_Priority, 0,
            NP_Input, 0, NP_Output, 0, NP_CloseInput, FALSE, NP_CloseOutput, FALSE,
            NP_CurrentDir, 0, NP_HomeDir, 0, NP_WindowPtr, -1, TAG_DONE);
        if (clipbase->cb_Watcher)
        {
            clipbase->cb_Watcher->tc_UserData = clipbase;
            emucall1(EMU_CALL_SYSTEM_TASK, (ULONG)clipbase->cb_Watcher);
        }
    }
    else
        Signal(clipbase->cb_Watcher, SIGBREAKF_CTRL_F);
    Permit();
}

static LONG clipboard_serve(struct ClipboardUnit *clip_unit, struct IOClipReq *clipreq)
{
    switch (clipreq->io_Command)
    {
        case CMD_READ:   return clipboard_read(clip_unit, clipreq);
        case CMD_WRITE:  return clipboard_write(clip_unit, clipreq);
        case CMD_UPDATE: return clipboard_update(clip_unit, clipreq);
        case CBD_POST:   return clipboard_post(clip_unit, clipreq);
    }
    return CLIP_DONE;
}

/* serve held requests until none can make progress */
static void clipboard_run_held(struct ClipboardUnit *clip_unit)
{
    BOOL progress = TRUE;

    while (progress)
    {
        struct IOClipReq *req;

        progress = FALSE;
        for (req = (struct IOClipReq *)clip_unit->cu_Held.lh_Head;
             req->io_Message.mn_Node.ln_Succ;
             req = (struct IOClipReq *)req->io_Message.mn_Node.ln_Succ)
        {
            if (clipboard_serve(clip_unit, req) == CLIP_DONE)
            {
                Remove(&req->io_Message.mn_Node);
                clipboard_reply_request((struct IORequest *)req);
                progress = TRUE;
                break;
            }
        }
    }
}

/*
 * The device is to go, and nobody has it open.  AmigaOS 3.1 has each clip in the
 * file CLIPS:<unit>, also one that was begun and not ended, and finds it there
 * when it is loaded again; all else starts anew (probe clipboard/expunge).
 * Here a clip is in the device's memory, so the device forgets all but the
 * clips.  TRUE: nothing is left that needs it.
 */
static BOOL clipboard_forget(struct ClipboardBase *clipbase)
{
    BOOL gone = !clipbase->cb_Watcher;      /* that process runs in the device's code */
    struct ClipboardUnit *clip_unit;

    for (clip_unit = (struct ClipboardUnit *)clipbase->cb_Units.lh_Head;
         clip_unit->cu_Partial.cu_Node.ln_Succ;
         clip_unit = (struct ClipboardUnit *)clip_unit->cu_Partial.cu_Node.ln_Succ)
    {
        if (!IsListEmpty(&clip_unit->cu_Held))
        {
            gone = FALSE;
            continue;
        }
        clipboard_free_hooks(clip_unit);
        if (clip_unit->cu_Writing && !clip_unit->cu_Awaited)
            clipboard_commit(clip_unit);
        clip_unit->cu_Writing = FALSE;
        clip_unit->cu_Awaited = FALSE;
        clip_unit->cu_PostActive = FALSE;
        clip_unit->cu_SatisfyPort = NULL;
        clip_unit->cu_SatisfySent = FALSE;
        clip_unit->cu_Readers = 0;
        clip_unit->cu_ReadID = 1;
        clip_unit->cu_WriteID = 1;
        if (clip_unit->cu_DataSize)
            gone = FALSE;
    }
    return gone;
}

/*
 * AmigaOS 3.1 behaviour (verified on the reference, Phase 220): an
 * Expunge() while the device is open only sets LIBF_DELEXP and leaves the
 * device in the DeviceList (a later OpenDevice() clears the flag again);
 * closing the last opener does not expunge.  Only an Expunge() with no
 * opener removes the device, unless it has a clip.
 */
static BPTR clipboard_expunge(struct ClipboardBase *clipbase)
{
    BPTR seglist = clipbase->cb_SegList;
    struct ClipboardUnit *clip_unit;

    if (!clipbase->cb_Device.dd_Library.lib_OpenCnt && !clipboard_forget(clipbase))
        return 0;
    if (!disklib_begin_expunge(&clipbase->cb_Device.dd_Library))
        return 0;

    while ((clip_unit = (struct ClipboardUnit *)RemHead(&clipbase->cb_Units)) != NULL)
        clipboard_free_unit(clip_unit);
    CloseLibrary((struct Library *)UtilityBase);
    CloseLibrary((struct Library *)DOSBase);
    disklib_free_base(&clipbase->cb_Device.dd_Library);
    return seglist;
}

/*
 * Device Init
 */
static struct Library * __g_lxa_clipboard_InitDev  ( register struct Library    *dev     __asm("d0"),
                                                      register BPTR              seglist __asm("a0"),
                                                      register struct ExecBase  *sysb    __asm("a6"))
{
    struct ClipboardBase *clipbase = (struct ClipboardBase *)dev;

    DPRINTF (LOG_DEBUG, "_clipboard: InitDev() called\n");

    SysBase = sysb;
    clipbase->cb_SegList = seglist;
    NEWLIST(&clipbase->cb_Units);
    DOSBase = (struct DosLibrary *)OpenLibrary((CONST_STRPTR)"dos.library", 37);
    UtilityBase = (struct UtilityBase *)OpenLibrary((CONST_STRPTR)"utility.library", 37);

    return dev;
}

/*
 * Device Open - every unit number opens its own clipboard (AmigaOS 3.1)
 */
static void __g_lxa_clipboard_Open ( register struct Library   *dev   __asm("a6"),
                                      register struct IORequest *ioreq __asm("a1"),
                                      register ULONG             unit  __asm("d0"),
                                      register ULONG             flags __asm("d1"))
{
    struct ClipboardBase *clipbase = (struct ClipboardBase *)dev;
    struct ClipboardUnit *clip_unit;

    DPRINTF (LOG_DEBUG, "_clipboard: Open() called, unit=%lu flags=0x%08lx\n", unit, flags);

    ioreq->io_Error = 0;

    dev->lib_OpenCnt++;             /* first: a failing allocation expunges closed devices */
    clip_unit = clipboard_get_unit(clipbase, unit);
    if (!clip_unit) {
        dev->lib_OpenCnt--;
        DPRINTF (LOG_ERROR, "_clipboard: Open() out of memory for unit\n");
        ioreq->io_Error = IOERR_OPENFAIL;
        return;
    }

    ioreq->io_Unit = (struct Unit *)&clip_unit->cu_Partial;
    ioreq->io_Device = (struct Device *)clipbase;

    clipbase->cb_Device.dd_Library.lib_Flags &= ~LIBF_DELEXP;
}

/*
 * Device Close
 */
static BPTR __g_lxa_clipboard_Close( register struct Library   *dev   __asm("a6"),
                                      register struct IORequest *ioreq __asm("a1"))
{
    struct ClipboardBase *clipbase = (struct ClipboardBase *)dev;

    DPRINTF (LOG_DEBUG, "_clipboard: Close() called\n");

    ioreq->io_Unit = NULL;
    ioreq->io_Device = NULL;

    if (clipbase->cb_Device.dd_Library.lib_OpenCnt > 0)
        clipbase->cb_Device.dd_Library.lib_OpenCnt--;

    /* the last Close() does not expunge, even with LIBF_DELEXP (3.1) */
    return 0;
}

/*
 * Device Expunge
 */
static BPTR __g_lxa_clipboard_Expunge ( register struct Library   *dev   __asm("a6"))
{
    DPRINTF(LOG_DEBUG, "_clipboard: Expunge() called\n");
    return clipboard_expunge((struct ClipboardBase *)dev);
}

/*
 * Device BeginIO - Execute a clipboard request
 */
static BPTR __g_lxa_clipboard_BeginIO ( register struct Library   *dev   __asm("a6"),
                                         register struct IORequest *ioreq __asm("a1"))
{
    struct ClipboardBase *clipbase = (struct ClipboardBase *)dev;
    struct IOClipReq *clipreq = (struct IOClipReq *)ioreq;
    struct ClipboardUnit *clip_unit = (struct ClipboardUnit *)ioreq->io_Unit;
    UWORD command = ioreq->io_Command;

    DPRINTF (LOG_DEBUG, "_clipboard: BeginIO() called, command=%u\n", command);

    ioreq->io_Error = 0;
    ioreq->io_Flags &= ~CLIPF_COUNTED;
    /* only CMD_READ and CMD_WRITE set io_Actual (AmigaOS 3.1) */

    if (!clip_unit) {
        ioreq->io_Error = IOERR_OPENFAIL;
        clipboard_reply_request(ioreq);
        return 0;
    }

    switch (command) {
        case CMD_READ:
        case CMD_WRITE:
        case CMD_UPDATE:
        case CBD_POST:
            if (clipreq->io_ClipID == 0)
            {
                if (command == CMD_READ)
                {
                    clipboard_take_host(clip_unit);
                    clipreq->io_ClipID = clip_unit->cu_ReadID;
                    ioreq->io_Flags |= CLIPF_COUNTED;
                }
                else if (command != CMD_UPDATE || !clip_unit->cu_Writing)
                {
                    clipreq->io_ClipID = ++clip_unit->cu_ReadID;
                }
            }

            Forbid();
            if (clipboard_serve(clip_unit, clipreq) == CLIP_HOLD)
            {
                /* held off: completes later */
                DPRINTF(LOG_DEBUG, "_clipboard: command %u held, clip %ld\n",
                        command, clipreq->io_ClipID);
                ioreq->io_Flags &= ~IOF_QUICK;
                ioreq->io_Message.mn_Node.ln_Type = NT_MESSAGE;
                AddTail(&clip_unit->cu_Held, &ioreq->io_Message.mn_Node);
                Permit();
                return 0;
            }
            clipboard_reply_request(ioreq);
            clipboard_run_held(clip_unit);
            Permit();
            return 0;

        case CBD_CURRENTREADID:
            clipboard_take_host(clip_unit);
            clipreq->io_ClipID = clip_unit->cu_ReadID;
            break;

        case CBD_CURRENTWRITEID:
            clipboard_take_host(clip_unit);
            clipreq->io_ClipID = clip_unit->cu_WriteID;
            break;

        case CBD_CHANGEHOOK: {
            struct Hook *hook = (struct Hook *)clipreq->io_Data;
            struct ClipboardHookNode *node;

            if (!hook) {
                ioreq->io_Error = IOERR_BADADDRESS;
                break;
            }

            node = clipboard_find_hook(clip_unit, hook);
            if (clipreq->io_Length == 0) {
                if (node) {
                    Remove(&node->chn_Node);
                    FreeMem(node, sizeof(*node));
                }
            } else if (!node) {
                node = (struct ClipboardHookNode *)AllocMem(sizeof(*node), MEMF_PUBLIC | MEMF_CLEAR);
                if (!node) {
                    ioreq->io_Error = IOERR_NOCMD;
                    break;
                }
                node->chn_Hook = hook;
                AddTail(&clip_unit->cu_ChangeHooks, &node->chn_Node);
                if (clip_unit->cu_Partial.cu_UnitNum == PRIMARY_CLIP)
                    clipboard_start_watcher(clipbase);
            }
            break;
        }

        case CMD_RESET:
            /* AmigaOS 3.1 (probe clipboard/reset): BeginIO() returns at
             * once, the request is marked in progress (IOF_QUICK cleared,
             * io_Flags bit 7, NT_MESSAGE) with io_Error IOERR_NOCMD and is
             * never replied - not after AbortIO() or later traffic either,
             * so DoIO(CMD_RESET) never returns there. */
            ioreq->io_Error = IOERR_NOCMD;
            ioreq->io_Flags = (ioreq->io_Flags & ~IOF_QUICK) | 0x80;
            ioreq->io_Message.mn_Node.ln_Type = NT_MESSAGE;
            return 0;

        default:
            /* CMD_INVALID, CMD_CLEAR, CMD_STOP, CMD_START, CMD_FLUSH, ... (3.1) */
            ioreq->io_Error = IOERR_NOCMD;
            break;
    }

    clipboard_reply_request(ioreq);
    return 0;
}

/*
 * Device AbortIO - abort a held request
 */
static ULONG __g_lxa_clipboard_AbortIO ( register struct Library   *dev   __asm("a6"),
                                           register struct IORequest *ioreq __asm("a1"))
{
    struct ClipboardUnit *clip_unit = (struct ClipboardUnit *)ioreq->io_Unit;
    struct Node *n;

    (void)dev;

    if (!clip_unit)
        return (ULONG)-1;

    Forbid();
    for (n = clip_unit->cu_Held.lh_Head; n->ln_Succ; n = n->ln_Succ)
    {
        if (n == &ioreq->io_Message.mn_Node)
        {
            Remove(n);
            ioreq->io_Error = IOERR_ABORTED;
            ((struct IOClipReq *)ioreq)->io_Actual = 0;
            clipboard_reply_request(ioreq);
            clipboard_run_held(clip_unit);
            Permit();
            return 0;
        }
    }
    Permit();

    return (ULONG)-1;
}

/*
 * Device data tables and initialization
 */

struct MyDataInit
{
    UWORD ln_Type_Init     ; UWORD ln_Type_Offset     ; UWORD ln_Type_Content     ;
    UBYTE ln_Name_Init     ; UBYTE ln_Name_Offset     ; ULONG ln_Name_Content     ;
    UWORD lib_Flags_Init   ; UWORD lib_Flags_Offset   ; UWORD lib_Flags_Content   ;
    UWORD lib_Version_Init ; UWORD lib_Version_Offset ; UWORD lib_Version_Content ;
    UWORD lib_Revision_Init; UWORD lib_Revision_Offset; UWORD lib_Revision_Content;
    UBYTE lib_IdString_Init; UBYTE lib_IdString_Offset; ULONG lib_IdString_Content;
    ULONG ENDMARK;
};

extern APTR              __g_lxa_clipboard_FuncTab [];
extern struct MyDataInit __g_lxa_clipboard_DataTab;
extern struct InitTable  __g_lxa_clipboard_InitTab;
extern APTR              __g_lxa_clipboard_EndResident;

static struct Resident __aligned ROMTag =
{
    RTC_MATCHWORD,                   // UWORD rt_MatchWord;           0
    &ROMTag,                         // struct Resident *rt_MatchTag; 2
    &__g_lxa_clipboard_EndResident,  // APTR  rt_EndSkip;             6
    RTF_AUTOINIT,                    // UBYTE rt_Flags;               10
    VERSION,                         // UBYTE rt_Version;             11
    NT_DEVICE,                       // UBYTE rt_Type;                12
    0,                               // BYTE  rt_Pri;                 13
    &_g_clipboard_ExDevName[0],      // char  *rt_Name;               14
    &_g_clipboard_ExDevID[0],        // char  *rt_IdString;           18
    &__g_lxa_clipboard_InitTab       // APTR  rt_Init;                22
};

APTR __g_lxa_clipboard_EndResident;
struct Resident *__lxa_clipboard_ROMTag = &ROMTag;

struct InitTable __g_lxa_clipboard_InitTab =
{
    (ULONG)               sizeof(struct ClipboardBase),  // DataSize
    (APTR              *) &__g_lxa_clipboard_FuncTab[0], // FunctionTable
    (APTR)                &__g_lxa_clipboard_DataTab,    // DataTable
    (APTR)                __g_lxa_clipboard_InitDev      // InitLibFn
};

APTR __g_lxa_clipboard_FuncTab [] =
{
    __g_lxa_clipboard_Open,
    __g_lxa_clipboard_Close,
    __g_lxa_clipboard_Expunge,
    0, /* Reserved */
    __g_lxa_clipboard_BeginIO,
    __g_lxa_clipboard_AbortIO,
    (APTR) ((LONG)-1)
};

struct MyDataInit __g_lxa_clipboard_DataTab =
{
    /* ln_Type      */ INITBYTE(OFFSET(Node,    ln_Type),      NT_DEVICE),
    /* ln_Name      */ 0x80, (UBYTE) (ULONG) OFFSET(Node,    ln_Name), (ULONG) &_g_clipboard_ExDevName[0],
    /* lib_Flags    */ INITBYTE(OFFSET(Library, lib_Flags),    LIBF_SUMUSED|LIBF_CHANGED),
    /* lib_Version  */ INITWORD(OFFSET(Library, lib_Version),  VERSION),
    /* lib_Revision */ INITWORD(OFFSET(Library, lib_Revision), REVISION),
    /* lib_IdString */ 0x80, (UBYTE) (ULONG) OFFSET(Library, lib_IdString), (ULONG) &_g_clipboard_ExDevID[0],
    (ULONG) 0
};
