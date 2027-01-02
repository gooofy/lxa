#include <exec/types.h>
//#include <exec/memory.h>
//#include <exec/libraries.h>
#include <exec/execbase.h>
#include <exec/alerts.h>
#include <exec/resident.h>
#include <exec/initializers.h>
#include <exec/io.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>

#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>
#include <dos/dostags.h>
#include <dos/dosasl.h>
#include <dos/exall.h>
#include <dos/rdargs.h>
#include <dos/record.h>
#include <dos/stdio.h>
#include <dos/var.h>
#include <dos/datetime.h>
#include <clib/dos_protos.h>
#include <inline/dos.h>

#include <intuition/intuition.h>
#include <clib/intuition_protos.h>
#include <inline/intuition.h>

#include <devices/conunit.h>
#include <devices/console.h>
#include <devices/timer.h>
#include <clib/alib_protos.h>

#include <clib/utility_protos.h>
#include <inline/utility.h>

//#include <string.h>

#include <stddef.h>

//#define ENABLE_DEBUG
#include "util.h"
#include "lxa_dostags.h"
#include "bcpl/lxa_bcpl.h"

#define FILE_KIND_REGULAR    42
#define FILE_KIND_CONSOLE    23
#define FILE_KIND_CON        99   /* CON:/RAW: window (m68k-side handling) */
#define FILE_KIND_DISCARD  100   /* PRT:, PAR:, SER: as Open() of the host returns them */

/* AmigaOS 3.1 reads and writes 196-byte blocks; SetVBuf() takes what is above 204
 * as it is, and less than that is 196 (Tests/Probes/dos/inputbuf) */
#define LXA_DOS_BUFFER_SIZE          196
#define LXA_DOS_BUFFER_ROUNDED       204

#define LXA_DOS_BUFFER_MAGIC 0x4C584142UL

#define HUNK_TYPE_UNIT     0x03E7
#define HUNK_TYPE_NAME     0x03E8
#define HUNK_TYPE_CODE     0x03E9
#define HUNK_TYPE_DATA     0x03EA
#define HUNK_TYPE_BSS      0x03EB
#define HUNK_TYPE_RELOC32  0x03EC
#define HUNK_TYPE_EXT      0x03EF
#define HUNK_TYPE_SYMBOL   0x03F0
#define HUNK_TYPE_DEBUG    0x03F1
#define HUNK_TYPE_END      0x03F2
#define HUNK_TYPE_HEADER   0x03F3

#define  IS_PROCESS(task)  (((struct Task *)task)->tc_Node.ln_Type == NT_PROCESS)

#define VERSION    40
#define REVISION   3
#define EXLIBNAME  "dos"
#define EXLIBVER   " 40.3 (2021/07/21)"

char __aligned _g_dos_ExLibName [] = EXLIBNAME ".library";
char __aligned _g_dos_ExLibID   [] = EXLIBNAME EXLIBVER;
char __aligned _g_dos_Copyright [] = "(C)opyright 2022 by G. Bartsch. Licensed under the MIT License.";

char __aligned _g_dos_VERSTRING [] = "\0$VER: " EXLIBNAME EXLIBVER;

extern struct ExecBase      *SysBase;
extern struct UtilityBase   *UtilityBase;
extern struct DosLibrary    *DOSBase;

static struct MsgPort *g_lxa_host_console_port;

LONG _dos_Flush ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"));
LONG _dos_Read ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                 register BPTR file __asm("d1"),
                                 register APTR buffer __asm("d2"),
                                 register LONG length __asm("d3"));
LONG _dos_Write ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                   register BPTR file __asm("d1"),
                                   register CONST APTR buffer __asm("d2"),
                                   register LONG length __asm("d3"));
LONG _dos_WaitForChar ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                        register BPTR file __asm("d1"),
                                        register LONG timeout __asm("d2"));
void _dos_Delay ( register struct DosLibrary * __libBase __asm("a6"),
                  register ULONG ticks __asm("d1"));
LONG _dos_Seek ( register struct DosLibrary * __libBase __asm("a6"),
                 register BPTR file __asm("d1"),
                 register LONG position __asm("d2"),
                 register LONG mode __asm("d3"));
LONG _dos_FPutC ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                 register BPTR fh __asm("d1"),
                                 register LONG ch __asm("d2"));
LONG _dos_VFPrintf ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                    register BPTR fh __asm("d1"),
                                    register CONST_STRPTR format __asm("d2"),
                                    register const APTR argarray __asm("d3"));

/*
 * A buffer of dos.library's own; fh_Buf and lxa_dos_owner.own point behind this.
 * While a task sleeps in Read() or Write() with it, 'users' is not 0: nobody else
 * puts anything into it then, and who wants to free it leaves that to the sleeper.
 */
struct lxa_dos_buffer
{
    LONG size;
    LONG late;              /* so many characters at its end came for a reader that slept (lxa_dos_arrived()) */
    WORD users;
    BOOL gone;              /* the last user frees it */
};
#define LXA_COLD __attribute__((noinline))
#define LXA_DOS_BUFFER(own) ((struct lxa_dos_buffer *)(own) - 1)

/* fh_Buf, fh_Pos and fh_End of a handle, or what they were before an argument line came */
struct __attribute__((may_alias)) lxa_dos_fields
{
    LONG buf, pos, end;
};
_Static_assert(__builtin_offsetof(struct FileHandle, fh_Pos) == __builtin_offsetof(struct FileHandle, fh_Buf) + 4 &&
               __builtin_offsetof(struct FileHandle, fh_End) == __builtin_offsetof(struct FileHandle, fh_Buf) + 8, "fh_Buf");
#define LXA_DOS_FIELDS(fh) ((struct lxa_dos_fields *)&(fh)->fh_Buf)

/* ... and what belongs to them */
struct lxa_dos_owner
{
    UBYTE *own;             /* the buffer, if it is dos.library's to free (struct lxa_dos_buffer) */
    BOOL   writing;
};

/* an argument line in a handle, and what was there before it came */
struct lxa_dos_inject
{
    struct lxa_dos_inject *next;    /* g_lxa_injects, the newest first */
    struct FileHandle *fh;
    struct Task *owner;             /* the process whose arguments they are */
    struct lxa_dos_fields f;        /* until the line is in the handle: the line */
    struct lxa_dos_owner  o;
    BOOL   empty;
    APTR   entry;                   /* where the process starts */
};
static struct lxa_dos_inject *g_lxa_injects;

/*
 * Buffered I/O.  The buffer is the one of the handle, as on AmigaOS 3.1, where
 * programs find it, and put text there for others to read (probe dos/inputbuf):
 * fh_Buf is 0 until it is needed; what is in it and not yet read is [fh_Pos, fh_End).
 *   -1, -1      nothing is in it
 *   fh_Pos -2   the last read found the end of the file; the next one tries again
 *   fh_Pos -3   ... and UnGetC(-1) came after that: the next one finds it, too
 *   fh_End 0    an empty argument line: the end, until Flush() or Seek()
 * While it is written, [0, fh_Pos) is what waits, and fh_End is the size.  What else
 * belongs to it is here, in fh_Func2 (offset 4, fh_Port, is the interactive flag
 * programs read - probe dos/fhport).
 *
 * Several processes may use one handle.  What looks at or changes the fields and the
 * buffer is under Forbid(), but never over a Read() or Write(), which may sleep.
 * After those nothing is as it was: another buffer, an argument line or more output may
 * be in the handle, and each call looks again (lxa_dos_wend(), lxa_dos_others()).
 *
 * Programs set the fields, too: whatever they hold, dos.library stays within its own
 * buffers (lxa_dos_within()).  3.1 does not: with fh_Pos -1 while output waits,
 * FPutC() writes before the buffer.
 */
struct lxa_dos_buffer_state
{
    ULONG  magic;
    struct lxa_dos_owner o;
    ULONG  size;
    WORD   users;           /* tasks that sleep with a buffer of the program's */
    LONG   mode;            /* BUF_LINE (default), BUF_FULL, BUF_NONE */
    BOOL   read;            /* a character was read with FGetC() and so on, or put back */
};

#define LXA_DOS_POS_NONE    (-1)
#define LXA_DOS_POS_EOF     (-2)
#define LXA_DOS_POS_REEOF   (-3)

extern LONG _console_SetMode(struct IOStdReq *iostd, LONG mode);
extern BOOL _console_InputWaiting(struct IOStdReq *iostd);
extern VOID _console_Watch(struct IOStdReq *iostd, struct Task *task);
extern BOOL _console_InputEnded(struct IOStdReq *iostd, BOOL ever);
extern BOOL _console_HasWindow(struct IOStdReq *iostd);
extern LONG _console_TakeInput(struct IOStdReq *iostd, char *buffer, LONG size);

static void lxa_dos_sprintf_hook(register UBYTE ch __asm("d0"),
                                 register STRPTR *cursor __asm("a3"));

static BSTR lxa_dos_alloc_name_bstr(CONST_STRPTR name);
static BOOL lxa_dos_copy_bstr(BSTR bstr, STRPTR buffer, ULONG size);
static BOOL lxa_dos_bstr_case_equal(BSTR left, BSTR right);
static BOOL lxa_dos_bstr_cstr_case_equal(const UBYTE *bstr, CONST_STRPTR cstr);
static BOOL lxa_dos_copy_until(CONST_STRPTR src, STRPTR dst, ULONG size, char stop);
static BOOL lxa_dos_lock_volume(BPTR lock, STRPTR name, ULONG size);

static BPTR lxa_dos_loadseg_handle(struct DosLibrary *DOSBase,
                                   BPTR fh,
                                   CONST_STRPTR debug_name,
                                   BOOL close_handle,
                                   const LONG *funcs);

/* Block passed as NP_ExitData to lxa_dos_runcommand_exit_cleanup. Allocated
 * by _dos_RunCommand and freed by lxa_dos_runcommand_exit_cleanup. */
struct lxa_dos_runcommand_block
{
    LONG *result_ptr;
    LONG *result2_ptr;      /* System(): IoErr() of the process at its end */
    struct Task *waiter;    /* System(): signalled (SIGF_SINGLE) at the end */
    volatile BOOL *done;
    APTR user_exit_code;    /* System(): the caller's NP_ExitCode, NP_ExitData */
    LONG user_exit_data;
    BOOL shell;             /* System(): the process is to become a shell */
    BOOL callers_path;      /* ... with the path of NP_Path */
};

/* NP_ExitCode finds its arguments in D0 and D1, lxa's own on the stack */
static void lxa_dos_call_exit(APTR code, LONG result, LONG data)
{
    register LONG d0 __asm("d0") = result;
    register LONG d1 __asm("d1") = data;
    register APTR a0 __asm("a0") = code;

    asm volatile ("move.l d1,-(sp)\n\tmove.l d0,-(sp)\n\tjsr (a0)\n\taddq.l #8,sp"
                  : "+r" (d0), "+r" (d1), "+r" (a0) : : "a1", "cc", "memory");
}

static void lxa_dos_free_var(struct LocalVar *lv);
static void lxa_dos_free_vars(struct MinList *vars);
static BOOL lxa_dos_copy_vars(const struct MinList *from, struct MinList *to);

struct MsgPort *lxa_dos_host_console_port(void);
BOOL lxa_dos_try_handle_special_port(struct MsgPort *port, struct Message *message);
/* the handlers of the file systems, one for each volume (lxa_dos_fs_port()) */
#define LXA_MAX_VOLNODES  16
#define LXA_VOLNODE_SIZE  80
struct lxa_fs_handler
{
    struct Process process;
    BPTR           root;            /* lock on the root, for packets without one */
    char           name[32];        /* of the process: the device's */
};
static struct lxa_fs_handler *g_lxa_fs_handlers;    /* LXA_MAX_VOLNODES */
static UBYTE *g_lxa_volnodes;       /* their volume nodes */
static struct lxa_fs_handler *lxa_dos_fs_handler(struct MsgPort *port);
/* one of lxa's own entries, and a number for what it stands for */
struct lxa_dosent
{
    struct DosList *dl;
    ULONG sign;
};
static struct lxa_dosent *g_lxa_dosents;    /* LXA_MAX_DOSLIST entries, allocated (ROM bss is small) */
static int g_lxa_ndosents;
static BOOL lxa_dos_is_volnode(struct DosList *dl);
/* the handlers of the floppy drives DF0:/DF1: (no disks): their processes
 * are not scheduled, lxa_dos_try_handle_special_port() answers packets */
static struct MsgPort *g_lxa_df_port[2];
static BOOL g_lxa_df_inhibit[2];
struct MsgPort *lxa_dos_df_port(int unit);
int lxa_dos_df_unit(CONST_STRPTR name);
struct MsgPort *lxa_dos_fs_port(void);
struct DosList * _dos_MakeDosEntry ( register struct DosLibrary * __dos_a6 __asm("a6"), register CONST_STRPTR name __asm("d1"), register LONG type __asm("d2"));

static BPTR lxa_dos_alloc_temp_console_handle(LONG arg1, struct FileHandle **fh_out);

void lxa_dos_io_discard(void);

static void lxa_dos_runcommand_exit_cleanup(LONG return_code, LONG exit_data)
{
    struct lxa_dos_runcommand_block *blk =
        (struct lxa_dos_runcommand_block *)exit_data;

    if (blk)
    {
        struct Process *me = (struct Process *)FindTask(NULL);

        /* no memory for its start-up code: it never became one, and System() fails (probe dos/sysnomem) */
        if (blk->shell && !me->pr_ShellPrivate)
        {
            return_code = -1;
            SetIoErr(ERROR_NO_FREE_STORE);
            if (blk->waiter && blk->callers_path && me->pr_CLI)     /* the caller's again */
                ((struct CommandLineInterface *)BADDR(me->pr_CLI))->cli_CommandDir = 0;
            if (!blk->waiter)
                LXA_UNIMPLEMENTED("dos", "SystemTagList", "partial: SYS_Asynch has returned 0, but there is no memory for the shell's start-up code (Phase 283)");
        }
        /* before the caller's function, whose SetIoErr() is not seen (probe dos/tagzero) */
        if (blk->result_ptr)
            *blk->result_ptr = return_code;
        if (blk->result2_ptr)
            *blk->result2_ptr = IoErr();
        me->pr_ExitCode = blk->user_exit_code;
        me->pr_ExitData = blk->user_exit_data;
        if (me->pr_ExitCode)
            lxa_dos_call_exit(me->pr_ExitCode, 0, me->pr_ExitData);     /* 0: as 3.1's shell */
        if (blk->waiter)
        {
            /* no switch before RemTask(): the caller frees what we use */
            Forbid();
            *blk->done = TRUE;
            Signal(blk->waiter, SIGF_SINGLE);
        }
        FreeVec(blk);
    }
}

#define GSLI_68KHUNK_TAG (TAG_USER + 4005)

LONG _dos_SystemTagList ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                    register CONST_STRPTR command  __asm("d1"),
                                    register const struct TagItem * tags __asm("d2"));
static LONG lxa_dos_system(struct DosLibrary *DOSBase, CONST_STRPTR command,
                           const struct TagItem *tags, BOOL shell);
static CONST_STRPTR lxa_dos_shell_path(struct DosLibrary *DOSBase);

struct DevProc * _dos_GetDeviceProc ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register struct DevProc * dp __asm("d2"));
LONG _dos_NameFromLock ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR lock __asm("d1"),
                                                        register STRPTR buffer __asm("d2"),
                                                        register LONG len __asm("d3"));
LONG _dos_NameFromFH ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                      register BPTR fh __asm("d1"),
                                                      register STRPTR buffer __asm("d2"),
                                                      register LONG len __asm("d3"));
VOID _dos_FreeDeviceProc ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct DevProc * dp __asm("d1"));
VOID _dos_SendPkt ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct DosPacket * dp __asm("d1"),
                                                        register struct MsgPort * port __asm("d2"),
                                                        register struct MsgPort * replyport __asm("d3"));
VOID _dos_ReplyPkt ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                         register struct DosPacket * dp __asm("d1"),
                                                         register LONG res1 __asm("d2"),
                                                         register LONG res2 __asm("d3"));
static VOID lxa_dos_reply_packet(struct DosPacket *dp, struct MsgPort *from, LONG res1, LONG res2);
static VOID lxa_dos_fs_packet(struct DosPacket *dp, struct MsgPort *port);
struct DosPacket * _dos_WaitPkt ( register struct DosLibrary * __dos_a6 __asm("a6"));

static BOOL lxa_dos_is_process(const struct Process *process)
{
    return process && process->pr_Task.tc_Node.ln_Type == NT_PROCESS;
}

static VOID lxa_dos_bind_packet_message(struct DosPacket *packet,
                                        struct Message *message)
{
    if (!packet || !message)
        return;

    message->mn_Node.ln_Name = (char *)packet;
    packet->dp_Link = message;
}

static BOOL lxa_dos_packet_is_bound(const struct DosPacket *packet)
{
    return packet && packet->dp_Link &&
           packet->dp_Link->mn_Node.ln_Name == (char *)packet;
}

static struct DosPacket *lxa_dos_packet_from_message(struct Message *message)
{
    if (!message)
        return NULL;

    return (struct DosPacket *)message->mn_Node.ln_Name;
}

static struct DosPacket *lxa_dos_wait_packet_on_port(struct Process *process,
                                                     struct MsgPort *msg_port)
{
    struct Message *message = NULL;

    if (!msg_port)
        return NULL;

    if (lxa_dos_is_process(process) && msg_port == &process->pr_MsgPort && process->pr_PktWait)
    {
        typedef struct Message *(*pktwait_fn_t)(register APTR __asm("a0"), register struct MsgPort * __asm("a1"), register struct ExecBase * __asm("a6"));
        pktwait_fn_t waitfn = (pktwait_fn_t)process->pr_PktWait;
        message = waitfn(process->pr_PktWait, msg_port, SysBase);
    }

    while (!message)
    {
        message = GetMsg(msg_port);
        if (!message)
            Wait(1UL << msg_port->mp_SigBit);
    }

    return lxa_dos_packet_from_message(message);
}

static VOID lxa_dos_store_packet_result2(struct Process *process,
                                         const struct DosPacket *packet)
{
    if (lxa_dos_is_process(process) && packet)
        process->pr_Result2 = packet->dp_Res2;
}

struct MsgPort *lxa_dos_host_console_port(void)
{
    if (!g_lxa_host_console_port)
    {
        g_lxa_host_console_port = (struct MsgPort *)AllocMem(sizeof(struct MsgPort),
                                                             MEMF_CLEAR | MEMF_PUBLIC);
        if (!g_lxa_host_console_port)
            return NULL;

        g_lxa_host_console_port->mp_Node.ln_Type = NT_MSGPORT;
        g_lxa_host_console_port->mp_Flags = PA_IGNORE;
        NEWLIST(&g_lxa_host_console_port->mp_MsgList);
        g_lxa_host_console_port->mp_MsgList.lh_Type = NT_MESSAGE;
    }

    return g_lxa_host_console_port;
}

static BOOL lxa_dos_fh_interactive(struct FileHandle *fh);

/* offset 4 (fh_Port): DOSTRUE for an interactive handle, else 0 */
void lxa_dos_fh_set_port(struct FileHandle *fh)
{
    if (fh)
        fh->fh_Port = lxa_dos_fh_interactive(fh) ? (struct MsgPort *)DOSTRUE : NULL;
}

static BPTR lxa_dos_alloc_temp_console_handle(LONG arg1, struct FileHandle **fh_out)
{
    struct FileHandle *fh;

    if (fh_out)
        *fh_out = NULL;

    fh = (struct FileHandle *)AllocDosObject(DOS_FILEHANDLE, NULL);
    if (!fh)
        return 0;

    fh->fh_Func3 = FILE_KIND_CONSOLE;
    fh->fh_Type = lxa_dos_host_console_port();
    fh->fh_Arg1 = arg1;
    lxa_dos_fh_set_port(fh);

    if (fh_out)
        *fh_out = fh;

    return MKBADDR(fh);
}

static BOOL lxa_dos_con_port_packet(struct MsgPort *port, struct Message *message);

BOOL lxa_dos_try_handle_special_port(struct MsgPort *port, struct Message *message)
{
    struct DosPacket *dp;
    LONG res1 = DOSFALSE;
    LONG res2 = 0;
    struct Process *me;
    struct FileHandle *fh = NULL;
    BPTR temp_fh = 0;

    if (lxa_dos_fs_handler(port))
    {
        /* packets to a DosList device's handler: lxa's file system has no
         * handler process (files are host files) and answers at once */
        dp = message ? lxa_dos_packet_from_message(message) : NULL;
        if (!dp)
        {
            if (message && message->mn_ReplyPort)
                ReplyMsg(message);
            return TRUE;
        }
        lxa_dos_fs_packet(dp, port);
        return TRUE;
    }

    if (port && (port == g_lxa_df_port[0] || port == g_lxa_df_port[1]))
    {
        /* a floppy drive without a disk (AmigaOS 3.1, probe dos/dfhandler;
         * Fred Fish FastDisk inhibits DF0:/DF1:, TurboBackup asks them) */
        int unit = port == g_lxa_df_port[1];
        dp = message ? lxa_dos_packet_from_message(message) : NULL;
        if (!dp)
        {
            if (message && message->mn_ReplyPort)
                ReplyMsg(message);
            return TRUE;
        }
        switch (dp->dp_Type)
        {
            case ACTION_IS_FILESYSTEM:
                res1 = DOSTRUE;
                break;
            case ACTION_INHIBIT:
                g_lxa_df_inhibit[unit] = dp->dp_Arg1 ? TRUE : FALSE;
                res1 = DOSTRUE;
                break;
            case ACTION_DISK_INFO:
            case ACTION_INFO:
            {
                struct InfoData *id = (struct InfoData *)BADDR(dp->dp_Type == ACTION_INFO ? dp->dp_Arg2 : dp->dp_Arg1);
                if (id)
                {
                    LONG k;
                    for (k = 0; k < (LONG)sizeof(*id); k++)
                        ((UBYTE *)id)[k] = 0;
                    id->id_UnitNumber = unit;
                    id->id_DiskState = ID_WRITE_PROTECTED;
                    id->id_DiskType = g_lxa_df_inhibit[unit] ? 0x42555359 /* BUSY */ : ID_NO_DISK_PRESENT;
                    /* a double density disk's, also without one (probe dos/emptydrive) */
                    id->id_NumBlocks = 1758;
                    id->id_NumBlocksUsed = 1757;
                    id->id_BytesPerBlock = 512;
                }
                res1 = DOSTRUE;
                break;
            }
            default:
                res2 = ERROR_NO_DISK;
                break;
        }
        _dos_ReplyPkt(DOSBase, dp, res1, res2);
        return TRUE;
    }

    if (lxa_dos_con_port_packet(port, message))
        return TRUE;

    if (!port || port != lxa_dos_host_console_port())
        return FALSE;

    if (!message)
        return TRUE;

    dp = lxa_dos_packet_from_message(message);
    if (!dp)
    {
        if (message->mn_ReplyPort)
            ReplyMsg(message);
        return TRUE;
    }

    me = U_getCurrentProcess();

    switch (dp->dp_Type)
    {
        case ACTION_READ:
            temp_fh = lxa_dos_alloc_temp_console_handle(dp->dp_Arg1, &fh);
            if (!temp_fh)
            {
                res2 = ERROR_NO_FREE_STORE;
                break;
            }
            res1 = _dos_Read(DOSBase, temp_fh, (APTR)dp->dp_Arg2, dp->dp_Arg3);
            res2 = me ? me->pr_Result2 : 0;
            break;

        case ACTION_WRITE:
            temp_fh = lxa_dos_alloc_temp_console_handle(dp->dp_Arg1, &fh);
            if (!temp_fh)
            {
                res2 = ERROR_NO_FREE_STORE;
                break;
            }
            res1 = _dos_Write(DOSBase, temp_fh, (CONST APTR)dp->dp_Arg2, dp->dp_Arg3);
            res2 = me ? me->pr_Result2 : 0;
            break;

        case ACTION_WAIT_CHAR:
            temp_fh = lxa_dos_alloc_temp_console_handle(dp->dp_Arg1, &fh);
            if (!temp_fh)
            {
                res2 = ERROR_NO_FREE_STORE;
                break;
            }
            res1 = _dos_WaitForChar(DOSBase, temp_fh, dp->dp_Arg2);
            break;

        case ACTION_SCREEN_MODE:
        case ACTION_CHANGE_SIGNAL:
        case ACTION_END:
            res1 = DOSTRUE;
            break;

        case ACTION_IS_FILESYSTEM:
            res1 = DOSFALSE;
            break;

        case ACTION_SEEK:
            res1 = DOSTRUE;
            res2 = ERROR_ACTION_NOT_KNOWN;
            break;

        case ACTION_PARENT_FH:
        case ACTION_COPY_DIR_FH:
            res1 = 0;
            break;

        default:
            res1 = DOSFALSE;
            res2 = ERROR_ACTION_NOT_KNOWN;
            break;
    }

    if (fh)
        FreeDosObject(DOS_FILEHANDLE, fh);

    _dos_ReplyPkt(DOSBase, dp, res1, res2);
    return TRUE;
}

/* Forward declaration for variable functions */
struct LocalVar * _dos_FindVar ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                 register CONST_STRPTR name __asm("d1"),
                                 register ULONG type __asm("d2"));

/*
 * RootNode and TaskArray implementation for proper CLI process numbering.
 * 
 * rn_TaskArray is a BPTR to an array of IPTRs (pointers):
 *   [0] = maximum number of CLI slots (size of array - 1)
 *   [1] = pointer to CLI process 1's MsgPort (or 0 if slot is free)
 *   [2] = pointer to CLI process 2's MsgPort (or 0 if slot is free)
 *   ...
 * 
 * When a CLI process is created, we find a free slot or expand the array.
 * When a CLI process exits, we clear its slot so it can be reused.
 *
 * IMPORTANT: RootNode must be dynamically allocated because ROM code
 * cannot have writable static data (it's in read-only memory).
 * We use DOSBase->dl_Root to store the pointer to the allocated RootNode.
 */

#define INITIAL_TASK_ARRAY_SIZE 8

/*
 * Helper function to resolve Amiga relative paths to absolute paths.
 * 
 * AmigaOS path resolution rules:
 * - If path contains ':', it's absolute (e.g., "SYS:C/Dir") - no change needed
 * - If path starts with '/', it's relative going UP from current dir (parent)
 * - Otherwise it's relative going DOWN from current dir
 *
 * Parameters:
 *   name - The input path (Amiga format)
 *   resolved - Buffer to store the resolved absolute path (must be at least 256 bytes)
 *
 * Returns:
 *   Pointer to the path to use (either the original name if absolute, or resolved if relative)
 */
static const char *resolve_path_from(BPTR curdir, const char *name, char *resolved)
{
    if (!name || !resolved) return name;
    
    /* ":name" is relative to the root of the current directory's volume
     * (AmigaOS 3.1, probe dos/lockcolon; Fred Fish Seeker locks ":") */
    if (name[0] == ':')
    {
        int i = 0, j;

        if (lxa_dos_lock_volume(curdir, (STRPTR)resolved, 251))
            i = strlen(resolved);
        else
        {
            resolved[i++] = 'S';
            resolved[i++] = 'Y';
            resolved[i++] = 'S';
        }
        for (j = 0; name[j] && i < 255; j++)
            resolved[i++] = name[j];
        resolved[i] = '\0';
        return resolved;
    }

    /* Check if this is an absolute path (contains ':') */
    const char *p = name;
    while (*p) {
        if (*p == ':') return name;  /* Absolute - use as-is */
        p++;
    }
    
    /* It's a relative path - need to resolve against current directory */
    if (!curdir) {
        /* No current directory: the root of the boot volume (probe
         * dos/dotnames; a leading '/' leads nowhere there either) */
        if (strlen(name) > 250)
            name = ":/?";
        strcpy(resolved, "SYS:");
        strcpy(resolved + 4, name);
        return resolved;
    }
    
    /* Get current directory path */
    char curdir_path[256];
    int cur_len = 0;

    if (NameFromLock(curdir, (STRPTR)curdir_path, sizeof(curdir_path)))
        cur_len = strlen(curdir_path);
    /* A name that does not fit, or a directory without one: no object has
     * the name (error 205).  A part of it, or the name alone, would mean
     * another object, the latter one in SYS:. */
    if (!cur_len || cur_len + strlen(name) > 254) {
        strcpy(resolved, "SYS::/?");
        return resolved;
    }
    
    /* Handle leading slashes - each '/' means "go up one level" */
    int up_count = 0;
    BOOL above_root = FALSE;
    while (*name == '/') {
        up_count++;
        name++;
    }
    
    if (up_count > 0) {
        /* Go up 'up_count' levels from current directory */
        for (int i = 0; i < up_count && cur_len > 0; i++) {
            /* Find last '/' or position after ':' */
            int last_slash = -1;
            int colon_pos = -1;
            for (int j = 0; j < cur_len; j++) {
                if (curdir_path[j] == ':') colon_pos = j;
                if (curdir_path[j] == '/') last_slash = j;
            }
            
            if (last_slash > colon_pos && last_slash > 0) {
                /* Remove last component */
                curdir_path[last_slash] = '\0';
                cur_len = last_slash;
            } else if (colon_pos >= 0 && cur_len > colon_pos + 1) {
                /* From a drawer in the root to the root */
                curdir_path[colon_pos + 1] = '\0';
                cur_len = colon_pos + 1;
            } else if (colon_pos >= 0) {
                /* The root has no parent (probe dos/rootparent): a drawer
                 * ":", which no volume can have, gives that error */
                curdir_path[colon_pos + 1] = ':';
                curdir_path[colon_pos + 2] = '\0';
                cur_len = colon_pos + 2;
                above_root = TRUE;
                break;
            }
        }
    }
    
    /* Now combine curdir_path with remaining name */
    if (*name) {
        /* There's more path after the slashes */
        int i;
        /* Check if curdir_path ends with ':' (root) */
        BOOL ends_with_colon = (cur_len > 0 && curdir_path[cur_len - 1] == ':' && !above_root);
        
        /* Copy curdir_path */
        for (i = 0; i < cur_len && i < 255; i++) {
            resolved[i] = curdir_path[i];
        }
        
        /* Add separator if needed */
        if (!ends_with_colon && i < 255) {
            resolved[i++] = '/';
        }
        
        /* Copy remaining name */
        for (int j = 0; name[j] && i < 255; j++) {
            resolved[i++] = name[j];
        }
        resolved[i] = '\0';
    } else {
        /* Just the parent directory(ies) */
        for (int i = 0; curdir_path[i] && i < 255; i++) {
            resolved[i] = curdir_path[i];
        }
        resolved[cur_len < 255 ? cur_len : 255] = '\0';
    }
    
    DPRINTF(LOG_DEBUG, "_dos: resolve_amiga_path() resolved: '%s' -> '%s'\n", name - up_count, resolved);
    return resolved;
}

static int _strnicmp_prefix(const char *s1, const char *s2, int n);

static const char *resolve_amiga_path(const char *name, char *resolved)
{
    struct Process *me = U_getCurrentProcess();

    /* PROGDIR: is the home directory of the process that uses the name (probe
     * dos/progdir).  Without one nothing has this name, for the host neither.
     * Only the first colon ends a device name: the file system finds nothing
     * with another one. */
    if (name && resolved && !_strnicmp_prefix(name, "PROGDIR:", 8) && lxa_dos_is_process(me) && me->pr_HomeDir)
    {
        const char *p;

        name += 8;
        for (p = name; *p; p++)
            if (*p == ':')
                return strcpy(resolved, "SYS::/?");
        return resolve_path_from(me->pr_HomeDir, name, resolved);
    }

    /* a plain task (it may open a disk library) has no current directory */
    return resolve_path_from(lxa_dos_is_process(me) ? me->pr_CurrentDir : 0, name, resolved);
}

/* A name for what is to be made or renamed: one that ends with the parent or the current
 * directory ("", "/", "x//") gets two slashes at its end, so that the host sees
 * that it has no last component (probes dos/roots, dos/slashnames); "x/" keeps its one. */
static const char *resolve_new_path(const char *name, char *resolved)
{
    const char *path = resolve_amiga_path(name, resolved);
    LONG n = strlen(name), r;

    if (path != resolved || (n && name[n - 1] != '/') || (n > 1 && name[n - 2] != '/' && name[n - 2] != ':'))
        return path;
    for (r = strlen(resolved); r > 1 && r < 255 && resolved[r - 1] != ':' &&
                               (resolved[r - 1] != '/' || resolved[r - 2] != '/'); r++)
    {
        resolved[r] = '/';
        resolved[r + 1] = 0;
    }
    return resolved;
}

/* The lock a packet to `port` means: 0 is the root of the handler's volume, a
 * normal value (pr_CurrentDir of a process on the boot volume).  The lock on
 * it stays, so that a directory scan can go on from packet to packet. */
static BPTR lxa_dos_packet_lock(struct MsgPort *port, BPTR lock)
{
    struct lxa_fs_handler *h = lxa_dos_fs_handler(port);

    if (lock || !h)
        return lock;
    if (!h->root)
    {
        struct DosList *vol = (struct DosList *)(g_lxa_volnodes + (h - g_lxa_fs_handlers) * LXA_VOLNODE_SIZE);
        const UBYTE *b = (const UBYTE *)BADDR(vol->dol_Name);
        char name[34];
        LONG i;

        if (b)
        {
            for (i = 0; i < b[0] && i < 32; i++)
                name[i] = b[i + 1];
            name[i++] = ':';
            name[i] = 0;
        }
        else
            strcpy(name, "SYS:");
        h->root = (BPTR)emucall2(EMU_CALL_DOS_LOCK, (ULONG)name, SHARED_LOCK);
    }
    return h->root;
}

/* The object a packet names: a BSTR relative to a lock, whatever stands
 * before a ':' (dos.library passes the name as the program gave it). */
static const char *lxa_dos_packet_path(struct MsgPort *port, BPTR lock, BPTR bname, char *resolved)
{
    const UBYTE *b = (const UBYTE *)BADDR(bname);
    char name[256];
    LONG i, n = b ? b[0] : 0, start = 0;

    for (i = 0; i < n; i++)
    {
        name[i] = b[i + 1];
        if (name[i] == ':' && !start)
            start = i + 1;
    }
    name[n] = 0;
    /* the result may be the name itself, which ends with this function */
    const char *path = resolve_path_from(lxa_dos_packet_lock(port, lock), name + start, resolved);
    if (path != resolved)
        strcpy(resolved, path);
    return resolved;
}

/* a handler fills in the strings of a FileInfoBlock as BSTRs; dos.library
 * makes C strings of them for Examine() and ExNext() */
static VOID lxa_dos_fib_bstr(char *s, LONG size)
{
    LONG n = 0, i;

    while (n < size - 1 && s[n])
        n++;
    for (i = n; i > 0; i--)
        s[i] = s[i - 1];
    s[0] = (char)n;
}

/*
 * A packet a program sent to the file system itself, with PutMsg() or DoPkt()
 * (probe dos/fspacket; Aegis Sonix reads directories that way, Fish
 * asendpacket writes a file).  Results and errors are the ones of the
 * dos.library call that would send the packet; the sender's IoErr() stays.
 */
static VOID lxa_dos_fs_packet(struct DosPacket *dp, struct MsgPort *port)
{
    struct Process *me = U_getCurrentProcess();
    LONG ioerr = lxa_dos_is_process(me) ? me->pr_Result2 : 0;
    LONG res1 = DOSFALSE, res2 = 0;
    char path[256];

    switch (dp->dp_Type)
    {
        case ACTION_IS_FILESYSTEM:
            res1 = DOSTRUE;
            break;

        case ACTION_LOCATE_OBJECT:
            res1 = emucall2(EMU_CALL_DOS_LOCK, (ULONG)lxa_dos_packet_path(port, dp->dp_Arg1, dp->dp_Arg2, path), dp->dp_Arg3);
            if (!res1)
                res2 = emucall1(EMU_CALL_DOS_LASTERROR, 0);
            break;

        case ACTION_FREE_LOCK:
            if (dp->dp_Arg1)
                emucall1(EMU_CALL_DOS_UNLOCK, dp->dp_Arg1);
            res1 = DOSTRUE;
            break;

        case ACTION_COPY_DIR:
            res1 = emucall1(EMU_CALL_DOS_DUPLOCK, (ULONG)lxa_dos_packet_lock(port, dp->dp_Arg1));
            if (!res1)
                res2 = emucall1(EMU_CALL_DOS_LASTERROR, 0);
            break;

        case ACTION_PARENT:
            if (dp->dp_Arg1)        /* else the root: it has none */
            {
                res1 = emucall1(EMU_CALL_DOS_PARENTDIR, dp->dp_Arg1);
                if (!res1)
                    res2 = emucall1(EMU_CALL_DOS_LASTERROR, 0);
            }
            break;

        case ACTION_EXAMINE_OBJECT:
        case ACTION_EXAMINE_NEXT:
        {
            struct FileInfoBlock *fib = (struct FileInfoBlock *)BADDR(dp->dp_Arg2);
            BOOL next = dp->dp_Type == ACTION_EXAMINE_NEXT;

            if (fib && emucall2(next ? EMU_CALL_DOS_EXNEXT : EMU_CALL_DOS_EXAMINE, (ULONG)lxa_dos_packet_lock(port, dp->dp_Arg1), (ULONG)fib))
            {
                lxa_dos_fib_bstr((char *)fib->fib_FileName, sizeof(fib->fib_FileName));
                lxa_dos_fib_bstr((char *)fib->fib_Comment, sizeof(fib->fib_Comment));
                res1 = DOSTRUE;
            }
            else
                res2 = next && fib ? ERROR_NO_MORE_ENTRIES : ERROR_OBJECT_NOT_FOUND;
            break;
        }

        case ACTION_FINDINPUT:
        case ACTION_FINDOUTPUT:
        case ACTION_FINDUPDATE:
        {
            /* the packet types are Open()'s modes */
            struct FileHandle *fh = (struct FileHandle *)BADDR(dp->dp_Arg1);
            struct FileHandle before;
            LONG err;

            if (!fh)
            {
                res2 = ERROR_REQUIRED_ARG_MISSING;
                break;
            }
            before = *fh;
            err = emucall3(EMU_CALL_DOS_OPEN, (ULONG)lxa_dos_packet_path(port, dp->dp_Arg2, dp->dp_Arg3, path), dp->dp_Type, (ULONG)fh);
            if (!err && fh->fh_Func3 == FILE_KIND_REGULAR)
            {
                fh->fh_Arg2 = before.fh_Arg2;
                res1 = DOSTRUE;
            }
            else
            {
                /* (CON:, "*": not this handler's) */
                res2 = !err ? ERROR_OBJECT_NOT_FOUND : fh->fh_Arg2 ? fh->fh_Arg2 : err;
                *fh = before;
            }
            break;
        }

        /* packets for an open file: dp_Arg1 is the handle's fh_Arg1, the
         * host file */
        case ACTION_READ:
        case ACTION_WRITE:
        case ACTION_SEEK:
        case ACTION_END:
        {
            struct FileHandle *fh = (struct FileHandle *)AllocDosObject(DOS_FILEHANDLE, NULL);

            if (!fh)
            {
                res2 = ERROR_NO_FREE_STORE;
                break;
            }
            fh->fh_Func3 = FILE_KIND_REGULAR;
            fh->fh_Type = port;
            fh->fh_Arg1 = dp->dp_Arg1;
            SetIoErr(0);
            if (dp->dp_Type == ACTION_READ)
                res1 = _dos_Read(DOSBase, MKBADDR(fh), (APTR)dp->dp_Arg2, dp->dp_Arg3);
            else if (dp->dp_Type == ACTION_WRITE)
                res1 = _dos_Write(DOSBase, MKBADDR(fh), (CONST APTR)dp->dp_Arg2, dp->dp_Arg3);
            else if (dp->dp_Type == ACTION_SEEK)
                res1 = _dos_Seek(DOSBase, MKBADDR(fh), dp->dp_Arg2, dp->dp_Arg3);
            else
            {
                emucall1(EMU_CALL_DOS_CLOSE, (ULONG)fh);
                res1 = DOSTRUE;
            }
            res2 = IoErr();
            fh->fh_Arg1 = 0;
            FreeDosObject(DOS_FILEHANDLE, fh);
            break;
        }

        case ACTION_INFO:
        case ACTION_DISK_INFO:
        {
            BOOL disk = dp->dp_Type == ACTION_DISK_INFO;
            BPTR id = disk ? dp->dp_Arg1 : dp->dp_Arg2;

            if (id && emucall2(EMU_CALL_DOS_INFO, (ULONG)lxa_dos_packet_lock(port, disk ? 0 : dp->dp_Arg1), (ULONG)BADDR(id)))
                res1 = DOSTRUE;
            else
                res2 = ERROR_OBJECT_NOT_FOUND;
            break;
        }

        default:
            res2 = ERROR_ACTION_NOT_KNOWN;
            break;
    }
    SetIoErr(ioerr);
    lxa_dos_reply_packet(dp, port, res1, res2);
}

static BOOL tag_exists(Tag tag, const struct TagItem *tags)
{
    return tags && FindTagItem(tag, (struct TagItem *)tags) != NULL;
}

struct InternalExAllControl
{
    struct ExAllControl eac;
    struct FileInfoBlock *fib;
    BOOL pending;           /* fib holds an entry that did not fit last time */
};

static ULONG exall_fixed_size(LONG data)
{
    switch (data)
    {
        case ED_NAME:
            return offsetof(struct ExAllData, ed_Type);

        case ED_TYPE:
            return offsetof(struct ExAllData, ed_Size);

        case ED_SIZE:
            return offsetof(struct ExAllData, ed_Prot);

        case ED_PROTECTION:
            return offsetof(struct ExAllData, ed_Days);

        case ED_DATE:
            return offsetof(struct ExAllData, ed_Comment);

        case ED_COMMENT:
            return offsetof(struct ExAllData, ed_OwnerUID);

        case ED_OWNER:
            return sizeof(struct ExAllData);
    }

    return 0;
}

static LONG bstr_to_cstr(BPTR bstr, STRPTR buf, LONG len)
{
    UBYTE *src;
    LONG copy_len;

    if (!bstr || !buf || len <= 0)
        return FALSE;

    src = (UBYTE *)BADDR(bstr);
    if (!src)
        return FALSE;

    copy_len = src[0];
    if (copy_len >= len)
        copy_len = len - 1;

    CopyMem(src + 1, buf, (ULONG)copy_len);
    buf[copy_len] = '\0';

    return TRUE;
}

/* GetProgramName()/GetPrompt()/GetCurrentDirName() (AmigaOS 3.1, verified on
 * the reference): copy at most len-1 characters, set ERROR_LINE_TOO_LONG when
 * the string does not fit with room to spare (strlen >= len-1), and return
 * DOSTRUE either way.  A zero-length buffer is left untouched. */
static LONG bstr_copy_to_cstr(BPTR bstr, STRPTR buf, LONG len)
{
    UBYTE *src;
    LONG src_len;
    LONG copy_len;

    if (!buf)
        return FALSE;

    if (len <= 0)
    {
        SetIoErr(ERROR_LINE_TOO_LONG);
        return DOSTRUE;
    }

    buf[0] = '\0';

    if (!bstr)
        return FALSE;

    src = (UBYTE *)BADDR(bstr);
    if (!src)
        return FALSE;

    src_len = src[0];
    copy_len = src_len;
    if (copy_len > len - 1)
        copy_len = len - 1;

    CopyMem(src + 1, buf, (ULONG)copy_len);
    buf[copy_len] = '\0';

    if (src_len >= len - 1)
        SetIoErr(ERROR_LINE_TOO_LONG);

    return DOSTRUE;
}

/* SetProgramName()/SetPrompt()/SetCurrentDirName(): the string is truncated to
 * the capacity of the CLI buffer; the call always succeeds (AmigaOS 3.1). */
static LONG bstr_set_from_cstr(BPTR bstr, CONST_STRPTR src)
{
    UBYTE *dst;
    ULONG alloc_size;
    LONG max_len;
    LONG len = 0;

    if (!src)
        src = (CONST_STRPTR)"";

    if (!bstr)
        return FALSE;

    dst = (UBYTE *)BADDR(bstr);
    if (!dst)
        return FALSE;

    /* buffers come from AllocVec(capacity + 2): the size is stored in front */
    alloc_size = *(((ULONG *)dst) - 1);
    if (alloc_size < 6)
        return FALSE;

    max_len = (LONG)alloc_size - 6;
    if (max_len > 255)
        max_len = 255;

    while (src[len] != '\0' && len < max_len)
        len++;

    dst[0] = (UBYTE)len;
    CopyMem((APTR)src, dst + 1, (ULONG)len);
    dst[len + 1] = '\0';

    return DOSTRUE;
}

/* a CLI's string for another CLI; one that is missing changes nothing */
static __attribute__((noinline)) void lxa_dos_inherit_bstr(BPTR to, BPTR from)
{
    char buf[256];

    if (bstr_to_cstr(from, (STRPTR)buf, sizeof(buf)))
        bstr_set_from_cstr(to, (CONST_STRPTR)buf);
}

static void lxa_dos_clear_bstr(BPTR bstr)
{
    UBYTE *ptr = (UBYTE *)BADDR(bstr);

    if (!ptr)
        return;

    ptr[0] = 0;
    ptr[1] = '\0';
}

static LONG lock_to_path(BPTR lock, STRPTR buffer, LONG len)
{
    if (!lock || !buffer || len <= 0)
        return FALSE;

    return emucall3(EMU_CALL_DOS_NAMEFROMLOCK, (ULONG)lock, (ULONG)buffer, (ULONG)len);
}

static void sync_cli_setname_from_lock(struct CommandLineInterface *cli, BPTR lock)
{
    UBYTE path[256];

    if (!cli)
        return;

    if (!lock)
    {
        bstr_set_from_cstr(cli->cli_SetName, (CONST_STRPTR)"");
        return;
    }

    if (lock_to_path(lock, (STRPTR)path, sizeof(path)))
        bstr_set_from_cstr(cli->cli_SetName, (CONST_STRPTR)path);
    else
        bstr_set_from_cstr(cli->cli_SetName, (CONST_STRPTR)"");
}

/* Initialize the RootNode and TaskArray if not already done.
 * Uses DOSBase->dl_Root to store the RootNode (allocated in RAM).
 * Returns the RootNode pointer, or NULL on failure. */
static struct RootNode *initRootNode(void)
{
    struct RootNode *rootNode;
    ULONG *taskArray;
    struct DosInfo *dosInfo;

    /* Check if already initialized - DOSBase->dl_Root will be non-NULL */
    if (DOSBase && DOSBase->dl_Root)
        return DOSBase->dl_Root;
    
    DPRINTF(LOG_DEBUG, "_dos: initRootNode() initializing RootNode\n");
    
    /* Allocate RootNode in RAM (not ROM static!) */
    rootNode = (struct RootNode *)AllocMem(sizeof(struct RootNode), MEMF_CLEAR | MEMF_PUBLIC);
    if (!rootNode)
    {
        LPRINTF(LOG_ERROR, "_dos: initRootNode() failed to allocate RootNode\n");
        return NULL;
    }

    /* Allocate initial TaskArray */
    taskArray = (ULONG *)AllocMem((INITIAL_TASK_ARRAY_SIZE + 1) * sizeof(ULONG), MEMF_CLEAR | MEMF_PUBLIC);
    if (!taskArray)
    {
        LPRINTF(LOG_ERROR, "_dos: initRootNode() failed to allocate TaskArray\n");
        FreeMem(rootNode, sizeof(struct RootNode));
        return NULL;
    }

    taskArray[0] = INITIAL_TASK_ARRAY_SIZE;  /* Max slots */
    /* Slots 1..INITIAL_TASK_ARRAY_SIZE are already 0 (free) due to MEMF_CLEAR */

    dosInfo = (struct DosInfo *)AllocMem(sizeof(struct DosInfo), MEMF_CLEAR | MEMF_PUBLIC);
    if (!dosInfo)
    {
        LPRINTF(LOG_ERROR, "_dos: initRootNode() failed to allocate DosInfo\n");
        FreeMem(taskArray, (INITIAL_TASK_ARRAY_SIZE + 1) * sizeof(ULONG));
        FreeMem(rootNode, sizeof(struct RootNode));
        return NULL;
    }

    InitSemaphore(&dosInfo->di_DevLock);
    InitSemaphore(&dosInfo->di_EntryLock);
    InitSemaphore(&dosInfo->di_DeleteLock);
    rootNode->rn_Info = MKBADDR(dosInfo);

    rootNode->rn_TaskArray = MKBADDR(taskArray);
    
    /* Initialize the MinList for CLI processes */
    rootNode->rn_CliList.mlh_Head = (struct MinNode *)&rootNode->rn_CliList.mlh_Tail;
    rootNode->rn_CliList.mlh_Tail = NULL;
    rootNode->rn_CliList.mlh_TailPred = (struct MinNode *)&rootNode->rn_CliList.mlh_Head;
    
    /* Link to DOSBase */
    if (DOSBase)
        DOSBase->dl_Root = rootNode;

    if (taskArray)
    {
        struct Process *me = U_getCurrentProcess();
        if (me && IS_PROCESS(me) && me->pr_TaskNum > 0 && (ULONG)me->pr_TaskNum <= INITIAL_TASK_ARRAY_SIZE)
            taskArray[me->pr_TaskNum] = (ULONG)&me->pr_MsgPort;
    }

    DPRINTF(LOG_DEBUG, "_dos: initRootNode() done, rootNode=0x%08lx, taskArray=0x%08lx\n", rootNode, taskArray);
    
    return rootNode;
}

/*
 * Allocate a CLI task number from the TaskArray.
 * Returns the task number (1..n) or 0 on failure.
 */
static LONG allocTaskNum(struct Process *process)
{
    struct RootNode *rootNode = initRootNode();
    if (!rootNode)
        return 0;
    
    ULONG *taskArray = (ULONG *)BADDR(rootNode->rn_TaskArray);
    if (!taskArray)
        return 0;

    {
        struct Process *current = U_getCurrentProcess();

        if (current && IS_PROCESS(current) && current->pr_TaskNum > 0 &&
            (ULONG)current->pr_TaskNum <= taskArray[0] && taskArray[current->pr_TaskNum] == 0)
        {
            taskArray[current->pr_TaskNum] = (ULONG)&current->pr_MsgPort;
        }
    }
    
    ULONG maxSlots = taskArray[0];
    
    Disable();
    
    /* Find a free slot */
    for (ULONG i = 1; i <= maxSlots; i++)
    {
        if (taskArray[i] == 0)
        {
            /* Found a free slot */
            taskArray[i] = (ULONG)&process->pr_MsgPort;
            Enable();
            DPRINTF(LOG_DEBUG, "_dos: allocTaskNum() assigned slot %lu to process 0x%08lx\n", i, process);
            return (LONG)i;
        }
    }
    
    Enable();
    
    /* No free slot - need to expand the array */
    DPRINTF(LOG_DEBUG, "_dos: allocTaskNum() no free slot, expanding from %lu\n", maxSlots);
    
    ULONG newMaxSlots = maxSlots + INITIAL_TASK_ARRAY_SIZE;
    ULONG *newTaskArray = (ULONG *)AllocMem((newMaxSlots + 1) * sizeof(ULONG), MEMF_CLEAR | MEMF_PUBLIC);
    if (!newTaskArray)
    {
        LPRINTF(LOG_ERROR, "_dos: allocTaskNum() failed to allocate expanded TaskArray\n");
        return 0;
    }
    
    /* Copy old entries */
    newTaskArray[0] = newMaxSlots;
    for (ULONG i = 1; i <= maxSlots; i++)
        newTaskArray[i] = taskArray[i];
    
    /* Assign the new slot */
    ULONG newSlot = maxSlots + 1;
    newTaskArray[newSlot] = (ULONG)&process->pr_MsgPort;
    
    /* Replace the array */
    Disable();
    rootNode->rn_TaskArray = MKBADDR(newTaskArray);
    Enable();
    
    /* Free old array */
    FreeMem(taskArray, (maxSlots + 1) * sizeof(ULONG));
    
    DPRINTF(LOG_DEBUG, "_dos: allocTaskNum() expanded to %lu slots, assigned slot %lu\n", newMaxSlots, newSlot);
    return (LONG)newSlot;
}

/*
 * Free a CLI task number, making it available for reuse.
 */
static void freeTaskNum(LONG taskNum)
{
    DPRINTF(LOG_DEBUG, "_dos: freeTaskNum(%ld) called\n", taskNum);
    
    if (taskNum <= 0)
        return;
    
    /* Get RootNode from DOSBase */
    if (!DOSBase || !DOSBase->dl_Root)
    {
        LPRINTF(LOG_ERROR, "_dos: freeTaskNum() DOSBase=0x%08lx, dl_Root=0x%08lx\n", 
                (ULONG)DOSBase, DOSBase ? (ULONG)DOSBase->dl_Root : 0);
        return;
    }
    
    struct RootNode *rootNode = DOSBase->dl_Root;
    ULONG *taskArray = (ULONG *)BADDR(rootNode->rn_TaskArray);
    if (!taskArray)
    {
        LPRINTF(LOG_ERROR, "_dos: freeTaskNum() taskArray is NULL\n");
        return;
    }
    
    ULONG maxSlots = taskArray[0];
    if ((ULONG)taskNum > maxSlots)
    {
        LPRINTF(LOG_ERROR, "_dos: freeTaskNum() taskNum %ld > maxSlots %lu\n", taskNum, maxSlots);
        return;
    }
    
    DPRINTF(LOG_DEBUG, "_dos: freeTaskNum() clearing slot %ld (was 0x%08lx)\n", taskNum, taskArray[taskNum]);
    
    Disable();
    taskArray[taskNum] = 0;  /* Mark slot as free */
    Enable();
    
    DPRINTF(LOG_DEBUG, "_dos: freeTaskNum() freed slot %ld\n", taskNum);
}

#if 0
struct DosLibrary * __g_lxa_dos_InitLib    ( register struct DosLibrary *dosb    __asm("d0"),
                                                      register BPTR               seglist __asm("a0"),
                                                      register struct ExecBase   *sysb    __asm("a6"));
struct DosLibrary * __g_lxa_dos_OpenLib    ( register struct DosLibrary *dosb    __asm("a6"));
BPTR                __g_lxa_dos_CloseLib   ( register struct DosLibrary *dosb    __asm("a6"));
BPTR                __g_lxa_dos_ExpungeLib ( register struct DosLibrary *dosb    __asm("a6"));
ULONG                        __g_lxa_dos_ExtFuncLib ( void );
#endif

struct DosLibrary * __g_lxa_dos_InitLib    ( register struct DosLibrary *dosb    __asm("d0"),
                                                      register BPTR               seglist __asm("a0"),
                                                      register struct ExecBase   *sysb    __asm("a6"))
{
    (void)seglist;
    (void)sysb;

    DPRINTF (LOG_DEBUG, "_dos: InitLib() called\n");

    DOSBase = dosb;

    dosb->dl_Root = NULL;
    dosb->dl_Errors = NULL;
    dosb->dl_TimeReq = NULL;
    dosb->dl_UtilityBase = NULL;
    dosb->dl_IntuitionBase = NULL;

    if (!initRootNode())
        return NULL;

    /* the BCPL global vector (Phase 239) */
    if (!lxa_bcpl_init(dosb))
        return NULL;

    if (!lxa_dos_host_console_port())
        return NULL;

    return dosb;
}

struct DosLibrary * __g_lxa_dos_OpenLib ( register struct DosLibrary  *DosLibrary __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_dos: OpenLib() called\n");
    DosLibrary->dl_lib.lib_OpenCnt++;
    DosLibrary->dl_lib.lib_Flags &= ~LIBF_DELEXP;
    return DosLibrary;
}

BPTR __g_lxa_dos_CloseLib ( register struct DosLibrary  *dosb __asm("a6"))
{
#if 0
 ExecBase->exb_LibNode.lib_OpenCnt--;

 if(!ExecBase->exb_LibNode.lib_OpenCnt)
  {
   if(ExecBase->exb_LibNode.lib_Flags & LIBF_DELEXP)
    {
     return( ExpungeLib(ExecBase) );
    }
  }
#endif

    return 0;
}

BPTR __g_lxa_dos_ExpungeLib ( register struct DosLibrary  *dosb      __asm("a6"))
{
#if 0
 struct ExecBase *ExecBase = exb;
 BPTR seglist;

 if(!ExecBase->exb_LibNode.lib_OpenCnt)
  {
   ULONG negsize, possize, fullsize;
   UBYTE *negptr = (UBYTE *) ExecBase;

   seglist = ExecBase->exb_SegList;

   Remove((struct Node *)ExecBase);

   L_CloseLibs();

   negsize  = ExecBase->exb_LibNode.lib_NegSize;
   possize  = ExecBase->exb_LibNode.lib_PosSize;
   fullsize = negsize + possize;
   negptr  -= negsize;

   FreeMem(negptr, fullsize);

   #ifdef __MAXON__
   CleanupModules();
   #endif

   return(seglist);
  }

 ExecBase->exb_LibNode.lib_Flags |= LIBF_DELEXP;
#endif
    return 0;
}

ULONG __g_lxa_dos_ExtFuncLib(void)
{
    PRIVATE_FUNCTION_ERROR("_dos", "ExtFuncLib");
    return 0;
}

/*
 * CON:/RAW: handler support structures and functions
 */

/* Case-insensitive string prefix comparison (like strncasecmp but simpler) */
static int _strnicmp_prefix(const char *s1, const char *s2, int n)
{
    for (int i = 0; i < n; i++) {
        char c1 = s1[i];
        char c2 = s2[i];
        /* Convert to uppercase */
        if (c1 >= 'a' && c1 <= 'z') c1 -= 32;
        if (c2 >= 'a' && c2 <= 'z') c2 -= 32;
        if (c1 != c2) return 1;
        if (c1 == '\0') return 0;
    }
    return 0;
}

/*
 * A parsed CON:/RAW: specification: "CON:x/y/w/h/title/option/option...",
 * see parse_con_path().
 */
#define CO_CLOSE     (1<<0)
#define CO_SIMPLE    (1<<1)
#define CO_NOSIZE    (1<<2)
#define CO_NODRAG    (1<<3)
#define CO_NODEPTH   (1<<4)
#define CO_BACKDROP  (1<<5)
#define CO_NOBORDER  (1<<6)
#define CO_INACTIVE  (1<<7)
#define CO_AUTO      (1<<8)     /* the window opens when it is needed */
#define CO_WAIT      (1<<9)     /* it stays after the last Close() */
#define CO_SCREEN    (1<<10)

#define CON_FULL_HEIGHT (-1)

struct ConSpec {
    WORD           box[4];      /* x, y, width, height */
    WORD           alt[4];      /* the zoom box, the first `alts' fields of it */
    WORD           alts;
    BOOL           has_alt;
    BOOL           is_raw;
    UWORD          options;
    struct Window *window;      /* WINDOW: the program's own */
    char           title[128];
    char           screen[MAXPUBSCREENNAME + 1];
};

/* Structure to hold CON: window state - stored in fh_Arg1 */
struct ConHandle {
    struct ConHandle *ch_Next;        /* in g_con_windows */
    LONG              ch_Handles;     /* open file handles: the last one closes the window */
    struct SignalSemaphore ch_Lock;   /* for ch_Window and what goes with it, see con_enter() */
    LONG              ch_Busy;        /* calls that use the window */
    struct Process   *ch_Watcher;     /* see con_watcher() */
    BOOL              ch_Gone;        /* it, or the last packet, frees this */
    struct Window    *ch_Window;      /* Intuition window; NULL: AUTO, and not open now */
    struct IOStdReq  *ch_IORequest;   /* Console device IORequest */
    struct MsgPort   *ch_MsgPort;     /* its reply port; I/O uses con_io() */
    BOOL              ch_RawMode;     /* TRUE for RAW:, FALSE for CON: */
    struct ConSpec    ch_Spec;        /* (Intuition keeps a pointer to the title) */
    WORD              ch_Zoom[4];     /* WA_Zoom box (Intuition keeps the pointer) */
    WORD              ch_Packets;     /* under way, under Forbid(): it is not freed before they are done */
    LONG              ch_LineLen;     /* the rest of a line that was read in part, or what was
                                         typed in a window that has closed since */
    char              ch_Line[512];
    struct MsgPort    ch_Port;        /* the window's handler port (fh_Type):
                                         packets are answered in
                                         lxa_dos_try_handle_special_port() */
};

static BOOL con_enter(struct ConHandle *ch);
static void con_leave(struct ConHandle *ch);
static void con_free(struct ConHandle *ch);
static void con_set_mode(struct ConHandle *ch, LONG mode);

static struct ConHandle *g_con_windows = NULL;  /* every open one; under Forbid() */

/* ln_Name of every console handler port: identifies them in PutMsg() */
static const char lxa_con_port_name[] = "CON";

/* a packet to a CON:/RAW: window's handler port (probe dos/conpkt) */
static BOOL lxa_dos_con_port_packet(struct MsgPort *port, struct Message *message)
{
    struct DosPacket *dp;
    LONG res1 = DOSFALSE;
    LONG res2 = 0;

    if (!port || port->mp_Node.ln_Name != (char *)lxa_con_port_name)
        return FALSE;
    {
        /* a CON:/RAW: window's handler (probe dos/conpkt) */
        struct ConHandle *ch = (struct ConHandle *)((UBYTE *)port - offsetof(struct ConHandle, ch_Port));
        struct FileHandle *tfh;
        struct Process *pme = U_getCurrentProcess();

        dp = message ? lxa_dos_packet_from_message(message) : NULL;
        if (!dp)
        {
            if (message && message->mn_ReplyPort)
                ReplyMsg(message);
            return TRUE;
        }
        Forbid();
        ch->ch_Packets++;
        Permit();
        switch (dp->dp_Type)
        {
            case ACTION_READ:
            case ACTION_WRITE:
            case ACTION_WAIT_CHAR:
                tfh = (struct FileHandle *)AllocDosObject(DOS_FILEHANDLE, NULL);
                if (!tfh)
                {
                    res2 = ERROR_NO_FREE_STORE;
                    break;
                }
                tfh->fh_Func3 = FILE_KIND_CON;
                tfh->fh_Type = port;
                tfh->fh_Arg1 = (LONG)ch;
                if (dp->dp_Type == ACTION_READ)
                    res1 = _dos_Read(DOSBase, MKBADDR(tfh), (APTR)dp->dp_Arg2, dp->dp_Arg3);
                else if (dp->dp_Type == ACTION_WRITE)
                    res1 = _dos_Write(DOSBase, MKBADDR(tfh), (CONST APTR)dp->dp_Arg2, dp->dp_Arg3);
                else
                    res1 = _dos_WaitForChar(DOSBase, MKBADDR(tfh), dp->dp_Arg1);
                res2 = pme ? pme->pr_Result2 : 0;
                tfh->fh_Arg1 = 0;
                FreeDosObject(DOS_FILEHANDLE, tfh);
                break;
            case ACTION_SCREEN_MODE:
                con_set_mode(ch, dp->dp_Arg1 ? 1 : 0);
                res1 = DOSTRUE;
                break;
            case ACTION_DISK_INFO:
            {
                struct InfoData *id = (struct InfoData *)BADDR(dp->dp_Arg1);
                if (!con_enter(ch))
                {
                    res2 = ERROR_NO_FREE_STORE;
                    break;
                }
                if (id)     /* the program gets the window's address: it does not close
                             * and open any more (probe dos/conauto) */
                    ch->ch_Spec.options &= ~CO_AUTO;
                con_leave(ch);
                if (id)
                {
                    UBYTE *b = (UBYTE *)id;
                    ULONG k;

                    for (k = 0; k < sizeof(*id); k++)
                        b[k] = 0;
                    id->id_DiskState = ID_VALIDATED;
                    id->id_DiskType = ch->ch_RawMode ? 0x52415700 : 0x434f4e00;   /* 'RAW\0' / 'CON\0' */
                    id->id_VolumeNode = (BPTR)ch->ch_Window;
                    id->id_InUse = (LONG)ch->ch_IORequest;
                    res1 = DOSTRUE;
                }
                break;
            }
            case ACTION_IS_FILESYSTEM:
                res1 = DOSFALSE;
                break;
            default:
                res2 = ERROR_ACTION_NOT_KNOWN;
                break;
        }
        Forbid();
        ch->ch_Packets--;
        if (ch->ch_Gone && !ch->ch_Watcher)     /* the user or the last Close() has closed it meanwhile */
            con_free(ch);
        Permit();
        _dos_ReplyPkt(DOSBase, dp, res1, res2);
        return TRUE;
    }
}

/* a field of the box: a number and nothing behind it, else 0 (AmigaOS 3.1,
 * probe dos/conbox); *p goes on behind the field and its slash */
static WORD con_number(const char **p)
{
    const char *s = *p;
    BOOL minus;
    LONG v = 0;

    while (*s == ' ' || *s == '\t')
        s++;
    minus = *s == '-';
    if (minus)
        s++;
    while (*s >= '0' && *s <= '9')
        v = v * 10 + (*s++ - '0');
    if (*s && *s != '/')
        v = 0;
    while (*s && *s != '/')
        s++;
    *p = *s ? s + 1 : s;
    return (WORD)(minus ? -v : v);
}

static struct Window *con_address(const char *s)
{
    ULONG v = 0;

    if (*s == ' ')
        s++;
    if (s[0] == '0' && (s[1] | 0x20) == 'x')
        s += 2;
    for (;; s++) {
        UBYTE c = *s | 0x20;

        if (*s >= '0' && *s <= '9')
            v = (v << 4) + (*s - '0');
        else if (c >= 'a' && c <= 'f')
            v = (v << 4) + (c - 'a' + 10);
        else
            return (struct Window *)v;
    }
}

/*
 * What AmigaOS 3.1 makes of a CON:/RAW: name (probes dos/conbox, conoptions).
 * An empty field of the box is 0; "CON:" alone is 0/0/<screen width>/100,
 * titled "AmigaDOS".  An option is what a field begins with, in upper or lower
 * case, of several the last one wins, and what is unknown is ignored.  ALT takes
 * the next fields as the zoom box ("ALTx/y/w/h"), and SCREEN all the rest as the
 * name of its screen, in which later options are found all the same.
 */
static void parse_con_path(const char *path, struct ConSpec *cs)
{
    static const struct { char name[10]; UWORD set, clear; } options[] = {
        {"CLOSE", CO_CLOSE, 0}, {"NOCLOSE", 0, CO_CLOSE}, {"SIMPLE", CO_SIMPLE, 0}, {"SMART", 0, CO_SIMPLE},
        {"NOSIZE", CO_NOSIZE, 0}, {"NODRAG", CO_NODRAG, 0}, {"NODEPTH", CO_NODEPTH, 0},
        {"BACKDROP", CO_BACKDROP, 0}, {"NOBORDER", CO_NOBORDER, 0}, {"INACTIVE", CO_INACTIVE, 0},
        {"AUTO", CO_AUTO | CO_CLOSE, 0}, {"WAIT", CO_WAIT, 0}};
    const char *p = path + 4;
    UWORD i, n;

    memset(cs, 0, sizeof(*cs));
    cs->options = CO_SIMPLE;
    cs->is_raw = !_strnicmp_prefix(path, "RAW:", 4);
    if (!*p) {
        cs->box[3] = 100;
        strcpy(cs->title, "AmigaDOS");
        return;
    }

    for (i = 0; i < 4; i++)
        cs->box[i] = *p ? con_number(&p) : i == 3 ? CON_FULL_HEIGHT : 0;
    for (n = 0; *p && *p != '/'; p++)
        if (n < sizeof(cs->title) - 1)
            cs->title[n++] = *p;

    while (*p) {
        p++;            /* the slash */
        for (i = 0; i < sizeof(options) / sizeof(options[0]); i++)
            if (!_strnicmp_prefix(p, options[i].name, strlen(options[i].name)))
                cs->options = (cs->options | options[i].set) & ~options[i].clear;
        if (!_strnicmp_prefix(p, "ALT", 3)) {
            p += 3;
            cs->has_alt = TRUE;
            for (cs->alts = 0; cs->alts < 4 && *p; cs->alts++)
                cs->alt[cs->alts] = con_number(&p);
            if (p[-1] == '/')
                p--;
        } else if (!_strnicmp_prefix(p, "SCREEN", 6)) {
            const char *name = p + (p[6] == ' ' ? 7 : 6);

            cs->options |= CO_SCREEN;
            for (n = 0; name[n] && n < sizeof(cs->screen) - 1; n++)
                cs->screen[n] = name[n];
            cs->screen[n] = 0;
        } else if (!_strnicmp_prefix(p, "WINDOW", 6))
            cs->window = con_address(p + 6);
        while (*p && *p != '/')
            p++;
    }
}

/* the public screen for the window: Workbench, or with SCREEN the one of that
 * name, with "*" the frontmost one, and the default one if there is none (probe
 * dos/conscreen) */
static struct Screen *con_screen(struct IntuitionBase *IntuitionBase, const struct ConSpec *cs)
{
    const char *name = cs->options & CO_SCREEN ? cs->screen : "Workbench";
    struct Screen *scr = NULL;
    struct Node *n;

    if (name[0] == '*' && !name[1]) {
        char front[MAXPUBSCREENNAME + 1];

        front[0] = 0;
        for (n = LockPubScreenList()->lh_Head; n->ln_Succ; n = n->ln_Succ)
            if (((struct PubScreenNode *)n)->psn_Screen == IntuitionBase->FirstScreen)
                strcpy(front, n->ln_Name);
        UnlockPubScreenList();
        scr = LockPubScreen((STRPTR)front);
    } else if (name[0])
        scr = LockPubScreen((STRPTR)name);
    return scr ? scr : LockPubScreen(NULL);
}

/* WINDOW: only an address where there is a window counts (probe dos/conownwin) */
static BOOL con_is_window(struct IntuitionBase *IntuitionBase, const struct Window *window)
{
    ULONG lock = LockIBase(0);
    struct Screen *s;
    struct Window *w = NULL;

    for (s = IntuitionBase->FirstScreen; s && !w; s = s->NextScreen)
        for (w = s->FirstWindow; w && w != window; w = w->NextWindow)
            ;
    UnlockIBase(lock);
    return w != NULL;
}

/* opens the window of a console that has none */
static struct Window *con_open_window(struct IntuitionBase *IntuitionBase, struct ConHandle *ch)
{
    const struct ConSpec *cs = &ch->ch_Spec;
    struct Screen *scr = con_screen(IntuitionBase, cs);
    struct Window *window;
    struct NewWindow nw;
    struct TagItem tags[3];
    WORD sw, sh, i;

    if (!scr)
        return NULL;
    sw = scr->Width;
    sh = scr->Height;
    memset(&nw, 0, sizeof(nw));

    /* Geometry (probe dos/conbox): no width means the screen width, the height
     * is at least 50, a window wider than 80 can shrink to 80, and the window is
     * moved (then shrunk) to fit on the screen. */
    nw.LeftEdge = cs->box[0] < 0 ? 0 : cs->box[0];
    nw.TopEdge = cs->box[1] < 0 ? 0 : cs->box[1];
    nw.Width = cs->box[2] <= 0 ? sw : cs->box[2];
    nw.Height = cs->box[3] < 0 ? sh : cs->box[3] < 50 ? 50 : cs->box[3];
    nw.MinWidth = nw.Width < 80 ? nw.Width : 80;
    nw.MinHeight = 50;
    if (nw.Width > sw)
        nw.Width = sw;
    if (nw.Height > sh)
        nw.Height = sh;
    if (nw.LeftEdge > sw - nw.Width)
        nw.LeftEdge = sw - nw.Width;
    if (nw.TopEdge > sh - nw.Height)
        nw.TopEdge = sh - nw.Height;

    nw.BlockPen = 1;
    /* default: drag, depth and size gadget, no close gadget, simple
     * refresh, activated; console.device gets the window's input */
    nw.Flags = cs->options & CO_SIMPLE ? WFLG_SIMPLE_REFRESH : (WFLG_SMART_REFRESH | WFLG_NOCAREREFRESH);
    if (!(cs->options & CO_INACTIVE))
        nw.Flags |= WFLG_ACTIVATE;
    if (cs->options & CO_BACKDROP) {
        nw.Flags |= WFLG_BACKDROP;          /* and no gadget but the close gadget */
    } else {
        if (!(cs->options & CO_NOSIZE))
            nw.Flags |= WFLG_SIZEGADGET;
        if (!(cs->options & CO_NODRAG))
            nw.Flags |= WFLG_DRAGBAR;
        if (!(cs->options & CO_NODEPTH))
            nw.Flags |= WFLG_DEPTHGADGET;
    }
    if (cs->options & CO_CLOSE)
        nw.Flags |= WFLG_CLOSEGADGET;
    if (cs->options & CO_NOBORDER)
        nw.Flags |= WFLG_BORDERLESS;
    /* a borderless window gets an empty title (AmigaOS 3.1) */
    nw.Title = (UBYTE *)(cs->options & CO_NOBORDER ? "" : cs->title);
    nw.MaxWidth = nw.MaxHeight = (UWORD)~0;
    nw.Type = PUBLICSCREEN;

    /* a sizeable window has a zoom gadget: the ALT box, where it says nothing
     * the window's own, or the screen */
    ch->ch_Zoom[0] = ch->ch_Zoom[1] = 0;
    ch->ch_Zoom[2] = sw;
    ch->ch_Zoom[3] = sh;
    if (cs->has_alt)
        for (i = 0; i < 4; i++)
            ch->ch_Zoom[i] = i < cs->alts ? cs->alt[i] : (&nw.LeftEdge)[i];
    tags[0].ti_Tag = WA_PubScreen;
    tags[0].ti_Data = (ULONG)scr;
    tags[1].ti_Tag = nw.Flags & WFLG_SIZEGADGET ? WA_Zoom : TAG_IGNORE;
    tags[1].ti_Data = (ULONG)ch->ch_Zoom;
    tags[2].ti_Tag = TAG_DONE;

    window = OpenWindowTagList(&nw, tags);
    UnlockPubScreen(NULL, scr);
    return window;
}

/* closes the unit and the window, with ch_Lock held; what was typed stays (probe dos/conauto) */
static void con_close(struct ConHandle *ch, BOOL window)
{
    struct IntuitionBase *IntuitionBase;

    if (!ch->ch_Window)
        return;
    if (ch->ch_IORequest) {
        if (ch->ch_IORequest->io_Unit) {
            /* closed by the program: its address may be another window's now */
            window = window && _console_HasWindow(ch->ch_IORequest);
            Forbid();
            ch->ch_LineLen += _console_TakeInput(ch->ch_IORequest, ch->ch_Line + ch->ch_LineLen,
                                                 sizeof(ch->ch_Line) - ch->ch_LineLen);
            Permit();
            CloseDevice((struct IORequest *)ch->ch_IORequest);
        }
        DeleteIORequest((struct IORequest *)ch->ch_IORequest);
        ch->ch_IORequest = NULL;
    }
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 0);
    if (IntuitionBase) {
        if (window)
            CloseWindow(ch->ch_Window); /* also the program's own (WINDOW) */
        CloseLibrary((struct Library *)IntuitionBase);
    }
    ch->ch_Window = NULL;
    ch->ch_Spec.window = NULL;
}

/* an AUTO window closes when the user ends the input and nobody reads: with ch_Lock held */
static void con_auto_close(struct ConHandle *ch)
{
    if (ch->ch_Window && (ch->ch_Spec.options & CO_AUTO) && !ch->ch_Busy &&
        _console_InputEnded(ch->ch_IORequest, FALSE))
        con_close(ch, TRUE);
}

/* or leaves that to the last packet: then under Forbid(), with ch_Gone set and no watcher */
static void con_free(struct ConHandle *ch)
{
    if (ch->ch_Packets)
        return;
    if (ch->ch_MsgPort)
        DeleteMsgPort(ch->ch_MsgPort);
    FreeMem(ch, sizeof(struct ConHandle));
}

/* takes it off the list, under Forbid(): nobody gets another handle on it */
static void con_unlink(struct ConHandle *ch)
{
    struct ConHandle **link;

    for (link = &g_con_windows; *link; link = &(*link)->ch_Next)
        if (*link == ch) {
            *link = ch->ch_Next;
            break;
        }
}

/*
 * The process that closes a window for the user, as 3.1's handler does (which has
 * one, "CON", for each console): an AUTO window while no program is in a call, and
 * one with WAIT after the last Close().  It is there as long as there is such a
 * window, and frees the console if that has gone meanwhile.
 * It hears of each end of the input once.  If a call is under way then, that call
 * closes the window in con_leave(); if handles are open, the last Close() does.
 */
static void con_watcher(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    struct ConHandle *ch = (struct ConHandle *)me->pr_Task.tc_UserData;
    BOOL ended;

    for (;;) {
        ObtainSemaphore(&ch->ch_Lock);
        con_auto_close(ch);
        ended = ch->ch_Window && _console_InputEnded(ch->ch_IORequest, TRUE);
        Forbid();
        /* the last Close() has left the console to this process, and its window is
         * to go, or has gone in con_auto_close() (probe dos/conmemory) */
        if ((ended || !ch->ch_Window) && ch->ch_Handles == 0 && !ch->ch_Busy && !ch->ch_Gone) {
            con_unlink(ch);
            ch->ch_Gone = TRUE;
            Permit();
            con_close(ch, TRUE);
            Forbid();
        }
        if (ch->ch_Gone ||
            (ch->ch_Handles && (!ch->ch_Window || !(ch->ch_Spec.options & (CO_AUTO | CO_WAIT))))) {
            if (ch->ch_Window)
                _console_Watch(ch->ch_IORequest, NULL);
            ch->ch_Watcher = NULL;
            ReleaseSemaphore(&ch->ch_Lock);
            break;
        }
        ReleaseSemaphore(&ch->ch_Lock);
        Permit();
        Wait(SIGBREAKF_CTRL_F);
    }
    /* still under Forbid(), which ends with the process: nobody makes another one first */
    if (ch->ch_Gone)
        con_free(ch);
}

/* starts it, or tells it of a new window: with ch_Lock held */
static BOOL con_watch(struct ConHandle *ch)
{
    static const struct TagItem tags[] = {
        {NP_Entry, (ULONG)con_watcher}, {NP_Name, (ULONG)lxa_con_port_name}, {NP_Priority, 5},
        {NP_StackSize, 8192}, {NP_CopyVars, FALSE}, {NP_CurrentDir, 0}, {NP_HomeDir, 0},
        {NP_ConsoleTask, 0}, {NP_WindowPtr, (ULONG)-1}, {TAG_DONE, 0}};

    if (!ch->ch_Watcher) {
        Forbid();
        ch->ch_Watcher = CreateNewProcTagList(tags);
        if (ch->ch_Watcher)
            ch->ch_Watcher->pr_Task.tc_UserData = ch;
        Permit();
    }
    if (ch->ch_Watcher)
        _console_Watch(ch->ch_IORequest, &ch->ch_Watcher->pr_Task);
    return ch->ch_Watcher != NULL;
}

/* opens the window and its console.device unit: with ch_Lock held */
static BOOL con_open(struct ConHandle *ch)
{
    struct IntuitionBase *IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 0);

    if (!IntuitionBase)
        return FALSE;
    if (ch->ch_Spec.window && !con_is_window(IntuitionBase, ch->ch_Spec.window))
        ch->ch_Spec.window = NULL;
    ch->ch_Window = ch->ch_Spec.window ? ch->ch_Spec.window : con_open_window(IntuitionBase, ch);
    CloseLibrary((struct Library *)IntuitionBase);
    if (!ch->ch_Window)
        return FALSE;
    ch->ch_IORequest = (struct IOStdReq *)CreateIORequest(ch->ch_MsgPort, sizeof(struct IOStdReq));
    if (ch->ch_IORequest) {
        ch->ch_IORequest->io_Data = (APTR)ch->ch_Window;
        ch->ch_IORequest->io_Length = sizeof(struct Window);
        if (!OpenDevice((STRPTR)"console.device", CONU_CHARMAP, (struct IORequest *)ch->ch_IORequest, 0)) {
            /* CON: echoes and edits the line, RAW: and the device itself do not */
            _console_SetMode(ch->ch_IORequest, ch->ch_RawMode ? 1 : 0);
            if (!(ch->ch_Spec.options & CO_AUTO) || con_watch(ch))
                return TRUE;
        } else
            ch->ch_IORequest->io_Unit = NULL;
    }
    con_close(ch, !ch->ch_Spec.window);     /* the program keeps its own: this has failed */
    return FALSE;
}

/*
 * A call needs the window: an AUTO console opens it.  The user cannot close it
 * until con_leave(); not for longer than the call: he may do so then.
 */
static BOOL con_enter(struct ConHandle *ch)
{
    BOOL ok;

    if (!ch)
        return FALSE;
    ObtainSemaphore(&ch->ch_Lock);
    ok = ch->ch_Window || ((ch->ch_Spec.options & CO_AUTO) && con_open(ch));
    if (ok)
        ch->ch_Busy++;
    ReleaseSemaphore(&ch->ch_Lock);
    if (!ok)
        SetIoErr(ERROR_NO_FREE_STORE);
    return ok;
}

static void con_leave(struct ConHandle *ch)
{
    ObtainSemaphore(&ch->ch_Lock);
    ch->ch_Busy--;
    con_auto_close(ch);
    if (!ch->ch_Handles && ch->ch_Watcher)      /* a packet after the last Close(): it waits for this */
        Signal(&ch->ch_Watcher->pr_Task, SIGBREAKF_CTRL_F);
    ReleaseSemaphore(&ch->ch_Lock);
}

static void con_set_mode(struct ConHandle *ch, LONG mode)
{
    ObtainSemaphore(&ch->ch_Lock);
    ch->ch_RawMode = mode != 0 && mode != 2;
    if (ch->ch_Window)          /* it does not open an AUTO window */
        _console_SetMode(ch->ch_IORequest, mode);
    ReleaseSemaphore(&ch->ch_Lock);
}

/*
 * Open() for a CON:/RAW: name
 * Returns the ConHandle on success, NULL on failure
 */
static struct ConHandle *open_con_window(const char *path)
{
    struct ConHandle *ch = (struct ConHandle *)AllocMem(sizeof(struct ConHandle), MEMF_PUBLIC | MEMF_CLEAR);

    if (!ch)
        return NULL;
    parse_con_path(path, &ch->ch_Spec);
    ch->ch_RawMode = ch->ch_Spec.is_raw;
    InitSemaphore(&ch->ch_Lock);
    ch->ch_MsgPort = CreateMsgPort();
    if (!ch->ch_MsgPort) {
        con_free(ch);
        return NULL;
    }
    /* the window may outlive this process: no signal of its own */
    FreeSignal(ch->ch_MsgPort->mp_SigBit);
    ch->ch_MsgPort->mp_Flags = PA_IGNORE;
    ch->ch_MsgPort->mp_SigBit = (UBYTE)-1;
    ch->ch_MsgPort->mp_SigTask = NULL;

    /* the window's handler port, as on AmigaOS 3.1 (probe dos/conpkt; Fish Mon
     * finds its window with ACTION_DISK_INFO) */
    ch->ch_Port.mp_Node.ln_Type = NT_MSGPORT;
    ch->ch_Port.mp_Node.ln_Name = (char *)lxa_con_port_name;
    ch->ch_Port.mp_Flags = PA_IGNORE;
    NEWLIST(&ch->ch_Port.mp_MsgList);

    if (!(ch->ch_Spec.options & CO_AUTO) && !con_open(ch)) {
        con_free(ch);
        return NULL;
    }
    ch->ch_Handles = 1;
    Forbid();
    ch->ch_Next = g_con_windows;
    g_con_windows = ch;
    Permit();
    return ch;
}

static BOOL is_console_name(const char *name)
{
    return (name[0] == '*' && !name[1]) || !_strnicmp_prefix(name, "CONSOLE:", 8);
}

/* a further handle on the CON:/RAW: window that has this port, NULL if none has */
static struct ConHandle *share_con_window(struct MsgPort *port)
{
    struct ConHandle *ch;

    Forbid();
    for (ch = g_con_windows; ch && &ch->ch_Port != port; ch = ch->ch_Next)
        ;
    if (ch)
        ch->ch_Handles++;
    Permit();
    return ch;
}

/* a handle on a CON:/RAW: window is closed: the window goes with the last one,
 * or with WAIT when the user ends its input, if he has not yet (probe dos/conwait) */
static void close_con_window(struct ConHandle *ch)
{
    struct Process *watcher;
    BOOL stays = FALSE;

    if (!ch) return;

    ObtainSemaphore(&ch->ch_Lock);
    if (ch->ch_Handles == 1 && ch->ch_Window && (ch->ch_Spec.options & CO_WAIT) && !ch->ch_RawMode)
        stays = !_console_InputEnded(ch->ch_IORequest, TRUE) && con_watch(ch);
    Forbid();
    if (--ch->ch_Handles > 0 || stays) {
        ReleaseSemaphore(&ch->ch_Lock);
        Permit();
        return;
    }
    con_unlink(ch);
    Permit();
    con_close(ch, TRUE);
    Forbid();
    ch->ch_Gone = TRUE;
    watcher = ch->ch_Watcher;
    ReleaseSemaphore(&ch->ch_Lock);
    if (watcher)
        Signal(&watcher->pr_Task, SIGBREAKF_CTRL_F);
    else
        con_free(ch);
    Permit();
}

/*
 * One request to the window's console.device unit, answered to the calling
 * process: the one that opened the window may have ended, and another may be
 * waiting in Read() (probe dos/conowner).
 */
static LONG con_io(struct ConHandle *ch, UWORD command, APTR data, LONG length)
{
    struct IOStdReq io = *ch->ch_IORequest;
    struct Process *me = (struct Process *)FindTask(NULL);
    struct MsgPort *own = CreateMsgPort();
    struct MsgPort *port = own;

    if (!port) {                /* no signal or memory left: as DoPkt() does */
        if (me->pr_Task.tc_Node.ln_Type != NT_PROCESS)
            return -1;
        port = &me->pr_MsgPort;
    }
    io.io_Message.mn_ReplyPort = port;
    io.io_Message.mn_Node.ln_Type = 0;
    io.io_Command = command;
    io.io_Data = data;
    io.io_Length = length;
    io.io_Offset = command == CMD_READ ? LXA_CON_HANDLER_READ : 0;
    DoIO((struct IORequest *)&io);
    if (own)
        DeleteMsgPort(own);
    else if (!IsListEmpty(&port->mp_MsgList))
        SetSignal(SIGF_DOS, SIGF_DOS);  /* another message came meanwhile */
    return io.io_Actual;
}

/* what an earlier read left of its line; 0: nothing */
static LONG con_take_rest(struct ConHandle *ch, char *buffer, LONG length)
{
    LONG n = 0, i;

    Forbid();
    while (n < length && n < ch->ch_LineLen) {
        buffer[n] = ch->ch_Line[n];
        if (buffer[n++] == '\n')
            break;
    }
    for (i = n; i < ch->ch_LineLen; i++)
        ch->ch_Line[i - n] = ch->ch_Line[i];
    ch->ch_LineLen -= n;
    Permit();
    return n;
}

/*
 * Read from a CON: window using console.device.  In cooked mode the unit gives
 * out whole lines, and what was typed in raw mode before (probe dos/conrepeat).
 */
static LONG con_read(struct ConHandle *ch, APTR buffer, LONG length)
{
    char line[256];
    char *to = (char *)buffer;
    LONG n, i;

    if (length <= 0) return 0;

    if (!con_enter(ch))         /* opens an AUTO window also when nothing is to be waited for */
        return -1;
    n = con_take_rest(ch, to, length);
    if (n > 0) {
        con_leave(ch);
        return n;
    }
    if (ch->ch_RawMode) {
        n = con_io(ch, CMD_READ, buffer, length);
        con_leave(ch);
        return n;
    }

    n = con_io(ch, CMD_READ, line, sizeof(line));
    for (i = 0; i < n; i++)     /* Return reads as '\n' */
        if (line[i] == '\r')
            line[i] = '\n';
    for (i = 0; i < n && i < length; i++)
        to[i] = line[i];
    if (n > length) {
        Forbid();
        for (; i < n && ch->ch_LineLen < (LONG)sizeof(ch->ch_Line); i++)
            ch->ch_Line[ch->ch_LineLen++] = line[i];
        Permit();
        n = length;
    }
    con_leave(ch);
    return n;
}

/*
 * Write to a CON: window using console.device
 */
static LONG con_write(struct ConHandle *ch, CONST APTR buffer, LONG length)
{
    LONG n;

    if (!con_enter(ch))
        return -1;
    n = con_io(ch, CMD_WRITE, (APTR)buffer, length);
    con_leave(ch);
    return n;
}

static LXA_COLD struct lxa_dos_buffer_state *lxa_dos_buffer_state_from_fh(struct FileHandle *fh)
{
    if (!fh || !fh->fh_Func2)
        return NULL;

    struct lxa_dos_buffer_state *state = (struct lxa_dos_buffer_state *)fh->fh_Func2;
    if (state->magic != LXA_DOS_BUFFER_MAGIC)
        return NULL;

    return state;
}

static void lxa_dos_buffer_empty(struct FileHandle *fh)
{
    fh->fh_Pos = fh->fh_End = LXA_DOS_POS_NONE;
}

/* the newest argument line in the handle's buffer */
static LXA_COLD struct lxa_dos_inject *lxa_dos_injected(const struct FileHandle *fh)
{
    struct lxa_dos_inject *in;

    for (in = g_lxa_injects; in && in->fh != fh; in = in->next)
        ;
    return in;
}

static LXA_COLD UBYTE *lxa_dos_buffer_new(LONG size)
{
    struct lxa_dos_buffer *b = (struct lxa_dos_buffer *)AllocVec(sizeof(*b) + size, MEMF_PUBLIC);

    if (!b)
        return NULL;
    b->size = size;
    b->late = 0;
    b->users = 0;
    b->gone = FALSE;
    return (UBYTE *)(b + 1);
}

static LXA_COLD void lxa_dos_buffer_free(UBYTE *own)
{
    if (!own)
        return;
    Forbid();
    if (LXA_DOS_BUFFER(own)->users)
        LXA_DOS_BUFFER(own)->gone = TRUE;
    else
        FreeVec(LXA_DOS_BUFFER(own));
    Permit();
}

/* Forbid() and Permit() for a few instructions: one character of a buffer */
#define LXA_FORBID_SHORT() do { SysBase->TDNestCnt++; asm volatile ("" : : : "memory"); } while (0)
#define LXA_PERMIT_SHORT() do { asm volatile ("" : : : "memory"); SysBase->TDNestCnt--; \
        if (SysBase->SysFlags & 0x8000) { Forbid(); Permit(); } } while (0)    /* SFF_SAR: a switch is due */

static LONG lxa_dos_min(LONG a, LONG b)
{
    return a < b ? a : b;
}

static void lxa_dos_arrived(struct FileHandle *fh, struct lxa_dos_buffer_state *state, UBYTE *data, LONG len);
static LONG lxa_dos_unread_in(const struct lxa_dos_fields *f, const struct lxa_dos_owner *o);

/*
 * Takes an argument line out of the handle, which has the buffer back that was there
 * before.  A newer line stays where it is, and this one goes from below it: each
 * process takes out its own only (AmigaOS 3.1, probe dos/inputbuf; what 3.1 puts back
 * in the end, when they do not go in the order in which they came, is a buffer that has
 * been freed).  What was written into the line's buffer and waits there is lost (3.1,
 * where it is lost also after a Flush(): lxa writes that).
 * Under Forbid(), which ends while output is written (lxa_dos_arrived()).
 */
static LXA_COLD void lxa_dos_uninject(struct lxa_dos_inject *in)
{
    struct FileHandle *fh = in->fh;
    struct lxa_dos_buffer_state *state = lxa_dos_buffer_state_from_fh(fh);
    struct lxa_dos_inject **link, *newer = NULL;
    struct lxa_dos_fields *f;
    struct lxa_dos_owner *o;
    UBYTE *own, *from;
    LONG unread, n;

    for (link = &g_lxa_injects; *link != in; link = &(*link)->next)     /* the one right above it */
        if ((*link)->fh == fh)
            newer = *link;
    *link = in->next;
    if (state)
    {
        /* an empty line: what was read ahead is gone, too (AmigaOS 3.1) */
        if (in->empty && !in->o.writing)
            in->f.end = 0;
        f = newer ? &newer->f : LXA_DOS_FIELDS(fh);
        o = newer ? &newer->o : &state->o;
        own = o->own;
        unread = own && (UBYTE *)BADDR(f->buf) == own && !o->writing ? lxa_dos_unread_in(f, o) : 0;
        from = own + f->pos;
        *f = in->f;
        *o = in->o;
        if (unread && LXA_DOS_BUFFER(own)->late)
        {
            n = lxa_dos_min(LXA_DOS_BUFFER(own)->late, unread);
            lxa_dos_arrived(fh, state, from + unread - n, n);
        }
        lxa_dos_buffer_free(own);
    }
    FreeVec(in);
}

static void lxa_dos_buffer_state_discard(struct FileHandle *fh)
{
    struct lxa_dos_buffer_state *state = lxa_dos_buffer_state_from_fh(fh);
    struct lxa_dos_inject *in;

    if (!state)
        return;

    Forbid();
    while ((in = lxa_dos_injected(fh)))
        lxa_dos_uninject(in);
    Permit();
    lxa_dos_buffer_free(state->o.own);

    state->magic = 0;
    FreeVec(state);
    fh->fh_Func2 = 0;
}

static LXA_COLD struct lxa_dos_buffer_state *lxa_dos_buffer_state_ensure(struct FileHandle *fh)
{
    struct lxa_dos_buffer_state *state;

    if (!fh)
        return NULL;

    state = lxa_dos_buffer_state_from_fh(fh);
    if (state)
        return state;

    state = (struct lxa_dos_buffer_state *)AllocVec(sizeof(*state), MEMF_PUBLIC | MEMF_CLEAR);
    if (!state)
        return NULL;

    state->magic = LXA_DOS_BUFFER_MAGIC;
    state->size = LXA_DOS_BUFFER_SIZE;
    state->mode = BUF_LINE;
    fh->fh_Func2 = (LONG)state;

    return state;
}

/* as IsInteractive(): CON:/RAW: windows, and the host console when it is
 * a terminal (liblxa's runner output behaves like RUN >file) */
static BOOL lxa_dos_fh_interactive(struct FileHandle *fh)
{
    if (!fh)
        return FALSE;
    if (fh->fh_Func3 == FILE_KIND_CON)
        return TRUE;
    if (fh->fh_Func3 != FILE_KIND_CONSOLE && fh->fh_Func3 != FILE_KIND_REGULAR)
        return FALSE;
    return emucall2(EMU_CALL_DOS_ISINTERACTIVE, fh->fh_Args, fh->fh_Func3) ? TRUE : FALSE;
}

/* a length or position in a buffer: not behind it, if it is dos.library's own */
static LXA_COLD LONG lxa_dos_within(LONG n, const UBYTE *buf, const UBYTE *own)
{
    return buf && buf == own && n > LXA_DOS_BUFFER(own)->size ? LXA_DOS_BUFFER(own)->size : n;
}

/* how many tasks sleep in Read() or Write() with the buffer (under Forbid()) */
static LXA_COLD WORD *lxa_dos_users(struct lxa_dos_buffer_state *state, const UBYTE *buf)
{
    return buf == state->o.own ? &LXA_DOS_BUFFER(buf)->users : &state->users;
}

/* ... and when one is back */
static LXA_COLD void lxa_dos_leave(WORD *users, UBYTE *buf)
{
    if (!--*users && users == &LXA_DOS_BUFFER(buf)->users && LXA_DOS_BUFFER(buf)->gone)
        FreeVec(LXA_DOS_BUFFER(buf));
}

/* the buffer, allocated when first needed, or when another task sleeps with the one that
 * is there; NULL: no memory (under Forbid()) */
static LXA_COLD UBYTE *lxa_dos_buffer_get(struct FileHandle *fh, struct lxa_dos_buffer_state *state)
{
    UBYTE *buf = (UBYTE *)BADDR(fh->fh_Buf);

    if (buf && !*lxa_dos_users(state, buf))
        return buf;
    buf = lxa_dos_buffer_new(state->size);
    if (buf)
    {
        lxa_dos_buffer_free(state->o.own);      /* also when a program has set fh_Buf to 0 */
        state->o.own = buf;
        fh->fh_Buf = MKBADDR(buf);
    }
    return buf;
}

/* Seek without looking at the buffer */
static LONG lxa_dos_raw_seek(struct FileHandle *fh, LONG position, LONG mode)
{
    LONG l;

    if (fh->fh_Func3 == FILE_KIND_CON)
    {
        SetIoErr(ERROR_ACTION_NOT_KNOWN);
        return -1;
    }
    l = emucall3(EMU_CALL_DOS_SEEK, (ULONG)fh, (ULONG)position, (ULONG)mode);
    if (l < 0)
        SetIoErr(fh->fh_Arg2);
    else
        SetIoErr(0);
    return l;
}

/* Buffered output goes through dos buffers on AmigaOS 3.1 and sends no
 * packet per call, so a call leaves IoErr() alone (unlike a plain Write(),
 * whose packet sets it), also when the disk is full. */
static LONG lxa_dos_buffered_write(struct DosLibrary *DOSBase, BPTR fh, CONST APTR buf, LONG len)
{
    LONG saved = IoErr();
    LONG result = _dos_Write(DOSBase, fh, buf, len);
    SetIoErr(saved);
    return result;
}

/* write out pending output; FALSE on a write error: then it stays in the
 * buffer, and IoErr() is as before (AmigaOS 3.1), unless it is to be forgotten.
 * Others run while it is written: they may have put more output, an argument line or
 * what they read into the handle */
static LXA_COLD BOOL lxa_dos_wflush(struct DosLibrary *DOSBase, struct FileHandle *fh, BOOL forget)
{
    struct lxa_dos_buffer_state *state = lxa_dos_buffer_state_from_fh(fh);
    UBYTE *buf;
    LONG len, n = 0;
    WORD *users;
    BOOL ok = TRUE;

    if (!state || !state->o.writing)
        return TRUE;
    Forbid();
    buf = (UBYTE *)BADDR(fh->fh_Buf);
    len = fh->fh_Pos;
    if (state->o.writing && len > 0 && buf)
    {
        len = lxa_dos_within(lxa_dos_min(len, state->size), buf, state->o.own);
        /* for the others it is written now */
        fh->fh_Pos = 0;
        fh->fh_End = state->size;
        users = lxa_dos_users(state, buf);
        ++*users;
        Permit();

        n = lxa_dos_buffered_write(DOSBase, MKBADDR(fh), buf, len);

        Forbid();
        if (n != len)
        {
            ok = FALSE;
            if (!forget && (UBYTE *)BADDR(fh->fh_Buf) == buf && state->o.writing && fh->fh_Pos <= 0)
            {
                /* what the disk still took is not written again */
                if (n > 0)
                    for (len -= n; fh->fh_Pos < len; fh->fh_Pos++)
                        buf[fh->fh_Pos] = buf[fh->fh_Pos + n];
                fh->fh_Pos = len;
            }
        }
        lxa_dos_leave(users, buf);
    }
    Permit();
    return ok;
}

/* ... and no more output: what cannot be written is forgotten.  What others write
 * meanwhile is written, too, and an argument line stays.  Under Forbid(), once; that
 * ends while it waits, and then everything in the handle may be another */
static LXA_COLD void lxa_dos_wend(struct DosLibrary *DOSBase, struct FileHandle *fh, struct lxa_dos_buffer_state *state)
{
    while (state->o.writing)
    {
        if (fh->fh_Pos <= 0 || !fh->fh_Buf)
        {
            state->o.writing = FALSE;
            lxa_dos_buffer_empty(fh);
            break;
        }
        Permit();
        lxa_dos_wflush(DOSBase, fh, TRUE);
        Forbid();
    }
}

/* For a call that wrote what waited ('waited'), and the newest argument line before that:
 * what is in the handle now came meanwhile and is for others.  The call leaves it there,
 * as if it had come after the call.  (What is read ahead in a file is not lost when it is
 * given back.)  Under Forbid() */
static LXA_COLD BOOL lxa_dos_others(struct FileHandle *fh, const struct lxa_dos_buffer_state *state,
                                    const struct lxa_dos_inject *line, BOOL waited)
{
    return lxa_dos_injected(fh) != line || (waited && !state->o.writing && fh->fh_Func3 != FILE_KIND_REGULAR);
}

/* characters in a buffer that have not been read yet */
static LXA_COLD LONG lxa_dos_unread_in(const struct lxa_dos_fields *f, const struct lxa_dos_owner *o)
{
    LONG end = lxa_dos_within(f->end, (UBYTE *)BADDR(f->buf), o->own);

    return f->pos >= 0 && f->pos < end ? end - f->pos : 0;
}

/* ... in the handle; what a program has put
 * there counts only when dos.library has begun to read the handle */
static LXA_COLD LONG lxa_dos_unread(struct FileHandle *fh, const struct lxa_dos_buffer_state *state)
{
    if (!state || !state->read || state->o.writing)
        return 0;
    return lxa_dos_unread_in(LXA_DOS_FIELDS(fh), &state->o);
}

/* drop them: the file position goes back to the logical one (Flush(), SetVBuf(),
 * Seek(), a switch to writing); that is a packet, which sets IoErr().  Nothing is
 * dropped while output waits, or when it is for others (lxa_dos_others()) */
static LXA_COLD void lxa_dos_rdiscard(struct FileHandle *fh, struct lxa_dos_buffer_state *state,
                                      const struct lxa_dos_inject *line, BOOL waited)
{
    LONG n;

    Forbid();
    if (!state->o.writing && !lxa_dos_others(fh, state, line, waited))
    {
        n = lxa_dos_unread(fh, state);
        if (n > 0)
            lxa_dos_raw_seek(fh, -n, OFFSET_CURRENT);
        lxa_dos_buffer_empty(fh);
    }
    Permit();
}

/* the buffer is for output from now on */
static void lxa_dos_wbegin(struct FileHandle *fh, struct lxa_dos_buffer_state *state)
{
    state->o.writing = TRUE;
    fh->fh_Pos = 0;
    fh->fh_End = state->size;
}

/*
 * What came from a Read() whose buffer is not the one in the handle any more: it goes
 * behind what has not been read there, after output that waits.  Behind an argument
 * line it is for whoever reads on, and stays when that is taken out.
 * Under Forbid(), once; that ends while output is written (lxa_dos_wend()).
 */
static void __attribute__((noinline)) lxa_dos_arrived(struct FileHandle *fh, struct lxa_dos_buffer_state *state,
                                                      UBYTE *data, LONG len)
{
    struct lxa_dos_fields *f = LXA_DOS_FIELDS(fh);
    UBYTE *own, *from;
    LONG n, late = len;

    lxa_dos_wend(DOSBase, fh, state);
    from = (UBYTE *)BADDR(f->buf);
    n = from ? lxa_dos_unread_in(f, &state->o) : 0;
    if (n && from == state->o.own)              /* some came late before, and is still there */
        late += lxa_dos_min(LXA_DOS_BUFFER(from)->late, n);
    own = lxa_dos_buffer_new(n + len + state->size);
    if (own)
    {
        CopyMem(from + f->pos, own, n);
        CopyMem(data, own + n, len);
        LXA_DOS_BUFFER(own)->late = late;
        lxa_dos_buffer_free(state->o.own);
        state->o.own = own;
        f->buf = MKBADDR(own);
        f->pos = 0;
        f->end = n + len;
    }
}

/* one character: -1 EOF, -2 error */
static LXA_COLD LONG lxa_dos_read_slowly(struct DosLibrary *DOSBase, struct FileHandle *fh,
                                     struct lxa_dos_buffer_state *state)
{
    UBYTE ch;
    UBYTE *buf;
    LONG result, pos, size;
    WORD *users = NULL;
    BOOL moved;

    if (!state)
        return -2;

    state->read = TRUE;
again:
    /* reading shows the output still pending on the handle (AmigaOS 3.1:
     * a prompt is visible while the console waits for input) */
    Forbid();
    lxa_dos_wend(DOSBase, fh, state);

    pos = fh->fh_Pos;
    buf = (UBYTE *)BADDR(fh->fh_Buf);
    if (buf && lxa_dos_unread_in(LXA_DOS_FIELDS(fh), &state->o))
    {
        ch = buf[pos];
        fh->fh_Pos = pos + 1;
        Permit();
        return ch;
    }
    if (!fh->fh_End || pos == LXA_DOS_POS_REEOF)
    {
        if (fh->fh_End)
            fh->fh_Pos = LXA_DOS_POS_EOF;
        Permit();
        return -1;
    }

    /* AmigaOS 3.1 reads a whole buffer (196 bytes by default), so an
     * unbuffered Read() continues behind it (Tests/Probes/dos/bufblock);
     * NIL: gets no buffer */
    buf = fh->fh_Type ? lxa_dos_buffer_get(fh, state) : NULL;
    size = 1;
    if (buf)
    {
        users = lxa_dos_users(state, buf);
        ++*users;
        if (buf == state->o.own)
            LXA_DOS_BUFFER(buf)->late = 0;      /* what it will have is nobody else's */
        if (state->mode != BUF_NONE)
            size = lxa_dos_within(state->size, buf, state->o.own);
    }
    Permit();

    result = _dos_Read(DOSBase, MKBADDR(fh), buf ? buf : &ch, size);

    if (!buf)
    {
        Forbid();
        if (!result && !state->o.writing && !lxa_dos_unread_in(LXA_DOS_FIELDS(fh), &state->o))
            fh->fh_Pos = LXA_DOS_POS_EOF;
        Permit();
        return result > 0 ? ch : result < 0 ? -2 : -1;
    }
    Forbid();
    moved = (UBYTE *)BADDR(fh->fh_Buf) != buf || state->o.writing;
    if (moved)
    {
        if (result > 0)
            lxa_dos_arrived(fh, state, buf, result);
    }
    else if (result >= 0)
    {
        fh->fh_Pos = result ? 1 : LXA_DOS_POS_EOF;
        if (result)
            fh->fh_End = result;
    }
    ch = buf[0];
    lxa_dos_leave(users, buf);
    Permit();
    if (result <= 0)
        return result ? -2 : -1;
    if (moved)
        goto again;
    return ch;
}

/* ... and the usual case: it is in the buffer */
static LXA_COLD LONG lxa_dos_read_single_byte(struct DosLibrary *DOSBase, struct FileHandle *fh,
                                              struct lxa_dos_buffer_state *state)
{
    UBYTE *buf;
    LONG pos, ch = -1;

    if (state && state->read)
    {
        LXA_FORBID_SHORT();
        pos = fh->fh_Pos;
        buf = (UBYTE *)BADDR(fh->fh_Buf);
        if (buf && buf == state->o.own && !state->o.writing && pos >= 0 && pos < fh->fh_End &&
            pos < LXA_DOS_BUFFER(buf)->size)
        {
            ch = buf[pos];
            fh->fh_Pos = pos + 1;
        }
        LXA_PERMIT_SHORT();
        if (ch >= 0)
            return ch;
    }
    return lxa_dos_read_slowly(DOSBase, fh, state);
}

/* buffered output of len bytes; a console in line mode is written up to the
 * last '\n', and what comes after that waits (AmigaOS 3.1: files never are,
 * whatever the mode - tests/scenarios/interactive/conbuf, Tests/Probes/dos/bufblock,
 * inputbuf) */
static LONG lxa_dos_bwrite(struct DosLibrary *DOSBase, struct FileHandle *fhp, BPTR fh,
                           const UBYTE *data, LONG len)
{
    struct lxa_dos_buffer_state *state = lxa_dos_buffer_state_ensure(fhp);
    struct lxa_dos_inject *in = NULL;
    UBYTE *buf;
    LONG i, line, pos, n;
    BOOL full, others = FALSE, waited = FALSE;

    if (!state)
    {
        SetIoErr(ERROR_NO_FREE_STORE);
        return -1;
    }
    if (!fhp->fh_Type)      /* NIL: needs no buffer */
        return len;

    /* what is to be written at once */
    line = state->mode == BUF_LINE ? len : 0;
    while (line > 0 && data[line - 1] != '\n')
        line--;
    if (line && !lxa_dos_fh_interactive(fhp))
        line = 0;
    i = 0;
    do
    {
        Forbid();
        if (waited)
            others = lxa_dos_others(fhp, state, in, TRUE);  /* then the rest needs no buffer */
        if (!others && !state->o.writing)
        {
            /* switch from reading: back to the logical position */
            lxa_dos_rdiscard(fhp, state, lxa_dos_injected(fhp), FALSE);
            lxa_dos_wbegin(fhp, state);
        }
        buf = others ? NULL : lxa_dos_buffer_get(fhp, state);
        if (!buf || state->mode == BUF_NONE)
        {
            Permit();
            len -= i;
            n = len ? lxa_dos_buffered_write(DOSBase, fh, (CONST APTR)(data + i), len) : 0;
            if (n == len)
                return i + len;
            if (n >= 0)
                SetIoErr(ERROR_DISK_FULL);
            return -1;
        }
        pos = fhp->fh_Pos < 0 ? 0 : fhp->fh_Pos;
        n = lxa_dos_within(state->size, buf, state->o.own) - pos;
        full = n <= 0;
        for (n = lxa_dos_min(n, (i < line ? line : len) - i); n > 0; n--)
            buf[pos++] = data[i++];
        fhp->fh_Pos = pos;
        waited = full || (line && i == line);
        if (waited)
            in = lxa_dos_injected(fhp);
        Permit();
        if (waited && !lxa_dos_wflush(DOSBase, fhp, FALSE))
            return full && i ? i : -1;
    } while (i < len);
    return len;
}

static LONG lxa_dos_fputc_internal(struct DosLibrary *DOSBase, struct FileHandle *fhp, BPTR fh, LONG ch)
{
    struct lxa_dos_buffer_state *state = lxa_dos_buffer_state_from_fh(fhp);
    UBYTE c = (UBYTE)ch;
    UBYTE *buf;
    LONG pos;

    /* the usual case: there is room */
    if (state && c != '\n')
    {
        LXA_FORBID_SHORT();
        buf = state->o.own;
        pos = fhp->fh_Pos;
        if (buf && buf == (UBYTE *)BADDR(fhp->fh_Buf) && state->o.writing && state->mode != BUF_NONE && pos >= 0 &&
            pos < (LONG)state->size && pos < LXA_DOS_BUFFER(buf)->size && !LXA_DOS_BUFFER(buf)->users)
        {
            buf[pos] = c;
            fhp->fh_Pos = pos + 1;
            state = NULL;
        }
        LXA_PERMIT_SHORT();
        if (!state)
            return ch;
    }
    return lxa_dos_bwrite(DOSBase, fhp, fh, &c, 1) == 1 ? ch : -1;
}

static LONG lxa_dos_buffer_state_setvbuf(struct DosLibrary *DOSBase, struct FileHandle *fh,
                                         STRPTR buff, LONG type, LONG size)
{
    struct lxa_dos_buffer_state *state = lxa_dos_buffer_state_ensure(fh);
    struct lxa_dos_inject *in = lxa_dos_injected(fh);
    UBYTE *own = NULL;
    BOOL waited;

    if (!state)
    {
        SetIoErr(ERROR_NO_FREE_STORE);
        return -1;
    }

    if (type != BUF_LINE && type != BUF_FULL && type != BUF_NONE)
        return 1;

    /* pending output is written, read-ahead data given back */
    waited = state->o.writing;
    lxa_dos_wflush(DOSBase, fh, TRUE);
    lxa_dos_rdiscard(fh, state, in, waited);
    state->mode = type;

    if (size == -1)
        return 0;
    /* the buffer with a command's arguments is RunCommand()'s: it stays (AmigaOS 3.1) */
    if (lxa_dos_injected(fh))
        return 1;

    if (size <= LXA_DOS_BUFFER_ROUNDED)
    {
        /* 3.1 takes the caller's buffer for one of 196 bytes, however small it is */
        if (!buff || size >= LXA_DOS_BUFFER_SIZE)
            size = LXA_DOS_BUFFER_SIZE;
    }
    if (buff)
    {
        /* fh_Buf is a BPTR; 3.1 rounds down and writes before the caller's buffer */
        LONG skip = -(LONG)buff & 3;

        buff = size > skip ? buff + skip : NULL;
        size = buff ? size - skip : LXA_DOS_BUFFER_SIZE;
    }
    if (!buff)
    {
        /* the same size: the buffer stays */
        if (state->o.own && state->o.own == (UBYTE *)BADDR(fh->fh_Buf) && state->size == (ULONG)size)
            return 0;
        own = lxa_dos_buffer_new(size);
        if (!own)
        {
            SetIoErr(ERROR_NO_FREE_STORE);
            return -1;
        }
    }
    Forbid();
    lxa_dos_wend(DOSBase, fh, state);       /* what others have written meanwhile */
    if (lxa_dos_injected(fh))       /* one has come meanwhile */
    {
        Permit();
        lxa_dos_buffer_free(own);
        return 1;
    }
    lxa_dos_rdiscard(fh, state, NULL, FALSE);     /* there is no line */
    lxa_dos_buffer_free(state->o.own);
    state->o.own = own;
    state->size = size;
    fh->fh_Buf = MKBADDR(own ? own : (UBYTE *)buff);
    lxa_dos_wbegin(fh, state);
    Permit();
    return 0;
}

/*
 * The command line in Input()'s buffer (AmigaOS 3.1, Tests/Probes/dos/
 * cmdline, inputbuf): the argument string is in the input handle's buffer, where
 * ReadArgs() and FGetC() find it; unbuffered Read() does not see it.  RunCommand()
 * puts it there, and for NP_Arguments the new process does so itself when it starts:
 * its creator may go on with the handle until then.  After the command, or at the end
 * of the process, the handle's own buffer is back.  An empty argument string leaves
 * the handle at end-of-file instead (also for the caller).
 */
static LXA_COLD struct lxa_dos_inject *lxa_dos_args_new(struct Task *owner, CONST_STRPTR args, LONG len)
{
    struct lxa_dos_inject *in = (struct lxa_dos_inject *)AllocVec(sizeof(*in), MEMF_PUBLIC | MEMF_CLEAR);

    if (!in)
        return NULL;
    in->o.own = lxa_dos_buffer_new(len > LXA_DOS_BUFFER_SIZE ? len : LXA_DOS_BUFFER_SIZE);
    if (!in->o.own)
    {
        FreeVec(in);
        return NULL;
    }
    CopyMem((APTR)args, in->o.own, len);
    in->owner = owner;
    in->f.buf = MKBADDR(in->o.own);
    in->f.end = len;
    in->empty = !len;
    return in;
}

/* ... into the handle; FALSE: no memory, and 'in' is gone */
static LXA_COLD BOOL lxa_dos_inject_input(struct DosLibrary *DOSBase, BPTR fh, struct lxa_dos_inject *in)
{
    struct FileHandle *fhp = (struct FileHandle *)BADDR(fh);
    struct lxa_dos_buffer_state *state = lxa_dos_buffer_state_ensure(fhp);
    struct lxa_dos_fields line = in->f;
    struct lxa_dos_owner o = in->o;

    if (!state)
    {
        lxa_dos_buffer_free(o.own);
        FreeVec(in);
        return FALSE;
    }
    /* output that waits in the handle is written before that of the command; 3.1 loses it */
    lxa_dos_wflush(DOSBase, fhp, FALSE);

    Forbid();
    in->fh = fhp;
    in->f = *LXA_DOS_FIELDS(fhp);
    in->o = state->o;
    in->next = g_lxa_injects;
    g_lxa_injects = in;
    *LXA_DOS_FIELDS(fhp) = line;
    state->o = o;
    Permit();
    return TRUE;
}

/* takes out the argument line 'in' of a process, or the newest one that it has (NULL);
 * FALSE: there is none, or the handle has been closed */
static LXA_COLD BOOL lxa_dos_inject_restore(struct Task *owner, struct lxa_dos_inject *in)
{
    struct lxa_dos_inject *is;

    Forbid();
    for (is = g_lxa_injects; is && (is->owner != owner || (in && is != in)); is = is->next)
        ;
    if (is)
        lxa_dos_uninject(is);
    Permit();
    return is != NULL;
}

/* a new process with an argument line for its input starts at lxa_dos_args_entry, with the
 * line on its stack (lxa_dos_args_at_start()) in the place for its real start address;
 * it goes on there with the registers and the stack that it would have had.  Who removes
 * the process with RemTask() before it starts loses the memory of 'in' and its buffer */
APTR lxa_dos_args_start(struct lxa_dos_inject *in)
{
    APTR entry = in->entry;

    lxa_dos_inject_input(DOSBase, ((struct Process *)FindTask(NULL))->pr_CIS, in);
    return entry;
}

extern void lxa_dos_args_entry(void);
asm("    .text                                \n"
    "    .even                                \n"
    "_lxa_dos_args_entry:                     \n"
    "    movem.l d0-d7/a0-a6, -(sp)           \n"
    "    move.l  60(sp), -(sp)                \n"
    "    jsr     _lxa_dos_args_start          \n"
    "    addq.l  #4, sp                       \n"
    "    move.l  d0, 60(sp)                   \n"
    "    movem.l (sp)+, d0-d7/a0-a6           \n"
    "    rts                                  \n");

/* after U_prepareProcess(): its start address, the SR and 15 registers are on the stack */
static void lxa_dos_args_at_start(struct Task *task, struct lxa_dos_inject *in)
{
    ULONG *sp = (ULONG *)((UWORD *)task->tc_SPReg - 2);
    WORD i;

    task->tc_SPReg = sp;
    in->entry = (APTR)sp[1];
    sp[0] = (ULONG)lxa_dos_args_entry;
    for (i = 2; i < 33; i++)
        ((UWORD *)sp)[i] = ((UWORD *)sp)[i + 2];
    *(struct lxa_dos_inject **)((UWORD *)sp + 33) = in;
}

/* pending buffered output of a handle (the end of the bootstrap program) */
void lxa_dos_flush_pending(struct DosLibrary *DOSBase, BPTR fh)
{
    lxa_dos_wflush(DOSBase, (struct FileHandle *)BADDR(fh), FALSE);
}

/* like sprintf() */
static void lxa_dos_format(char *to, const char *format, APTR args)
{
    STRPTR cursor = (STRPTR)to;

    RawDoFmt((CONST_STRPTR)format, args, (VOID (*)())lxa_dos_sprintf_hook, &cursor);
}

static void lxa_dos_count_hook(register UBYTE ch __asm("d0"),
                               register ULONG *count __asm("a3"))
{
    (void)ch;
    (*count)++;
}

static void lxa_dos_sprintf_hook(register UBYTE ch __asm("d0"),
                                 register STRPTR *cursor __asm("a3"))
{
    if (!cursor)
        return;

    **cursor = ch;
    (*cursor)++;
}

static BSTR lxa_dos_alloc_name_bstr(CONST_STRPTR name)
{
    ULONG len = 0;
    ULONG copy_len;
    UBYTE *buffer;

    if (!name)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return 0;
    }

    while (name[len] != '\0')
        len++;

    copy_len = len;
    if (copy_len > 255)
        copy_len = 255;

    buffer = (UBYTE *)AllocVec(copy_len + 2, MEMF_PUBLIC | MEMF_CLEAR);
    if (!buffer)
    {
        SetIoErr(ERROR_NO_FREE_STORE);
        return 0;
    }

    buffer[0] = (UBYTE)copy_len;
    if (copy_len > 0)
        CopyMem((APTR)name, buffer + 1, copy_len);
    buffer[copy_len + 1] = '\0';

    return MKBADDR(buffer);
}

static BOOL lxa_dos_copy_bstr(BSTR bstr, STRPTR buffer, ULONG size)
{
    UBYTE *src;
    ULONG len;
    ULONG i;

    if (!buffer || size == 0)
        return FALSE;

    buffer[0] = '\0';

    src = (UBYTE *)BADDR(bstr);
    if (!src)
        return FALSE;

    len = src[0];
    if (len >= size)
        len = size - 1;

    for (i = 0; i < len; i++)
        buffer[i] = src[i + 1];

    buffer[len] = '\0';
    return TRUE;
}

static BOOL lxa_dos_bstr_case_equal(BSTR left, BSTR right)
{
    UBYTE *left_str = (UBYTE *)BADDR(left);
    UBYTE *right_str = (UBYTE *)BADDR(right);
    ULONG left_len;
    ULONG right_len;
    ULONG i;

    if (!left_str || !right_str)
        return left_str == right_str;

    left_len = left_str[0];
    right_len = right_str[0];
    if (left_len != right_len)
        return FALSE;

    for (i = 0; i < left_len; i++)
    {
        UBYTE left_ch = left_str[i + 1];
        UBYTE right_ch = right_str[i + 1];

        if (left_ch >= 'a' && left_ch <= 'z')
            left_ch -= 'a' - 'A';
        if (right_ch >= 'a' && right_ch <= 'z')
            right_ch -= 'a' - 'A';

        if (left_ch != right_ch)
            return FALSE;
    }

    return TRUE;
}

static BOOL lxa_dos_bstr_cstr_case_equal(const UBYTE *bstr, CONST_STRPTR cstr)
{
    ULONG len;
    ULONG i;

    if (!bstr || !cstr)
        return bstr == (const UBYTE *)cstr;

    len = bstr[0];
    for (i = 0; i < len; i++)
    {
        UBYTE left_ch = bstr[i + 1];
        UBYTE right_ch = (UBYTE)cstr[i];

        if (right_ch == '\0')
            return FALSE;

        if (left_ch >= 'a' && left_ch <= 'z')
            left_ch -= 'a' - 'A';
        if (right_ch >= 'a' && right_ch <= 'z')
            right_ch -= 'a' - 'A';

        if (left_ch != right_ch)
            return FALSE;
    }

    return cstr[len] == '\0';
}

static BOOL lxa_dos_copy_until(CONST_STRPTR src, STRPTR dst, ULONG size, char stop)
{
    ULONG i = 0;

    if (!dst || size == 0)
        return FALSE;

    dst[0] = '\0';

    if (!src)
        return FALSE;

    while (src[i] && src[i] != stop)
    {
        if (i + 1 < size)
            dst[i] = src[i];
        i++;
    }

    if (size > 0)
    {
        ULONG term = (i < size) ? i : (size - 1);
        dst[term] = '\0';
    }

    return i > 0;
}

/* the name of the device or volume (LDF_DEVICES, LDF_VOLUMES) of a handler */
static BOOL lxa_dos_lookup_task_name(struct MsgPort *task, ULONG kind, STRPTR buffer, ULONG size)
{
    struct DosList *dol;
    BOOL found = FALSE;

    if (!task)
        return FALSE;

    dol = LockDosList(kind | LDF_READ);
    while (!found && (dol = NextDosEntry(dol, kind)))
        if (dol->dol_Task == task)
            found = lxa_dos_copy_bstr(dol->dol_Name, buffer, size);
    UnLockDosList(kind | LDF_READ);
    return found;
}

BPTR _dos_Open ( register struct DosLibrary * __dos_a6        __asm("a6"),
                                 register CONST_STRPTR        ___name        __asm("d1"),
                                 register LONG                ___accessMode  __asm("d2"))
{
    ___accessMode = (LONG)(WORD)___accessMode; /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_dos: Open() ___name=%s, ___accessMode=%ld\n", ___name ? (char *)___name : "NULL", ___accessMode);

    if (!___name) return 0;

    /* "*" and "CONSOLE:" are the console of the process, in every mode: another
     * handle on its CON:/RAW: window (probe dos/constar) or the terminal that
     * lxa runs in.  Without a console, or with one that is closed, the handle
     * is like one on NIL: (probes dos/nocon, dos/gonecon). */
    char resolved_path[256];
    struct ConHandle *shared = NULL;
    const char *path_to_use;

    if (is_console_name((const char *)___name))
    {
        struct MsgPort *console = GetConsoleTask();

        shared = share_con_window(console);
        if (!shared && console != lxa_dos_host_console_port())
            ___name = (CONST_STRPTR)"NIL:";
        path_to_use = shared ? "CON:" : (const char *)___name;
    }
    else
        path_to_use = ___accessMode == MODE_NEWFILE ? resolve_new_path((const char *)___name, resolved_path) :
                                                      resolve_amiga_path((const char *)___name, resolved_path);

    struct FileHandle *fh = (struct FileHandle *) AllocDosObject (DOS_FILEHANDLE, NULL);

    DPRINTF (LOG_DEBUG, "_dos: Open() fh=0x%08lx\n", fh);

    LONG error = ERROR_NO_FREE_STORE;
    if (fh)
    {

        int err = emucall3 (EMU_CALL_DOS_OPEN, (ULONG) path_to_use, ___accessMode, (ULONG) fh);

        DPRINTF (LOG_DEBUG, "_dos: Open() result from emucall3: err=%d, fh->Args=%d\n", err, fh->fh_Args);

        if (!err)
        {
            if (fh->fh_Func3 == FILE_KIND_DISCARD)
            {
                LXA_UNIMPLEMENTED("dos", "PRT: PAR: SER:", "partial: what is written is discarded (Phase 283)");
                fh->fh_Func3 = FILE_KIND_REGULAR;       /* on the host's /dev/null */
            }

            /* Check if this is a CON:/RAW: window that needs m68k-side setup */
            if (fh->fh_Func3 == FILE_KIND_CON)
            {
                DPRINTF (LOG_DEBUG, "_dos: Open() FILE_KIND_CON detected, opening window for '%s'\n", ___name);
                struct ConHandle *ch = shared ? shared : open_con_window((const char *)___name);
                if (!ch)
                {
                    DPRINTF (LOG_DEBUG, "_dos: Open() open_con_window failed\n");
                    FreeDosObject (DOS_FILEHANDLE, fh);
                    SetIoErr (ERROR_NO_FREE_STORE);
                    return 0;
                }
                /* Store ConHandle pointer in fh_Arg1 for Read/Write/Close */
                fh->fh_Arg1 = (LONG)ch;
                fh->fh_Type = &ch->ch_Port;
                DPRINTF (LOG_DEBUG, "_dos: Open() CON: window opened, ch=0x%08lx\n", ch);
            }

            if (fh->fh_Func3 == FILE_KIND_CONSOLE && !fh->fh_Type)
                fh->fh_Type = lxa_dos_host_console_port();
            /* a file's handler port, as on AmigaOS 3.1: programs send it
             * packets (ACTION_WRITE ...) themselves */
            if (fh->fh_Func3 == FILE_KIND_REGULAR && !fh->fh_Type &&
                !((___name[0] | 0x20) == 'n' && (___name[1] | 0x20) == 'i' &&
                  (___name[2] | 0x20) == 'l' && ___name[3] == ':'))
                fh->fh_Type = lxa_dos_fs_port();     /* NIL: has none (probe dos/nilread) */

            lxa_dos_fh_set_port(fh);
            if (!lxa_dos_buffer_state_ensure(fh))
            {
                if (fh->fh_Func3 == FILE_KIND_CON)
                {
                    struct ConHandle *ch = (struct ConHandle *)fh->fh_Arg1;
                    if (ch)
                        close_con_window(ch);
                }
                FreeDosObject(DOS_FILEHANDLE, fh);
                return 0;
            }
            
            BPTR f = MKBADDR (fh);
            /* a successful packet leaves IoErr() == 0 (AmigaOS 3.1); NIL: gets none */
            if (fh->fh_Type)
                SetIoErr(0);
            DPRINTF (LOG_DEBUG, "_dos: Open() ___name=%s, ___accessMode=%ld -> BPTR 0x%08lx (APTR 0x%08lx)\n",
                     ___name ? (char *)___name : "NULL", ___accessMode, f, fh);
            return f;
        }
        else
        {
            error = fh->fh_Arg2 ? fh->fh_Arg2 : err;
            FreeDosObject (DOS_FILEHANDLE, fh);
        }
    }
    close_con_window(shared);

    SetIoErr (error);

    return 0;
}

LONG _dos_Close ( register struct DosLibrary * __libBase __asm("a6"),
                                  register BPTR file  __asm("d1"))
{
    (void)__libBase;   /* dos works with any a6 (AmigaOS 3.1, tests/probes/dos/a6base.c) */
    (void)DOSBase; /* used by FreeDosObject macro */
    
    DPRINTF (LOG_DEBUG, "_dos: Close called, file=0x%08lx\n", file);

    struct FileHandle *fh = (struct FileHandle *) BADDR(file);

    /* Close() returns DOSTRUE (-1) on success and DOSFALSE on failure
     * (verified on AmigaOS 3.1 with the trace-fileio relay trace) */
    if (!fh)
        return DOSTRUE;

    int l = 0;

    /* pending buffered output is written first */
    lxa_dos_wflush(DOSBase, fh, FALSE);
    
    /* Check if this is a CON:/RAW: window */
    if (fh->fh_Func3 == FILE_KIND_CON)
    {
        DPRINTF (LOG_DEBUG, "_dos: Close() FILE_KIND_CON, closing window\n");
        struct ConHandle *ch = (struct ConHandle *)fh->fh_Arg1;
        if (ch)
        {
            close_con_window(ch);
            fh->fh_Arg1 = 0;
        }
        /* Still call emucall to let host know the handle is closed */
        emucall1 (EMU_CALL_DOS_CLOSE, (ULONG) fh);
    }
    else
    {
        l = emucall1 (EMU_CALL_DOS_CLOSE, (ULONG) fh);
        DPRINTF (LOG_DEBUG, "_dos: Close() result from emucall1: l=%ld\n", l);

        if (l<0)
        {
            SetIoErr(fh->fh_Arg2);
        }
    }

    lxa_dos_buffer_state_discard(fh);
    
    /* Free the FileHandle */
    FreeDosObject (DOS_FILEHANDLE, fh);

    return l >= 0 ? DOSTRUE : DOSFALSE;
}

LONG _dos_Read ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                 register BPTR                file    __asm("d1"),
                                 register APTR                buffer  __asm("d2"),
                                 register LONG                length  __asm("d3"))
{
    struct FileHandle *fh = (struct FileHandle *) BADDR(file);
    int l;

    DPRINTF (LOG_DEBUG, "_dos: Read called: file=0x%08lx length=%ld\n", file, length);

    /* A NULL handle fails with ERROR_INVALID_LOCK (verified on AmigaOS 3.1) */
    if (!file)
    {
        SetIoErr(ERROR_INVALID_LOCK);
        return -1;
    }
    
    /* Check if this is a CON:/RAW: window */
    if (fh->fh_Func3 == FILE_KIND_CON)
    {
        struct ConHandle *ch = (struct ConHandle *)fh->fh_Arg1;
        DPRINTF (LOG_DEBUG, "_dos: Read() FILE_KIND_CON, ch=0x%08lx\n", ch);
        if (ch)
        {
            l = con_read(ch, buffer, length);
            DPRINTF (LOG_DEBUG, "_dos: Read() con_read result: l=%ld\n", l);
        }
        else
        {
            l = -1;
            SetIoErr(ERROR_OBJECT_NOT_FOUND);
        }
    }
    else
    {
        BOOL terminal = fh->fh_Func3 == FILE_KIND_CONSOLE;

        /* The other tasks go on until a line is typed in the terminal.  Nobody
         * else may take it between the look and the read, which would wait in the
         * host then, and all of lxa with it. */
        if (terminal)
        {
            Forbid();
            while (emucall2(EMU_CALL_DOS_WAITFORCHAR, (ULONG)fh, WAITFORCHAR_TICK_US) == WAITFORCHAR_AGAIN)
            {
                Permit();
                _dos_Delay(DOSBase, 1);
                Forbid();
            }
        }
        l = emucall3 (EMU_CALL_DOS_READ, (ULONG) fh, (ULONG) buffer, length);
        if (terminal)
            Permit();

        DPRINTF (LOG_DEBUG, "_dos: Read() result: l=%ld\n", l);

        if (l<0)
        {
            SetIoErr(fh->fh_Arg2);
        }
        else if (fh->fh_Type)
        {
            SetIoErr(0);    /* successful packet (AmigaOS 3.1); NIL: gets none */
        }
    }

    return l;
}

LONG _dos_Write ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                  register BPTR                file    __asm("d1"),
                                  register CONST APTR          buffer  __asm("d2"),
                                  register LONG                length  __asm("d3"))
{
    DPRINTF (LOG_DEBUG, "_dos: Write called, file=0x%08lx buffer=0x%08lx length=%ld\n\n", file, buffer, length);

    /* A NULL handle fails with ERROR_INVALID_LOCK (verified on AmigaOS 3.1) */
    if (!file)
    {
        SetIoErr(ERROR_INVALID_LOCK);
        return -1;
    }

    // U_hexdump (LOG_INFO, buffer, length);

    struct FileHandle *fh = (struct FileHandle *) BADDR(file);
    int l;
    
    /* Check if this is a CON:/RAW: window */
    if (fh->fh_Func3 == FILE_KIND_CON)
    {
        struct ConHandle *ch = (struct ConHandle *)fh->fh_Arg1;
        DPRINTF (LOG_DEBUG, "_dos: Write() FILE_KIND_CON, ch=0x%08lx\n", ch);
        if (ch)
        {
            l = con_write(ch, buffer, length);
            DPRINTF (LOG_DEBUG, "_dos: Write() con_write result: l=%ld\n", l);
            if (l >= 0)
                SetIoErr(0);    /* as for a file (probe dos/nocon) */
        }
        else
        {
            l = -1;
            SetIoErr(ERROR_OBJECT_NOT_FOUND);
        }
    }
    else
    {
        l = emucall3 (EMU_CALL_DOS_WRITE, (ULONG) fh, (ULONG) buffer, length);

        DPRINTF (LOG_DEBUG, "_dos: Write() result from emucall3: l=%ld\n", l);

        if (l<0)
        {
            SetIoErr(fh->fh_Arg2);
        }
        else if (fh->fh_Type)
        {
            SetIoErr(0);    /* successful packet (AmigaOS 3.1); NIL: gets none */
        }
    }

    return l;
}

BPTR _dos_Input ( register struct DosLibrary * __libBase __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_dos: Input() called.\n");

    struct Process *p = (struct Process *) FindTask (NULL);

    BPTR i = p->pr_CIS;

    DPRINTF (LOG_DEBUG, "_dos: Input() p=0x%08lx, o=%ld\n", p, i);

    return i;
}

BPTR _dos_Output ( register struct DosLibrary * __libBase __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_dos: Output() called.\n");

    struct Process *p = (struct Process *) FindTask (NULL);

    BPTR o = p->pr_COS;

    DPRINTF (LOG_DEBUG, "_dos: Output() p=0x%08lx, o=%ld\n", p, o);

    return o;
}

LONG _dos_Seek ( register struct DosLibrary * __libBase __asm("a6"),
                                 register BPTR file      __asm("d1"),
                                 register LONG position  __asm("d2"),
                                 register LONG mode      __asm("d3"))
{
    mode = (LONG)(WORD)mode; /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_dos: Seek() called file=0x%08lx, position=%d, mode=%d\n", file, position, mode);

    /* A NULL handle fails with ERROR_INVALID_LOCK (verified on AmigaOS 3.1) */
    if (!file)
    {
        SetIoErr(ERROR_INVALID_LOCK);
        return -1;
    }

    struct FileHandle *fh = (struct FileHandle *) BADDR(file);
    struct lxa_dos_buffer_state *state = lxa_dos_buffer_state_from_fh(fh);
    struct lxa_dos_inject *line = lxa_dos_injected(fh);
    BOOL others = state && state->o.writing;
    LONG unread;
    int l;

    /* buffered data: pending output is written, read-ahead given back; the
     * position is the logical one (AmigaOS 3.1, Tests/Probes/dos/bufblock) */
    if (!lxa_dos_wflush(__libBase, fh, FALSE))
        return -1;
    Forbid();
    others = state && lxa_dos_others(fh, state, line, others);
    unread = others ? 0 : lxa_dos_unread(fh, state);
    /* in a file 3.1 goes on when that fails (inputbuf); what came from a pipe
     * would be lost */
    if (unread > 0 && fh->fh_Func3 != FILE_KIND_CON && lxa_dos_raw_seek(fh, -unread, OFFSET_CURRENT) < 0 &&
        fh->fh_Func3 != FILE_KIND_REGULAR)
    {
        Permit();
        return -1;
    }
    if (!others && (!state || !state->o.writing))
        lxa_dos_buffer_empty(fh);
    Permit();

    if (fh->fh_Func3 == FILE_KIND_CON)      /* succeeds (probe dos/conauto) */
        l = 0;
    else
        l = emucall3 (EMU_CALL_DOS_SEEK, (ULONG) fh, (ULONG) position, (ULONG) mode);

    DPRINTF (LOG_DEBUG, "_dos: Seek() result from emucall3: l=%ld\n", l);

    if (l<0)
    {
        SetIoErr(fh->fh_Arg2);
        return l;
    }

    SetIoErr(0);    /* successful packet (AmigaOS 3.1) */
    return l;
}

LONG _dos_DeleteFile ( register struct DosLibrary * __libBase __asm("a6"),
                                                        register CONST_STRPTR ___name  __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: DeleteFile() called, name=%s\n", ___name ? (char *)___name : "NULL");

    if (!___name) {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return DOSFALSE;
    }

    /* Resolve relative paths */
    char resolved_path[256];
    const char *path_to_use = resolve_amiga_path((const char *)___name, resolved_path);
    
    LONG result = emucall1(EMU_CALL_DOS_DELETE, (ULONG)path_to_use);

    DPRINTF (LOG_DEBUG, "_dos: DeleteFile() result: %ld\n", result);

    if (!result) {
        SetIoErr(emucall1(EMU_CALL_DOS_LASTERROR, 0));
        return DOSFALSE;
    }

    SetIoErr(0);    /* successful packet (AmigaOS 3.1) */
    return DOSTRUE;
}

LONG _dos_Rename ( register struct DosLibrary * __libBase __asm("a6"),
                                                        register CONST_STRPTR ___oldName  __asm("d1"),
                                                        register CONST_STRPTR ___newName  __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: Rename() called, old=%s, new=%s\n", 
             ___oldName ? (char *)___oldName : "NULL",
             ___newName ? (char *)___newName : "NULL");

    if (!___oldName || !___newName) {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return DOSFALSE;
    }

    /* Resolve relative paths */
    char resolved_old[256], resolved_new[256];
    const char *old_to_use = resolve_new_path((const char *)___oldName, resolved_old);
    const char *new_to_use = resolve_new_path((const char *)___newName, resolved_new);
    
    LONG result = emucall2(EMU_CALL_DOS_RENAME, (ULONG)old_to_use, (ULONG)new_to_use);

    DPRINTF (LOG_DEBUG, "_dos: Rename() result: %ld\n", result);

    if (!result) {
        SetIoErr(emucall1(EMU_CALL_DOS_LASTERROR, 0));
        return DOSFALSE;
    }

    SetIoErr(0);    /* successful packet (AmigaOS 3.1) */
    return DOSTRUE;
}

LONG _dos_ErrorReport ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register LONG code __asm("d1"),
                                                        register LONG type __asm("d2"),
                                                        register ULONG arg1 __asm("d3"),
                                                        register struct MsgPort * device __asm("d4"));
BPTR _dos_Lock ( register struct DosLibrary * __libBase __asm("a6"),
                                                        register CONST_STRPTR ___name  __asm("d1"),
                                                        register LONG ___type  __asm("d2"));

/*
 * Lock() as programs call it: a volume that is not there brings up the
 * "Please insert volume" requester (unless pr_WindowPtr is -1); Retry
 * tries again, Cancel fails with ERROR_DEVICE_NOT_MOUNTED (AmigaOS 3.1,
 * probe dos/volreq; Fred Fish hack locks "hack_game:").  lxa's own code
 * calls _dos_Lock() and never asks.
 */
BPTR _dos_LockLVO ( register struct DosLibrary * __libBase __asm("a6"),
                                                        register CONST_STRPTR ___name  __asm("d1"),
                                                        register LONG ___type  __asm("d2"))
{
    struct DosLibrary *DOSBase = __libBase;

    for (;;)
    {
        BPTR l = _dos_Lock(__libBase, ___name, ___type);
        const char *c;

        if (!l && IoErr() == ERROR_NO_DISK && lxa_dos_df_unit(___name) >= 0)
        {
            /* "No disk present in device DF0:" */
            if (_dos_ErrorReport(DOSBase, ERROR_NO_DISK, REPORT_TASK, 0,
                                 lxa_dos_df_port(lxa_dos_df_unit(___name))) != DOSFALSE)
                return 0;
            continue;
        }
        if (l || IoErr() != ERROR_DEVICE_NOT_MOUNTED || !___name)
            return l;
        for (c = (const char *)___name; *c && *c != ':'; c++)
            ;
        if (*c != ':' || c == (const char *)___name)
            return l;
        DPRINTF(LOG_DEBUG, "_dos: Lock(): asking for the volume of %s\n", ___name);
        if (_dos_ErrorReport(DOSBase, ERROR_DEVICE_NOT_MOUNTED, REPORT_INSERT, (ULONG)___name, NULL) != DOSFALSE)
            return 0;
    }
}

BPTR _dos_Lock ( register struct DosLibrary * __libBase __asm("a6"),
                                                        register CONST_STRPTR ___name  __asm("d1"),
                                                        register LONG ___type  __asm("d2"))
{
    ___type = (LONG)(WORD)___type; /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_dos: Lock() called, name=%s, type=%ld\n", ___name ? (char *)___name : "NULL", ___type);

    /* a NULL name is the empty one: the current directory (AmigaOS 3.1,
     * probe dos/locknull; Fred Fish Slideshow) */
    if (!___name)
        ___name = (CONST_STRPTR)"";

    /* Resolve relative paths */
    char resolved_path[256];
    const char *path_to_use = resolve_amiga_path((const char *)___name, resolved_path);

    ULONG lock_id = emucall2(EMU_CALL_DOS_LOCK, (ULONG)path_to_use, (ULONG)___type);

    DPRINTF (LOG_DEBUG, "_dos: Lock() result: lock_id=%lu\n", lock_id);

    if (lock_id == 0) {
        LONG err = emucall1(EMU_CALL_DOS_LASTERROR, 0);
        /* a floppy drive lxa has no disk for (probe dos/dfhandler) */
        if (err == ERROR_DEVICE_NOT_MOUNTED && lxa_dos_df_unit((CONST_STRPTR)path_to_use) >= 0)
            err = ERROR_NO_DISK;
        SetIoErr(err);
        return 0;
    }

    /* The lock_id from host is used directly as BPTR */
    SetIoErr(0);    /* successful packet (AmigaOS 3.1) */
    return (BPTR)lock_id;
}

void _dos_UnLock ( register struct DosLibrary * __libBase __asm("a6"),
                                                        register BPTR ___lock  __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: UnLock() called, lock=0x%08lx\n", ___lock);

    if (!___lock) return;

    emucall1(EMU_CALL_DOS_UNLOCK, (ULONG)___lock);
}

BPTR _dos_DupLock ( register struct DosLibrary * __libBase __asm("a6"),
                                                        register BPTR ___lock  __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: DupLock() called, lock=0x%08lx\n", ___lock);

    if (!___lock) return 0;

    ULONG lock_id = emucall1(EMU_CALL_DOS_DUPLOCK, (ULONG)___lock);

    DPRINTF (LOG_DEBUG, "_dos: DupLock() result: lock_id=%lu\n", lock_id);

    if (!lock_id)
    {
        LONG err = emucall1(EMU_CALL_DOS_LASTERROR, 0);
        if (err)
            SetIoErr(err);
    }

    return (BPTR)lock_id;
}

LONG _dos_Examine ( register struct DosLibrary * __libBase __asm("a6"),
                                                        register BPTR ___lock  __asm("d1"),
                                                        register struct FileInfoBlock * ___fileInfoBlock  __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: Examine() called, lock=0x%08lx, fib=0x%08lx\n", ___lock, ___fileInfoBlock);

    if (!___lock || !___fileInfoBlock) {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return DOSFALSE;
    }

    LONG result = emucall2(EMU_CALL_DOS_EXAMINE, (ULONG)___lock, (ULONG)___fileInfoBlock);

    DPRINTF (LOG_DEBUG, "_dos: Examine() result: %ld\n", result);

    if (!result) {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return DOSFALSE;
    }

    SetIoErr(0);    /* successful packet (AmigaOS 3.1) */
    return DOSTRUE;
}

LONG _dos_ExNext ( register struct DosLibrary * __libBase __asm("a6"),
                                                        register BPTR ___lock  __asm("d1"),
                                                        register struct FileInfoBlock * ___fileInfoBlock  __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: ExNext() called, lock=0x%08lx, fib=0x%08lx\n", ___lock, ___fileInfoBlock);

    if (!___lock || !___fileInfoBlock) {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return DOSFALSE;
    }

    LONG result = emucall2(EMU_CALL_DOS_EXNEXT, (ULONG)___lock, (ULONG)___fileInfoBlock);

    DPRINTF (LOG_DEBUG, "_dos: ExNext() result: %ld\n", result);

    if (!result) {
        SetIoErr(ERROR_NO_MORE_ENTRIES);
        return DOSFALSE;
    }

    return DOSTRUE;
}

LONG _dos_Info ( register struct DosLibrary * __libBase __asm("a6"),
                                                        register BPTR ___lock  __asm("d1"),
                                                        register struct InfoData * ___parameterBlock  __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: Info() called, lock=0x%08lx, infodata=0x%08lx\n", ___lock, ___parameterBlock);

    if (!___lock || !___parameterBlock) {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return DOSFALSE;
    }

    LONG result = emucall2(EMU_CALL_DOS_INFO, (ULONG)___lock, (ULONG)___parameterBlock);

    DPRINTF (LOG_DEBUG, "_dos: Info() result: %ld\n", result);

    if (!result) {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return DOSFALSE;
    }

    return DOSTRUE;
}

BPTR _dos_CreateDir ( register struct DosLibrary * __libBase __asm("a6"),
                                                        register CONST_STRPTR ___name  __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: CreateDir() called, name=%s\n", ___name ? (char *)___name : "NULL");

    if (!___name) {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return 0;
    }

    /* Resolve relative paths */
    char resolved_path[256];
    const char *path_to_use = resolve_new_path((const char *)___name, resolved_path);
    
    ULONG lock_id = emucall1(EMU_CALL_DOS_CREATEDIR, (ULONG)path_to_use);

    DPRINTF (LOG_DEBUG, "_dos: CreateDir() result: lock_id=%lu\n", lock_id);

    if (lock_id == 0) {
        SetIoErr(emucall1(EMU_CALL_DOS_LASTERROR, 0));
        return 0;
    }

    SetIoErr(0);    /* successful packet (AmigaOS 3.1) */
    return (BPTR)lock_id;
}

BPTR _dos_CurrentDir ( register struct DosLibrary * __libBase __asm("a6"),
                                                        register BPTR ___lock  __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: CurrentDir() called, lock=0x%08lx\n", ___lock);

    struct Process *me = U_getCurrentProcess();
    BPTR old_lock = me->pr_CurrentDir;
    me->pr_CurrentDir = ___lock;

    if (me->pr_CLI)
    {
        struct CommandLineInterface *cli = (struct CommandLineInterface *)BADDR(me->pr_CLI);
        sync_cli_setname_from_lock(cli, ___lock);
    }

    DPRINTF (LOG_DEBUG, "_dos: CurrentDir() old_lock=0x%08lx\n", old_lock);

    return old_lock;
}

LONG _dos_IoErr ( register struct DosLibrary * __dos_a6 __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_dos: IoErr() called.\n");

    struct Process *me = U_getCurrentProcess();

    if (!lxa_dos_is_process(me))
        return 0;

    return me->pr_Result2;
}

struct MsgPort * _dos_CreateProc ( register struct DosLibrary * __libBase __asm("a6"),
                                                   register CONST_STRPTR ___name  __asm("d1"),
                                                   register LONG ___pri  __asm("d2"),
                                                   register BPTR ___segList  __asm("d3"),
                                                   register LONG ___stackSize  __asm("d4"))
{
    (void)__libBase;   /* dos works with any a6 (AmigaOS 3.1, tests/probes/dos/a6base.c) */
    (void)DOSBase;

    ___pri = (LONG)(WORD)___pri; /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_dos: CreateProc() name='%s' pri=%ld seglist=0x%08lx stackSize=%ld\n",
             ___name ? (const char*)___name : "(null)", ___pri, (ULONG)___segList, ___stackSize);

    /*
     * CreateProc() is the old-style (pre-V36) process creation function.
     * It creates a process from a seglist and returns the process's MsgPort.
     *
     * We implement this using CreateNewProc() internally.
     */
    
    if (!___segList) {
        DPRINTF (LOG_ERROR, "_dos: CreateProc() called with NULL seglist\n");
        return NULL;
    }
    
    /* Build tags for CreateNewProc */
    struct TagItem procTags[] = {
        { NP_Seglist, (ULONG)___segList },
        { NP_Name, (ULONG)(___name ? ___name : (CONST_STRPTR)"Background Process") },
        { NP_Priority, (LONG)___pri },
        { NP_StackSize, ___stackSize > 0 ? (ULONG)___stackSize : 4096 },
        { NP_FreeSeglist, FALSE },  /* CreateProc does NOT free seglist on exit */
        /* AmigaOS 3.1 (probe dos/newprocrun): the process gets no I/O
         * streams and no current/home directory of the caller - a
         * detaching program's child must not share (and later close) the
         * handles of the process that started it */
        { NP_Input, 0 },
        { NP_Output, 0 },
        { NP_CloseInput, FALSE },
        { NP_CloseOutput, FALSE },
        { NP_CurrentDir, 0 },
        { NP_HomeDir, 0 },
        { NP_CopyVars, FALSE },     /* nor its variables (probe dos/copyvars) */
        { TAG_DONE, 0 }
    };
    
    struct Process *proc = CreateNewProc(procTags);
    DPRINTF (LOG_DEBUG, "_dos: CreateNewProc() done, process=0x%08lx\n", (ULONG)proc);
    if (!proc) {
        DPRINTF (LOG_ERROR, "_dos: CreateProc() - CreateNewProc failed\n");
        return NULL;
    }
    
    /* Return the process's MsgPort */
    struct MsgPort *msgPort = &proc->pr_MsgPort;
    DPRINTF (LOG_DEBUG, "_dos: CreateProc() returning MsgPort=0x%08lx\n", (ULONG)msgPort);
    
    /* Debug: Show A5 frame to find return address */
    /* LINK A5 saves old A5 at (A5), return address is at 4(A5) */
    {
        register ULONG *a5 __asm("a5");
        DPRINTF (LOG_DEBUG, "_dos: CreateProc() A5=0x%08lx, [A5]=0x%08lx, retaddr=[A5+4]=0x%08lx\n", 
                 (ULONG)a5, a5[0], a5[1]);
    }
    
    return msgPort;
}

/* where Exit() called by a process's NP_ExitCode function goes: it is not called again,
 * and the process stays for ever, with all that it has (AmigaOS 3.1, probe dos/procend) */
static void lxa_dos_stay(void)
{
    for (;;)
        Wait(0x80000000UL);
}

/* flags: PRF_FREE... and PRF_CLOSE... */
static void lxa_dos_release(struct DosLibrary *DOSBase, struct Process *me, ULONG flags)
{
    if (flags & PRF_FREECURRDIR)
        UnLock(me->pr_CurrentDir);
    UnLock(me->pr_HomeDir);
    if (flags & PRF_CLOSEOUTPUT)
        Close(me->pr_COS);
    if ((flags & PRF_CLOSEINPUT) && !((flags & PRF_CLOSEOUTPUT) && me->pr_CIS == me->pr_COS))
        Close(me->pr_CIS);
    while (lxa_dos_inject_restore(&me->pr_Task, NULL))
        ;
    if (flags & PRF_FREEARGS)
        FreeVec(me->pr_Arguments);
    me->pr_CurrentDir = me->pr_HomeDir = 0;     /* the handles stay there (probe dos/sysnomem) */
    me->pr_Arguments = NULL;
}

/*
 * The end of a process, or of a command.  The order for a process is that of AmigaOS 3.1
 * (probe dos/procend): NP_ExitCode finds everything as it was; then go the current and
 * the home directory, output, input, the CLI, and the task number last.  pr_Flags as they
 * were before NP_ExitCode say what is released, and it is what the process has then.
 * A shell that System() started has nothing but its CLI any more when that is called.
 */
void _dos_Exit ( register struct DosLibrary * __libBase __asm("a6"),
                 register LONG ___returnCode  __asm("d1"))
{
    (void)__libBase;   /* dos works with any a6 (AmigaOS 3.1, tests/probes/dos/a6base.c) */
    (void)DOSBase; /* used by FreeDosObject macro */

    DPRINTF (LOG_DEBUG, "_dos: Exit() called, returnCode=%ld\n", ___returnCode);

    struct Process *me = U_getCurrentProcess();

    /* A command started by RunCommand() returns from RunCommand() with the
     * return code: the stack goes back to the frame pr_ReturnAddr points
     * at (AmigaOS: sp = pr_ReturnAddr - 4; rts). */
    if (me && IS_PROCESS(me) && me->pr_ReturnAddr)
    {
        register LONG rc_d0 __asm("d0") = ___returnCode;
        register APTR frame_a0 __asm("a0") = me->pr_ReturnAddr;

        __asm volatile ("lea -4(%%a0), %%sp\n\t"
                        "rts"
                        : : "r" (rc_d0), "r" (frame_a0) : "memory");
    }

    ULONG flags = me->pr_Flags;
    BPTR segment = U_processSegArray(me)[3];

    if (me->pr_ExitCode == (APTR)lxa_dos_runcommand_exit_cleanup)
    {
        lxa_dos_release(DOSBase, me, flags);
        flags &= PRF_FREECLI | PRF_FREESEGLIST;
        me->pr_Flags = flags & PRF_FREECLI;
    }
    if (me->pr_ExitCode)
    {
        APTR frame[2] = { (APTR)lxa_dos_stay, NULL };   /* for the return above */

        me->pr_ReturnAddr = &frame[1];
        lxa_dos_call_exit(me->pr_ExitCode, ___returnCode, me->pr_ExitData);
        me->pr_ReturnAddr = NULL;
    }
    lxa_dos_release(DOSBase, me, flags);
    if (flags & PRF_FREESEGLIST)
        UnLoadSeg(segment);

    /* Only the process's own CLI: a program that detached itself may have
     * put its parent's there (probe dos/sharedcli) */
    if (me->pr_CLI && (flags & PRF_FREECLI))
    {
        APTR cli = BADDR(me->pr_CLI);

        me->pr_CLI = 0;
        FreeDosObject(DOS_CLI, cli);
    }

    /* its variables and aliases: a shell sets some for each command (probe dos/climem) */
    lxa_dos_free_vars(&me->pr_LocalVars);

    /* so that other processes can have it */
    if (me->pr_TaskNum > 0)
    {
        freeTaskNum(me->pr_TaskNum);
        me->pr_TaskNum = 0;
    }

    /* Remove ourselves from the task system. This will not return. */
    RemTask(NULL);

    /* Should never reach here */
    LPRINTF (LOG_ERROR, "_dos: Exit() RemTask returned - this should not happen!\n");
    assert(FALSE);
}

static BOOL lxa_ld_read_string(struct DosLibrary *DOSBase, const LONG *funcs, BPTR f, char **res);

/*
 * Hunk loader I/O.  Without a function array the loader uses Read() and
 * AllocMem()/FreeMem(); InternalLoadSeg() passes the caller's array:
 *   funcs[0] ReadFunc(readhandle, buffer, length)(d1/d2/d3)
 *   funcs[1] AllocFunc(size, flags)(d0/d1)
 *   funcs[2] FreeFunc(memory, size)(a1/d0)
 * all called with a6 = DOSBase.  Every hunk is one allocation: the first
 * longword holds the allocation size, the seglist BPTR points at the second
 * (the link to the next hunk) - the AmigaOS segment layout.
 */
static LONG lxa_ld_read(struct DosLibrary *DOSBase, const LONG *funcs, BPTR fh, APTR buf, LONG len)
{
    if (!funcs)
        return Read(fh, buf, len);

    {
        register LONG d0 __asm("d0");
        register LONG d1 __asm("d1") = (LONG)fh;
        register LONG d2 __asm("d2") = (LONG)buf;
        register LONG d3 __asm("d3") = len;
        register APTR a0 __asm("a0") = (APTR)funcs[0];
        register struct DosLibrary *a6 __asm("a6") = DOSBase;

        __asm volatile ("jsr (%%a0)"
                        : "=r" (d0), "+r" (d1), "+r" (a0)
                        : "r" (d2), "r" (d3), "r" (a6)
                        : "a1", "cc", "memory");
        return d0;
    }
}

static ULONG *lxa_ld_alloc(struct DosLibrary *DOSBase, const LONG *funcs, ULONG size, ULONG flags)
{
    ULONG *mem;

    if (!funcs)
    {
        mem = (ULONG *)AllocMem(size, flags);
    }
    else
    {
        register LONG d0 __asm("d0") = (LONG)size;
        register LONG d1 __asm("d1") = (LONG)flags;
        register APTR a0 __asm("a0") = (APTR)funcs[1];
        register struct DosLibrary *a6 __asm("a6") = DOSBase;

        __asm volatile ("jsr (%%a0)"
                        : "+r" (d0), "+r" (d1), "+r" (a0)
                        : "r" (a6)
                        : "a1", "cc", "memory");
        mem = (ULONG *)d0;
    }

    if (mem)
        mem[0] = size;
    return mem;
}

static void lxa_ld_free(struct DosLibrary *DOSBase, const LONG *funcs, ULONG *mem)
{
    if (!mem)
        return;

    if (!funcs)
    {
        FreeMem(mem, mem[0]);
    }
    else
    {
        register LONG d0 __asm("d0") = (LONG)mem[0];
        register LONG d1 __asm("d1");
        register APTR a1 __asm("a1") = mem;
        register APTR a0 __asm("a0") = (APTR)funcs[2];
        register struct DosLibrary *a6 __asm("a6") = DOSBase;

        __asm volatile ("jsr (%%a0)"
                        : "+r" (d0), "=r" (d1), "+r" (a1), "+r" (a0)
                        : "r" (a6)
                        : "cc", "memory");
    }
}

static BOOL lxa_ld_read_string(struct DosLibrary *DOSBase, const LONG *funcs, BPTR f, char **res)
{
    ULONG num_longs;
    ULONG l;
    char *str;

    if (lxa_ld_read(DOSBase, funcs, f, &num_longs, 4) != 4)
        return FALSE;

    if (num_longs == 0)
    {
        *res = NULL;
        return TRUE;
    }

    l = num_longs * 4;
    str = AllocVec(l + 1, MEMF_CLEAR);
    if (!str || lxa_ld_read(DOSBase, funcs, f, str, l) != (LONG)l)
        return FALSE;

    *res = str;
    return TRUE;
}

#define HUNK_TYPE_OVERLAY 0x3F5
#define HUNK_TYPE_DREL32  0x3F7
#define HUNK_TYPE_RELOC32SHORT 0x3FC
#define HUNK_TYPE_RELRELOC32   0x3FD
#define HUNK_TYPE_BREAK   0x3F6
#define LXA_OVERLAY_MAGIC 0x0000ABCD

static BPTR lxa_dos_loadseg_handle_ovl(struct DosLibrary *DOSBase,
                                       BPTR fh,
                                       CONST_STRPTR debug_name,
                                       BOOL close_handle,
                                       const LONG *funcs,
                                       ULONG *node_table);

static BPTR lxa_dos_loadseg_handle(struct DosLibrary *DOSBase,
                                   BPTR fh,
                                   CONST_STRPTR debug_name,
                                   BOOL close_handle,
                                   const LONG *funcs)
{
    return lxa_dos_loadseg_handle_ovl(DOSBase, fh, debug_name, close_handle, funcs, NULL);
}

/*
 * Overlaid executables (HUNK_OVERLAY, AmigaDOS manual; behaviour verified
 * on AmigaOS 3.1 with probe dos/overlay): LoadSeg() loads the root node, reads the overlay
 * table and stops; the root's first hunk carries $ABCD in its third
 * longword, LoadSeg() fills in the open file (which stays open), the
 * overlay table, the hunk table (BPTR) and the global vector, and the
 * program's overlay manager later loads nodes with LoadSeg(NULL) and
 * D2 = hunk table, D3 = file, the file positioned at the node (Phase 237c:
 * Fred Fish's "Movie" players, MRBackup, DataEasy ... are overlaid).
 * node_table: load one node into that hunk table (up to HUNK_BREAK).
 */
static BPTR lxa_dos_loadseg_handle_ovl_inner(struct DosLibrary *DOSBase,
                                             BPTR fh,
                                             CONST_STRPTR debug_name,
                                             BOOL close_handle,
                                             const LONG *funcs,
                                             ULONG *node_table);

/* LoadSeg() reads its file in large buffered blocks on AmigaOS 3.1; lxa's
 * loader reads every longword with Read().  While it loads, the host
 * charges the file operations' emulated time as for 4 KB reads (Phase
 * 237d, probe dos/iotime) instead of per call. */
static BPTR lxa_dos_loadseg_handle_ovl(struct DosLibrary *DOSBase,
                                       BPTR fh,
                                       CONST_STRPTR debug_name,
                                       BOOL close_handle,
                                       const LONG *funcs,
                                       ULONG *node_table)
{
    BPTR r;

    if (funcs)
        return lxa_dos_loadseg_handle_ovl_inner(DOSBase, fh, debug_name, close_handle, funcs, node_table);
    emucall1(EMU_CALL_DOS_IOCOST, 0);
    r = lxa_dos_loadseg_handle_ovl_inner(DOSBase, fh, debug_name, close_handle, funcs, node_table);
    emucall1(EMU_CALL_DOS_IOCOST, 1);
    return r;
}

static BPTR lxa_dos_loadseg_handle_ovl_inner(struct DosLibrary *DOSBase,
                                             BPTR fh,
                                             CONST_STRPTR debug_name,
                                             BOOL close_handle,
                                             const LONG *funcs,
                                             ULONG *node_table)
{
    ULONG *overlay_table = NULL;
    BOOL success = FALSE;
    ULONG table_size = 0;
    ULONG hunk_first_slot = 0;
    ULONG last_hunk_slot = 0;
    ULONG *hunk_table = NULL;
    ULONG hunk_first = 0;
    CONST_STRPTR load_name = debug_name ? debug_name : (CONST_STRPTR)"<fh>";

    if (!fh)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return 0;
    }

    {
        ULONG ht;
        if (lxa_ld_read(DOSBase, funcs, fh, &ht, 4) != 4)
        {
            DPRINTF(LOG_DEBUG, "_dos: LoadSeg() failed to read header hunk type\n");
            goto finish;
        }
        DPRINTF(LOG_DEBUG, "_dos: LoadSeg() header hunk type: 0x%08lx\n", ht);
        if (ht != HUNK_TYPE_HEADER)
        {
            SetIoErr(ERROR_OBJECT_WRONG_TYPE);      /* AmigaOS 3.1, probe dos/loadfail */
            goto finish;
        }
    }

    {
        ULONG num_longs;
        if (lxa_ld_read(DOSBase, funcs, fh, &num_longs, 4) != 4)
            goto finish;
        if (num_longs)
        {
            SetIoErr(ERROR_FILE_NOT_OBJECT);
            goto finish;
        }
    }

    if (lxa_ld_read(DOSBase, funcs, fh, &table_size, 4) != 4)
        goto finish;
    if (lxa_ld_read(DOSBase, funcs, fh, &hunk_first_slot, 4) != 4)
        goto finish;
    if (lxa_ld_read(DOSBase, funcs, fh, &last_hunk_slot, 4) != 4)
        goto finish;

    DPRINTF(LOG_DEBUG,
            "_dos: LoadSeg() reading hunk header, table_size=%ld, hunk_first_slot=%ld, last_hunk_slot=%ld\n",
            table_size, hunk_first_slot, last_hunk_slot);

    if (node_table)
    {
        hunk_table = node_table;
    }
    else
    {
        /* the hunk table is allocated (and freed) through the loader's
         * AllocFunc/FreeFunc too, as on AmigaOS 3.1 */
        hunk_table = lxa_ld_alloc(DOSBase, funcs, (table_size + 2) * 4, MEMF_PUBLIC | MEMF_CLEAR);
        if (!hunk_table)
        {
            SetIoErr(ERROR_NO_FREE_STORE);
            goto finish;
        }
        hunk_table++;
        {
            ULONG k;
            for (k = 0; k <= table_size; k++)
                hunk_table[k] = 0;
        }
    }

    {
        ULONG hunk_prev = 0;
        ULONG i;

        for (i = hunk_first_slot; i <= last_hunk_slot; i++)
        {
            ULONG cnt;
            ULONG mem_flags;
            ULONG mem_size;
            ULONG req = MEMF_CLEAR | MEMF_PUBLIC;
            ULONG *hunk_ptr;

            if (lxa_ld_read(DOSBase, funcs, fh, &cnt, 4) != 4)
                goto finish;

            mem_flags = (cnt & 0xC0000000) >> 29;
            mem_size = (cnt & 0x3FFFFFFF) * 4;

            if (mem_flags == (MEMF_FAST | MEMF_CHIP))
            {
                if (lxa_ld_read(DOSBase, funcs, fh, &req, 4) != 4)
                    goto finish;
            }
            else
            {
                req |= mem_flags;
            }

            /* size longword + link + hunk data */
            mem_size += 8;
            hunk_ptr = lxa_ld_alloc(DOSBase, funcs, mem_size, req);
            if (!hunk_ptr)
            {
                SetIoErr(ERROR_NO_FREE_STORE);
                goto finish;
            }
            hunk_ptr = (ULONG *)hunk_ptr + 1;

            hunk_table[i] = MKBADDR(hunk_ptr);
            if (!hunk_first)
                hunk_first = hunk_table[i];
            if (hunk_prev)
                ((BPTR *)(BADDR(hunk_prev)))[0] = hunk_table[i];
            hunk_prev = hunk_table[i];
        }
    }

    {
        ULONG hunk_type;
        ULONG hunk_cur = hunk_first_slot;
        ULONG hunk_last = 0;
        BOOL in_hunk = FALSE;       /* since code, data or bss, until HUNK_END */
        LONG got;

        while ((got = lxa_ld_read(DOSBase, funcs, fh, &hunk_type, 4)) == 4)
        {
            hunk_type &= 0x3FFFFFFF;

            switch (hunk_type)
            {
                case HUNK_TYPE_CODE:
                case HUNK_TYPE_DATA:
                case HUNK_TYPE_BSS:
                {
                    ULONG cnt;
                    if (lxa_ld_read(DOSBase, funcs, fh, &cnt, 4) != 4)
                        goto finish;

                    if (hunk_type != HUNK_TYPE_BSS)
                    {
                        APTR hunk_mem = BADDR(hunk_table[hunk_cur] + 1);
                        ULONG hunk_size = cnt * 4;
                        if (lxa_ld_read(DOSBase, funcs, fh, hunk_mem, hunk_size) != hunk_size)
                            goto finish;
                    }

                    hunk_last = hunk_cur;
                    hunk_cur++;
                    in_hunk = TRUE;
                    break;
                }

                case HUNK_TYPE_RELOC32:
                {
                    while (TRUE)
                    {
                        ULONG cnt;
                        ULONG hunk_id;

                        if (lxa_ld_read(DOSBase, funcs, fh, &cnt, 4) != 4)
                            goto finish;
                        if (!cnt)
                            break;
                        if (lxa_ld_read(DOSBase, funcs, fh, &hunk_id, 4) != 4)
                            goto finish;

                        /* the offsets in blocks: one Read() per longword
                         * made large programs slow to load */
                        while (cnt > 0)
                        {
                            ULONG offsets[32];   /* small: LoadSeg runs on 4 KB stacks */
                            ULONG n = cnt > 32 ? 32 : cnt, i;
                            UBYTE *base = (UBYTE *)BADDR(hunk_table[hunk_last] + 1);
                            ULONG target = (ULONG)BADDR(hunk_table[hunk_id] + 1);

                            if (lxa_ld_read(DOSBase, funcs, fh, offsets, n * 4) != (LONG)(n * 4))
                                goto finish;
                            for (i = 0; i < n; i++)
                                *(ULONG *)(base + offsets[i]) += target;
                            cnt -= n;
                        }
                    }
                    break;
                }

                case HUNK_TYPE_SYMBOL:
                {
                    while (TRUE)
                    {
                        char *name;
                        ULONG offset;
                        ULONG hunk_base;

                        if (!lxa_ld_read_string(DOSBase, funcs, fh, &name))
                            goto finish;
                        if (!name)
                            break;
                        if (lxa_ld_read(DOSBase, funcs, fh, &offset, 4) != 4)
                        {
                            FreeVec(name);
                            goto finish;
                        }

                        hunk_base = (ULONG)BADDR(hunk_table[hunk_last] + 1);
                        emucall2(EMU_CALL_SYMBOL, hunk_base + offset, (intptr_t)name);
                        FreeVec(name);              /* the host has a copy */
                    }
                    break;
                }

                case HUNK_TYPE_END:
                    in_hunk = FALSE;
                    break;

                case HUNK_TYPE_NAME:
                {
                    /* skipped (AmigaOS 3.1, probe dos/hunks) */
                    ULONG cnt, skip;
                    if (lxa_ld_read(DOSBase, funcs, fh, &cnt, 4) != 4)
                        goto finish;
                    while (cnt--)
                        if (lxa_ld_read(DOSBase, funcs, fh, &skip, 4) != 4)
                            goto finish;
                    break;
                }

                case HUNK_TYPE_RELOC32SHORT:
                case HUNK_TYPE_DREL32:          /* a short relocation in load files */
                case HUNK_TYPE_RELRELOC32:      /* PC-relative, same layout */
                {
                    /* UWORD count, hunk, offsets...; count 0 ends; padded
                     * to a longword (AmigaOS 3.1, probe dos/hunks) */
                    ULONG words = 0;
                    UWORD w;
                    while (TRUE)
                    {
                        UWORD cnt, hunk_id;
                        if (lxa_ld_read(DOSBase, funcs, fh, &cnt, 2) != 2)
                            goto finish;
                        words++;
                        if (!cnt)
                            break;
                        if (lxa_ld_read(DOSBase, funcs, fh, &hunk_id, 2) != 2)
                            goto finish;
                        words++;
                        while (cnt--)
                        {
                            UWORD offset;
                            ULONG *addr;
                            if (lxa_ld_read(DOSBase, funcs, fh, &offset, 2) != 2)
                                goto finish;
                            words++;
                            addr = (ULONG *)(BADDR(hunk_table[hunk_last] + 1) + offset);
                            if (hunk_type == HUNK_TYPE_RELRELOC32)
                                *addr += (ULONG)BADDR(hunk_table[hunk_id] + 1) - (ULONG)addr;
                            else
                                *addr += (ULONG)BADDR(hunk_table[hunk_id] + 1);
                        }
                    }
                    if (words & 1)
                        if (lxa_ld_read(DOSBase, funcs, fh, &w, 2) != 2)
                            goto finish;
                    break;
                }

                case HUNK_TYPE_OVERLAY:
                {
                    ULONG cnt;
                    if (node_table || overlay_table)
                    {
                        SetIoErr(ERROR_BAD_HUNK);
                        goto finish;
                    }
                    if (lxa_ld_read(DOSBase, funcs, fh, &cnt, 4) != 4)
                        goto finish;
                    overlay_table = AllocVec(cnt * 4 + 8, MEMF_PUBLIC | MEMF_CLEAR);
                    if (!overlay_table)
                    {
                        SetIoErr(ERROR_NO_FREE_STORE);
                        goto finish;
                    }
                    if (lxa_ld_read(DOSBase, funcs, fh, overlay_table, cnt * 4 + 4) != (LONG)(cnt * 4 + 4))
                        goto finish;
                    goto loaded;
                }

                case HUNK_TYPE_BREAK:
                    if (!node_table)
                    {
                        SetIoErr(ERROR_BAD_HUNK);
                        goto finish;
                    }
                    goto loaded;

                case HUNK_TYPE_DEBUG:
                {
                    ULONG cnt;
                    ULONG skip;
                    if (lxa_ld_read(DOSBase, funcs, fh, &cnt, 4) != 4)
                        goto finish;
                    /* read and discard: a custom ReadFunc cannot seek */
                    while (cnt--)
                    {
                        if (lxa_ld_read(DOSBase, funcs, fh, &skip, 4) != 4)
                            goto finish;
                    }
                    break;
                }

                default:
                    SetIoErr(ERROR_BAD_HUNK);       /* AmigaOS 3.1, probe dos/hunks */
                    LPRINTF(LOG_ERROR, "_dos: LoadSeg() unknown hunk type 0x%08lx in file %s\n", hunk_type, load_name);
                    goto finish;
            }
        }
        /* a read error, or the file ends within a hunk (probe dos/loadfail) */
        if (got < 0 || in_hunk)
            goto finish;
    }

loaded:
    success = TRUE;

    if (overlay_table)
    {
        ULONG *h = (ULONG *)BADDR(hunk_table[hunk_first_slot]);

        if (h && h[2] == LXA_OVERLAY_MAGIC)
        {
            h[3] = (ULONG)fh;
            h[4] = (ULONG)overlay_table;
            h[5] = (ULONG)MKBADDR(hunk_table);
            h[6] = (ULONG)DOSBase->dl_GV;
            return hunk_first;          /* file and hunk table stay */
        }
        FreeVec(overlay_table);
        overlay_table = NULL;
        SetIoErr(ERROR_BAD_HUNK);
        success = FALSE;
    }

finish:
    {
        LONG err = IoErr();
        ULONG i;

        if (overlay_table)
            FreeVec(overlay_table);
        if (close_handle)
            Close(fh);

        SetIoErr(err);

        if (!success)
        {
            if (hunk_table)
            {
                for (i = hunk_first_slot; i <= last_hunk_slot; i++)
                {
                    if (hunk_table[i])
                    {
                        lxa_ld_free(DOSBase, funcs, (ULONG *)BADDR(hunk_table[i]) - 1);
                        if (node_table)
                            hunk_table[i] = 0;
                    }
                }
                if (!node_table)
                    lxa_ld_free(DOSBase, funcs, hunk_table - 1);
            }
            hunk_first = 0;
        }
        else if (hunk_table && !node_table)
        {
            lxa_ld_free(DOSBase, funcs, hunk_table - 1);
        }
    }

    return hunk_first;
}

BPTR _dos_LoadSeg ( register struct DosLibrary * __dos_a6 __asm("a6"),
                    register CONST_STRPTR        ___name   __asm("d1"),
                    register BPTR                ___table  __asm("d2"),
                    register BPTR                ___ovfh   __asm("d3"))
{
    BPTR f;

    DPRINTF(LOG_INFO, "_dos: LoadSeg() called, name=%s\n", STRORNULL(___name));

    /* an overlay manager loading a node of its program (see above) */
    if (!___name)
    {
        if (!___table || !___ovfh)
        {
            SetIoErr(ERROR_REQUIRED_ARG_MISSING);
            return 0;
        }
        return lxa_dos_loadseg_handle_ovl(DOSBase, ___ovfh, (CONST_STRPTR)"<overlay node>", FALSE, NULL,
                                          (ULONG *)BADDR(___table));
    }

    f = Open(___name, MODE_OLDFILE);
    if (!f)
    {
        LPRINTF(LOG_ERROR, "_dos: LoadSeg() Open() for name=%s failed\n", STRORNULL(___name));
        return 0;
    }

    return lxa_dos_loadseg_handle(DOSBase, f, ___name, TRUE, NULL);
}

void _dos_UnLoadSeg ( register struct DosLibrary * __libBase __asm("a6"),
                                    register BPTR ___seglist  __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: UnLoadSeg() called for seglist 0x%08lx\n", ___seglist);

    if (!___seglist)
        return;

    /*
     * Walk the seglist chain and free each hunk.
     *
     * LoadSeg allocates each hunk with AllocVec(). The first longword
     * at BADDR(seg) is the BPTR to the next segment in the chain.
     * We walk the chain, freeing each hunk with FreeVec().
     */
    BPTR seg = ___seglist;
    int count = 0;

    {
        ULONG *h = (ULONG *)BADDR(___seglist);
        struct DosLibrary *db = (struct DosLibrary *)__libBase;

        if (h[2] == LXA_OVERLAY_MAGIC && h[6] == (ULONG)db->dl_GV && h[3] && h[5])
        {
            /* an overlaid program: its file, overlay and hunk tables */
            Close((BPTR)h[3]);
            if (h[4])
                FreeVec((APTR)h[4]);
            FreeMem((ULONG *)BADDR(h[5]) - 1, ((ULONG *)BADDR(h[5]))[-1]);
            h[3] = h[4] = h[5] = 0;
        }
    }

    while (seg)
    {
        BPTR *seg_ptr = (BPTR *)BADDR(seg);
        BPTR next = seg_ptr[0];  /* next segment BPTR */

        DPRINTF (LOG_DEBUG, "_dos: UnLoadSeg() freeing segment %d at 0x%08lx (next=0x%08lx)\n",
                 count, seg_ptr, next);

        FreeMem(seg_ptr - 1, seg_ptr[-1]);

        seg = next;
        count++;
    }

    DPRINTF (LOG_DEBUG, "_dos: UnLoadSeg() freed %d segments\n", count);
}


VOID _dos_private0 ( register struct DosLibrary * __dos_a6 __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_dos", "private0");
}

VOID _dos_private1 ( register struct DosLibrary * __dos_a6 __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_dos", "private1");
}

void  _dos_ClearVec (register struct DosLibrary * __libBase __asm("a6"),
                                     register BPTR ___bVector  __asm("d1"),
                                     register BPTR ___upb      __asm("d2"))
{
    PRIVATE_FUNCTION_ERROR("_dos", "ClearVec");
}

void _dos_NoReqLoadSeg (register struct DosLibrary * __libBase __asm("a6"),
                                        register BPTR ___bFileName             __asm("d1"))
{
    PRIVATE_FUNCTION_ERROR("_dos", "NoReqLoadSeg");
}

struct MsgPort * _dos_DeviceProc ( register struct DosLibrary * __libBase __asm("a6"),
                                                        register CONST_STRPTR ___name  __asm("d1"))
{
    struct DevProc *dvp = _dos_GetDeviceProc(__libBase, ___name, NULL);
    struct MsgPort *result = NULL;
    LONG ioerr = ERROR_DEVICE_NOT_MOUNTED;

    if (!dvp)
        return NULL;
    /* the lock is the assign's own; one that would have to be released is
     * nothing for this function (probe dos/devproc: path assigns) */
    if (!(dvp->dvp_Flags & DVPF_UNLOCK))
    {
        result = dvp->dvp_Port;
        ioerr = (LONG)dvp->dvp_Lock;
    }
    _dos_FreeDeviceProc(__libBase, dvp);
    SetIoErr(ioerr);
    return result;
}

LONG _dos_SetComment ( register struct DosLibrary * __libBase __asm("a6"),
                                                        register CONST_STRPTR ___name  __asm("d1"),
                                                        register CONST_STRPTR ___comment  __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: SetComment() called, name=%s, comment=%s\n", 
             ___name ? (char *)___name : "NULL",
             ___comment ? (char *)___comment : "NULL");

    if (!___name) {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return DOSFALSE;
    }

    /* comments hold at most 79 characters (AmigaOS 3.1) */
    if (___comment && strlen((const char *)___comment) > 79) {
        SetIoErr(ERROR_COMMENT_TOO_BIG);
        return DOSFALSE;
    }

    /* Resolve relative paths */
    char resolved_path[256];
    const char *path_to_use = resolve_amiga_path((const char *)___name, resolved_path);

    LONG result = emucall2(EMU_CALL_DOS_SETCOMMENT, (ULONG)path_to_use, (ULONG)___comment);

    DPRINTF (LOG_DEBUG, "_dos: SetComment() result: %ld\n", result);

    if (!result) {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return DOSFALSE;
    }

    return DOSTRUE;
}

LONG _dos_SetProtection ( register struct DosLibrary * __libBase __asm("a6"),
                                                        register CONST_STRPTR ___name  __asm("d1"),
                                                        register LONG ___protect  __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: SetProtection() called, name=%s, protect=0x%08lx\n", 
             ___name ? (char *)___name : "NULL", ___protect);

    if (!___name) {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return DOSFALSE;
    }

    /* Resolve relative paths */
    char resolved_path2[256];
    const char *path_to_use2 = resolve_amiga_path((const char *)___name, resolved_path2);
    
    LONG result = emucall2(EMU_CALL_DOS_SETPROTECTION, (ULONG)path_to_use2, (ULONG)___protect);

    DPRINTF (LOG_DEBUG, "_dos: SetProtection() result: %ld\n", result);

    if (!result) {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return DOSFALSE;
    }

    return DOSTRUE;
}

struct DateStamp * _dos_DateStamp ( register struct DosLibrary *__dos_a6 __asm("a6"),
                                    register struct DateStamp  *ds      __asm("d1"))
{
    struct timeval tv;
    struct Library *timer;

    /* the system time of timer.device (which TR_SETSYSTIME, e.g. C:Date,
     * sets); the host clock until timer.device is there */
    Forbid();
    timer = (struct Library *)FindName(&SysBase->DeviceList, (CONST_STRPTR)"timer.device");
    Permit();
    if (timer)
    {
        struct timeval *tvp = &tv;
        __asm volatile ("move.l %%a6,-(%%sp)\n\t"
                        "move.l %0,%%a6\n\t"
                        "move.l %1,%%a0\n\t"
                        "jsr -66(%%a6)\n\t"
                        "move.l (%%sp)+,%%a6"
                        : : "d" (timer), "d" (tvp)
                        : "d0", "d1", "a0", "a1", "cc", "memory");
    }
    else
        emucall1 (EMU_CALL_GETSYSTIME, (intptr_t) &tv);

    DPRINTF (LOG_DEBUG, "_dos_DateStamp: EMU_CALL_GETSYSTIME -> tv.tv_secs=%ld, tv.tv_micro=%ld\n",
             tv.tv_secs, tv.tv_micro);

    ULONG s = tv.tv_secs;

    // number of days since Jan. 1, 1978
    ds->ds_Days = s / (3600 * 24);
    s %= 3600*24;

    // number of minutes past midnight
    ds->ds_Minute = s / 60;
    s %= 60;

    // number of ticks past the minute
    ds->ds_Tick = (tv.tv_micro + s * 1000000) / 20000;

    DPRINTF (LOG_DEBUG, "_dos_DateStamp: -> ds->ds_Days=%ld, ds->ds_Minute=%ld, ds->ds_Tick=%ld\n",
             ds->ds_Days, ds->ds_Minute, ds->ds_Tick);

    return ds;
}

/* one look for WaitForChar(): the host knows the files, not the windows */
static LONG wait_for_char_once(struct FileHandle *fh, ULONG timeout, BOOL first)
{
    if (fh->fh_Func3 == FILE_KIND_CON)
    {
        struct ConHandle *ch = (struct ConHandle *)fh->fh_Arg1;

        BOOL waiting;

        if (!ch)
            return 0;
        /* a window that has closed meanwhile: that is an answer, too.  Nobody
         * closes it between this look and con_enter(), which would open it again
         * (probe dos/conwaitgo) */
        ObtainSemaphore(&ch->ch_Lock);
        if (!first && !ch->ch_Window) {
            ReleaseSemaphore(&ch->ch_Lock);
            return 1;
        }
        waiting = con_enter(ch);
        ReleaseSemaphore(&ch->ch_Lock);
        if (!waiting)
            return 0;
        waiting = ch->ch_LineLen > 0 || _console_InputWaiting(ch->ch_IORequest);
        con_leave(ch);
        if (waiting)
            return 1;
        return timeout >= WAITFORCHAR_TICK_US ? WAITFORCHAR_AGAIN : 0;
    }
    return emucall2(EMU_CALL_DOS_WAITFORCHAR, (ULONG)fh, timeout);
}

LONG _dos_WaitForChar ( register struct DosLibrary * __libBase __asm("a6"),
                                        register BPTR ___file  __asm("d1"),
                                        register LONG ___timeout  __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: WaitForChar() called, file=0x%08lx, timeout=%ld\n", ___file, ___timeout);

    if (!___file) {
        return DOSFALSE;
    }

    struct FileHandle *fh = (struct FileHandle *) BADDR(___file);
    LONG result = wait_for_char_once(fh, (ULONG)___timeout, TRUE);

    if (result == WAITFORCHAR_AGAIN)
    {
        ULONG timeout = (ULONG)___timeout, ticks;
        struct DateStamp start, now;

        _dos_DateStamp(DOSBase, &start);
        do
        {
            _dos_Delay(DOSBase, 1);
            _dos_DateStamp(DOSBase, &now);
            ticks = (now.ds_Days - start.ds_Days) * (24 * 60 * 60 * TICKS_PER_SECOND)
                  + (now.ds_Minute - start.ds_Minute) * (60 * TICKS_PER_SECOND) + now.ds_Tick - start.ds_Tick;
            result = wait_for_char_once(fh, ticks >= timeout / WAITFORCHAR_TICK_US ? 0
                                            : timeout - ticks * WAITFORCHAR_TICK_US, FALSE);
        } while (result == WAITFORCHAR_AGAIN);
    }

    DPRINTF (LOG_DEBUG, "_dos: WaitForChar() result: %ld\n", result);

    return result ? DOSTRUE : DOSFALSE;
}

BPTR _dos_ParentDir ( register struct DosLibrary * __libBase __asm("a6"),
                                      register BPTR ___lock  __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: ParentDir() called, lock=0x%08lx\n", ___lock);

    if (!___lock) {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return 0;
    }

    ULONG lock_id = emucall1(EMU_CALL_DOS_PARENTDIR, (ULONG)___lock);

    DPRINTF (LOG_DEBUG, "_dos: ParentDir() result: lock_id=%lu\n", lock_id);

    /* A return of 0 is valid - means we're at root (IoErr() == 0) */
    if (!lock_id)
        SetIoErr(emucall1(EMU_CALL_DOS_LASTERROR, 0));
    return (BPTR)lock_id;
}

LONG _dos_IsInteractive ( register struct DosLibrary *__dos_a6 __asm("a6"),
                                   register BPTR               file    __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: IsInteractive() called, file=0x%08lx\n", file);
    struct FileHandle *fh = (struct FileHandle *) BADDR(file);
    ULONG kind = fh->fh_Func3;
    if (kind == FILE_KIND_CON)
        return DOSTRUE;     /* CON:/RAW: windows (probe dos/conauto) */
    if (kind != FILE_KIND_CONSOLE && kind != FILE_KIND_REGULAR)
        return 0;
    /* a file is interactive when it is a device (PRT:) */
    return emucall2(EMU_CALL_DOS_ISINTERACTIVE, fh->fh_Args, kind) ? 1 : 0;
}

void _dos_Delay ( register struct DosLibrary * __libBase __asm("a6"),
                  register ULONG ticks __asm("d1"))
{
    /*
     * Waits with a request on the stack, a copy of the open one in dl_TimeReq: it
     * needs no memory, so it waits when there is none, too (probe exec/allmem8).
     */
    struct ExecBase *SysBase = *(struct ExecBase **)4;
    struct MsgPort port;
    struct timerequest request, *tr = &request;
    struct Process *me = (struct Process *)FindTask(NULL);
    ULONG pending = 0;
    BYTE signal;

    DPRINTF (LOG_DEBUG, "_dos: Delay(%ld) called.\n", ticks);

    if (ticks == 0)
        return;

    signal = AllocSignal(-1);
    if (signal < 0)
        pending = SetSignal(0, SIGF_DOS) & SIGF_DOS;
    port.mp_Node.ln_Type = NT_MSGPORT;
    port.mp_Node.ln_Name = NULL;
    port.mp_Flags = PA_SIGNAL;
    port.mp_SigBit = signal >= 0 ? signal : SIGB_DOS;      /* not SIGF_SINGLE (probe dos/delaysignal) */
    port.mp_SigTask = me;
    NEWLIST(&port.mp_MsgList);

    request = *DOSBase->dl_TimeReq;
    tr->tr_node.io_Message.mn_ReplyPort = &port;

    /* AmigaOS 3.1 ends a Delay() at the first vertical blank by which
     * the time has passed, i.e. at the end of the tick in which it runs
     * out: Delay(1) takes up to two ticks (probe dos/delayticks: 100 x
     * Delay(1) = 200 ticks, 4 x Delay(50) = 204).  The system clock's
     * ticks start on whole seconds, so round the end time up to the next
     * multiple of 20 ms. */
    {
        ULONG secs, micro, end_micro;

        tr->tr_node.io_Command = TR_GETSYSTIME;
        DoIO((struct IORequest *)tr);
        secs = tr->tr_time.tv_secs;
        micro = tr->tr_time.tv_micro;

        end_micro = micro + (ticks % 50) * 20000;
        secs = ticks / 50;
        if (end_micro % 20000)
            end_micro += 20000 - end_micro % 20000;
        end_micro -= micro;              /* time from now, < 2 s */
        secs += end_micro / 1000000;
        tr->tr_node.io_Command = TR_ADDREQUEST;
        tr->tr_time.tv_secs    = secs;
        tr->tr_time.tv_micro   = end_micro % 1000000;
    }

    DPRINTF(LOG_DEBUG, "_dos: Delay() - DoIO with %lu.%06lu secs\n",
            tr->tr_time.tv_secs, tr->tr_time.tv_micro);

    /* DoIO blocks until the timer expires */
    DoIO((struct IORequest *)tr);

    if (signal >= 0)
        FreeSignal(signal);
    else
        /* a packet may have come meanwhile */
        SetSignal(IS_PROCESS(me) && !IsListEmpty(&me->pr_MsgPort.mp_MsgList) ? SIGF_DOS : pending, SIGF_DOS);
}

static CONST_STRPTR lxa_dos_shell_path(struct DosLibrary *DOSBase)
{
    static const char * const candidates[] = { "SYS:System/Shell", "System:Shell", NULL };
    int i;

    for (i = 0; candidates[i]; i++)
    {
        BPTR lock = Lock((CONST_STRPTR)candidates[i], SHARED_LOCK);
        if (lock)
        {
            UnLock(lock);
            return (CONST_STRPTR)candidates[i];
        }
    }
    return NULL;
}

/* the shell binary, for the BCPL console segment (bcpl/bcpl_cli.c) */
CONST_STRPTR lxa_dos_shell_name(void)
{
    return lxa_dos_shell_path(DOSBase);
}

LONG _dos_Execute ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                    register CONST_STRPTR ___string  __asm("d1"),
                                    register BPTR ___file  __asm("d2"),
                                    register BPTR ___file2  __asm("d3"))
{
    /*
     * Execute(command, input, output) - AmigaOS 3.1 semantics (verified on
     * the reference): a shell runs 'command' and then reads further
     * commands from 'input' until EOF.  The result is DOSTRUE once the
     * shell could be started - the commands' return codes are not
     * returned (an unknown command is reported by the shell).  Input and
     * output 0 are those of System() (lxa_dos_system_streams()).
     */
    struct TagItem tags[6];

    DPRINTF (LOG_DEBUG, "_dos: Execute('%s', input=0x%08lx, output=0x%08lx) called.\n",
             ___string ? ___string : (CONST_STRPTR)"NULL", ___file, ___file2);

    tags[0].ti_Tag = SYS_Output;
    tags[0].ti_Data = (ULONG)___file2;
    tags[1].ti_Tag = NP_Priority;       /* whatever the caller's is (probe dos/newprocpri) */
    tags[1].ti_Data = 0;
    tags[2].ti_Tag = SYS_Input;
    tags[2].ti_Data = (ULONG)___file;
    tags[3].ti_Tag = LXA_NP_Background;
    tags[3].ti_Data = TRUE;
    tags[4].ti_Tag = TAG_IGNORE;
    tags[4].ti_Data = TRUE;
    tags[5].ti_Tag = TAG_DONE;
    tags[5].ti_Data = 0;

    if (___string && *___string && !___file)
    {
        lxa_dos_system(DOSBase, ___string, tags, TRUE);
    }

    if (___file)
    {
        CONST_STRPTR shell = lxa_dos_shell_path(DOSBase);
        STRPTR line;
        LONG rc;

        if (!shell)
        {
            SetIoErr(ERROR_OBJECT_NOT_FOUND);
            return DOSFALSE;
        }
        if (!___string || !*___string)
            return lxa_dos_system(DOSBase, shell, tags, FALSE) == -1 ? DOSFALSE : DOSTRUE;

        /* one shell, as on 3.1 (probe dos/runload: no second one delays the caller):
         * it runs these lines, then those of its input (probe dos/syslines) */
        line = AllocVec(strlen((const char *)shell) + strlen((const char *)___string) + 3, MEMF_ANY);
        if (!line)
        {
            SetIoErr(ERROR_NO_FREE_STORE);
            return DOSFALSE;
        }
        strcpy((char *)line, (const char *)shell);
        strcat((char *)line, " " LXA_SHELL_THEN_INPUT);
        strcat((char *)line, (const char *)___string);
        tags[4].ti_Tag = LXA_NP_ArgsRead;       /* only there, not in the input */
        rc = lxa_dos_system(DOSBase, line, tags, FALSE);
        FreeVec(line);
        if (rc == -1)
            return DOSFALSE;
    }

    return DOSTRUE;
}

void lxa_dos_free_path(BPTR path)
{
    while (path)
    {
        BPTR *entry = (BPTR *)BADDR(path);

        path = entry[0];
        if (entry[1])
            UnLock(entry[1]);
        FreeVec(entry);
    }
}

/* a path (cli_CommandDir) of its own for another CLI; 0: empty or no memory */
BPTR lxa_dos_copy_path(BPTR path)
{
    BPTR copy = 0, *link = &copy;

    for (; path; path = *(BPTR *)BADDR(path))
    {
        BPTR *entry = (BPTR *)AllocVec(2 * sizeof(BPTR), MEMF_PUBLIC | MEMF_CLEAR);
        BPTR  lock  = ((BPTR *)BADDR(path))[1];

        if (entry)
        {
            *link = MKBADDR(entry);
            link = entry;
            entry[1] = lock ? DupLock(lock) : 0;
        }
        if (!entry || (lock && !entry[1]))
        {
            lxa_dos_free_path(copy);
            return 0;
        }
    }
    return copy;
}

void *_dos_AllocDosObject (register struct DosLibrary *__dos_a6 __asm("a6"),
                                    register ULONG              type    __asm("d1"),
                                    register struct TagItem    *tags    __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: AllocDosObject() called type=%ld\n", type);

    switch (type)
    {
        case DOS_FILEHANDLE:
        {
            APTR m = AllocVec (sizeof(struct FileHandle), MEMF_CLEAR);

            if (m)
            {
                lxa_dos_buffer_empty((struct FileHandle *)m);
            }
            DPRINTF (LOG_DEBUG, "_dos: AllocDosObject() allocated new DOS_FILEHANDLE object: 0x%08lx\n", m);
            return m;
        }

        case DOS_EXALLCONTROL:
        {
            /*
             * ExAllControl structure - MUST be allocated via AllocDosObject()
             * per RKRM. Used to control ExAll() directory scanning.
             * All fields must be initialized to 0, especially eac_LastKey.
             */
            struct InternalExAllControl *eac = AllocVec(sizeof(struct InternalExAllControl), MEMF_PUBLIC | MEMF_CLEAR);
            if (!eac)
            {
                SetIoErr(ERROR_NO_FREE_STORE);
                return NULL;
            }
            DPRINTF(LOG_DEBUG, "_dos: AllocDosObject() allocated new DOS_EXALLCONTROL object: 0x%08lx\n", eac);
            return eac;
        }

        case DOS_FIB:
        {
            APTR m = AllocVec (sizeof(struct FileInfoBlock), MEMF_CLEAR);
            DPRINTF (LOG_DEBUG, "_dos: AllocDosObject() allocated new DOS_FIB object: 0x%08lx\n", m);
            return m;
        }

        case DOS_CLI:
        {
            ULONG   dirBufLen   = GetTagData (ADO_DirLen     , 255, tags);
            ULONG   commNameLen = GetTagData (ADO_CommNameLen, 255, tags);
            ULONG   commFileLen = GetTagData (ADO_CommFileLen, 255, tags);
            ULONG   promptLen   = GetTagData (ADO_PromptLen  , 255, tags);

            STRPTR  dirBuf      = NULL;
            STRPTR  commandBuf  = NULL;
            STRPTR  fileBuf     = NULL;
            STRPTR  promptBuf   = NULL;

            struct CommandLineInterface *cli = AllocVec (sizeof(struct CommandLineInterface), MEMF_CLEAR);
            if (!cli) goto OOM;

            cli->cli_FailLevel  = RETURN_ERROR;
            cli->cli_Background = DOSTRUE;

            dirBuf = AllocVec(dirBufLen + 2, MEMF_PUBLIC | MEMF_CLEAR);
            if (!dirBuf) goto OOM;
            dirBuf[0] = 0;
            dirBuf[1] = 0;
            cli->cli_SetName = MKBADDR(dirBuf);

            commandBuf = AllocVec(commNameLen + 2, MEMF_PUBLIC | MEMF_CLEAR);
            if (!commandBuf) goto OOM;
            commandBuf[0] = 0;
            commandBuf[1] = 0;
            cli->cli_CommandName = MKBADDR(commandBuf);

            fileBuf = AllocVec(commFileLen + 2, MEMF_PUBLIC | MEMF_CLEAR);
            if (!fileBuf) goto OOM;
            fileBuf[0] = 0;
            fileBuf[1] = 0;
            cli->cli_CommandFile = MKBADDR(fileBuf);

            promptBuf = AllocVec(promptLen + 2, MEMF_PUBLIC | MEMF_CLEAR);
            if (!promptBuf) goto OOM;
            promptBuf[0] = 0;
            promptBuf[1] = 0;
            cli->cli_Prompt = MKBADDR(promptBuf);

            return cli;

OOM:
            FreeVec(cli);

            FreeVec(dirBuf);
            FreeVec(commandBuf);
            FreeVec(fileBuf);
            FreeVec(promptBuf);

            SetIoErr(ERROR_NO_FREE_STORE);

            return NULL;
        }

        case DOS_STDPKT:
        {
            /*
             * StandardPacket - used for packet-level I/O.
             * Contains a Message and a DosPacket, with proper linkage.
             */
            struct StandardPacket *sp = AllocVec(sizeof(struct StandardPacket), MEMF_PUBLIC | MEMF_CLEAR);
            if (!sp)
            {
                SetIoErr(ERROR_NO_FREE_STORE);
                return NULL;
            }

            /* Link the packet to the message per RKRM */
            sp->sp_Msg.mn_Node.ln_Name = (char *)&sp->sp_Pkt;
            sp->sp_Pkt.dp_Link = &sp->sp_Msg;

            DPRINTF(LOG_DEBUG, "_dos: AllocDosObject() allocated new DOS_STDPKT object: 0x%08lx\n", sp);
            /* AmigaOS 3.1 returns the struct DosPacket; the linked
             * struct Message sits in front of it (verified on 3.1) */
            return &sp->sp_Pkt;
        }

        case DOS_RDARGS:
        {
            /* Allocate an RDArgs structure for ReadArgs().
             * This allows programs to customize argument parsing.
             */
            struct RDArgs *rdargs = AllocVec(sizeof(struct RDArgs), MEMF_PUBLIC | MEMF_CLEAR);
            if (!rdargs)
            {
                SetIoErr(ERROR_NO_FREE_STORE);
                return NULL;
            }
            DPRINTF(LOG_DEBUG, "_dos: AllocDosObject() allocated new DOS_RDARGS object: 0x%08lx\n", rdargs);
            return rdargs;
        }

        default:
            /* unknown types: NULL, IoErr() untouched (AmigaOS 3.1) */
            DPRINTF (LOG_DEBUG, "_dos: AllocDosObject() unknown type=%ld\n", type);
            return NULL;
    }

    return NULL;
}

void _dos_FreeDosObject (register struct DosLibrary *__dos_a6 __asm("a6"),
                                  register ULONG              type    __asm("d1"),
                                  register void              *ptr     __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: FreeDosObject() called, type=%d, ptr=0x%08lx\n", type, ptr);

    if (!ptr)
        return;

    switch (type)
    {
        case DOS_FILEHANDLE:
        {
            struct FileHandle *fh = (struct FileHandle *)ptr;
            FreeVec(fh);
            break;
        }

        case DOS_FIB:
        {
            FreeVec(ptr);
            break;
        }

        case DOS_CLI:
        {
            struct CommandLineInterface *cli = (struct CommandLineInterface *)ptr;

            BPTR path = cli->cli_CommandDir;

            FreeVec(BADDR(cli->cli_SetName));
            FreeVec(BADDR(cli->cli_CommandName));
            FreeVec(BADDR(cli->cli_CommandFile));
            FreeVec(BADDR(cli->cli_Prompt));
            FreeVec(cli);

            lxa_dos_free_path(path);
            break;

    	}

        case DOS_RDARGS:
        {
            /* Free an RDArgs structure.
             * Note: FreeArgs() should be called first to free any allocations
             * made by ReadArgs(), but the RDArgs structure itself can be freed here.
             */
            FreeVec(ptr);
            break;
        }

        case DOS_EXALLCONTROL:
        {
            struct InternalExAllControl *eac = (struct InternalExAllControl *)ptr;
            if (eac->fib)
                FreeDosObject(DOS_FIB, eac->fib);
            FreeVec(ptr);
            break;
        }

        case DOS_STDPKT:
        {
            /* ptr is the DosPacket returned by AllocDosObject() */
            FreeVec((UBYTE *)ptr - offsetof(struct StandardPacket, sp_Pkt));
            break;
        }

	default:
		LPRINTF (LOG_ERROR, "_dos: FreeDosObject() unknown type=%d, ptr=0x%08lx\n", type, ptr);
		/* Don't assert — just log and free the memory */
		FreeVec(ptr);
		break;
	}
}

LONG _dos_DoPkt ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct MsgPort * port __asm("d1"),
                                                        register LONG action __asm("d2"),
                                                        register LONG arg1 __asm("d3"),
                                                        register LONG arg2 __asm("d4"),
                                                        register LONG arg3 __asm("d5"),
                                                        register LONG arg4 __asm("d6"),
                                                        register LONG arg5 __asm("d7"))
{
    struct Process *me = U_getCurrentProcess();
    struct StandardPacket *sp;
    struct MsgPort *replyport;
    struct DosPacket *reply;
    LONG res;
    BOOL use_process_port;

    if (!port)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return DOSFALSE;
    }

    {
        struct DosPacket *pkt = (struct DosPacket *)AllocDosObject(DOS_STDPKT, NULL);

        if (!pkt)
            return DOSFALSE;
        sp = (struct StandardPacket *)((UBYTE *)pkt - offsetof(struct StandardPacket, sp_Pkt));
    }

    use_process_port = lxa_dos_is_process(me);

    if (use_process_port)
    {
        replyport = &me->pr_MsgPort;
    }
    else
    {
        replyport = CreateMsgPort();
        if (!replyport)
        {
            FreeDosObject(DOS_STDPKT, &sp->sp_Pkt);
            SetIoErr(ERROR_NO_FREE_STORE);
            return DOSFALSE;
        }
    }

    sp->sp_Pkt.dp_Type = action;
    sp->sp_Pkt.dp_Arg1 = arg1;
    sp->sp_Pkt.dp_Arg2 = arg2;
    sp->sp_Pkt.dp_Arg3 = arg3;
    sp->sp_Pkt.dp_Arg4 = arg4;
    sp->sp_Pkt.dp_Arg5 = arg5;
    sp->sp_Pkt.dp_Res1 = 0;
    sp->sp_Pkt.dp_Res2 = 0;

    _dos_SendPkt(DOSBase, &sp->sp_Pkt, port, replyport);

    reply = lxa_dos_wait_packet_on_port(use_process_port ? me : NULL, replyport);
    if (!reply)
    {
        if (!use_process_port)
            DeleteMsgPort(replyport);
        FreeDosObject(DOS_STDPKT, &sp->sp_Pkt);
        return DOSFALSE;
    }

    if (reply != &sp->sp_Pkt)
        Alert(AN_AsyncPkt);

    res = reply->dp_Res1;
    lxa_dos_store_packet_result2(me, reply);

    if (!use_process_port)
        DeleteMsgPort(replyport);
    else
        replyport = NULL;

    FreeDosObject(DOS_STDPKT, &sp->sp_Pkt);
    return res;
}

VOID _dos_SendPkt ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct DosPacket * dp __asm("d1"),
                                                        register struct MsgPort * port __asm("d2"),
                                                        register struct MsgPort * replyport __asm("d3"))
{
    if (!dp || !port || !replyport)
        return;

    if (!lxa_dos_packet_is_bound(dp))
        lxa_dos_bind_packet_message(dp, dp->dp_Link);

    if (!lxa_dos_packet_is_bound(dp))
        return;

    dp->dp_Port = replyport;
    dp->dp_Link->mn_ReplyPort = replyport;
    PutMsg(port, dp->dp_Link);
}

struct DosPacket * _dos_WaitPkt ( register struct DosLibrary * __dos_a6 __asm("a6"))
{
    struct Process *me = U_getCurrentProcess();

    if (!lxa_dos_is_process(me))
        return NULL;

    return lxa_dos_wait_packet_on_port(me, &me->pr_MsgPort);
}

VOID _dos_ReplyPkt ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct DosPacket * dp __asm("d1"),
                                                        register LONG res1 __asm("d2"),
                                                        register LONG res2 __asm("d3"))
{
    struct Process *me = U_getCurrentProcess();

    lxa_dos_reply_packet(dp, lxa_dos_is_process(me) ? &me->pr_MsgPort : NULL, res1, res2);
}

/* `from`: the port the handler takes its packets at; the sender finds it in
 * dp_Port */
static VOID lxa_dos_reply_packet(struct DosPacket *dp, struct MsgPort *from, LONG res1, LONG res2)
{
    struct MsgPort *replyport;
    struct Message *msg;

    if (!dp || !dp->dp_Link || !dp->dp_Port)
        return;

    replyport = dp->dp_Port;
    msg = dp->dp_Link;
    lxa_dos_bind_packet_message(dp, msg);
    dp->dp_Port = from;
    dp->dp_Res1 = res1;
    dp->dp_Res2 = res2;
    PutMsg(replyport, msg);
}

VOID _dos_AbortPkt ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct MsgPort * port __asm("d1"),
                                                        register struct DosPacket * pkt __asm("d2"))
{
    LXA_UNIMPLEMENTED("dos", "AbortPkt", "stub: packet not aborted (Phase 283)");

    (void)DOSBase;
    (void)port;
    (void)pkt;
}

LONG _dos_LockRecord ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"),
                                                        register ULONG offset __asm("d2"),
                                                        register ULONG length __asm("d3"),
                                                        register ULONG mode __asm("d4"),
                                                        register ULONG timeout __asm("d5"))
{
    struct FileHandle *fhp;
    LONG result;

    DPRINTF(LOG_DEBUG,
            "_dos: LockRecord() called fh=0x%08lx offset=%lu length=%lu mode=%lu timeout=%lu\n",
            fh, offset, length, mode, timeout);

    fhp = (struct FileHandle *)BADDR(fh);
    if (!fhp)
    {
        SetIoErr(ERROR_INVALID_LOCK);
        return DOSFALSE;
    }

    result = emucall5(EMU_CALL_DOS_LOCKRECORD, (ULONG)fhp, offset, length, mode, timeout);
    if (!result)
    {
        LONG ioerr = fhp->fh_Arg2;
        SetIoErr(ioerr ? ioerr : ERROR_ACTION_NOT_KNOWN);
        return DOSFALSE;
    }

    SetIoErr(0);
    return DOSTRUE;
}

static BOOL dos_unlockrecord_internal(BPTR fh, ULONG offset, ULONG length)
{
    struct FileHandle *fhp;

    fhp = (struct FileHandle *)BADDR(fh);
    if (!fhp)
    {
        return DOSFALSE;
    }

    return emucall3(EMU_CALL_DOS_UNLOCKRECORD, (ULONG)fhp, offset, length) ? DOSTRUE : DOSFALSE;
}

LONG _dos_LockRecords ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct RecordLock * recArray __asm("d1"),
                                                        register ULONG timeout __asm("d2"))
{
    struct RecordLock *first;

    (void)DOSBase;

    DPRINTF(LOG_DEBUG, "_dos: LockRecords(recArray=%p, timeout=%lu) called.\n",
            (void *)recArray, timeout);

    if (recArray == NULL)
    {
        SetIoErr(ERROR_INVALID_LOCK);
        return DOSFALSE;
    }

    first = recArray;
    while (recArray->rec_FH != 0)
    {
        struct RecordLock *rollback;

        if (!_dos_LockRecord(DOSBase,
                             recArray->rec_FH,
                             recArray->rec_Offset,
                             recArray->rec_Length,
                             recArray->rec_Mode,
                             timeout))
        {
            rollback = first;
            while (rollback != recArray)
            {
                if (!dos_unlockrecord_internal(rollback->rec_FH,
                                               rollback->rec_Offset,
                                               rollback->rec_Length))
                {
                    break;
                }

                rollback++;
            }

            return DOSFALSE;
        }

        recArray++;
    }

    SetIoErr(0);
    return DOSTRUE;
}

LONG _dos_UnLockRecord ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"),
                                                        register ULONG offset __asm("d2"),
                                                        register ULONG length __asm("d3"))
{
    struct FileHandle *fhp;

    (void)DOSBase;

    DPRINTF(LOG_DEBUG,
            "_dos: UnLockRecord() called fh=0x%08lx offset=%lu length=%lu\n",
            fh, offset, length);

    fhp = (struct FileHandle *)BADDR(fh);
    if (!fhp)
    {
        SetIoErr(ERROR_INVALID_LOCK);
        return DOSFALSE;
    }

    if (!emucall3(EMU_CALL_DOS_UNLOCKRECORD, (ULONG)fhp, offset, length))
    {
        LONG ioerr = fhp->fh_Arg2;
        SetIoErr(ioerr ? ioerr : ERROR_ACTION_NOT_KNOWN);
        return DOSFALSE;
    }

    SetIoErr(0);
    return DOSTRUE;
}

LONG _dos_UnLockRecords ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct RecordLock * recArray __asm("d1"))
{
    (void)DOSBase;

    DPRINTF(LOG_DEBUG, "_dos: UnLockRecords(recArray=%p) called.\n",
            (void *)recArray);

    if (recArray == NULL)
    {
        SetIoErr(ERROR_INVALID_LOCK);
        return DOSFALSE;
    }

    while (recArray->rec_FH != 0)
    {
        if (!_dos_UnLockRecord(DOSBase,
                               recArray->rec_FH,
                               recArray->rec_Offset,
                               recArray->rec_Length))
        {
            return DOSFALSE;
        }

        recArray++;
    }

    SetIoErr(0);
    return DOSTRUE;
}

BPTR _dos_SelectInput ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: SelectInput(fh=%08lx) called.\n", fh);
    
    struct Process *me = (struct Process *) FindTask(NULL);
    if (!IS_PROCESS(me))
    {
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return 0;
    }
    
    /* Save the old input stream */
    BPTR old_input = me->pr_CIS;
    
    /* Set the new input stream */
    me->pr_CIS = fh;
    
    DPRINTF (LOG_DEBUG, "_dos: SelectInput: old=%08lx, new=%08lx\n", old_input, fh);
    return old_input;
}

BPTR _dos_SelectOutput ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: SelectOutput(fh=%08lx) called.\n", fh);
    
    struct Process *me = (struct Process *) FindTask(NULL);
    if (!IS_PROCESS(me))
    {
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return 0;
    }
    
    /* Save the old output stream */
    BPTR old_output = me->pr_COS;
    
    /* Set the new output stream */
    me->pr_COS = fh;
    
    DPRINTF (LOG_DEBUG, "_dos: SelectOutput: old=%08lx, new=%08lx\n", old_output, fh);
    return old_output;
}

LONG _dos_FGetC ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: FGetC(fh=%08lx) called.\n", fh);
    
    if (!fh)
    {
        SetIoErr(ERROR_INVALID_LOCK);
        return -1;
    }
    
    struct FileHandle *fhp = (struct FileHandle *) BADDR(fh);
    struct lxa_dos_buffer_state *state = lxa_dos_buffer_state_ensure(fhp);
    LONG ch = lxa_dos_read_single_byte(DOSBase, fhp, state);

    if (ch < 0)
        return -1;
    
    DPRINTF (LOG_DEBUG, "_dos: FGetC: returning char %ld ('%c')\n", (LONG)ch, ch > 31 ? ch : '?');
    return (LONG)ch;
}

LONG _dos_FPutC ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"),
                                                        register LONG ch __asm("d2"))
{
    ch = (LONG)(WORD)ch; /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_dos: FPutC(fh=%08lx, ch=%ld) called.\n", fh, ch);
    
    if (!fh)
    {
        SetIoErr(ERROR_INVALID_LOCK);
        return -1;
    }
    
    struct FileHandle *fhp = (struct FileHandle *) BADDR(fh);
    LONG result = lxa_dos_fputc_internal(DOSBase, fhp, fh, ch);

    if (result < 0)
        return -1;

    DPRINTF (LOG_DEBUG, "_dos: FPutC: wrote char %ld\n", ch);
    return ch;
}

LONG _dos_UnGetC ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"),
                                                        register LONG character __asm("d2"))
{
    character = (LONG)(WORD)character; /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_dos: UnGetC(fh=%08lx, ch=%ld) called.\n", fh, character);
    
    if (!fh)
    {
        SetIoErr(ERROR_INVALID_LOCK);
        return -1;
    }
    
    struct FileHandle *fhp = (struct FileHandle *) BADDR(fh);
    struct lxa_dos_buffer_state *state = lxa_dos_buffer_state_ensure(fhp);
    BOOL waited;

    if (!state)
    {
        SetIoErr(ERROR_NO_FREE_STORE);
        return -1;
    }

    /* -1 pushes back the last character read and returns -1, others are put in front
     * of what has not been read; 0: there is no room.  After EOF -1 gives 0, and the
     * next read is EOF again (AmigaOS 3.1, Tests/Probes/dos/bufio, inputbuf).
     * At the end of an empty file there is no room, either: 3.1 writes the character
     * before its buffer there, where fh_End is -1, and returns it. */
    state->read = TRUE;
    Forbid();
    waited = state->o.writing;
    lxa_dos_wend(DOSBase, fhp, state);
    if (waited)         /* nothing had been read, and what is there now is another's */
    {
        Permit();
        return 0;
    }
    if (character != -1 && fhp->fh_Pos <= LXA_DOS_POS_EOF)
        fhp->fh_Pos = fhp->fh_End;
    if (fhp->fh_Pos == LXA_DOS_POS_EOF)
        fhp->fh_Pos = LXA_DOS_POS_REEOF;
    /* (a fh_Pos behind the buffer is none of ours) */
    if (fhp->fh_Pos <= 0 || !fhp->fh_Buf ||
        fhp->fh_Pos > lxa_dos_within(fhp->fh_Pos, (UBYTE *)BADDR(fhp->fh_Buf), state->o.own))
    {
        Permit();
        return 0;
    }
    fhp->fh_Pos--;
    if (character != -1)
    {
        ((UBYTE *)BADDR(fhp->fh_Buf))[fhp->fh_Pos] = (UBYTE)character;
        character &= 0xff;
    }
    Permit();
    return character;
}

LONG _dos_FRead ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"),
                                                        register APTR block __asm("d2"),
                                                        register ULONG blocklen __asm("d3"),
                                                        register ULONG number __asm("d4"))
{
    struct FileHandle *fhp;
    struct lxa_dos_buffer_state *state;
    UBYTE *dst;
    ULONG bytes_read = 0;
    ULONG total;
    LONG last_status = 0;

    DPRINTF (LOG_DEBUG, "_dos: FRead(fh=%08lx, block=%08lx, blocklen=%lu, number=%lu) called.\n",
             fh, block, blocklen, number);

    if (!fh || !block)
    {
        SetIoErr(ERROR_BAD_NUMBER);
        return -1;
    }

    if (blocklen == 0 || number == 0)
    {
        SetIoErr(0);
        return 0;
    }

    total = blocklen * number;
    fhp = (struct FileHandle *)BADDR(fh);
    state = lxa_dos_buffer_state_ensure(fhp);
    if (!state)
    {
        SetIoErr(ERROR_NO_FREE_STORE);
        return -1;
    }

    dst = (UBYTE *)block;

    while (bytes_read < total)
    {
        LONG ch = lxa_dos_read_single_byte(DOSBase, fhp, state);
        if (ch < 0)
        {
            last_status = ch;
            break;
        }

        dst[bytes_read++] = (UBYTE)ch;
    }

    if (bytes_read == 0)
    {
        if (last_status == -2)
            return -1;
        return 0;
    }

    return (LONG)(bytes_read / blocklen);
}

LONG _dos_FWrite ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"),
                                                        register const APTR block __asm("d2"),
                                                        register ULONG blocklen __asm("d3"),
                                                        register ULONG number __asm("d4"))
{
    struct FileHandle *fhp;
    const UBYTE *src;
    ULONG written = 0;
    ULONG total;

    DPRINTF (LOG_DEBUG, "_dos: FWrite(fh=%08lx, block=%08lx, blocklen=%lu, number=%lu) called.\n",
             fh, block, blocklen, number);

    if (!fh || !block)
    {
        SetIoErr(ERROR_BAD_NUMBER);
        return -1;
    }

    if (blocklen == 0 || number == 0)
    {
        SetIoErr(0);
        return 0;
    }

    total = blocklen * number;
    fhp = (struct FileHandle *)BADDR(fh);
    src = (const UBYTE *)block;

    {
        LONG r = lxa_dos_bwrite(DOSBase, fhp, fh, src, (LONG)total);
        if (r <= 0)
            return -1;
        written = (ULONG)r;
    }

    return (LONG)(written / blocklen);
}

STRPTR _dos_FGets ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"),
                                                        register STRPTR buf __asm("d2"),
                                                        register ULONG buflen __asm("d3"))
{
    DPRINTF (LOG_DEBUG, "_dos: FGets(fh=%08lx, buf=%08lx, buflen=%lu) called.\n", fh, buf, buflen);
    
    if (!fh || !buf || buflen < 2)
    {
        SetIoErr(ERROR_BAD_NUMBER);
        return NULL;
    }
    
    struct FileHandle *fhp = (struct FileHandle *)BADDR(fh);
    struct lxa_dos_buffer_state *state = lxa_dos_buffer_state_ensure(fhp);

    if (!state)
    {
        SetIoErr(ERROR_NO_FREE_STORE);
        return NULL;
    }

    ULONG pos = 0;
    ULONG maxread = buflen - 1;  /* Leave room for null terminator */
    
    while (pos < maxread)
    {
        LONG ch = lxa_dos_read_single_byte(DOSBase, fhp, state);

        if (ch < 0)
        {
            DPRINTF (LOG_DEBUG, "_dos: FGets: Read error at pos %lu\n", pos);
            if (pos == 0)
                return NULL;
            break;
        }
        
        buf[pos++] = ch;
        
        if (ch == '\n')
        {
            /* End of line */
            break;
        }
    }
    
    buf[pos] = '\0';  /* Null terminate */
    
    DPRINTF (LOG_DEBUG, "_dos: FGets: returning %lu chars\n", pos);
    return buf;
}

LONG _dos_FPuts ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"),
                                                        register CONST_STRPTR str __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: FPuts(fh=%08lx, str=%08lx) called.\n", fh, str);
    
    if (!fh)
    {
        SetIoErr(ERROR_INVALID_LOCK);
        return -1;
    }
    
    if (!str)
    {
        return 0;  /* Nothing to write, but not an error */
    }
    
    if (_dos_FWrite(DOSBase, fh, (CONST APTR)str, 1, strlen((const char *)str)) < 0)
        return -1;

    return 0;
}

/* BCPL width character: '0'-'9', then 'A'-'Z' for 10-35 (base 36) */
static LONG lxa_dos_writef_width(UBYTE c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'Z')
        return c - 'A' + 10;
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 10;
    return 0;
}

VOID _dos_VFWritef ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"),
                                                        register CONST_STRPTR format __asm("d2"),
                                                        register const LONG * argarray __asm("d3"))
{
    /* BCPL formats (autodoc; widths and truncation reference-verified,
     * Tests/Probes/dos/bufio): %S C string, %Tx left-justified string of
     * at least x, %C character, %Ox/%Xx exactly x octal/hex digits (high
     * digits dropped, zero-padded), %Ix/%Ux decimal right-justified in at
     * least x, %N decimal, %$ skips an argument; any other character after
     * '%' is printed.  "*N" and friends are not interpreted. */
    const UBYTE *f = (const UBYTE *)format;
    const LONG *arg = argarray;
    struct FileHandle *fhp = (struct FileHandle *)BADDR(fh);

    if (!fh || !format)
        return;

    while (*f)
    {
        UBYTE c = *f++;
        if (c != '%' || !*f)
        {
            lxa_dos_fputc_internal(DOSBase, fhp, fh, c);
            continue;
        }
        c = *f++;
        if (c >= 'a' && c <= 'z')
            c -= 32;
        switch (c)
        {
            case 'S':
            case 'T':
            {
                const UBYTE *str = (const UBYTE *)*arg++;
                LONG w = 0, n = 0;
                if (c == 'T' && *f)
                    w = lxa_dos_writef_width(*f++);
                while (str && str[n])
                    lxa_dos_fputc_internal(DOSBase, fhp, fh, str[n++]);
                while (n++ < w)
                    lxa_dos_fputc_internal(DOSBase, fhp, fh, ' ');
                break;
            }
            case 'C':
                lxa_dos_fputc_internal(DOSBase, fhp, fh, (UBYTE)*arg++);
                break;
            case 'O':
            case 'X':
            {
                ULONG v = (ULONG)*arg++;
                LONG w = *f ? lxa_dos_writef_width(*f++) : 0, i;
                UBYTE digits[36];
                ULONG shift = c == 'O' ? 3 : 4, mask = c == 'O' ? 7 : 15;
                for (i = w - 1; i >= 0; i--)
                {
                    digits[i] = "0123456789ABCDEF"[v & mask];
                    v = shift < 32 ? v >> shift : 0;
                }
                for (i = 0; i < w; i++)
                    lxa_dos_fputc_internal(DOSBase, fhp, fh, digits[i]);
                break;
            }
            case 'I':
            case 'U':
            case 'N':
            {
                LONG v = *arg++;
                LONG w = (c != 'N' && *f) ? lxa_dos_writef_width(*f++) : 0, n = 0;
                ULONG u = (c == 'I' || c == 'N') && v < 0 ? (ULONG)-v : (ULONG)v;
                UBYTE tmp[12];
                BOOL neg = (c == 'I' || c == 'N') && v < 0;
                do
                {
                    tmp[n++] = (UBYTE)('0' + u % 10);
                    u /= 10;
                } while (u);
                if (neg)
                    tmp[n++] = '-';
                while (w-- > n)
                    lxa_dos_fputc_internal(DOSBase, fhp, fh, ' ');
                while (n)
                    lxa_dos_fputc_internal(DOSBase, fhp, fh, tmp[--n]);
                break;
            }
            case '$':
                arg++;
                break;
            default:
                lxa_dos_fputc_internal(DOSBase, fhp, fh, c);
                break;
        }
    }
}

/* RawDoFmt() output in small pieces: no memory for all of it (probe dos/printnomem) */
struct lxa_dos_pieces
{
    struct DosLibrary *DOSBase;
    BPTR  fh;
    LONG  left;             /* without the terminating NUL */
    LONG  used;
    BOOL  failed;
    UBYTE text[64];
};

static void lxa_dos_pieces_hook(register UBYTE ch __asm("d0"),
                                register struct lxa_dos_pieces *p __asm("a3"))
{
    if (p->left <= 0)
        return;
    p->left--;
    p->text[p->used++] = ch;
    if (p->used < (LONG)sizeof(p->text) && p->left)
        return;
    if (!p->failed && lxa_dos_bwrite(p->DOSBase, (struct FileHandle *)BADDR(p->fh), p->fh, p->text, p->used) != p->used)
        p->failed = TRUE;
    p->used = 0;
}

static LONG __attribute__((noinline)) lxa_dos_print_pieces(struct DosLibrary *DOSBase, BPTR fh, CONST_STRPTR format,
                                                           const APTR argarray, LONG length)
{
    struct lxa_dos_pieces p;

    p.DOSBase = DOSBase;
    p.fh = fh;
    p.left = length;
    p.used = 0;
    p.failed = FALSE;
    RawDoFmt(format, argarray, (VOID (*)())lxa_dos_pieces_hook, &p);
    return p.failed ? -1 : length;
}

LONG _dos_VFPrintf ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"),
                                                        register CONST_STRPTR format __asm("d2"),
                                                        register const APTR argarray __asm("d3"))
{
    STRPTR formatted;
    LONG result;

    DPRINTF (LOG_DEBUG, "_dos: VFPrintf(fh=%08lx, format='%s') called.\n", fh, format ? format : (CONST_STRPTR)"NULL");

    if (!fh || !format)
    {
        SetIoErr(ERROR_BAD_NUMBER);
        return -1;
    }

    /* RawDoFmt output up to its terminating NUL - which can include the
     * stray NUL it leaves after zero-padded negative numbers ("%05ld" of -1
     * writes "-0001\0", 9 bytes for "%05ld|x\n" on AmigaOS 3.1) */
    {
        ULONG count = 0;
        STRPTR cursor;
        RawDoFmt(format, argarray, (VOID (*)())lxa_dos_count_hook, &count);
        formatted = AllocVec(count + 1, MEMF_PUBLIC | MEMF_CLEAR);
        if (!formatted)
        {
            struct FileHandle *fhp = (struct FileHandle *)BADDR(fh);
            struct lxa_dos_buffer_state *state = lxa_dos_buffer_state_from_fh(fhp);

            /* 3.1 needs memory for the file's buffer only, and leaves IoErr() alone */
            if (state && (fhp->fh_Buf || state->mode == BUF_NONE))
                return lxa_dos_print_pieces(DOSBase, fh, format, argarray, count > 0 ? (LONG)count - 1 : 0);
            return -1;
        }
        cursor = formatted;
        RawDoFmt(format, argarray, (VOID (*)())lxa_dos_sprintf_hook, &cursor);
        result = count > 0 ? (LONG)count - 1 : 0;
        if (result > 0 && lxa_dos_bwrite(DOSBase, (struct FileHandle *)BADDR(fh), fh,
                                         (const UBYTE *)formatted, result) != result)
            result = -1;
    }
    FreeVec(formatted);

    if (result < 0)
        return -1;

    return result;
}

LONG _dos_Flush ( register struct DosLibrary * __dos_a6 __asm("a6"),
													register BPTR fh __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: Flush() called fh=%08lx\n", fh);
    struct FileHandle *fhp = (struct FileHandle *) BADDR(fh);

    if (fhp)
    {
        /* pending output is written; read-ahead data is given back, the
         * file position returns to the logical one (AmigaOS 3.1) */
        struct lxa_dos_buffer_state *state = lxa_dos_buffer_state_from_fh(fhp);
        if (state)
        {
            struct lxa_dos_inject *in = lxa_dos_injected(fhp);
            BOOL waited = state->o.writing;

            /* DOSTRUE also when the disk is full (AmigaOS 3.1) */
            if (!lxa_dos_wflush(DOSBase, fhp, FALSE))
                return DOSTRUE;
            lxa_dos_rdiscard(fhp, state, in, waited);
        }
        if (fhp->fh_Func3 == FILE_KIND_CON)
            return DOSTRUE;
    }

    /* DOSTRUE on success (AmigaOS 3.1, reference-verified) */
    return emucall1(EMU_CALL_DOS_FLUSH, (ULONG)fhp) ? DOSTRUE : DOSFALSE;
}

LONG _dos_SetVBuf ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"),
                                                        register STRPTR buff __asm("d2"),
                                                        register LONG type __asm("d3"),
                                                        register LONG size __asm("d4"))
{
    struct FileHandle *fhp = (struct FileHandle *)BADDR(fh);

    type = (LONG)(WORD)type; /* sign-extend: GCC m68k move.w workaround */

    if (!fhp)
    {
        SetIoErr(ERROR_INVALID_LOCK);
        return -1;
    }

    return lxa_dos_buffer_state_setvbuf(DOSBase, fhp, buff, type, size);
}

BPTR _dos_DupLockFromFH ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: DupLockFromFH() called, fh=0x%08lx\n", fh);

    if (!fh) {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return 0;
    }

    struct FileHandle *fhp = (struct FileHandle *) BADDR(fh);
    ULONG lock_id = emucall1(EMU_CALL_DOS_DUPLOCKFROMFH, (ULONG)fhp);

    DPRINTF (LOG_DEBUG, "_dos: DupLockFromFH() result: lock_id=%lu\n", lock_id);

    if (!lock_id) {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return 0;
    }

    return (BPTR)lock_id;
}

BPTR _dos_OpenFromLock ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR lock __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: OpenFromLock() called, lock=0x%08lx\n", lock);

    if (!lock) {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return 0;
    }

    /* Allocate a FileHandle */
    struct FileHandle *fh = (struct FileHandle *) AllocDosObject(DOS_FILEHANDLE, NULL);
    if (!fh) {
        SetIoErr(ERROR_NO_FREE_STORE);
        return 0;
    }

    /* Call emucall with lock_id and fh pointer */
    LONG result = emucall2(EMU_CALL_DOS_OPENFROMLOCK, (ULONG)lock, (ULONG)fh);

    DPRINTF (LOG_DEBUG, "_dos: OpenFromLock() result: %ld\n", result);

    if (!result) {
        FreeDosObject(DOS_FILEHANDLE, fh);
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return 0;
    }
    lxa_dos_fh_set_port(fh);

    return MKBADDR(fh);
}

BPTR _dos_ParentOfFH ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: ParentOfFH() called, fh=0x%08lx\n", fh);

    if (!fh) {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return 0;
    }

    struct FileHandle *fhp = (struct FileHandle *) BADDR(fh);
    ULONG lock_id = emucall1(EMU_CALL_DOS_PARENTOFFH, (ULONG)fhp);

    DPRINTF (LOG_DEBUG, "_dos: ParentOfFH() result: lock_id=%lu\n", lock_id);

    if (!lock_id) {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return 0;
    }

    return (BPTR)lock_id;
}

LONG _dos_ExamineFH ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"),
                                                        register struct FileInfoBlock * fib __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: ExamineFH() called, fh=0x%08lx, fib=0x%08lx\n", fh, fib);

    if (!fh || !fib) {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return FALSE;
    }

    struct FileHandle *fhp = (struct FileHandle *) BADDR(fh);
    LONG result = emucall2(EMU_CALL_DOS_EXAMINEFH, (ULONG)fhp, (ULONG)fib);

    DPRINTF (LOG_DEBUG, "_dos: ExamineFH() result: %ld\n", result);

    if (!result) {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return FALSE;
    }

    return TRUE;
}

LONG _dos_SetFileDate ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register const struct DateStamp * date __asm("d2"))
{
    char resolved_path[256];
    const char *path_to_use;
    LONG ioerr = 0;
    LONG result;

    DPRINTF (LOG_DEBUG, "_dos: SetFileDate() called, name=%s, date=0x%08lx\n",
             STRORNULL(name), date);

    if (!name || !date)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return DOSFALSE;
    }

    path_to_use = resolve_amiga_path((const char *)name, resolved_path);
    result = emucall3(EMU_CALL_DOS_SETFILEDATE, (ULONG)path_to_use, (ULONG)date, (ULONG)&ioerr);

    if (!result)
    {
        SetIoErr(ioerr ? ioerr : ERROR_OBJECT_NOT_FOUND);
        return DOSFALSE;
    }

    return DOSTRUE;
}

LONG _dos_NameFromLock ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR lock __asm("d1"),
                                                        register STRPTR buffer __asm("d2"),
                                                        register LONG len __asm("d3"))
{
    DPRINTF (LOG_DEBUG, "_dos: NameFromLock() called, lock=0x%08lx, buffer=0x%08lx, len=%ld\n", lock, buffer, len);

    /* no room, not even for the end: programs begin so and let their buffer
     * grow as long as this is the error (AmigaOS 3.1, probe dos/namelen) */
    if (!buffer || len <= 0) {
        SetIoErr(ERROR_LINE_TOO_LONG);
        return DOSFALSE;
    }
    if (!lock) {
        if (len < 5) {
            SetIoErr(ERROR_LINE_TOO_LONG);
            return DOSFALSE;
        }
        strcpy((char *)buffer, "SYS:");
        return DOSTRUE;
    }

    LONG result = emucall3(EMU_CALL_DOS_NAMEFROMLOCK, (ULONG)lock, (ULONG)buffer, (ULONG)len);

    DPRINTF (LOG_DEBUG, "_dos: NameFromLock() result: %ld\n", result);

    if (!result) {
        LONG err = emucall1(EMU_CALL_DOS_LASTERROR, 0);
        SetIoErr(err ? err : ERROR_OBJECT_NOT_FOUND);
        return DOSFALSE;
    }

    return DOSTRUE;
}

LONG _dos_NameFromFH ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"),
                                                        register STRPTR buffer __asm("d2"),
                                                        register LONG len __asm("d3"))
{
    DPRINTF (LOG_DEBUG, "_dos: NameFromFH() called, fh=0x%08lx, buffer=0x%08lx, len=%ld\n", fh, buffer, len);

    if (!fh) {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return DOSFALSE;
    }
    if (!buffer || len <= 0) {
        SetIoErr(ERROR_LINE_TOO_LONG);
        return DOSFALSE;
    }

    struct FileHandle *fhp = (struct FileHandle *) BADDR(fh);
    LONG result = emucall3(EMU_CALL_DOS_NAMEFROMFH, (ULONG)fhp, (ULONG)buffer, (ULONG)len);

    DPRINTF (LOG_DEBUG, "_dos: NameFromFH() result: %ld\n", result);

    if (!result) {
        SetIoErr(emucall1(EMU_CALL_DOS_LASTERROR, 0));
        return DOSFALSE;
    }

    return DOSTRUE;
}

WORD _dos_SplitName ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register UBYTE separator __asm("d2"),
                                                        register STRPTR buf __asm("d3"),
                                                        register WORD oldpos __asm("d4"),
                                                        register LONG size __asm("d5"))
{
    CONST_STRPTR cursor;
    LONG copied = 0;
    LONG available;
    WORD position;
    BOOL truncated = FALSE;

    size = (LONG)(WORD)size; /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG,
             "_dos: SplitName() called, name='%s', separator='%c', buf=0x%08lx, oldpos=%d, size=%ld\n",
             STRORNULL(name), separator ? separator : ' ', (ULONG)buf, oldpos, size);

    if (!name || !buf)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return -1;
    }

    if (oldpos < 0)
    {
        SetIoErr(ERROR_BAD_NUMBER);
        return -1;
    }

    /* AmigaOS 3.1 (verified on the reference): at most size-1 characters are
     * copied and the buffer is always terminated (even for size 0).  When
     * the component filled the buffer (truncated or exactly size-1 long),
     * the position returned is that of the separator itself rather than
     * the character after it. */
    cursor = name;
    position = 0;
    available = size - 1;

    while (position < oldpos && *cursor)
    {
        cursor++;
        position++;
    }

    while (*cursor && *cursor != separator)
    {
        if (copied < available)
            buf[copied++] = *cursor;
        else
            truncated = TRUE;

        cursor++;
        position++;
    }

    buf[copied] = '\0';

    if (*cursor == separator)
        return (truncated || copied >= available) ? position : position + 1;

    return -1;
}

LONG _dos_SameLock ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR lock1 __asm("d1"),
                                                        register BPTR lock2 __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: SameLock() called, lock1=0x%08lx, lock2=0x%08lx\n", lock1, lock2);

    LONG result = emucall2(EMU_CALL_DOS_SAMELOCK, (ULONG)lock1, (ULONG)lock2);

    DPRINTF (LOG_DEBUG, "_dos: SameLock() result: %ld\n", result);

    /* Returns LOCK_SAME (0), LOCK_SAME_VOLUME (1), or LOCK_DIFFERENT (-1) */
    return result;
}

LONG _dos_SetMode ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"),
                                                        register LONG mode __asm("d2"))
{
    struct FileHandle *fhp;

    (void)DOSBase;

    mode = (LONG)(WORD)mode; /* sign-extend: GCC m68k move.w workaround */

    DPRINTF(LOG_DEBUG, "_dos: SetMode() called, fh=0x%08lx, mode=%ld\n", fh, mode);

    fhp = (struct FileHandle *)BADDR(fh);
    if (!fhp)
    {
        SetIoErr(ERROR_INVALID_LOCK);
        return DOSFALSE;
    }

    if (fhp->fh_Func3 == FILE_KIND_CON)
    {
        struct ConHandle *ch = (struct ConHandle *)fhp->fh_Arg1;

        if (!ch)
        {
            SetIoErr(ERROR_OBJECT_NOT_FOUND);
            return DOSFALSE;
        }
        con_set_mode(ch, mode);
        SetIoErr(0);
        return 1;               /* not DOSTRUE (probe dos/conrepeat) */
    }

    if (fhp->fh_Func3 == FILE_KIND_CONSOLE)
    {
        SetIoErr(0);
        return DOSTRUE;
    }

    SetIoErr(ERROR_ACTION_NOT_KNOWN);
    return DOSFALSE;
}

LONG _dos_ExAll ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR lock __asm("d1"),
                                                        register struct ExAllData * buffer __asm("d2"),
                                                        register LONG size __asm("d3"),
                                                        register LONG data __asm("d4"),
                                                        register struct ExAllControl * control __asm("d5"))
{
    struct InternalExAllControl *icontrol = (struct InternalExAllControl *)control;
    struct ExAllData *curr;
    struct ExAllData *last;
    UBYTE *end;
    ULONG fixed_size;
    LONG err = 0;

    data = (LONG)(WORD)data; /* sign-extend: GCC m68k move.w workaround */

    DPRINTF(LOG_DEBUG, "_dos: ExAll() called, lock=0x%08lx, buffer=0x%08lx, size=%ld, data=%ld, control=0x%08lx\n",
            lock, buffer, size, data, control);

    if (!lock || !buffer || !control)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return DOSFALSE;
    }

    if (size <= 0)
    {
        SetIoErr(ERROR_BAD_NUMBER);
        return DOSFALSE;
    }

    if (data < ED_NAME || data > ED_OWNER)
    {
        SetIoErr(ERROR_BAD_NUMBER);
        return DOSFALSE;
    }

    if (!icontrol->fib)
    {
        icontrol->fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
        if (!icontrol->fib)
            return DOSFALSE;
    }

    control->eac_Entries = 0;

    if (control->eac_LastKey == 0)
    {
        icontrol->pending = FALSE;
        if (!_dos_Examine(DOSBase, lock, icontrol->fib))
            return DOSFALSE;

        if (icontrol->fib->fib_DirEntryType <= 0)
        {
            SetIoErr(ERROR_OBJECT_WRONG_TYPE);
            return DOSFALSE;
        }
    }

    fixed_size = exall_fixed_size(data);
    end = ((UBYTE *)buffer) + size;
    last = buffer;
    curr = buffer;

    for (;;)
    {
        UBYTE *next;
        ULONG name_len;
        ULONG comment_len;
        LONG match_data;

        /* an entry that did not fit into the previous buffer comes first */
        if (icontrol->pending)
            icontrol->pending = FALSE;
        else if (!_dos_ExNext(DOSBase, lock, icontrol->fib))
        {
            err = IoErr();
            break;
        }

        control->eac_LastKey = icontrol->fib->fib_DiskKey;
        if (!control->eac_LastKey)
            control->eac_LastKey = 1;   /* "scan in progress" for the next call */

        if (control->eac_MatchString &&
            !MatchPatternNoCase((CONST UBYTE *)control->eac_MatchString,
                                icontrol->fib->fib_FileName))
            continue;

        next = ((UBYTE *)curr) + fixed_size;
        if (next > end)
        {
            err = (last == curr) ? ERROR_BUFFER_OVERFLOW : 0;
            icontrol->pending = TRUE;
            break;
        }

        /* only the fields of the requested level exist in the buffer: an
         * ED_NAME entry is 8 bytes, writing the whole ExAllData overran a
         * small buffer into the following memory */
        if (data >= ED_OWNER)
        {
            curr->ed_OwnerUID = icontrol->fib->fib_OwnerUID;
            curr->ed_OwnerGID = icontrol->fib->fib_OwnerGID;
        }

        if (data >= ED_COMMENT)
        {
            comment_len = strlen((const char *)icontrol->fib->fib_Comment) + 1;
            curr->ed_Comment = (STRPTR)next;
            if (next + comment_len > end)
            {
                err = (last == curr) ? ERROR_BUFFER_OVERFLOW : 0;
                icontrol->pending = TRUE;
                break;
            }
            CopyMem(icontrol->fib->fib_Comment, next, comment_len);
            if (icontrol->fib->fib_Comment[0] == '\0')
                curr->ed_Comment = NULL;
            next += comment_len;
        }

        if (data >= ED_DATE)
        {
            curr->ed_Days = icontrol->fib->fib_Date.ds_Days;
            curr->ed_Mins = icontrol->fib->fib_Date.ds_Minute;
            curr->ed_Ticks = icontrol->fib->fib_Date.ds_Tick;
        }

        if (data >= ED_PROTECTION)
            curr->ed_Prot = icontrol->fib->fib_Protection;

        if (data >= ED_SIZE)
            curr->ed_Size = icontrol->fib->fib_Size;

        if (data >= ED_TYPE)
            curr->ed_Type = icontrol->fib->fib_DirEntryType;

        name_len = strlen((const char *)icontrol->fib->fib_FileName) + 1;
        curr->ed_Name = (STRPTR)next;
        if (next + name_len > end)
        {
            err = (last == curr) ? ERROR_BUFFER_OVERFLOW : 0;
            icontrol->pending = TRUE;
            break;
        }
        CopyMem(icontrol->fib->fib_FileName, next, name_len);
        next += name_len;

        curr->ed_Next = (struct ExAllData *)ALIGN((ULONG)next, sizeof(APTR));

        match_data = data;
        if (control->eac_MatchFunc && !CallHookPkt(control->eac_MatchFunc, curr, &match_data))
            continue;

        last = curr;
        curr = curr->ed_Next;
        control->eac_Entries++;

        if ((UBYTE *)curr > end)
            break;
    }

    last->ed_Next = NULL;
    SetIoErr(err);

    return (err == 0) ? DOSTRUE : DOSFALSE;
}

LONG _dos_ReadLink ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct MsgPort * port __asm("d1"),
                                                        register BPTR lock __asm("d2"),
                                                        register CONST_STRPTR path __asm("d3"),
                                                        register STRPTR buffer __asm("d4"),
                                                        register ULONG size __asm("d5"))
{
    char resolved_path[256];
    const char *path_to_use;
    LONG ioerr = 0;
    LONG result;

    (void)port;
    (void)lock;

    DPRINTF(LOG_DEBUG, "_dos: ReadLink() called, lock=0x%08lx, path=%s, buffer=0x%08lx, size=%lu\n",
            lock, STRORNULL(path), buffer, size);

    if (!path || !buffer || size == 0)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return -1;
    }

    path_to_use = resolve_amiga_path((const char *)path, resolved_path);
    result = emucall4(EMU_CALL_DOS_READLINK, (ULONG)path_to_use, (ULONG)buffer, (ULONG)size, (ULONG)&ioerr);

    if (result < 0)
        SetIoErr(ioerr ? ioerr : ERROR_OBJECT_NOT_FOUND);

    return result;
}

LONG _dos_MakeLink ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register LONG dest __asm("d2"),
                                                        register LONG soft __asm("d3"))
{
    char resolved_name[256];
    char dest_path[256];
    const char *name_to_use;
    ULONG dest_param;
    LONG ioerr = 0;
    LONG result;

    soft = (LONG)(WORD)soft; /* sign-extend: GCC m68k move.w workaround */

    DPRINTF(LOG_DEBUG, "_dos: MakeLink() called, name=%s, dest=0x%08lx, soft=%ld\n",
            STRORNULL(name), dest, soft);

    if (!name)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return DOSFALSE;
    }

    name_to_use = resolve_amiga_path((const char *)name, resolved_name);

    if (soft == LINK_SOFT)
    {
        if (!dest)
        {
            SetIoErr(ERROR_REQUIRED_ARG_MISSING);
            return DOSFALSE;
        }
        dest_param = (ULONG)resolve_amiga_path((const char *)dest, dest_path);
    }
    else
    {
        dest_param = (ULONG)dest;
    }

    result = emucall5(EMU_CALL_DOS_MAKELINK, (ULONG)name_to_use, dest_param, (ULONG)soft, (ULONG)&ioerr, 0);

    if (!result)
    {
        SetIoErr(ioerr ? ioerr : ERROR_OBJECT_NOT_FOUND);
        return DOSFALSE;
    }

    return DOSTRUE;
}

LONG _dos_ChangeMode ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register LONG type __asm("d1"),
                                                        register BPTR fh __asm("d2"),
                                                        register LONG newmode __asm("d3"))
{
    LONG ioerr = 0;

    (void)DOSBase;

    type = (LONG)(WORD)type; /* sign-extend: GCC m68k move.w workaround */
    newmode = (LONG)(WORD)newmode;

    DPRINTF(LOG_DEBUG, "_dos: ChangeMode() called, type=%ld, object=0x%08lx, newmode=%ld\n",
            type, fh, newmode);

    if (!emucall4(EMU_CALL_DOS_CHANGEMODE, (ULONG)type, (ULONG)fh, (ULONG)newmode, (ULONG)&ioerr))
    {
        SetIoErr(ioerr ? ioerr : ERROR_ACTION_NOT_KNOWN);
        return DOSFALSE;
    }

    SetIoErr(0);
    return DOSTRUE;
}

LONG _dos_SetFileSize ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d1"),
                                                        register LONG pos __asm("d2"),
                                                        register LONG mode __asm("d3"))
{
    struct FileHandle *fhp;
    LONG result;

    mode = (LONG)(WORD)mode; /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_dos: SetFileSize() called, fh=0x%08lx, pos=%ld, mode=%ld\n",
             fh, pos, mode);

    fhp = (struct FileHandle *)BADDR(fh);
    if (!fhp)
    {
        SetIoErr(ERROR_INVALID_LOCK);
        return -1;
    }

    result = emucall3(EMU_CALL_DOS_SETFILESIZE, (ULONG)fhp, (ULONG)pos, (ULONG)mode);
    if (result < 0)
    {
        SetIoErr(fhp->fh_Arg2);
    }

    return result;
}

LONG _dos_SetIoErr ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                     register LONG result __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: SetIoErr() called, result=%ld\n", result);

    ULONG prevErrorCode;

    struct Process *me = (struct Process *) FindTask (NULL);

    if (((struct Task *)me)->tc_Node.ln_Type != NT_PROCESS)
        return 0;

    prevErrorCode = me->pr_Result2;
    me->pr_Result2 = result;

    return prevErrorCode;
}

/* AmigaOS 3.1 error texts (reference-verified: every code -5..999 that
 * has a message, Tests/Probes/dos/misc) */
static const struct
{
    WORD        code;
    const char *message;
} g_dos_fault_texts[] =
{
    { 103, "not enough memory available" },
    { 105, "process table full" },
    { 114, "bad template" },
    { 115, "bad number" },
    { 116, "required argument missing" },
    { 117, "value after keyword missing" },
    { 118, "wrong number of arguments" },
    { 119, "unmatched quotes" },
    { 120, "argument line invalid or too long" },
    { 121, "file is not executable" },
    { 122, "invalid resident library" },
    { 202, "object is in use" },
    { 203, "object already exists" },
    { 204, "directory not found" },
    { 205, "object not found" },
    { 206, "invalid window description" },
    { 207, "object too large" },
    { 209, "packet request type unknown" },
    { 210, "object name invalid" },
    { 211, "invalid object lock" },
    { 212, "object is not of required type" },
    { 213, "disk not validated" },
    { 214, "disk is write-protected" },
    { 215, "rename across devices attempted" },
    { 216, "directory not empty" },
    { 217, "too many levels" },
    { 218, "device (or volume) is not mounted" },
    { 219, "seek failure" },
    { 220, "comment is too long" },
    { 221, "disk is full" },
    { 222, "object is protected from deletion" },
    { 223, "file is write protected" },
    { 224, "file is read protected" },
    { 225, "not a valid DOS disk" },
    { 226, "no disk in drive" },
    { 232, "no more entries in directory" },
    { 233, "object is soft link" },
    { 234, "object is linked" },
    { 235, "bad loadfile hunk" },
    { 236, "function not implemented" },
    { 240, "record not locked" },
    { 241, "record lock collision" },
    { 242, "record lock timeout" },
    { 243, "record unlock error" },
    { 303, "buffer overflow" },
    { 304, "***Break" },
    { 305, "file not executable" },
    { 0, NULL }
};

/* one piece of Fault()'s output: copies at most avail-1 characters and
 * uses one more slot for the terminator, as AmigaOS 3.1 does piece by
 * piece (the returned length counts those slots) */
static void lxa_dos_fault_piece(char **d, LONG *avail, LONG *used, const char *src)
{
    LONG n = 0;
    if (*avail <= 0)
        return;
    while (src[n] && n < *avail - 1)
    {
        (*d)[n] = src[n];
        n++;
    }
    (*d)[n] = '\0';
    *d += n;
    *avail -= n + 1;
    *used += n + 1;
}

LONG _dos_Fault ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register LONG code __asm("d1"),
                                                        register STRPTR header __asm("d2"),
                                                        register STRPTR buffer __asm("d3"),
                                                        register LONG len __asm("d4"))
{
    /*
     * AmigaOS 3.1 (reference-verified, Tests/Probes/dos/misc):
     *  - code 0: returns 0, buffer untouched;
     *  - "header: text" (a non-NULL empty header still gives ": text");
     *  - codes without a text: "Error <code>";
     *  - header, ": ", the text (and "Error ", the number) are copied as
     *    separate pieces; each piece that gets any room uses one slot for
     *    its terminator, and the result is the number of slots used (the
     *    text length + number of pieces when nothing is truncated);
     *  - IoErr() is not changed.
     */
    const char *msg = NULL;
    char num[12];
    char *d;
    LONG avail, used = 0;

    DPRINTF(LOG_DEBUG, "_dos: Fault(code=%ld, header=%s, buffer=%p, len=%ld)\n",
            code, header ? (char*)header : "NULL", buffer, len);

    if (!code || !buffer || len <= 0)
        return 0;

    for (int i = 0; g_dos_fault_texts[i].message; i++)
    {
        if (g_dos_fault_texts[i].code == code)
        {
            msg = g_dos_fault_texts[i].message;
            break;
        }
    }

    d = (char *)buffer;
    avail = len;
    if (header)
    {
        lxa_dos_fault_piece(&d, &avail, &used, (const char *)header);
        lxa_dos_fault_piece(&d, &avail, &used, ": ");
    }
    if (msg)
        lxa_dos_fault_piece(&d, &avail, &used, msg);
    else
    {
        ULONG u = code < 0 ? (ULONG)-code : (ULONG)code;
        char tmp[12];
        int n = 0, k = 0;
        do
        {
            tmp[n++] = (char)('0' + u % 10);
            u /= 10;
        } while (u);
        if (code < 0)
            num[k++] = '-';
        while (n)
            num[k++] = tmp[--n];
        num[k] = 0;
        lxa_dos_fault_piece(&d, &avail, &used, "Error ");
        lxa_dos_fault_piece(&d, &avail, &used, num);
    }

    return used;
}

LONG _dos_PrintFault ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register LONG code __asm("d1"),
                                                        register CONST_STRPTR header __asm("d2"))
{
    /*
     * "header: text\n" through buffered output on Output() (autodoc); code
     * 0 prints nothing.  IoErr() is set to the code.  A header may be as long
     * as it likes (probe dos/faultlong).
     */
    UBYTE buffer[128];
    BPTR out;

    DPRINTF(LOG_DEBUG, "_dos: PrintFault(code=%ld, header=%s)\n",
            code, header ? (char*)header : "NULL");

    out = Output();
    if (code && out)
    {
        if (header)
            _dos_FPuts(DOSBase, out, header);
        if (_dos_Fault(DOSBase, code, header ? (STRPTR)"" : NULL, buffer, sizeof(buffer)) > 0)
        {
            _dos_FPuts(DOSBase, out, (CONST_STRPTR)buffer);
            _dos_FPutC(DOSBase, out, '\n');
        }
    }
    SetIoErr(code);
    return DOSTRUE;
}

/* the name of the volume a lock is on, however long its path is; FALSE: none */
static BOOL lxa_dos_lock_volume(BPTR lock, STRPTR name, ULONG size)
{
    char path[256];
    LONG error = IoErr();
    BPTR up, at = 0;
    BOOL found = lock && NameFromLock(lock, (STRPTR)path, sizeof(path));

    if (lock && !found)
    {
        /* from the volume's root */
        for (up = ParentDir(lock); up; up = ParentDir(at))
        {
            if (at)
                UnLock(at);
            at = up;
        }
        found = at && NameFromLock(at, (STRPTR)path, sizeof(path));
        if (at)
            UnLock(at);
    }
    SetIoErr(error);
    return found && lxa_dos_copy_until((CONST_STRPTR)path, name, size, ':');
}

LONG _dos_ErrorReport ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register LONG code __asm("d1"),
                                                        register LONG type __asm("d2"),
                                                        register ULONG arg1 __asm("d3"),
                                                        register struct MsgPort * device __asm("d4"))
{
    struct Process *me;
    struct IntuitionBase *IntuitionBase;
    struct EasyStruct es;
    ULONG idcmp = type == REPORT_VOLUME ? 0 : IDCMP_DISKINSERTED;
    struct MsgPort *port = device;
    CONST_STRPTR what = (CONST_STRPTR)"Volume", where = NULL;
    BOOL have_volume = FALSE;
    char volume[108], place[128], device_name[108];
    APTR args[4];
    LONG result;
    BPTR up;

    code = (LONG)(WORD)code; /* sign-extend: GCC m68k move.w workaround */
    type = (LONG)(WORD)type;

    DPRINTF(LOG_DEBUG,
            "_dos: ErrorReport(code=%ld, type=%ld, arg1=0x%08lx, device=%p) called.\n",
            code, type, arg1, (void *)device);

    /* The texts are three lines: what is asked, the volume and where, all as on
     * AmigaOS 3.1 (probe dos/errreport).  Codes ErrorReport() does not handle
     * return DOSTRUE at once and leave IoErr() untouched. */
    switch (code)
    {
        case ERROR_DISK_NOT_VALIDATED:
            where = (CONST_STRPTR)"is not validated";
            break;
        case ERROR_DISK_WRITE_PROTECTED:
            where = (CONST_STRPTR)"is write protected";
            break;
        case ERROR_DISK_FULL:
            where = (CONST_STRPTR)"is full";
            break;
        case ABORT_DISK_ERROR:
            where = (CONST_STRPTR)"has a read/write error";
            break;
        case ERROR_DEVICE_NOT_MOUNTED:
            what = type == REPORT_INSERT ? (CONST_STRPTR)"Please insert volume" : (CONST_STRPTR)"Please replace volume";
            if (type != REPORT_STREAM)
                where = (CONST_STRPTR)"in any drive";
            break;
        case ERROR_NOT_A_DOS_DISK:
            what = (CONST_STRPTR)"Not a DOS disk";
            break;
        case ERROR_NO_DISK:
            what = (CONST_STRPTR)"No disk present";
            break;
        case ABORT_BUSY:
            what = (CONST_STRPTR)"You MUST replace volume";
            break;
        default:
            return DOSTRUE;
    }

    me = (struct Process *)FindTask(NULL);
    if (!IS_PROCESS(me) || me->pr_WindowPtr == (APTR)-1)
    {
        SetIoErr(code);
        return DOSTRUE;
    }

    switch (type)
    {
        case REPORT_STREAM:
            if (arg1)
            {
                port = ((struct FileHandle *)BADDR((BPTR)arg1))->fh_Type;
                up = ParentOfFH((BPTR)arg1);
                have_volume = lxa_dos_lock_volume(up, (STRPTR)volume, sizeof(volume));
                if (up)
                    UnLock(up);
            }
            break;
        case REPORT_LOCK:
            /* without a lock it is about the handler's volume */
            if (!arg1 && port)
                have_volume = lxa_dos_lookup_task_name(port, LDF_VOLUMES, (STRPTR)volume, sizeof(volume));
            else
                have_volume = lxa_dos_lock_volume((BPTR)arg1, (STRPTR)volume, sizeof(volume));
            break;
        case REPORT_VOLUME:
        {
            struct DeviceList *dl = (struct DeviceList *)BADDR((BPTR)arg1);

            if (dl)
            {
                port = dl->dl_Task;
                have_volume = lxa_dos_copy_bstr(dl->dl_Name, (STRPTR)volume, sizeof(volume));
            }
            break;
        }
        case REPORT_INSERT:
            if (arg1 && where)
                have_volume = lxa_dos_copy_until((CONST_STRPTR)arg1, (STRPTR)volume, sizeof(volume), ':');
            port = NULL;
            break;
        default:
            port = NULL;            /* also the volume of a handler stays unnamed */
            if (device && device == lxa_dos_df_port(1))
                port = device;
            break;
    }

    if (!where)
    {
        if (type != REPORT_TASK && port && lxa_dos_lookup_task_name(port, LDF_DEVICES, (STRPTR)device_name, sizeof(device_name)))
        {
            args[0] = device_name;
            lxa_dos_format(place, code == ABORT_BUSY ? "in device %s!!!" : "in device %s", args);
        }
        else
        {
            args[0] = (APTR)(type == REPORT_TASK && port ? 1L : 0L);
            lxa_dos_format(place, code == ABORT_BUSY ? "in unit %ld!!!" : "in unit %ld", args);
            /* 3.1 has no volume for these, and names the unit twice instead of
             * the volume to insert */
            have_volume = type == REPORT_INSERT;
            if (have_volume)
                strcpy(volume, place);
        }
        where = (CONST_STRPTR)place;
    }

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 0);
    if (!IntuitionBase)
    {
        SetIoErr(code);
        return DOSTRUE;
    }

    args[0] = (APTR)what;
    args[1] = have_volume ? (APTR)volume : (APTR)where;
    args[2] = (APTR)where;
    es.es_StructSize = sizeof(es);
    es.es_Flags = 0;
    es.es_Title = NULL;
    es.es_TextFormat = have_volume ? (UBYTE *)"%s\n%s\n%s" : (UBYTE *)"%s\n%s";
    es.es_GadgetFormat = (UBYTE *)"Retry|Cancel";
    result = EasyRequestArgs((struct Window *)me->pr_WindowPtr, &es, &idcmp, args) ? DOSFALSE : DOSTRUE;

    CloseLibrary((struct Library *)IntuitionBase);
    SetIoErr(code);
    return result;
}

VOID _dos_private2 ( register struct DosLibrary * __dos_a6 __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_dos", "private2");
}

struct CommandLineInterface * _dos_Cli ( register struct DosLibrary * __dos_a6 __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_dos: Cli() called.\n");

    struct Process *me = (struct Process *) FindTask (NULL);
    if (IS_PROCESS(me))
        return (struct CommandLineInterface *) BADDR(me->pr_CLI);
    else
        return NULL;
}

// Minimum stack size for AmigaOS processes (4KB is the standard minimum)
#define MIN_STACK_SIZE 4096
// Minimum stack for RunCommand() and for the shell System() starts
#define LXA_MIN_COMMAND_STACK 32768

void exec_reschedule(struct ExecBase *SysBase);    /* exec.c */

/* CreateNewProc() has no memory: what it has made before goes again */
static struct Process *lxa_dos_no_process(BPTR nil_input, BPTR nil_output, char *args, struct MinList *vars)
{
    lxa_dos_free_vars(vars);
    Close(nil_input);
    Close(nil_output);
    FreeVec(args);
    SetIoErr(ERROR_NO_FREE_STORE);
    return NULL;
}

struct Process * _dos_CreateNewProc ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                      register const struct TagItem * tags __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: CreateNewProc() called.\n");

    // determine stack size, input, output

    ULONG           stackSize = 8192;
    struct Process *me        = (struct Process *) FindTask (NULL);

    if (IS_PROCESS(me))
    {
        struct CommandLineInterface *cli = Cli();

        if (cli)
        {
            LONG parent_stackSize = cli->cli_DefaultStack * 4;
            if (parent_stackSize > stackSize)
                stackSize = parent_stackSize;
        }
    }

    // examine tags

           stackSize =          GetTagData(NP_StackSize, stackSize            , tags);
    /* its creator's, unless the tag says otherwise (probe dos/newprocpri) */
    LONG   pri       =          GetTagData(NP_Priority , SysBase->ThisTask->tc_Node.ln_Pri, tags);
    STRPTR name      = (STRPTR) GetTagData(NP_Name     , (ULONG) "new process", tags);
    APTR   initpc    = (APTR)   GetTagData(NP_Entry    , 0                    , tags);
    BPTR   seglist   =          GetTagData(NP_Seglist  , 0                    , tags);
    BOOL   do_cli    =          GetTagData(NP_Cli      , 0                    , tags);
    APTR   windowPtr = (APTR)   GetTagData(NP_WindowPtr, 0                    , tags);
    BOOL   freeSeglist =        GetTagData(NP_FreeSeglist, FALSE              , tags);
    /* without a tag NIL:, with 0 none (probe dos/tagzero); closed when the
     * process ends, unless told otherwise */
    BOOL   nilInput    =        IS_PROCESS(me) && !tag_exists(NP_Input, tags);
    BOOL   nilOutput   =        IS_PROCESS(me) && !tag_exists(NP_Output, tags);
    BOOL   closeInput  =        GetTagData(NP_CloseInput, TRUE                , tags);
    BOOL   closeOutput =        GetTagData(NP_CloseOutput, TRUE               , tags);
    BPTR   inp       =          GetTagData(NP_Input    , 0                    , tags);
    BPTR   outp      =          GetTagData(NP_Output   , 0                    , tags);
    char  *args      = (char*)  GetTagData(NP_Arguments, (ULONG)NULL          , tags);
    BPTR   curdir    =          GetTagData(NP_CurrentDir, 0                   , tags);
    BPTR   homedir   =          GetTagData(NP_HomeDir  , 0                    , tags);
    BOOL   hasWindowPtrTag = tag_exists(NP_WindowPtr, tags);
    APTR   userExitCode = (APTR)GetTagData(NP_ExitCode, (ULONG)NULL            , tags);
    LONG   userExitData =       GetTagData(NP_ExitData, 0                      , tags);
    BPTR   nil_input = 0, nil_output = 0;   /* opened here */
    ULONG  flags = 0;                       /* what is released at the end, for Exit() */
    struct MinList vars;
    struct List *list = (struct List *)&vars;

    // Enforce minimum stack size
    if (stackSize < MIN_STACK_SIZE)
    {
        DPRINTF (LOG_WARNING, "_dos: CreateNewProc() stack size %lu too small, using minimum %d\n",
                 stackSize, MIN_STACK_SIZE);
        stackSize = MIN_STACK_SIZE;
    }

    if (!initpc)
    {
        if (!seglist)
        {
            LPRINTF (LOG_ERROR, "_dos: CreateNewProc() called without NP_Entry or NP_Seglist!\n");
            return NULL;
        }
        initpc = BADDR(seglist) + sizeof(BPTR);
    }
    else
        seglist = 0;    /* nor is it freed (probe dos/procend) */

    NEWLIST (list);

    if (args)
    {
        int l = strlen (args);
        char *nargs = AllocVec (l+1, MEMF_PUBLIC);
        if (!nargs) {
            LPRINTF(LOG_ERROR, "_dos: CreateNewProc failed to allocate args buffer!\n");
            return lxa_dos_no_process(0, 0, NULL, &vars);
        }
        CopyMem (args, nargs, l+1);
        args = nargs;
    }

    /* without a tag the child gets copies of its creator's directories, which
     * go when it ends (AmigaOS 3.1, probe dos/newprocdir) */
    BOOL copyCurrent = IS_PROCESS(me) && me->pr_CurrentDir && !tag_exists(NP_CurrentDir, tags);
    BOOL copyHome    = IS_PROCESS(me) && me->pr_HomeDir && !tag_exists(NP_HomeDir, tags);

    if (nilInput)
        inp = nil_input = Open((CONST_STRPTR)"NIL:", MODE_OLDFILE);
    if (nilOutput)
        outp = nil_output = Open((CONST_STRPTR)"NIL:", MODE_NEWFILE);
    if ((nilInput && !inp) || (nilOutput && !outp))
        return lxa_dos_no_process(nil_input, nil_output, args, &vars);

    /* its creator's variables and aliases, unless told otherwise (probe dos/copyvars) */
    if (IS_PROCESS(me) && GetTagData(NP_CopyVars, TRUE, tags) && !lxa_dos_copy_vars(&me->pr_LocalVars, &vars))
        return lxa_dos_no_process(nil_input, nil_output, args, &vars);

    // create process

    struct Process *process = (struct Process *) U_allocTask (name, pri, stackSize, /*isProcess=*/ TRUE);

    if (!process)
        return lxa_dos_no_process(nil_input, nil_output, args, &vars);

    if (copyCurrent)
        curdir = DupLock(me->pr_CurrentDir);
    if (copyHome)
        homedir = DupLock(me->pr_HomeDir);

    U_prepareProcess (process, initpc, 0, stackSize, args);

    /* the child finds its segment at pr_SegList[3]; for NP_Entry 3.1 has
       a non-zero entry there too (tests/probes/dos/seglist.c) */
    U_processSegArray(process)[3] = seglist ? seglist : ((BPTR *)BADDR(process->pr_SegList))[1];

    if (do_cli)
    {
        // Assign task number from RootNode TaskArray (supports recycling)
        process->pr_TaskNum = allocTaskNum(process);

        struct CommandLineInterface *cli = (struct CommandLineInterface *) AllocDosObject (DOS_CLI, (struct TagItem *)tags);
        /* a copy of the creator's path, or the one of NP_Path, which is the
         * child's then (probe dos/childpath) */
        BPTR parentPath = IS_PROCESS(me) && me->pr_CLI ?
                          ((struct CommandLineInterface *)BADDR(me->pr_CLI))->cli_CommandDir : 0;

        if (cli && tag_exists(NP_Path, tags))
            cli->cli_CommandDir = GetTagData(NP_Path, 0, tags);
        else if (cli && parentPath && !(cli->cli_CommandDir = lxa_dos_copy_path(parentPath)))
        {
            FreeDosObject(DOS_CLI, cli);
            cli = NULL;
        }
        if (!cli)
        {
            LPRINTF (LOG_ERROR, "_dos: CreateNewProc() failed to allocate CLI structure\n");
            // Clean up and return NULL
            // Note: process is on tc_MemEntry, will be cleaned up by RemTask eventually,
            // but since we haven't added it to TaskReady yet, we need to free it manually
            freeTaskNum(process->pr_TaskNum);
            U_freeTask (&process->pr_Task);
            if (copyCurrent)
                UnLock(curdir);
            if (copyHome)
                UnLock(homedir);
            return lxa_dos_no_process(nil_input, nil_output, args, &vars);
        }

        cli->cli_Background = GetTagData(LXA_NP_Background, DOSTRUE, tags) ? DOSTRUE : DOSFALSE;
        cli->cli_DefaultStack = (GetTagData(LXA_NP_DefaultStack, process->pr_StackSize, tags) + 3) / 4;

        /* what its creator's CLI has, if there is one (the prompt: RKRM) */
        if (IS_PROCESS(me) && me->pr_CLI)
        {
            struct CommandLineInterface *parentCli = (struct CommandLineInterface *)BADDR(me->pr_CLI);

            lxa_dos_inherit_bstr(cli->cli_Prompt, parentCli->cli_Prompt);
            lxa_dos_inherit_bstr(cli->cli_SetName, parentCli->cli_SetName);
            lxa_dos_inherit_bstr(cli->cli_CommandName, parentCli->cli_CommandName);
        }

        /* also an empty one or 0, which is none (probe dos/cliname) */
        if (tag_exists(NP_CommandName, tags))
            bstr_set_from_cstr(cli->cli_CommandName, (CONST_STRPTR)GetTagData(NP_CommandName, 0, tags));

        /* the directory's name: that of the lock of NP_CurrentDir, "SYS:" when
         * that is 0, and without the tag what the creator's CLI has, none
         * without a CLI (probe dos/tagzero) */
        if (tag_exists(NP_CurrentDir, tags))
        {
            if (curdir)
                sync_cli_setname_from_lock(cli, curdir);
            else
                bstr_set_from_cstr(cli->cli_SetName, (CONST_STRPTR)"SYS:");
        }

        process->pr_CLI = MKBADDR(cli);
        flags |= PRF_FREECLI;
    }

    while (vars.mlh_Head->mln_Succ)
        AddTail((struct List *)&process->pr_LocalVars, RemHead(list));
    process->pr_CIS = inp;
    process->pr_COS = outp;
    process->pr_CurrentDir = curdir;
    process->pr_HomeDir = homedir;
    process->pr_ExitCode = userExitCode;
    process->pr_ExitData = userExitData;
    if (freeSeglist && seglist)
        flags |= PRF_FREESEGLIST;
    /* that of NP_CurrentDir goes with the process, too (probe dos/progdir) */
    if (curdir)
        flags |= PRF_FREECURRDIR;
    if (closeInput)
        flags |= PRF_CLOSEINPUT;
    if (closeOutput)
        flags |= PRF_CLOSEOUTPUT;
    if (args)
        flags |= PRF_FREEARGS;
    process->pr_Flags = flags;

    /* Without NP_WindowPtr the child gets NULL, unless the parent has
     * requesters disabled (-1), which is inherited (AmigaOS 3.1). */
    if (hasWindowPtrTag)
        process->pr_WindowPtr = windowPtr;
    else if (IS_PROCESS(me) && me->pr_WindowPtr == (APTR)-1)
        process->pr_WindowPtr = (APTR)-1;
    else
        process->pr_WindowPtr = NULL;
    /* the parent's, unless told otherwise (probe dos/contask) */
    process->pr_ConsoleTask = (APTR)GetTagData(NP_ConsoleTask, (ULONG)process->pr_ConsoleTask, tags);

    /* (after U_prepareProcess(), which puts the start address on the stack)
     * NP_Arguments also go into the child's Input() buffer (AmigaOS 3.1,
     * Tests/Probes/dos/cmdline: FGets(Input()) in the child returns them) */
    ULONG args_read = GetTagData(LXA_NP_ArgsRead, LXA_ARGS_INPUT, tags);
    if (args && inp && args_read != LXA_ARGS_NOT_INPUT)
    {
        struct lxa_dos_inject *in = lxa_dos_args_new(&process->pr_Task, (CONST_STRPTR)args, strlen(args));

        if (in)
        {
            if (args_read == LXA_ARGS_READ)
                in->f.pos = in->f.end;
            lxa_dos_args_at_start(&process->pr_Task, in);
        }
    }

    // launch it

    Disable();

    process->pr_Task.tc_State = TS_READY;
    Enqueue (&SysBase->TaskReady, &process->pr_Task.tc_Node);

    Enable();

    /*
     * The new process only preempts the caller when it has a higher
     * priority (as with AddTask()).  At equal priority AmigaOS 3.1 returns
     * to the caller first and the child runs when the caller waits or its
     * quantum ends (Phase 237, probe dos/newprocrun): SAS/C programs that
     * detach with CreateProc() on their own seglist share one data hunk
     * with the child, and the child running first overwrote the parent's
     * saved stack pointer (Fish JbSpool, ColorSaver).
     * Inside Forbid()/Disable() the switch waits: the caller relies on
     * finishing the child's setup first (the AmigaOberon runtime creates its
     * processes at priority 127 inside Forbid() and only then fills in the
     * child's tc_TrapData).
     */
    exec_reschedule(SysBase);

    DPRINTF (LOG_DEBUG, "_dos: CreateNewProc() done, process=0x%08lx\n", process);

    return process;
}

/*
 * In-process command call used by RunCommand() (AmigaOS semantics: the
 * command runs on a new stack in the *calling* process).
 *
 *   lxa_dos_rc_call(entry, stack_top, stack_size, args, len, &pr_ReturnAddr,
 *                   globvec, stack_lower)
 *
 * The new stack holds [caller sp][stack size][return address]; at entry
 * the command sees the stack size at 4(sp) and in d2, the arguments in
 * a0/d0 and d3/d4 (AmigaOS 3.1, tests/probes/dos/entryregs.c).
 * pr_ReturnAddr points at the stack size slot, so Exit() can unwind with
 * sp = pr_ReturnAddr - 4; rts (see _dos_Exit).
 * Every command also gets the BCPL environment (Phase 239): a2 = the
 * global vector, a5/a6 = the BCPL call/return routines and a1 = the stack
 * bottom, where BCPL frames grow upwards - BCPL commands (1.x C:) start
 * with "movea.l n(a2),a4; moveq #k,d0; jsr (a5)".
 */
LONG lxa_dos_rc_call(APTR entry, APTR stack_top, ULONG stack_size,
                     CONST_STRPTR args, LONG len, APTR *return_addr,
                     APTR globvec, APTR stack_lower);

asm(
"        .text                                                                              \n"
"        .even                                                                              \n"
"_lxa_dos_rc_call:                                                                          \n"
"        movem.l    d2-d7/a2-a6, -(sp)              | 44 bytes                              \n"
"        move.l     sp, a1                          | caller frame                          \n"
"        move.l     52(a1), a2                      | stack_top                             \n"
"        move.l     a1, -(a2)                       | caller sp                             \n"
"        move.l     56(a1), -(a2)                   | stack size -> 4(sp) at entry          \n"
"        move.l     68(a1), a3                      | &pr_ReturnAddr                        \n"
"        move.l     a2, (a3)                        | pr_ReturnAddr                         \n"
"        move.l     48(a1), a3                      | entry                                 \n"
"        move.l     60(a1), a0                      | args                                  \n"
"        move.l     64(a1), d0                      | length                                \n"
"        move.l     56(a1), d2                      | d2 = stack size (as on 3.1)           \n"
"        move.l     a0, d3                          | d3 = args                             \n"
"        move.l     d0, d4                          | d4 = length                           \n"
"        move.l     a3, d5                          | no caller frame pointers in d5        \n"
"        move.l     a3, d1                          | d1: no leftover argument value         \n"
"        move.l     72(a1), a6                      | global vector                         \n"
"        move.l     76(a1), a1                      | a1 = stack bottom: BCPL frames        \n"
"        move.l     a2, sp                                                                  \n"
"        move.l     sp, a4                          | a4 near sp                            \n"
"        move.l     a6, a2                          | a2 = global vector                    \n"
"        lea        _lxa_bcpl_jsr, a5               | a5 = BCPL call                        \n"
"        lea        _lxa_bcpl_rts, a6               | a6 = BCPL return                      \n"
"        jsr        (a3)                                                                    \n"
"        move.l     4(sp), sp                       | back to the caller stack              \n"
"        movem.l    (sp)+, d2-d7/a2-a6                                                      \n"
"        rts                                                                                \n"
);

/* exec's bootstrap runs the program like a shell command but on a
 * larger stack than the one it reports (lxa_dos_set_next_command_stack) */
static ULONG g_next_command_stack;

void lxa_dos_set_next_command_stack(ULONG bytes)
{
    g_next_command_stack = bytes;
}

LONG _dos_RunCommand ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR seg __asm("d1"),
                                                        register LONG stack __asm("d2"),
                                                        register CONST_STRPTR paramptr __asm("d3"),
                                                        register LONG paramlen __asm("d4"))
{
    /*
     * AmigaOS semantics: the command runs in the calling process (its
     * Input()/Output(), current directory, CLI structure and local
     * variables) on a fresh stack of 'stack' bytes; the result is the
     * command's return code, -1 if the stack could not be allocated.
     * pr_Arguments holds the argument string while the command runs, and
     * Input()'s buffer starts with it.
     */
    struct Process *me = U_getCurrentProcess();
    UBYTE *stack_mem;
    char *args;
    APTR old_lower, old_upper, old_return;
    STRPTR old_args;
    ULONG old_stacksize;
    BPTR in;
    struct lxa_dos_inject *injected;
    LONG len, result, req_stack;

    (void)DOSBase;

    if (!me || !IS_PROCESS(me) || !seg)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return -1;
    }

    len = paramptr ? paramlen : 0;
    if (len < 0)
        len = 0;

    /* lxa's ROM functions (ReadArgs() alone keeps ~2.5 KB of locals) need
     * more stack than Kickstart's: commands get at least 32 KB, but see the
     * size that was asked for (d2, 4(sp)) as on AmigaOS 3.1 */
    req_stack = stack;
    if (stack < LXA_MIN_COMMAND_STACK)
        stack = LXA_MIN_COMMAND_STACK;
    if (stack < (LONG)g_next_command_stack)
        stack = g_next_command_stack;
    g_next_command_stack = 0;
    stack = (stack + 3) & ~3;

    stack_mem = (UBYTE *)AllocVec(stack, MEMF_PUBLIC);
    args = (char *)AllocVec(len + 1, MEMF_PUBLIC);
    if (!stack_mem || !args)
    {
        if (stack_mem)
            FreeVec(stack_mem);
        if (args)
            FreeVec(args);
        SetIoErr(ERROR_NO_FREE_STORE);
        return -1;
    }
    if (len)
        CopyMem((APTR)paramptr, args, len);
    args[len] = '\0';

    old_lower = me->pr_Task.tc_SPLower;
    old_upper = me->pr_Task.tc_SPUpper;
    old_return = me->pr_ReturnAddr;
    old_args = me->pr_Arguments;
    old_stacksize = me->pr_StackSize;

    me->pr_Arguments = (STRPTR)args;
    me->pr_StackSize = stack;
    /* the argument line goes into Input()'s buffer, where ReadArgs() reads
     * it; the caller's buffer is back afterwards (AmigaOS 3.1) */
    in = me->pr_CIS;
    injected = in ? lxa_dos_args_new(&me->pr_Task, (CONST_STRPTR)args, len) : NULL;
    if (injected && !lxa_dos_inject_input(DOSBase, in, injected))
        injected = NULL;
    me->pr_Task.tc_SPLower = stack_mem;
    me->pr_Task.tc_SPUpper = stack_mem + stack;

    /* a0 is the caller's own buffer on 3.1; pr_Arguments keeps the copy */
    result = lxa_dos_rc_call(BADDR(seg) + sizeof(BPTR), stack_mem + stack, req_stack,
                             (paramptr && len) ? paramptr : (CONST_STRPTR)args, len,
                             &me->pr_ReturnAddr,
                             me->pr_GlobVec ? me->pr_GlobVec : DOSBase->dl_GV, stack_mem);

    me->pr_Task.tc_SPLower = old_lower;
    me->pr_Task.tc_SPUpper = old_upper;
    me->pr_ReturnAddr = old_return;
    me->pr_Arguments = old_args;
    me->pr_StackSize = old_stacksize;
    if (injected)
        lxa_dos_inject_restore(&me->pr_Task, injected);

    FreeVec(stack_mem);
    FreeVec(args);
    return result;
}

struct MsgPort * _dos_GetConsoleTask ( register struct DosLibrary * __dos_a6 __asm("a6"))
{
    struct Task *me = FindTask(NULL);

    (void)DOSBase;

    if (!me || me->tc_Node.ln_Type != NT_PROCESS)
        return NULL;

    return ((struct Process *)me)->pr_ConsoleTask;
}

struct MsgPort * _dos_SetConsoleTask ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register const struct MsgPort * task __asm("d1"))
{
    struct Task *me = FindTask(NULL);
    struct Process *process;
    struct MsgPort *old_task;

    (void)DOSBase;

    if (!me || me->tc_Node.ln_Type != NT_PROCESS)
        return NULL;

    process = (struct Process *)me;
    old_task = process->pr_ConsoleTask;
    process->pr_ConsoleTask = (struct MsgPort *)task;

    return old_task;
}

struct MsgPort * _dos_GetFileSysTask ( register struct DosLibrary * __dos_a6 __asm("a6"))
{
    struct Task *me = FindTask(NULL);

    (void)DOSBase;

    if (!me || me->tc_Node.ln_Type != NT_PROCESS)
        return NULL;

    return ((struct Process *)me)->pr_FileSystemTask;
}

struct MsgPort * _dos_SetFileSysTask ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register const struct MsgPort * task __asm("d1"))
{
    struct Task *me = FindTask(NULL);
    struct Process *process;
    struct MsgPort *old_task;

    (void)DOSBase;

    if (!me || me->tc_Node.ln_Type != NT_PROCESS)
        return NULL;

    process = (struct Process *)me;
    old_task = process->pr_FileSystemTask;
    process->pr_FileSystemTask = (struct MsgPort *)task;

    return old_task;
}

STRPTR _dos_GetArgStr ( register struct DosLibrary * __dos_a6 __asm("a6"))
{
    struct Task *me = FindTask(NULL);

    (void)DOSBase;

    if (!me || me->tc_Node.ln_Type != NT_PROCESS)
        return NULL;

    return ((struct Process *)me)->pr_Arguments;
}

STRPTR _dos_SetArgStr ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR string __asm("d1"))
{
    struct Task *me = FindTask(NULL);
    struct Process *process;
    STRPTR old_string;

    (void)DOSBase;

    if (!me || me->tc_Node.ln_Type != NT_PROCESS)
        return NULL;

    process = (struct Process *)me;
    old_string = process->pr_Arguments;
    process->pr_Arguments = (STRPTR)string;

    return old_string;
}

struct Process * _dos_FindCliProc ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register ULONG num __asm("d1"))
{
    struct RootNode *root;
    ULONG *taskArray;
    struct MsgPort *port;
    struct Process *current;

    DPRINTF (LOG_DEBUG, "_dos: FindCliProc() called, num=%lu\n", num);

    if (!DOSBase || !DOSBase->dl_Root || num == 0)
        return NULL;

    root = DOSBase->dl_Root;
    taskArray = (ULONG *)BADDR(root->rn_TaskArray);
    current = U_getCurrentProcess();

    if (taskArray && current && IS_PROCESS(current) && current->pr_TaskNum > 0 &&
        (ULONG)current->pr_TaskNum <= taskArray[0] && taskArray[current->pr_TaskNum] == 0)
    {
        taskArray[current->pr_TaskNum] = (ULONG)&current->pr_MsgPort;
    }

    if (!taskArray || num > taskArray[0] || taskArray[num] == 0)
        return NULL;

    port = (struct MsgPort *)taskArray[num];
    return (struct Process *)((UBYTE *)port - offsetof(struct Process, pr_MsgPort));
}

ULONG _dos_MaxCli ( register struct DosLibrary * __dos_a6 __asm("a6"))
{
    struct RootNode *root;
    ULONG *taskArray;
    ULONG retval;
    struct Process *current;

    DPRINTF (LOG_DEBUG, "_dos: MaxCli() called.\n");

    if (!DOSBase || !DOSBase->dl_Root)
        return 0;

    root = DOSBase->dl_Root;
    taskArray = (ULONG *)BADDR(root->rn_TaskArray);
    if (!taskArray)
        return 0;

    current = U_getCurrentProcess();
    if (current && IS_PROCESS(current) && current->pr_TaskNum > 0 &&
        (ULONG)current->pr_TaskNum <= taskArray[0] && taskArray[current->pr_TaskNum] == 0)
    {
        taskArray[current->pr_TaskNum] = (ULONG)&current->pr_MsgPort;
    }

    retval = taskArray[0];
    while (retval > 0 && taskArray[retval] == 0)
        retval--;

    return retval;
}

LONG _dos_SetCurrentDirName ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"))
{
    struct Process *pr;
    struct CommandLineInterface *cli;

    DPRINTF (LOG_DEBUG, "_dos: SetCurrentDirName() called.\n");

    pr = (struct Process *)FindTask(NULL);
    if (!pr || !pr->pr_CLI)
    {
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return FALSE;
    }

    cli = (struct CommandLineInterface *)BADDR(pr->pr_CLI);
    if (!cli)
    {
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return FALSE;
    }

    return bstr_set_from_cstr(cli->cli_SetName, name);
}

LONG _dos_GetCurrentDirName ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register STRPTR buf __asm("d1"),
                                                        register LONG len __asm("d2"))
{
    struct Process *pr;
    struct CommandLineInterface *cli;

    DPRINTF (LOG_DEBUG, "_dos: GetCurrentDirName() called.\n");

    if (!buf)
        return FALSE;

    pr = (struct Process *)FindTask(NULL);
    if (!pr)
        return FALSE;

    cli = pr->pr_CLI ? (struct CommandLineInterface *)BADDR(pr->pr_CLI) : NULL;
    if (!cli)
    {
        if (pr->pr_CurrentDir && _dos_NameFromLock(DOSBase, pr->pr_CurrentDir, buf, len))
            return TRUE;

        buf[0] = '\0';
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return FALSE;
    }

    return bstr_copy_to_cstr(cli->cli_SetName, buf, len);
}

LONG _dos_SetProgramName ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"))
{
    struct Process *pr;
    struct CommandLineInterface *cli;

    DPRINTF (LOG_DEBUG, "_dos: SetProgramName() called.\n");

    pr = (struct Process *)FindTask(NULL);
    if (!pr || !pr->pr_CLI)
    {
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return FALSE;
    }

    cli = (struct CommandLineInterface *)BADDR(pr->pr_CLI);
    if (!cli)
    {
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return FALSE;
    }

    return bstr_set_from_cstr(cli->cli_CommandName, name);
}

LONG _dos_GetProgramName ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register STRPTR buf __asm("d1"),
                                                        register LONG len __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: GetProgramName() called.\n");

    struct Process *pr;
    struct CommandLineInterface *cli;

    if (!buf)
        return FALSE;

    pr = (struct Process *)FindTask(NULL);
    if (!pr || !pr->pr_CLI)
    {
        if (len > 0)
            buf[0] = '\0';
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return FALSE;
    }

    cli = (struct CommandLineInterface *)BADDR(pr->pr_CLI);
    if (!cli)
    {
        buf[0] = '\0';
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return FALSE;
    }

    return bstr_copy_to_cstr(cli->cli_CommandName, buf, len);

}

LONG _dos_SetPrompt ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"))
{
    struct Process *pr;
    struct CommandLineInterface *cli;

    DPRINTF (LOG_DEBUG, "_dos: SetPrompt() called.\n");

    pr = (struct Process *)FindTask(NULL);
    if (!pr || !pr->pr_CLI)
    {
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return FALSE;
    }

    cli = (struct CommandLineInterface *)BADDR(pr->pr_CLI);
    if (!cli)
    {
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return FALSE;
    }

    return bstr_set_from_cstr(cli->cli_Prompt, name);
}

LONG _dos_GetPrompt ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register STRPTR buf __asm("d1"),
                                                        register LONG len __asm("d2"))
{
    struct Process *pr;
    struct CommandLineInterface *cli;

    DPRINTF (LOG_DEBUG, "_dos: GetPrompt() called.\n");

    if (!buf)
        return FALSE;

    pr = (struct Process *)FindTask(NULL);
    if (!pr || !pr->pr_CLI)
    {
        buf[0] = '\0';
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return FALSE;
    }

    cli = (struct CommandLineInterface *)BADDR(pr->pr_CLI);
    if (!cli)
    {
        buf[0] = '\0';
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return FALSE;
    }

    return bstr_copy_to_cstr(cli->cli_Prompt, buf, len);
}

BPTR _dos_SetProgramDir ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR lock __asm("d1"))
{
    struct Process *pr = (struct Process *)FindTask(NULL);
    BPTR old_lock;

    if (!pr)
        return 0;

    old_lock = pr->pr_HomeDir;
    pr->pr_HomeDir = lock;
    return old_lock;
}

BPTR _dos_GetProgramDir ( register struct DosLibrary * __dos_a6 __asm("a6"))
{
    struct Process *pr = (struct Process *)FindTask(NULL);
    
    DPRINTF (LOG_DEBUG, "_dos: GetProgramDir() called, pr_HomeDir=0x%08lx\n", (ULONG)pr->pr_HomeDir);
    
    /* Return the home directory of the current process */
    return pr->pr_HomeDir;
}

/*
 * Input, output and console of what System() starts, synchronous or not; Execute()
 * is the same with its input and output as SYS_Input and SYS_Output.  As on
 * AmigaOS 3.1 (probe dos/sysstream), but for the last two columns:
 *
 *   input           is                 console
 *   no SYS_Input    the caller's       as for that handle:
 *   a handle        that one           a window, a terminal: that one
 *                                      a file, lxa's stdin from a file or pipe: the caller's
 *                                      NIL: none (Run names one, LXA_SYS_ConsoleTask)
 *   0               a new NIL:         the caller's
 *
 *   output          is, by the console found above:
 *                                      none     a window     the terminal lxa runs in
 *   no SYS_Output   the caller's in every case
 *   a handle        that one in every case
 *   0                                  NIL:     "*" on it    lxa's stdout, wherever it goes, if
 *                                                            the caller's output is on it, else "*"
 *
 * "The caller's" console is that of NP_ConsoleTask when that tag is there.  3.1 has
 * no such stdout: "*" is lxa's stderr when stdout is redirected, and what a
 * program's commands say belongs with what the program says.
 */
struct lxa_dos_streams
{
    BPTR            input, output;
    struct MsgPort *console;
    BOOL            close_input, close_output;  /* opened here */
};

static void lxa_dos_close_streams(struct lxa_dos_streams *s)
{
    if (s->close_input)
        Close(s->input);
    if (s->close_output)
        Close(s->output);
}

/* FALSE: no memory */
static BOOL lxa_dos_system_streams(struct DosLibrary *DOSBase, const struct TagItem *tags, struct lxa_dos_streams *s)
{
    struct Process *me = U_getCurrentProcess();
    BPTR my_input = IS_PROCESS(me) ? me->pr_CIS : 0, my_output = IS_PROCESS(me) ? me->pr_COS : 0;
    struct MsgPort *mine = (struct MsgPort *)GetTagData(NP_ConsoleTask, IS_PROCESS(me) ? (ULONG)me->pr_ConsoleTask : 0, tags);
    struct FileHandle *in, *out = (struct FileHandle *)BADDR(my_output);

    s->input = GetTagData(SYS_Input, my_input, tags);
    s->close_input = s->close_output = FALSE;
    s->console = mine;
    in = (struct FileHandle *)BADDR(s->input);
    if (in && lxa_dos_fh_interactive(in))
        s->console = in->fh_Type;
    else if (in && !in->fh_Type)
        s->console = (struct MsgPort *)GetTagData(LXA_SYS_ConsoleTask, 0, tags);
    else if (!in)
    {
        s->input = Open((CONST_STRPTR)"NIL:", MODE_OLDFILE);
        if (!s->input)
            return FALSE;
        s->close_input = TRUE;
    }

    s->output = GetTagData(SYS_Output, my_output, tags);
    if (!s->output && s->console == lxa_dos_host_console_port() && out && out->fh_Type == s->console)
        s->output = my_output;
    else if (!s->output)
    {
        struct MsgPort *old = SetConsoleTask(s->console);

        s->output = Open((CONST_STRPTR)"*", MODE_NEWFILE);      /* NIL: without a console */
        SetConsoleTask(old);
        if (!s->output)
        {
            lxa_dos_close_streams(s);
            return FALSE;
        }
        s->close_output = TRUE;
    }
    return TRUE;
}

/* no signal is lost: the child sets *done before it signals (its exit hook) */
static void lxa_dos_wait_done(volatile BOOL *done)
{
    SetSignal(0, SIGF_SINGLE);
    while (!*done)
        Wait(SIGF_SINGLE);
    SetSignal(0, SIGF_SINGLE);
}

static void lxa_dos_empty_process(void)
{
}

/*
 * System() cannot start a shell.  3.1, whose shell is in the ROM, first makes the
 * process: where there is memory for that, but not for the shell, the process ends at
 * once, before System() returns -1.  NP_ExitCode is called then, and the lock of
 * NP_CurrentDir is released; everything else is still the caller's (probe dos/sysnomem).
 */
static LONG lxa_dos_no_shell(struct DosLibrary *DOSBase, const struct TagItem *tags)
{
    struct lxa_dos_runcommand_block *blk = AllocVec(sizeof(*blk), MEMF_CLEAR | MEMF_PUBLIC);

    if (blk)
    {
        volatile BOOL done = FALSE;
        struct TagItem ptags[] = {
            { NP_Cli, TRUE },
            { NP_Path, 0 },
            { NP_Entry, (ULONG)lxa_dos_empty_process },
            { NP_Name, (ULONG)"Background CLI" },
            { NP_StackSize, MIN_STACK_SIZE },
            { NP_Priority, GetTagData(NP_Priority, SysBase->ThisTask->tc_Node.ln_Pri, tags) },
            { NP_CurrentDir, GetTagData(NP_CurrentDir, 0, tags) },
            { NP_HomeDir, 0 },
            { NP_Input, 0 },
            { NP_Output, 0 },
            { NP_CopyVars, FALSE },
            { NP_ExitCode, (ULONG)lxa_dos_runcommand_exit_cleanup },
            { NP_ExitData, (ULONG)blk },
            { TAG_DONE, 0 }
        };
        struct Process *process;

        blk->user_exit_code = (APTR)GetTagData(NP_ExitCode, 0, tags);
        blk->user_exit_data = GetTagData(NP_ExitData, 0, tags);
        blk->waiter = FindTask(NULL);
        blk->done = &done;
        /* lxa's process needs more memory than 3.1's: rather one without a CLI than none */
        process = _dos_CreateNewProc(DOSBase, ptags);
        if (!process)
        {
            process = _dos_CreateNewProc(DOSBase, ptags + 2);
            if (process && blk->user_exit_code)
                LXA_UNIMPLEMENTED("dos", "SystemTagList", "partial: with 4.5 to 5.6 KB of memory the process that calls NP_ExitCode has no CLI (Phase 283)");
        }
        if (process)
            lxa_dos_wait_done(&done);
        else
            FreeVec(blk);
    }
    SetIoErr(ERROR_NO_FREE_STORE);
    return -1;
}

/* System() core.  'shell' selects what the AmigaOS shell started by
 * SystemTagList() does: report an unknown command ("Unknown command",
 * RETURN_ERROR) and return codes >= the fail level.  Without it an unknown
 * command returns -1 silently (Execute() then tries the line as a script). */
static LONG lxa_dos_system(struct DosLibrary *DOSBase, CONST_STRPTR command,
                           const struct TagItem *tags, BOOL shell)
{
    DPRINTF (LOG_DEBUG, "_dos: SystemTagList() called command='%s'\n", command);

    char bin_name[256];
    char *args = NULL;
    int i = 0;

    if (GetTagData(SYS_CustomShell, 0, tags))
        LXA_UNIMPLEMENTED("dos", "SystemTagList", "partial: SYS_CustomShell runs the usual shell, also when there is none of that name (Phase 283)");

    /* Skip leading spaces */
    while (*command == ' ' || *command == '\t') command++;

    /*
     * AmigaOS: System() runs the command line in a shell (redirection,
     * variables, aliases, internal commands, command files).  A synchronous
     * System() starts SYS:System/Shell with the command line as its
     * arguments; the shell runs it and returns its return code (it also
     * reports "Unknown command" and "failed returncode").  An asynchronous
     * System() runs its line in a shell too (Phase 237d: Fish Recorder
     * starts itself with SYS_Asynch and "<name> <NIL: >>file PROCESS n";
     * the redirections must not reach it as arguments).
     */
    BOOL via_shell = FALSE;
    if (shell)
    {
        CONST_STRPTR sp = lxa_dos_shell_path(DOSBase);
        if (sp)
        {
            while (*sp && i < 255)
                bin_name[i++] = *sp++;
            bin_name[i] = '\0';
            /* no line at all: the shell would read its input (probe dos/syslines) */
            args = lxa_nothing_to_run((const char *)command) ? ";" : (char *)command;
            via_shell = TRUE;
        }
    }

    if (via_shell) {
        /* bin_name/args set above */
    } else
    /* The command name may be quoted ("name with spaces" args) */
    if (*command == '"') {
        command++;
        while (*command && *command != '"' && *command != '\n' && i < 255) {
            bin_name[i++] = *command++;
        }
        if (*command == '"')
            command++;
    } else {
        while (*command && *command != ' ' && *command != '\t' && *command != '\n' && i < 255) {
            bin_name[i++] = *command++;
        }
    }
    if (!via_shell) {
        bin_name[i] = '\0';

        /* Args start after the space/command */
        if (*command) args = (char *)command; // Points to space or rest of string
    }

    /* If no args, provide at least a newline (Amiga startup convention) */
    if (!args || !*args) {
        args = "\n";
    }

    /* Try to load */
    BPTR seglist = _dos_LoadSeg(DOSBase, (STRPTR)bin_name, 0, 0);
    {
        /* the 3.1 shell is resident: starting one reads nothing from disk
         * (Phase 237d, probe dos/runload: Execute() returns while the
         * command started with Run is still loading) */
        CONST_STRPTR sp = lxa_dos_shell_path(DOSBase);
        if (seglist && sp && !strcmp((const char *)sp, bin_name))
            lxa_dos_io_discard();
    }
    if (!seglist && via_shell)
        return lxa_dos_no_shell(DOSBase, tags);     /* its file is there (probe dos/systags) */
    if (!seglist) {
        /* Try C: prefix if no path component */
        int has_colon = 0;
        int has_slash = 0;
        for(int j=0; bin_name[j]; j++) {
            if(bin_name[j] == ':') has_colon=1;
            if(bin_name[j] == '/') has_slash=1;
        }

         if (!has_colon && !has_slash) {
              char tmp[256];
              // Simple strcpy/cat
              char *s = "C:";
              char *d = tmp;
              while(*s) *d++ = *s++;
              char *n = bin_name;
              while(*n) *d++ = *n++;
              *d = 0;

              seglist = _dos_LoadSeg(DOSBase, (STRPTR)tmp, 0, 0);
         }

    }

    if (!seglist) {
        /* The shell System() runs reports an unknown command and fails with
         * RETURN_ERROR (verified on AmigaOS 3.1). */
        BPTR err_out = GetTagData(SYS_Output, 0, tags);
        struct Process *self = U_getCurrentProcess();
        LONG fmt_args[3];

        DPRINTF(LOG_DEBUG, "_dos: SystemTagList() failed to load '%s'\n", bin_name);
        if (!shell)
            return -1;
        if (!err_out && IS_PROCESS(self))
            err_out = self->pr_COS;
        if (err_out) {
            fmt_args[0] = (LONG)bin_name;
            fmt_args[1] = (LONG)bin_name;
            fmt_args[2] = RETURN_ERROR;
            VFPrintf(err_out, (CONST_STRPTR)"%s: Unknown command\n%s failed returncode %ld\n", fmt_args);
            Flush(err_out);
        }
        lxa_dos_free_path(GetTagData(NP_Path, 0, tags));    /* as the shell would */
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return RETURN_ERROR;
    }

    DPRINTF(LOG_DEBUG, "_dos: SystemTagList() loaded '%s', seglist=0x%08lx\n", bin_name, seglist);

    /* Create Process */
    BOOL asynch = GetTagData(SYS_Asynch, FALSE, tags);
    struct lxa_dos_streams streams;
    if (!lxa_dos_system_streams(DOSBase, tags, &streams)) {
        _dos_UnLoadSeg(DOSBase, seglist);
        return lxa_dos_no_shell(DOSBase, tags);
    }
    BPTR input = streams.input, output = streams.output;
    /* the default stack of the commands that the shell runs, else the caller's;
     * the shell's own does not depend on it (probe dos/systags) */
    struct CommandLineInterface *callerCli = Cli();
    ULONG defaultStack = GetTagData(NP_StackSize, 0, tags);
    if (!defaultStack)
        defaultStack = callerCli ? callerCli->cli_DefaultStack * 4 : 4096;
    ULONG stackSize = shell && !via_shell ? defaultStack : 32768;
    struct Process *me = U_getCurrentProcess();
    APTR childWindowPtr = (APTR)GetTagData(NP_WindowPtr, !asynch && IS_PROCESS(me) ? (ULONG)me->pr_WindowPtr : 0, tags);

    /* Synchronous runs collect the command's return code through the same
     * exit hook RunCommand() uses. */
    LONG result = 0, result2 = 0;
    volatile BOOL done = FALSE;
    struct lxa_dos_runcommand_block *blk = NULL;
    APTR userExitCode = (APTR)GetTagData(NP_ExitCode, 0, tags);
    if (!asynch || userExitCode) {
        blk = (struct lxa_dos_runcommand_block *)AllocVec(sizeof(*blk), MEMF_CLEAR | MEMF_PUBLIC);
        if (!blk) {
            lxa_dos_close_streams(&streams);
            _dos_UnLoadSeg(DOSBase, seglist);
            return lxa_dos_no_shell(DOSBase, tags);
        }
        blk->shell = via_shell;
        blk->callers_path = tag_exists(NP_Path, tags);
        blk->user_exit_code = userExitCode;
        blk->user_exit_data = GetTagData(NP_ExitData, 0, tags);
        if (!asynch) {
            blk->result_ptr = &result;
            blk->result2_ptr = &result2;
            blk->waiter = FindTask(NULL);
            blk->done = &done;
        }
    }

    /* 0: the caller's, not none as for CreateNewProc(); its name is the
     * lock's, whatever the caller calls it (probe dos/tagzero) */
    BPTR currentDir = GetTagData(NP_CurrentDir, 0, tags);
    if (!currentDir && IS_PROCESS(me) && me->pr_CurrentDir)
        currentDir = DupLock(me->pr_CurrentDir);
    struct TagItem procTags[] = {
        { NP_Seglist, (ULONG)seglist },
        { NP_FreeSeglist, asynch },     /* a synchronous one is unloaded below */
        /* also with NP_Name */
        { NP_Name, (ULONG)"Background CLI" },
        { NP_StackSize, stackSize },
        { LXA_NP_DefaultStack, defaultStack },
        { tag_exists(NP_Path, tags) ? NP_Path : TAG_IGNORE, GetTagData(NP_Path, 0, tags) },
        { currentDir ? NP_CurrentDir : TAG_IGNORE, currentDir },
        { NP_Priority, GetTagData(NP_Priority, (ULONG)(LONG)me->pr_Task.tc_Node.ln_Pri, tags) },
        { NP_Cli, TRUE },
        { NP_Input, input },
        { NP_Output, output },
        /* an asynchronous System() closes the handles it was given, too */
        { NP_CloseInput, asynch && (streams.close_input || GetTagData(SYS_Input, 0, tags)) },
        { NP_CloseOutput, asynch && (streams.close_output || GetTagData(SYS_Output, 0, tags)) },
        { NP_Arguments, (ULONG)args },
        /* an asynchronous child shares nothing with the caller's buffer */
        { LXA_NP_ArgsRead, asynch || GetTagData(LXA_NP_ArgsRead, LXA_ARGS_INPUT, tags) ? LXA_ARGS_NOT_INPUT :
                           via_shell ? LXA_ARGS_READ : LXA_ARGS_INPUT },
        { LXA_NP_Background, GetTagData(LXA_NP_Background, asynch, tags) },     /* probe dos/syslines */
        { NP_WindowPtr, (ULONG)childWindowPtr },
        { NP_ConsoleTask, (ULONG)streams.console },
        { NP_CopyVars, GetTagData(NP_CopyVars, TRUE, tags) },
        { blk ? NP_ExitCode : TAG_IGNORE, (ULONG)lxa_dos_runcommand_exit_cleanup },
        { blk ? NP_ExitData : TAG_IGNORE, (ULONG)blk },
        { TAG_DONE, 0 }
    };

    struct Process *proc = _dos_CreateNewProc(DOSBase, procTags);
    if (!proc) {
        LPRINTF(LOG_ERROR, "_dos: SystemTagList() failed to create process\n");
        if (blk)
            FreeVec(blk);
        lxa_dos_close_streams(&streams);
        if (!GetTagData(NP_CurrentDir, 0, tags))
            UnLock(currentDir);
        _dos_UnLoadSeg(DOSBase, seglist);
        return lxa_dos_no_shell(DOSBase, tags);
    }

    DPRINTF(LOG_DEBUG, "_dos: SystemTagList() created process 0x%08lx, taskNum=%ld\n", proc, proc->pr_TaskNum);

    /* Check for asynchronous execution */
    if (asynch) {
        /* SYS_Asynch: Don't wait for the child to complete, return immediately.
         * The child will run independently and clean up after itself when done.
         * This is used for launching GUI applications that don't exit immediately.
         */
        DPRINTF(LOG_INFO, "_dos: SystemTagList() running '%s' asynchronously\n", bin_name);
        return 0;  /* Success - child launched but not waited for */
    }

    lxa_dos_wait_done(&done);

    _dos_UnLoadSeg(DOSBase, seglist);

    /* Like the shell: a return code at or above the fail level (10) is
     * reported (verified on AmigaOS 3.1). */
    if (shell && !via_shell && result >= RETURN_ERROR && output) {
        LONG fmt_args[2];
        fmt_args[0] = (LONG)bin_name;
        fmt_args[1] = result;
        VFPrintf(output, (CONST_STRPTR)"%s failed returncode %ld\n", fmt_args);
        Flush(output);
    }
    lxa_dos_close_streams(&streams);

    SetIoErr(result2);      /* why it failed (probe dos/loadfail) */
    return result;
}

LONG _dos_SystemTagList ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR command __asm("d1"),
                                                        register const struct TagItem * tags __asm("d2"))
{
    return lxa_dos_system(DOSBase, command, tags, TRUE);
}

/*
 * Phase 7: Assignment System
 *
 * These functions manage logical name assignments (like C:, LIBS:, etc.)
 * The actual assign storage is handled by the host VFS layer.
 */

/* Assign type constants for emucall */
#define ASSIGN_TYPE_LOCK 0   /* Points to a specific directory (resolved once) */
#define ASSIGN_TYPE_LATE 1   /* Late-binding: path resolved when accessed */
#define ASSIGN_TYPE_PATH 2   /* Non-binding path (like AssignPath) */
#define ASSIGN_TYPE_ADD  3   /* Append path to multi-assign */

LONG _dos_AssignLock ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register BPTR lock __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: AssignLock() called, name=%s, lock=0x%08lx\n",
             name ? (char *)name : "NULL", lock);

    if (!name)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return DOSFALSE;
    }

    /* AssignLock(name, 0) removes the assign; AmigaOS 3.1 returns DOSTRUE
     * whether or not it existed */
    if (!lock)
    {
        emucall1(EMU_CALL_DOS_ASSIGN_REMOVE, (ULONG)name);
        return DOSTRUE;
    }

    /* Get path from lock using NameFromLock */
    char path[256];
    if (!_dos_NameFromLock(DOSBase, lock, (STRPTR)path, sizeof(path)))
    {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return DOSFALSE;
    }

    DPRINTF (LOG_DEBUG, "_dos: AssignLock() path from lock: %s\n", path);

    /* Call host to create the assign (type 0 = ASSIGN_LOCK) */
    LONG result = emucall3(EMU_CALL_DOS_ASSIGN_ADD, (ULONG)name, (ULONG)path, ASSIGN_TYPE_LOCK);

    if (result)
    {
        /* On success, we consume the lock (AmigaOS behavior) */
        _dos_UnLock(DOSBase, lock);
        return DOSTRUE;
    }

    SetIoErr(ERROR_OBJECT_EXISTS);
    return DOSFALSE;
}

LONG _dos_AssignLate ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register CONST_STRPTR path __asm("d2"))
{
    char resolved_path[256];
    const char *path_to_use;

    DPRINTF (LOG_DEBUG, "_dos: AssignLate() called, name=%s, path=%s\n",
             name ? (char *)name : "NULL", path ? (char *)path : "NULL");
    
    if (!name || !path)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return FALSE;
    }
    
    path_to_use = resolve_amiga_path((const char *)path, resolved_path);

    LONG result = emucall3(EMU_CALL_DOS_ASSIGN_ADD, (ULONG)name, (ULONG)path_to_use, ASSIGN_TYPE_LATE);
    
    if (result)
    {
        return TRUE;
    }
    
    SetIoErr(ERROR_OBJECT_EXISTS);
    return FALSE;
}

LONG _dos_AssignPath ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register CONST_STRPTR path __asm("d2"))
{
    char resolved_path[256];
    const char *path_to_use;

    DPRINTF (LOG_DEBUG, "_dos: AssignPath() called, name=%s, path=%s\n",
             name ? (char *)name : "NULL", path ? (char *)path : "NULL");
    
    if (!name || !path)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return FALSE;
    }
    
    path_to_use = resolve_amiga_path((const char *)path, resolved_path);

    LONG result = emucall3(EMU_CALL_DOS_ASSIGN_ADD, (ULONG)name, (ULONG)path_to_use, ASSIGN_TYPE_PATH);
    
    if (result)
    {
        return TRUE;
    }
    
    SetIoErr(ERROR_OBJECT_EXISTS);
    return FALSE;
}

LONG _dos_AssignAdd ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register BPTR lock __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: AssignAdd() called, name=%s, lock=0x%08lx\n",
             name ? (char *)name : "NULL", lock);
    
    if (!name || !lock)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return FALSE;
    }
    
    /* Get path from lock using NameFromLock */
    char path[256];
    if (!_dos_NameFromLock(DOSBase, lock, (STRPTR)path, sizeof(path)))
    {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return FALSE;
    }
    
    DPRINTF (LOG_DEBUG, "_dos: AssignAdd() path from lock: %s\n", path);
    
    LONG result = emucall3(EMU_CALL_DOS_ASSIGN_ADD, (ULONG)name, (ULONG)path, ASSIGN_TYPE_ADD);
    
    if (result)
    {
        /* On success, we consume the lock (AmigaOS behavior) */
        _dos_UnLock(DOSBase, lock);
        return DOSTRUE;
    }
    
    SetIoErr(ERROR_OBJECT_EXISTS);
    return FALSE;
}

LONG _dos_RemAssignList ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register BPTR lock __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: RemAssignList() called, name=%s, lock=0x%08lx\n",
             name ? (char *)name : "NULL", lock);

    if (!name)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return DOSFALSE;
    }

    LONG result;
    char path[256];

    /*
     * AmigaOS 3.1 (verified): only the directory matching 'lock' is removed
     * (the assign goes away with its last directory); the caller keeps the
     * lock.  A NULL lock matches nothing.  Failures leave IoErr() alone.
     * Use AssignLock(name, 0) to remove a whole assign.
     */
    if (!lock)
        return DOSFALSE;

    if (!_dos_NameFromLock(DOSBase, lock, (STRPTR)path, sizeof(path)))
        return DOSFALSE;

    result = emucall2(EMU_CALL_DOS_ASSIGN_REMOVE_PATH, (ULONG)name, (ULONG)path);

    return result ? DOSTRUE : DOSFALSE;
}

VOID _dos_FreeDeviceProc ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct DevProc * dp __asm("d1"))
{
    if (!dp)
        return;

    if ((dp->dvp_Flags & DVPF_UNLOCK) && dp->dvp_Lock)
        UnLock(dp->dvp_Lock);

    FreeMem(dp, sizeof(struct DevProc));
}

/*
 * The DosList (Phase 237c, probe dos/devlist): lxa's drives (DLT_DEVICE),
 * their volumes (DLT_VOLUME) and the assigns (DLT_DIRECTORY) live in
 * rn_Info->di_DevInfo like on AmigaOS, so programs that walk it (1.x
 * programs under Forbid(), LockDosList()/NextDosEntry() ones such as Fish
 * ReOrg) see them.  The host-side state is the truth: the list is brought
 * up to date at boot and by every LockDosList().  Volume entries are the
 * nodes the locks' fl_Volume points to.  Entries others add with
 * AddDosEntry() stay.  A device entry and that of its volume carry the port of
 * their handler (packets: lxa_dos_try_handle_special_port()).
 */
#define LXA_MAX_DOSLIST 96

/* The handlers: a process for each volume, as on 3.1 (probe dos/handlers;
 * Directory Opus 5 finds the device of a volume by its port).  A handler's port
 * is its process's pr_MsgPort: programs reach the process from DeviceProc()'s
 * result (Directory Opus 4).  The processes are not scheduled, packets are
 * answered by lxa_dos_try_handle_special_port().  Handler i belongs to volume
 * node i, whose dol_Task it is; the host copies that into the locks and file
 * handles of the volume. */
static void lxa_dos_init_fs_handlers(void)
{
    LONG i;

    g_lxa_fs_handlers = AllocMem(LXA_MAX_VOLNODES * sizeof(struct lxa_fs_handler), MEMF_CLEAR | MEMF_PUBLIC);
    if (!g_lxa_fs_handlers)
        return;
    for (i = 0; i < LXA_MAX_VOLNODES; i++)
    {
        struct lxa_fs_handler *h = &g_lxa_fs_handlers[i];
        struct MsgPort *port = &h->process.pr_MsgPort;

        strcpy(h->name, "File System");
        h->process.pr_Task.tc_Node.ln_Type = NT_PROCESS;
        h->process.pr_Task.tc_Node.ln_Name = h->name;
        h->process.pr_Task.tc_State = TS_WAIT;
        port->mp_SigTask = &h->process.pr_Task;
        port->mp_Node.ln_Type = NT_MSGPORT;
        port->mp_Flags = PA_IGNORE;
        NEWLIST(&port->mp_MsgList);
        port->mp_MsgList.lh_Type = NT_MESSAGE;
        if (g_lxa_volnodes)
            ((struct DosList *)(g_lxa_volnodes + i * LXA_VOLNODE_SIZE))->dol_Task = port;
    }
}

/* the handler with this port, or NULL */
static struct lxa_fs_handler *lxa_dos_fs_handler(struct MsgPort *port)
{
    LONG i;

    if (!g_lxa_fs_handlers || (UBYTE *)port < (UBYTE *)g_lxa_fs_handlers ||
        (UBYTE *)port >= (UBYTE *)(g_lxa_fs_handlers + LXA_MAX_VOLNODES))
        return NULL;
    i = ((UBYTE *)port - (UBYTE *)g_lxa_fs_handlers) / sizeof(struct lxa_fs_handler);
    return port == &g_lxa_fs_handlers[i].process.pr_MsgPort ? &g_lxa_fs_handlers[i] : NULL;
}

/* the first one, for what is on no volume */
struct MsgPort *lxa_dos_fs_port(void)
{
    if (!g_lxa_fs_handlers)
        lxa_dos_init_fs_handlers();
    return g_lxa_fs_handlers ? &g_lxa_fs_handlers[0].process.pr_MsgPort : NULL;
}

/* FileLock and volume node tables in emulated memory (see the host's
 * lxa_dos_host.c: locks are BPTRs to these FileLocks, Phase 237c) */
#define LXA_MAX_LOCKS     256

void lxa_dos_init_lock_tables(void)
{
    APTR locks = AllocMem(LXA_MAX_LOCKS * 20, MEMF_PUBLIC | MEMF_CLEAR);
    g_lxa_volnodes = AllocMem(LXA_MAX_VOLNODES * LXA_VOLNODE_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    if (locks && g_lxa_volnodes)
        emucall3(EMU_CALL_DOS_LOCK_TABLES, (ULONG)locks, (ULONG)g_lxa_volnodes, (ULONG)lxa_dos_fs_port());
}

static BOOL lxa_dos_is_volnode(struct DosList *dl)
{
    return g_lxa_volnodes && (UBYTE *)dl >= g_lxa_volnodes &&
           (UBYTE *)dl < g_lxa_volnodes + LXA_MAX_VOLNODES * LXA_VOLNODE_SIZE;
}

static void lxa_dos_free_entry(struct DosList *dl)
{
    if (lxa_dos_is_volnode(dl))
        return;             /* the host's volume node, shared with the locks */
    if (dl->dol_Type == DLT_DIRECTORY)
    {
        struct AssignList *al = dl->dol_misc.dol_assign.dol_List, *next;

        UnLock(dl->dol_Lock);
        for (; al; al = next)
        {
            next = al->al_Next;
            UnLock(al->al_Lock);
            FreeVec(al);
        }
    }
    else if (dl->dol_Type == DLT_LATE || dl->dol_Type == DLT_NONBINDING)
        FreeVec(dl->dol_misc.dol_assign.dol_AssignName);
    if (dl->dol_Name)
        FreeVec(BADDR(dl->dol_Name));
    FreeVec(dl);
}

/* takes an entry out of the list; FALSE if it was not in it */
static BOOL lxa_dos_unlink_entry(struct DosInfo *info, struct DosList *dl)
{
    BPTR *link = &info->di_DevInfo;

    while (*link)
    {
        struct DosList *d = (struct DosList *)BADDR(*link);

        if (d == dl)
        {
            *link = d->dol_Next;
            return TRUE;
        }
        link = &d->dol_Next;
    }
    return FALSE;
}

/* an entry that a program removed is the program's */
static void lxa_dos_disown_entry(struct DosList *dl)
{
    int i;

    for (i = 0; i < g_lxa_ndosents; i++)
        if (g_lxa_dosents[i].dl == dl)
        {
            g_lxa_dosents[i] = g_lxa_dosents[--g_lxa_ndosents];
            return;
        }
}

/*
 * DF0: and DF1: - the device nodes of the two floppy drives, with the
 * startup message that names trackdisk.device and the unit, at the end
 * of the list (probe exec/tdunits; Fred Fish NoClick toggles the drives'
 * click through them).  lxa has no disks in them: the nodes have no
 * handler.
 */
/* "DF0:..." -> 0, "DF1:..." -> 1, else -1 */
int lxa_dos_df_unit(CONST_STRPTR name)
{
    if (name && (name[0] | 0x20) == 'd' && (name[1] | 0x20) == 'f' &&
        (name[2] == '0' || name[2] == '1') && name[3] == ':')
        return name[2] - '0';
    return -1;
}

struct MsgPort *lxa_dos_df_port(int unit)
{
    static const char *names[2] = { "DF0", "DF1" };

    if (unit < 0 || unit > 1)
        return NULL;
    if (!g_lxa_df_port[unit])
    {
        struct Process *p = (struct Process *)AllocMem(sizeof(struct Process), MEMF_CLEAR | MEMF_PUBLIC);
        if (!p)
            return NULL;
        p->pr_Task.tc_Node.ln_Type = NT_PROCESS;
        p->pr_Task.tc_Node.ln_Name = (char *)names[unit];
        p->pr_Task.tc_Node.ln_Pri = 10;
        p->pr_Task.tc_State = TS_WAIT;
        g_lxa_df_port[unit] = &p->pr_MsgPort;
        g_lxa_df_port[unit]->mp_SigTask = &p->pr_Task;
        g_lxa_df_port[unit]->mp_Node.ln_Type = NT_MSGPORT;
        g_lxa_df_port[unit]->mp_Flags = PA_IGNORE;
        NEWLIST(&g_lxa_df_port[unit]->mp_MsgList);
    }
    return g_lxa_df_port[unit];
}

static void lxa_dos_add_floppies(struct DosLibrary *DOSBase, struct DosInfo *info)
{
    static BOOL done;
    static const ULONG env[] = {
        16, 128, 0, 2, 1, 11, 2, 0, 0, 0, 79, 5, MEMF_CHIP, 0x00200000, 0x7ffffffe, 0, ID_DOS_DISK
    };
    int i;

    if (done)
        return;
    done = TRUE;
    for (i = 0; i < 2; i++)
    {
        struct DosList *dl;
        struct FileSysStartupMsg *fssm;
        UBYTE *dev;
        ULONG *de;
        BPTR *link;

        dl = _dos_MakeDosEntry(DOSBase, (CONST_STRPTR)(i ? "DF1" : "DF0"), DLT_DEVICE);
        fssm = AllocVec(sizeof(*fssm) + 20 + sizeof(env) + 4, MEMF_PUBLIC | MEMF_CLEAR);
        if (!dl || !fssm)
            return;
        dev = (UBYTE *)(fssm + 1);
        dev[0] = 17;        /* the name and its NUL, as on 3.1 */
        CopyMem((APTR)"trackdisk.device", dev + 1, 17);
        de = (ULONG *)(((ULONG)dev + 20 + 3) & ~3UL);
        CopyMem((APTR)env, de, sizeof(env));
        fssm->fssm_Unit = i;
        fssm->fssm_Device = MKBADDR(dev);
        fssm->fssm_Environ = MKBADDR(de);
        dl->dol_misc.dol_handler.dol_Startup = MKBADDR(fssm);
        dl->dol_Task = lxa_dos_df_port(i);
        dl->dol_misc.dol_handler.dol_StackSize = 600;
        dl->dol_misc.dol_handler.dol_Priority = 10;
        Forbid();
        link = &info->di_DevInfo;
        while (*link)
            link = &((struct DosList *)BADDR(*link))->dol_Next;
        *link = MKBADDR(dl);
        dl->dol_Next = 0;
        Permit();
    }
}

struct DosList * _dos_FindDosEntry ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register const struct DosList * dlist __asm("d1"),
                                                        register CONST_STRPTR name __asm("d2"),
                                                        register ULONG flags __asm("d3"));

/* The drawers of an assign, "M<path>" strings from p on. */
static BOOL lxa_dos_fill_assign(struct DosList *dl, UBYTE *p)
{
    struct AssignList **link = &dl->dol_misc.dol_assign.dol_List;

    if (dl->dol_Type != DLT_DIRECTORY)
    {
        STRPTR name = AllocVec(strlen((char *)p) + 1, MEMF_PUBLIC);

        if (name)
            strcpy((char *)name, (char *)p + 1);
        dl->dol_misc.dol_assign.dol_AssignName = name;
        return name != NULL;
    }
    dl->dol_Lock = Lock((STRPTR)p + 1, SHARED_LOCK);
    if (!dl->dol_Lock)
        return FALSE;
    dl->dol_Task = ((struct FileLock *)BADDR(dl->dol_Lock))->fl_Task;
    for (p += strlen((char *)p) + 1; *p == 'M'; p += strlen((char *)p) + 1)
    {
        struct AssignList *al = AllocVec(sizeof(*al), MEMF_PUBLIC | MEMF_CLEAR);

        if (!al)
            return FALSE;
        *link = al;
        link = &al->al_Next;
        al->al_Lock = Lock((STRPTR)p + 1, SHARED_LOCK);
        if (!al->al_Lock)
            return FALSE;
    }
    return TRUE;
}

/*
 * Brings the list up to date.  Entries that stand for the same as before stay
 * where they are in memory: a program may hold one from GetDeviceProc() while
 * another makes an assign (probe dos/devproc).  The caller has di_DevLock, and
 * had it not before: who walks through the list may lock it once more.
 */
#define LXA_DOSLIST_TEXT 16384

static void lxa_dos_sync_doslist(struct DosLibrary *DOSBase)
{
    struct RootNode *root = initRootNode();
    struct DosInfo *info;
    static ULONG state;         /* of the host's list the entries were made from */
    ULONG now;
    UBYTE *buf, *p;
    struct lxa_dosent *old, *new;
    struct DosList *devs[LXA_MAX_DOSLIST / 2];
    int i, nnew = 0, nold, ndevs = 0;
    BOOL complete = TRUE;

    if (!root || !(info = (struct DosInfo *)BADDR(root->rn_Info)))
        return;
    buf = AllocVec(LXA_DOSLIST_TEXT, MEMF_CLEAR | MEMF_PUBLIC);
    if (!buf)
        return;
    now = emucall2(EMU_CALL_DOS_DEVICE_LIST, (ULONG)buf, LXA_DOSLIST_TEXT);
    if (now == state ||         /* nothing new: the entries stay (probe dos/devlist) */
        !(new = AllocMem(LXA_MAX_DOSLIST * sizeof(*new), MEMF_CLEAR | MEMF_PUBLIC)))
    {
        FreeVec(buf);
        return;
    }
    old = g_lxa_dosents;
    nold = g_lxa_ndosents;

    for (p = buf; *p && nnew < LXA_MAX_DOSLIST; )
    {
        UBYTE kind = p[0], *name = p + 1, *paths, *q;
        LONG type = kind == 'D' ? DLT_DEVICE : kind == 'V' ? DLT_VOLUME : kind == 'L' ? DLT_LATE :
                    kind == 'P' ? DLT_NONBINDING : DLT_DIRECTORY;
        struct DosList *dl = NULL, *other;
        ULONG sign = kind;

        paths = p + strlen((char *)p) + 1;
        for (p = paths; *p == 'M'; p += strlen((char *)p) + 1)
            ;
        for (q = name; q < p; q++)
            sign = (sign ^ *q) * 16777619UL;

        if (type == DLT_VOLUME)     /* the node its locks' fl_Volume points to */
            dl = (struct DosList *)emucall1(EMU_CALL_DOS_VOLNODE, (ULONG)name);
        for (i = 0; !dl && i < nold; i++)
            if (old[i].dl && old[i].sign == sign && old[i].dl->dol_Type == type)
            {
                dl = old[i].dl;
                old[i].dl = NULL;
            }
        if (!dl)
        {
            /* one that a program has put into the list itself comes first */
            other = _dos_FindDosEntry(DOSBase, (struct DosList *)&info->di_DevInfo, name,
                                      type == DLT_DEVICE ? LDF_DEVICES : type == DLT_VOLUME ? LDF_VOLUMES : LDF_ASSIGNS);
            for (i = 0; other && i < nold; i++)
                if (old[i].dl == other)
                    other = NULL;
            if (!other && (dl = _dos_MakeDosEntry(DOSBase, name, type)))
            {
                dl->dol_Task = lxa_dos_fs_port();
                if (type == DLT_VOLUME)
                    dl->dol_misc.dol_volume.dol_DiskType = ID_DOS_DISK;
                else if (type != DLT_DEVICE && !lxa_dos_fill_assign(dl, paths))
                {
                    complete = FALSE;       /* no memory, no lock, no such drawer: try again */
                    sign = 0;
                }
            }
            else if (!other)
                complete = FALSE;
        }
        if (type == DLT_DEVICE && ndevs < LXA_MAX_DOSLIST / 2)
            devs[ndevs++] = dl;
        if (type == DLT_VOLUME)
        {
            /* the devices come first, their volumes in the reverse order */
            struct DosList *dev = ndevs > 0 ? devs[--ndevs] : NULL;
            struct lxa_fs_handler *h = dl ? lxa_dos_fs_handler(dl->dol_Task) : NULL;

            if (h && dev && lxa_dos_is_volnode(dl))
            {
                dev->dol_Task = dl->dol_Task;
                lxa_dos_copy_bstr(dev->dol_Name, (STRPTR)h->name, sizeof(h->name));
            }
            if (dl && !dl->dol_misc.dol_volume.dol_VolumeDate.ds_Days)      /* a new one */
                DateStamp(&dl->dol_misc.dol_volume.dol_VolumeDate);
        }
        if (dl)
        {
            new[nnew].dl = dl;
            new[nnew++].sign = sign;
        }
    }

    /* the new entries, in the host's order, in front of the others; entries that
     * are no longer needed are still in old[], those that stay are taken out too */
    Forbid();
    for (i = 0; i < nold; i++)
        if (old[i].dl && !lxa_dos_unlink_entry(info, old[i].dl))
            old[i].dl = NULL;       /* taken out by a program without RemDosEntry() */
    for (i = 0; i < nnew; i++)
        lxa_dos_unlink_entry(info, new[i].dl);
    for (i = nnew - 1; i >= 0; i--)
    {
        new[i].dl->dol_Next = info->di_DevInfo;
        info->di_DevInfo = MKBADDR(new[i].dl);
    }
    g_lxa_dosents = new;
    g_lxa_ndosents = nnew;
    Permit();
    for (i = 0; i < nold; i++)
        if (old[i].dl)
            lxa_dos_free_entry(old[i].dl);
    if (old)
        FreeMem(old, LXA_MAX_DOSLIST * sizeof(*old));
    FreeVec(buf);
    state = complete ? now : 0;
    lxa_dos_add_floppies(DOSBase, info);
}

/* the fake head LockDosList() returns: its dol_Next is di_DevInfo */
static struct DosList *lxa_dos_list_head(void)
{
    struct RootNode *root = initRootNode();
    struct DosInfo *info = root ? (struct DosInfo *)BADDR(root->rn_Info) : NULL;
    return info ? (struct DosList *)&info->di_DevInfo : NULL;
}

static BOOL lxa_dos_entry_matches(const struct DosList *dl, ULONG flags)
{
    switch (dl->dol_Type)
    {
        case DLT_DEVICE:
            return (flags & LDF_DEVICES) != 0;
        case DLT_VOLUME:
            return (flags & LDF_VOLUMES) != 0;
        case DLT_DIRECTORY:
        case DLT_LATE:
        case DLT_NONBINDING:
            return (flags & LDF_ASSIGNS) != 0;
        default:
            return FALSE;
    }
}

struct DosList * _dos_LockDosList ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register ULONG flags __asm("d1"))
{
    struct RootNode *root = initRootNode();
    struct DosInfo *info = root ? (struct DosInfo *)BADDR(root->rn_Info) : NULL;

    DPRINTF(LOG_DEBUG, "_dos: LockDosList(flags=0x%lx)\n", flags);
    if (!info)
        return NULL;
    ObtainSemaphore(&info->di_DevLock);     /* first: others may be walking the list */
    if (info->di_DevLock.ss_NestCount == 1)
        lxa_dos_sync_doslist(__dos_a6);
    return lxa_dos_list_head();
}

VOID _dos_UnLockDosList ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register ULONG flags __asm("d1"))
{
    struct RootNode *root = initRootNode();
    struct DosInfo *info = root ? (struct DosInfo *)BADDR(root->rn_Info) : NULL;

    DPRINTF(LOG_DEBUG, "_dos: UnLockDosList(flags=0x%lx)\n", flags);
    if (info)
        ReleaseSemaphore(&info->di_DevLock);
}

struct DosList * _dos_AttemptLockDosList ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register ULONG flags __asm("d1"))
{
    struct RootNode *root = initRootNode();
    struct DosInfo *info = root ? (struct DosInfo *)BADDR(root->rn_Info) : NULL;

    if (!info)
        return NULL;
    if (!AttemptSemaphore(&info->di_DevLock))
        return NULL;
    if (info->di_DevLock.ss_NestCount == 1)
        lxa_dos_sync_doslist(__dos_a6);
    return lxa_dos_list_head();
}

LONG _dos_RemDosEntry ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct DosList * dlist __asm("d1"))
{
    struct RootNode *root;
    struct DosInfo *dos_info;
    BOOL found;

    (void)DOSBase;

    if (!dlist)
        return FALSE;

    root = initRootNode();
    if (!root)
        return FALSE;

    dos_info = (struct DosInfo *)BADDR(root->rn_Info);
    if (!dos_info)
        return FALSE;

    ObtainSemaphore(&dos_info->di_DevLock);

    Forbid();
    found = lxa_dos_unlink_entry(dos_info, dlist);
    if (found)
        lxa_dos_disown_entry(dlist);
    Permit();

    ReleaseSemaphore(&dos_info->di_DevLock);
    return found ? DOSTRUE : DOSFALSE;      /* -1, as AmigaOS 3.1 (reference-verified) */
}

LONG _dos_AddDosEntry ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct DosList * dlist __asm("d1"))
{
    struct RootNode *root;
    struct DosInfo *dos_info;
    struct DosList *current;

    (void)DOSBase;

    if (!dlist)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return DOSFALSE;
    }

    root = initRootNode();
    if (!root)
        return DOSFALSE;

    dos_info = (struct DosInfo *)BADDR(root->rn_Info);
    if (!dos_info)
        return DOSFALSE;

    ObtainSemaphore(&dos_info->di_DevLock);

    /* AmigaOS 3.1 rejects a name already used by a device/assign (for
     * devices and assigns) or by another volume (for volumes)
     * (reference-verified, Phase 220) */
    {
        BOOL is_volume = dlist->dol_Type == DLT_VOLUME;

        current = (struct DosList *)BADDR(dos_info->di_DevInfo);
        while (current)
        {
            if ((current->dol_Type == DLT_VOLUME) == is_volume &&
                lxa_dos_bstr_case_equal(current->dol_Name, dlist->dol_Name))
            {
                ReleaseSemaphore(&dos_info->di_DevLock);
                SetIoErr(ERROR_OBJECT_EXISTS);
                return DOSFALSE;
            }

            current = (struct DosList *)BADDR(current->dol_Next);
        }
    }

    dlist->dol_Next = dos_info->di_DevInfo;
    dos_info->di_DevInfo = MKBADDR(dlist);

    ReleaseSemaphore(&dos_info->di_DevLock);
    SetIoErr(0);
    return DOSTRUE;
}

struct DosList * _dos_FindDosEntry ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register const struct DosList * dlist __asm("d1"),
                                                        register CONST_STRPTR name __asm("d2"),
                                                        register ULONG flags __asm("d3"))
{
    const struct DosList *dl;
    ULONG len = 0;

    if (!dlist || !name)
        return NULL;
    while (name[len] && name[len] != ':')
        len++;
    for (dl = (const struct DosList *)BADDR(dlist->dol_Next); dl; dl = (const struct DosList *)BADDR(dl->dol_Next))
    {
        const UBYTE *b = (const UBYTE *)BADDR(dl->dol_Name);
        ULONG i;

        if (!b || !lxa_dos_entry_matches(dl, flags) || b[0] != len)
            continue;
        for (i = 0; i < len; i++)
        {
            UBYTE a = name[i], c = b[i + 1];
            if (a >= 'a' && a <= 'z') a -= 32;
            if (c >= 'a' && c <= 'z') c -= 32;
            if (a != c)
                break;
        }
        if (i == len)
            return (struct DosList *)dl;
    }
    return NULL;
}

/* the drawer that follows the one with this lock in an assign, NULL: the first */
static struct AssignList *lxa_dos_next_drawer(struct DosList *dl, BPTR lock)
{
    struct AssignList *al = dl->dol_misc.dol_assign.dol_List;

    if (lock == dl->dol_Lock)
        return al;
    while (al && al->al_Lock != lock)
        al = al->al_Next;
    return al ? al->al_Next : NULL;
}

/*
 * 3.1 (probe dos/devproc): a device or a volume has its entry in the DosList
 * and no lock.  An assign has the assign's own lock, not a copy; DVPF_ASSIGN
 * says that another drawer follows, for which the program calls again with the
 * structure.  Only the lock of a path assign (DLT_NONBINDING) is new and
 * released by FreeDeviceProc() (DVPF_UNLOCK).  A late assign becomes a common
 * one.  Names without a device belong to the current directory.  At the end the
 * structure is freed and IoErr() stays.
 */
struct DevProc * _dos_GetDeviceProc ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register struct DevProc * dp __asm("d2"))
{
    struct Process *me = (struct Process *)FindTask(NULL);
    BOOL process = lxa_dos_is_process(me);
    struct DosList *list, *dl = NULL;
    LONG error = ERROR_DEVICE_NOT_MOUNTED;      /* also when it is found */
    BPTR lock = 0, dir;
    ULONG len = 0, flags = 0;

    if (!name)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return NULL;
    }

    if (dp)
    {
        struct AssignList *al;

        if (!(dp->dvp_Flags & DVPF_ASSIGN))
        {
            _dos_FreeDeviceProc(__dos_a6, dp);
            return NULL;
        }
        _dos_LockDosList(__dos_a6, LDF_READ | LDF_ASSIGNS);
        al = lxa_dos_next_drawer(dp->dvp_DevNode, dp->dvp_Lock);
        if (al)
        {
            dp->dvp_Lock = al->al_Lock;
            dp->dvp_Port = ((struct FileLock *)BADDR(al->al_Lock))->fl_Task;
            dp->dvp_Flags = al->al_Next ? DVPF_ASSIGN : 0;
        }
        _dos_UnLockDosList(__dos_a6, LDF_READ | LDF_ASSIGNS);
        if (!al)
        {
            _dos_FreeDeviceProc(__dos_a6, dp);
            dp = NULL;
        }
        SetIoErr(ERROR_NO_MORE_ENTRIES);
        return dp;
    }

    dp = (struct DevProc *)AllocMem(sizeof(struct DevProc), MEMF_PUBLIC | MEMF_CLEAR);
    if (!dp)
    {
        SetIoErr(ERROR_NO_FREE_STORE);
        return NULL;
    }

    while (name[len] && name[len] != ':')
        len++;
    if (!_strnicmp_prefix((const char *)name, "PROGDIR:", 8))
    {
        lock = process ? me->pr_HomeDir : 0;
        if (lock)
        {
            dp->dvp_Port = ((struct FileLock *)BADDR(lock))->fl_Task;
            dp->dvp_Lock = lock;
            SetIoErr(error);
            return dp;
        }
    }
    list = _dos_LockDosList(__dos_a6, LDF_READ | LDF_ALL);
    if (len == 0 || !name[len])
    {
        dir = process ? me->pr_CurrentDir : 0;
        if (dir)
        {
            struct FileLock *fl = (struct FileLock *)BADDR(dir);

            dl = (struct DosList *)BADDR(fl->fl_Volume);
            dp->dvp_Port = fl->fl_Task;
            lock = name[len] ? 0 : dir;
        }
        else if ((dl = _dos_FindDosEntry(__dos_a6, list, (CONST_STRPTR)"SYS", LDF_ALL)))
            dp->dvp_Port = dl->dol_Task;
    }
    else
    {
        char path[256];
        BOOL late, named;

        dl = _dos_FindDosEntry(__dos_a6, list, name, LDF_ASSIGNS);
        if (!dl)
            dl = _dos_FindDosEntry(__dos_a6, list, name, LDF_DEVICES);
        if (!dl)
            dl = _dos_FindDosEntry(__dos_a6, list, name, LDF_VOLUMES);
        /* until it is unlocked another program may make it a common assign and
         * free the text (below), with no more than Forbid() */
        Forbid();
        late = dl && dl->dol_Type == DLT_LATE;
        named = late || (dl && dl->dol_Type == DLT_NONBINDING);
        path[0] = 0;
        if (named && dl->dol_misc.dol_assign.dol_AssignName && strlen((char *)dl->dol_misc.dol_assign.dol_AssignName) < sizeof(path))
            strcpy(path, (char *)dl->dol_misc.dol_assign.dol_AssignName);
        Permit();
        if (named)
        {
            char assign[64];

            lxa_dos_copy_bstr(dl->dol_Name, (STRPTR)assign, sizeof(assign));
            _dos_UnLockDosList(__dos_a6, LDF_READ | LDF_ALL);
            lock = Lock((STRPTR)path, SHARED_LOCK);
            if (lock && late && _dos_AssignLock(__dos_a6, (STRPTR)assign, lock))
                lock = 0;           /* the assign's now */
            else if (lock)
                flags = DVPF_UNLOCK;
            else
                assign[0] = 0;
            list = _dos_LockDosList(__dos_a6, LDF_READ | LDF_ALL);
            dl = assign[0] ? _dos_FindDosEntry(__dos_a6, list, (STRPTR)assign, LDF_ASSIGNS) : NULL;
            if (dl)
                error = 0;
            if (dl && dl->dol_Type == DLT_LATE && late && !lock)
            {
                /* the program has the list locked itself, so it is brought up
                 * to date later: the entry becomes the common assign here
                 * (probe dos/devproclock) */
                BPTR own = Lock((STRPTR)path, SHARED_LOCK);
                APTR text = NULL;

                Forbid();
                if (own && dl->dol_Type == DLT_LATE)
                {
                    text = dl->dol_misc.dol_assign.dol_AssignName;
                    dl->dol_misc.dol_assign.dol_AssignName = NULL;
                    dl->dol_Lock = own;
                    dl->dol_Type = DLT_DIRECTORY;
                    own = 0;
                }
                Permit();
                if (text)
                    FreeVec(text);
                if (own)
                    UnLock(own);    /* another task was first */
                if (dl->dol_Type == DLT_LATE)
                    dl = NULL;
            }
        }
        if (dl)
        {
            dp->dvp_Port = dl->dol_Task;
            if (dl->dol_Type == DLT_DIRECTORY && !lock)
            {
                lock = dl->dol_Lock;
                if (dl->dol_misc.dol_assign.dol_List)
                    flags = DVPF_ASSIGN;
            }
            if (lock)
                dp->dvp_Port = ((struct FileLock *)BADDR(lock))->fl_Task;
        }
    }
    _dos_UnLockDosList(__dos_a6, LDF_READ | LDF_ALL);
    dp->dvp_Lock = lock;
    dp->dvp_Flags = flags;
    dp->dvp_DevNode = dl;
    if (!dl)
    {
        _dos_FreeDeviceProc(__dos_a6, dp);
        dp = NULL;
    }
    SetIoErr(error);
    return dp;
}

struct DosList * _dos_NextDosEntry ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register const struct DosList * dlist __asm("d1"),
                                                        register ULONG flags __asm("d2"))
{
    const struct DosList *dl;

    if (!dlist)
        return NULL;
    for (dl = (const struct DosList *)BADDR(dlist->dol_Next); dl; dl = (const struct DosList *)BADDR(dl->dol_Next))
        if (lxa_dos_entry_matches(dl, flags))
            return (struct DosList *)dl;
    return NULL;
}

struct DosList * _dos_MakeDosEntry ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register LONG type __asm("d2"))
{
    struct DosList *dlist;

    (void)DOSBase;

    type = (LONG)(WORD)type; /* sign-extend: GCC m68k move.w workaround */

    dlist = (struct DosList *)AllocVec(sizeof(*dlist), MEMF_PUBLIC | MEMF_CLEAR);
    if (!dlist)
    {
        SetIoErr(ERROR_NO_FREE_STORE);
        return NULL;
    }

    {
        /* AmigaOS 3.1 copies the whole name; the BCPL length byte simply
         * wraps for names longer than 255 characters (verified on 3.1). */
        ULONG len = 0;
        UBYTE *buf;

        while (name[len])
            len++;

        buf = (UBYTE *)AllocVec(len + 2, MEMF_PUBLIC | MEMF_CLEAR);
        if (!buf)
        {
            FreeVec(dlist);
            SetIoErr(ERROR_NO_FREE_STORE);
            return NULL;
        }
        buf[0] = (UBYTE)len;
        CopyMem((APTR)name, buf + 1, len);
        dlist->dol_Name = MKBADDR(buf);
    }

    dlist->dol_Type = type;
    SetIoErr(0);
    return dlist;
}

VOID _dos_FreeDosEntry ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct DosList * dlist __asm("d1"))
{
    (void)DOSBase;

    if (!dlist || lxa_dos_is_volnode(dlist))
        return;

    if (dlist->dol_Name)
        FreeVec((APTR)BADDR(dlist->dol_Name));

    FreeVec(dlist);
}

LONG _dos_IsFileSystem ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"))
{
    /*
     * IsFileSystem - Check if a device name refers to a filesystem
     *
     * Returns TRUE for devices that support file operations (like SYS:, DF0:).
     * Returns FALSE for devices like CON:, RAW:, SER:, PAR:, etc.
     *
     * In lxa, all mounted drives are filesystems. Console and other
     * special devices are not filesystem devices.
     */
    DPRINTF(LOG_DEBUG, "_dos: IsFileSystem(name=%s)\n", name ? (char*)name : "NULL");
    
    if (!name)
    {
        return FALSE;
    }
    
    /* Check for known non-filesystem devices */
    const char *n = (const char *)name;
    
    /* Skip any leading path components to get device name */
    const char *colon = NULL;
    for (const char *p = n; *p; p++)
    {
        if (*p == ':')
        {
            colon = p;
            break;
        }
    }
    
    /* Get device name length */
    int len = colon ? (int)(colon - n) : 0;
    for (const char *p = n; *p && *p != ':'; p++) {
        if (!colon) len++;
    }
    if (colon) len = (int)(colon - n);
    
    /* Check for console devices */
    if (len == 3)
    {
        /* CON: RAW: SER: PAR: PRT: AUX: NIL: */
        char d0 = n[0], d1 = n[1], d2 = n[2];
        if (d0 >= 'a' && d0 <= 'z') d0 -= 32;
        if (d1 >= 'a' && d1 <= 'z') d1 -= 32;
        if (d2 >= 'a' && d2 <= 'z') d2 -= 32;
        
        if ((d0 == 'C' && d1 == 'O' && d2 == 'N') ||  /* CON: */
            (d0 == 'R' && d1 == 'A' && d2 == 'W') ||  /* RAW: */
            (d0 == 'S' && d1 == 'E' && d2 == 'R') ||  /* SER: */
            (d0 == 'P' && d1 == 'A' && d2 == 'R') ||  /* PAR: */
            (d0 == 'P' && d1 == 'R' && d2 == 'T') ||  /* PRT: */
            (d0 == 'A' && d1 == 'U' && d2 == 'X') ||  /* AUX: */
            (d0 == 'N' && d1 == 'I' && d2 == 'L'))    /* NIL: */
        {
            return FALSE;
        }
    }
    
    /* Check for PIPE: */
    if (len == 4)
    {
        char d0 = n[0], d1 = n[1], d2 = n[2], d3 = n[3];
        if (d0 >= 'a' && d0 <= 'z') d0 -= 32;
        if (d1 >= 'a' && d1 <= 'z') d1 -= 32;
        if (d2 >= 'a' && d2 <= 'z') d2 -= 32;
        if (d3 >= 'a' && d3 <= 'z') d3 -= 32;
        
        if (d0 == 'P' && d1 == 'I' && d2 == 'P' && d3 == 'E')
        {
            return FALSE;
        }
    }
    
    /* Everything else (SYS:, DF0:, DH0:, assigns, etc.) is a filesystem */
    return TRUE;
}

LONG _dos_Format ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR filesystem __asm("d1"),
                                                        register CONST_STRPTR volumename __asm("d2"),
                                                        register ULONG dostype __asm("d3"))
{
    struct DevProc *dvp;
    BSTR volume_bstr;
    LONG status;
    CONST_STRPTR p;

    if (!filesystem || !volumename)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return DOSFALSE;
    }

    for (p = filesystem; *p != '\0'; p++)
    {
        if (*p == ':')
            break;
    }

    if (*p != ':')
    {
        SetIoErr(ERROR_INVALID_COMPONENT_NAME);
        return DOSFALSE;
    }

    dvp = _dos_GetDeviceProc(DOSBase, filesystem, NULL);
    if (!dvp)
        return DOSFALSE;

    if (dvp->dvp_DevNode && dvp->dvp_DevNode->dol_Type != DLT_DEVICE && dvp->dvp_DevNode->dol_Type != DLT_VOLUME)
    {
        _dos_FreeDeviceProc(DOSBase, dvp);
        SetIoErr(ERROR_DEVICE_NOT_MOUNTED);
        return DOSFALSE;
    }

    /* the device is resolved first: AmigaOS 3.1 reports an unknown device
     * (ERROR_DEVICE_NOT_MOUNTED) before looking at the new name */
    for (p = volumename; *p != '\0'; p++)
    {
        if (*p == ':')
        {
            _dos_FreeDeviceProc(DOSBase, dvp);
            SetIoErr(ERROR_INVALID_COMPONENT_NAME);
            return DOSFALSE;
        }
    }

    volume_bstr = lxa_dos_alloc_name_bstr(volumename);
    if (!volume_bstr)
    {
        _dos_FreeDeviceProc(DOSBase, dvp);
        return DOSFALSE;
    }

    if (!dvp->dvp_Port)
    {
        FreeVec((APTR)BADDR(volume_bstr));
        _dos_FreeDeviceProc(DOSBase, dvp);
        SetIoErr(ERROR_ACTION_NOT_KNOWN);
        return DOSFALSE;
    }

    status = _dos_DoPkt(DOSBase,
                        dvp->dvp_Port,
                        ACTION_FORMAT,
                        (LONG)volume_bstr,
                        (LONG)dostype,
                        0,
                        0,
                        0);

    FreeVec((APTR)BADDR(volume_bstr));
    _dos_FreeDeviceProc(DOSBase, dvp);

    return status;
}

LONG _dos_Relabel ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR drive __asm("d1"),
                                                        register CONST_STRPTR newname __asm("d2"))
{
    struct DevProc *dvp;
    BSTR newname_bstr;
    LONG status;
    CONST_STRPTR p;

    if (!drive || !newname)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return DOSFALSE;
    }

    for (p = drive; *p != '\0'; p++)
    {
        if (*p == ':')
            break;
    }

    if (*p != ':')
    {
        SetIoErr(ERROR_INVALID_COMPONENT_NAME);
        return DOSFALSE;
    }

    dvp = _dos_GetDeviceProc(DOSBase, drive, NULL);
    if (!dvp)
        return DOSFALSE;

    if (dvp->dvp_DevNode && dvp->dvp_DevNode->dol_Type != DLT_DEVICE && dvp->dvp_DevNode->dol_Type != DLT_VOLUME)
    {
        _dos_FreeDeviceProc(DOSBase, dvp);
        SetIoErr(ERROR_DEVICE_NOT_MOUNTED);
        return DOSFALSE;
    }

    /* the device is resolved first: AmigaOS 3.1 reports an unknown device
     * (ERROR_DEVICE_NOT_MOUNTED) before looking at the new name */
    for (p = newname; *p != '\0'; p++)
    {
        if (*p == ':')
        {
            _dos_FreeDeviceProc(DOSBase, dvp);
            SetIoErr(ERROR_INVALID_COMPONENT_NAME);
            return DOSFALSE;
        }
    }

    newname_bstr = lxa_dos_alloc_name_bstr(newname);
    if (!newname_bstr)
    {
        _dos_FreeDeviceProc(DOSBase, dvp);
        return DOSFALSE;
    }

    if (!dvp->dvp_Port)
    {
        FreeVec((APTR)BADDR(newname_bstr));
        _dos_FreeDeviceProc(DOSBase, dvp);
        SetIoErr(ERROR_ACTION_NOT_KNOWN);
        return DOSFALSE;
    }

    status = _dos_DoPkt(DOSBase,
                        dvp->dvp_Port,
                        ACTION_RENAME_DISK,
                        (LONG)newname_bstr,
                        0,
                        0,
                        0,
                        0);

    FreeVec((APTR)BADDR(newname_bstr));
    _dos_FreeDeviceProc(DOSBase, dvp);

    return status;
}

LONG _dos_Inhibit ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register LONG onoff __asm("d2"))
{
    struct DevProc *dvp;
    LONG status;
    CONST_STRPTR p;

    onoff = (LONG)(WORD)onoff; /* sign-extend: GCC m68k move.w workaround */

    if (!name)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return DOSFALSE;
    }

    for (p = name; *p != '\0'; p++)
    {
        if (*p == ':')
            break;
    }

    if (*p != ':')
    {
        SetIoErr(ERROR_INVALID_COMPONENT_NAME);
        return DOSFALSE;
    }

    dvp = _dos_GetDeviceProc(DOSBase, name, NULL);
    if (!dvp)
        return DOSFALSE;

    if (dvp->dvp_DevNode && dvp->dvp_DevNode->dol_Type != DLT_DEVICE && dvp->dvp_DevNode->dol_Type != DLT_VOLUME)
    {
        _dos_FreeDeviceProc(DOSBase, dvp);
        SetIoErr(ERROR_DEVICE_NOT_MOUNTED);
        return DOSFALSE;
    }

    if (!dvp->dvp_Port)
    {
        _dos_FreeDeviceProc(DOSBase, dvp);
        SetIoErr(ERROR_ACTION_NOT_KNOWN);
        return DOSFALSE;
    }

    status = _dos_DoPkt(DOSBase,
                        dvp->dvp_Port,
                        ACTION_INHIBIT,
                        onoff,
                        0,
                        0,
                        0,
                        0);

    _dos_FreeDeviceProc(DOSBase, dvp);

    return status;
}

LONG _dos_AddBuffers ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register LONG number __asm("d2"))
{
    struct DevProc *dvp;
    LONG status;
    CONST_STRPTR p;

    number = (LONG)(WORD)number; /* sign-extend: GCC m68k move.w workaround */

    if (!name)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return DOSFALSE;
    }

    for (p = name; *p != '\0'; p++)
    {
        if (*p == ':')
            break;
    }

    if (*p != ':')
    {
        SetIoErr(ERROR_INVALID_COMPONENT_NAME);
        return DOSFALSE;
    }

    dvp = _dos_GetDeviceProc(DOSBase, name, NULL);
    if (!dvp)
        return DOSFALSE;

    if (dvp->dvp_DevNode && dvp->dvp_DevNode->dol_Type != DLT_DEVICE && dvp->dvp_DevNode->dol_Type != DLT_VOLUME)
    {
        _dos_FreeDeviceProc(DOSBase, dvp);
        SetIoErr(ERROR_DEVICE_NOT_MOUNTED);
        return DOSFALSE;
    }

    if (!dvp->dvp_Port)
    {
        _dos_FreeDeviceProc(DOSBase, dvp);
        SetIoErr(ERROR_ACTION_NOT_KNOWN);
        return DOSFALSE;
    }

    status = _dos_DoPkt(DOSBase,
                        dvp->dvp_Port,
                        ACTION_MORE_CACHE,
                        number,
                        0,
                        0,
                        0,
                        0);

    _dos_FreeDeviceProc(DOSBase, dvp);

    if (status > 0)
    {
        SetIoErr(status);
        return DOSTRUE;
    }

    return status;
}

LONG _dos_CompareDates ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register const struct DateStamp * date1 __asm("d1"),
                                                        register const struct DateStamp * date2 __asm("d2"))
{
    /*
     * CompareDates - Compare two DateStamps
     *
     * Returns:
     *   <0 if date1 is later than date2 (date1 > date2)
     *   =0 if date1 equals date2
     *   >0 if date1 is earlier than date2 (date1 < date2)
     *
     * Note: The return value is inverted from what you might expect!
     * This allows the result to be used directly for sorting in
     * descending (newest first) order.
     */
    DPRINTF(LOG_DEBUG, "_dos: CompareDates(date1=%p, date2=%p)\n", date1, date2);
    
    if (!date1 || !date2)
    {
        return 0;
    }
    
    /* Compare days first */
    if (date1->ds_Days != date2->ds_Days)
    {
        return date2->ds_Days - date1->ds_Days;
    }
    
    /* Days equal, compare minutes */
    if (date1->ds_Minute != date2->ds_Minute)
    {
        return date2->ds_Minute - date1->ds_Minute;
    }
    
    /* Minutes equal, compare ticks */
    return date2->ds_Tick - date1->ds_Tick;
}

/*
 * DateToStr()/StrToDate() - AmigaOS 3.1 behaviour, reference-verified with
 * Tests/Probes/dos/misc (Phase 222a).
 */
static const char * const g_dos_month_names[12] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
};
static const char * const g_dos_day_names[7] = {
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"
};

static BOOL lxa_dos_leap(LONG y)
{
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

static LONG lxa_dos_month_days(LONG y, LONG m)
{
    static const UBYTE dim[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return m == 1 && lxa_dos_leap(y) ? 29 : dim[m];
}

static void lxa_dos_put2(char *d, LONG v)
{
    d[0] = (char)('0' + (v / 10) % 10);
    d[1] = (char)('0' + v % 10);
}

static void lxa_dos_strcpy(char *d, const char *s)
{
    while ((*d++ = *s++) != 0)
        ;
}

LONG _dos_DateToStr ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct DateTime * datetime __asm("d1"))
{
    /*
     * The stamp is converted as seconds since 1978 in 32 bits, like
     * utility.library/Amiga2Date (days * 86400 wraps: day -1 prints a
     * February 2114 date).  Formats: DOS dd-Mmm-yy, INT yy-Mmm-dd, USA
     * mm-dd-yy, CDN dd-mm-yy.  DTF_SUBST replaces the date by "Today",
     * "Yesterday", "Tomorrow", "Future" (two or more days ahead) or the
     * weekday name (two to seven days back).
     */
    ULONG secs, days, rem;
    LONG year = 1978, month = 0, day, wday;
    char *d;

    DPRINTF(LOG_DEBUG, "_dos: DateToStr(datetime=%p)\n", datetime);

    if (!datetime)
        return DOSFALSE;

    secs = (ULONG)datetime->dat_Stamp.ds_Days * 86400UL +
           (ULONG)datetime->dat_Stamp.ds_Minute * 60UL +
           (ULONG)datetime->dat_Stamp.ds_Tick / TICKS_PER_SECOND;
    days = secs / 86400UL;
    rem = secs % 86400UL;
    wday = (LONG)(days % 7);

    while (days >= (ULONG)(lxa_dos_leap(year) ? 366 : 365))
    {
        days -= lxa_dos_leap(year) ? 366 : 365;
        year++;
    }
    while (days >= (ULONG)lxa_dos_month_days(year, month))
    {
        days -= lxa_dos_month_days(year, month);
        month++;
    }
    day = (LONG)days + 1;

    if (datetime->dat_StrDay)
        lxa_dos_strcpy((char *)datetime->dat_StrDay, g_dos_day_names[wday]);

    if ((d = (char *)datetime->dat_StrDate) != NULL)
    {
        const char *subst = NULL;

        if (datetime->dat_Flags & DTF_SUBST)
        {
            struct DateStamp now;
            LONG delta;
            DateStamp(&now);
            delta = datetime->dat_Stamp.ds_Days - now.ds_Days;
            if (delta == 0)
                subst = "Today";
            else if (delta == -1)
                subst = "Yesterday";
            else if (delta == 1)
                subst = "Tomorrow";
            else if (delta > 1)
                subst = "Future";
            else if (delta >= -7)
                subst = g_dos_day_names[wday];
        }

        if (subst)
            lxa_dos_strcpy(d, subst);
        else
        {
            LONG y2 = year % 100;
            switch (datetime->dat_Format)
            {
                case FORMAT_INT:            /* yy-Mmm-dd */
                    lxa_dos_put2(d, y2);
                    d[2] = '-';
                    lxa_dos_strcpy(d + 3, g_dos_month_names[month]);
                    d[6] = '-';
                    lxa_dos_put2(d + 7, day);
                    d[9] = 0;
                    break;
                case FORMAT_USA:            /* mm-dd-yy */
                    lxa_dos_put2(d, month + 1);
                    d[2] = '-';
                    lxa_dos_put2(d + 3, day);
                    d[5] = '-';
                    lxa_dos_put2(d + 6, y2);
                    d[8] = 0;
                    break;
                case FORMAT_CDN:            /* dd-mm-yy */
                    lxa_dos_put2(d, day);
                    d[2] = '-';
                    lxa_dos_put2(d + 3, month + 1);
                    d[5] = '-';
                    lxa_dos_put2(d + 6, y2);
                    d[8] = 0;
                    break;
                default:                    /* FORMAT_DOS: dd-Mmm-yy */
                    lxa_dos_put2(d, day);
                    d[2] = '-';
                    lxa_dos_strcpy(d + 3, g_dos_month_names[month]);
                    d[6] = '-';
                    lxa_dos_put2(d + 7, y2);
                    d[9] = 0;
                    break;
            }
        }
    }

    if ((d = (char *)datetime->dat_StrTime) != NULL)
    {
        lxa_dos_put2(d, (LONG)(rem / 3600));
        d[2] = ':';
        lxa_dos_put2(d + 3, (LONG)(rem / 60 % 60));
        d[5] = ':';
        lxa_dos_put2(d + 6, (LONG)(rem % 60));
        d[8] = 0;
    }

    return DOSTRUE;
}

static UBYTE lxa_dos_lc(UBYTE c)
{
    return (c >= 'A' && c <= 'Z') ? (UBYTE)(c + 32) : c;
}

/* 1-2 digit number; returns the position after it or NULL */
static const UBYTE *lxa_dos_num2(const UBYTE *s, LONG *v)
{
    if (*s < '0' || *s > '9')
        return NULL;
    *v = *s++ - '0';
    if (*s >= '0' && *s <= '9')
        *v = *v * 10 + (*s++ - '0');
    return s;
}

/* month as number or name (first three letters count) */
static const UBYTE *lxa_dos_month(const UBYTE *s, LONG *m)
{
    LONG i;
    if (*s >= '0' && *s <= '9')
    {
        s = lxa_dos_num2(s, m);
        if (s)
            (*m)--;
        return s;
    }
    for (i = 0; i < 12; i++)
    {
        const char *n = g_dos_month_names[i];
        if (lxa_dos_lc(s[0]) == lxa_dos_lc(n[0]) && lxa_dos_lc(s[1]) == lxa_dos_lc(n[1]) &&
            lxa_dos_lc(s[2]) == lxa_dos_lc(n[2]))
        {
            s += 3;
            while ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z'))
                s++;
            *m = i;
            return s;
        }
    }
    return NULL;
}

/* a whole word (case-insensitive), allowing an abbreviation of >= 3 letters */
static BOOL lxa_dos_word(const UBYTE *s, const char *word)
{
    LONG n = 0;
    while (s[n] && word[n] && lxa_dos_lc(s[n]) == lxa_dos_lc((UBYTE)word[n]))
        n++;
    return !s[n] && (n >= 3 || !word[n]) && n > 0;
}

LONG _dos_StrToDate ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct DateTime * datetime __asm("d1"))
{
    /*
     * The time ("h:m" or "h:m:s", 1-2 digits each, leading blanks allowed)
     * is parsed and stored first; a bad time fails without changes, a bad
     * date fails after the time was stored.  Dates: fields separated by
     * '-', two-digit years (78-99 -> 19xx, 00-77 -> 20xx), the month as a
     * number or a name, day-in-month checked.  The words Today, Yesterday,
     * Tomorrow, Future (today + 2) and weekday names are accepted; a
     * weekday counts back (or with DTF_FUTURE forward) one to seven days
     * from today, relative to the weekday of the stamp passed in
     * (AmigaOS 3.1 behaviour).
     */
    const UBYTE *s;

    DPRINTF(LOG_DEBUG, "_dos: StrToDate(datetime=%p)\n", datetime);

    if (!datetime)
        return DOSFALSE;

    if ((s = (const UBYTE *)datetime->dat_StrTime) != NULL)
    {
        LONG h, m, sec = 0;
        while (*s == ' ' || *s == '\t')
            s++;
        if (!(s = lxa_dos_num2(s, &h)) || *s++ != ':' || !(s = lxa_dos_num2(s, &m)))
            return DOSFALSE;
        if (*s == ':')
        {
            if (!(s = lxa_dos_num2(s + 1, &sec)))
                return DOSFALSE;
        }
        if (*s || h > 23 || m > 59 || sec > 60)
            return DOSFALSE;
        datetime->dat_Stamp.ds_Minute = h * 60 + m;
        datetime->dat_Stamp.ds_Tick = (sec * TICKS_PER_SECOND) % (60 * TICKS_PER_SECOND);
    }

    if ((s = (const UBYTE *)datetime->dat_StrDate) != NULL)
    {
        struct DateStamp now;
        LONG day = 0, month = 0, year = 0, i, total;

        DateStamp(&now);
        if (lxa_dos_word(s, "Today"))
        {
            datetime->dat_Stamp.ds_Days = now.ds_Days;
            return DOSTRUE;
        }
        if (lxa_dos_word(s, "Yesterday"))
        {
            datetime->dat_Stamp.ds_Days = now.ds_Days - 1;
            return DOSTRUE;
        }
        if (lxa_dos_word(s, "Tomorrow"))
        {
            datetime->dat_Stamp.ds_Days = now.ds_Days + 1;
            return DOSTRUE;
        }
        if (lxa_dos_word(s, "Future"))
        {
            datetime->dat_Stamp.ds_Days = now.ds_Days + 2;
            return DOSTRUE;
        }
        for (i = 0; i < 7; i++)
        {
            if (lxa_dos_word(s, g_dos_day_names[i]))
            {
                LONG ref = datetime->dat_Stamp.ds_Days % 7, d;
                if (ref < 0)
                    ref += 7;
                if (datetime->dat_Flags & DTF_FUTURE)
                {
                    d = (i - ref + 7) % 7;
                    datetime->dat_Stamp.ds_Days = now.ds_Days + (d ? d : 7);
                }
                else
                {
                    d = (ref - i + 7) % 7;
                    datetime->dat_Stamp.ds_Days = now.ds_Days - (d ? d : 7);
                }
                return DOSTRUE;
            }
        }

        switch (datetime->dat_Format)
        {
            case FORMAT_INT:
                if (!(s = lxa_dos_num2(s, &year)) || *s++ != '-' || !(s = lxa_dos_month(s, &month)) ||
                    *s++ != '-' || !(s = lxa_dos_num2(s, &day)))
                    return DOSFALSE;
                break;
            case FORMAT_USA:
                if (!(s = lxa_dos_month(s, &month)) || *s++ != '-' || !(s = lxa_dos_num2(s, &day)) ||
                    *s++ != '-' || !(s = lxa_dos_num2(s, &year)))
                    return DOSFALSE;
                break;
            default:                        /* DOS and CDN: day first */
                if (!(s = lxa_dos_num2(s, &day)) || *s++ != '-' || !(s = lxa_dos_month(s, &month)) ||
                    *s++ != '-' || !(s = lxa_dos_num2(s, &year)))
                    return DOSFALSE;
                break;
        }
        if (*s)
            return DOSFALSE;
        year += year < 78 ? 2000 : 1900;
        if (month < 0 || month > 11 || day < 1 || day > lxa_dos_month_days(year, month))
            return DOSFALSE;

        total = 0;
        for (i = 1978; i < year; i++)
            total += lxa_dos_leap(i) ? 366 : 365;
        for (i = 0; i < month; i++)
            total += lxa_dos_month_days(year, i);
        datetime->dat_Stamp.ds_Days = total + day - 1;
    }

    return DOSTRUE;
}

BPTR _dos_InternalLoadSeg ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR fh __asm("d0"),
                                                        register BPTR table __asm("a0"),
                                                        register const LONG * funcarray __asm("a1"),
                                                        register LONG * stack __asm("a2"))
{
    (void)table;    /* overlay table: overlays are not supported by the loader */
    (void)stack;

    if (!funcarray)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return 0;
    }

    return lxa_dos_loadseg_handle(DOSBase, fh, (CONST_STRPTR)"<InternalLoadSeg>", FALSE, funcarray);
}

LONG _dos_InternalUnLoadSeg ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR seglist __asm("d1"),
                                                        register VOID (*freefunc)() __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_dos: InternalUnLoadSeg() called, seglist=0x%08lx, freefunc=0x%08lx\n",
             seglist, freefunc);

    if (!seglist)
        return TRUE;

    /*
     * InternalUnLoadSeg is like UnLoadSeg but uses a custom free function.
     * If freefunc is NULL, use FreeVec() as the default.
     * The freefunc signature matches FreeMem(ptr, size) but we use FreeVec()
     * since LoadSeg uses AllocVec().
     */
    BPTR seg = seglist;

    while (seg)
    {
        BPTR *seg_ptr = (BPTR *)BADDR(seg);
        BPTR next = seg_ptr[0];  /* next segment BPTR */

        if (freefunc)
        {
            /* FreeFunc(memory, size)(a1/d0): the hunk's allocation starts
             * with its size longword */
            LONG funcs[3];

            funcs[2] = (LONG)freefunc;
            lxa_ld_free(DOSBase, funcs, (ULONG *)(seg_ptr - 1));
        }
        else
        {
            FreeMem(seg_ptr - 1, seg_ptr[-1]);
        }

        seg = next;
    }

    return TRUE;
}

BPTR _dos_NewLoadSeg ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR file __asm("d1"),
                                                        register const struct TagItem * tags __asm("d2"))
{
    (void)tags;

    return _dos_LoadSeg(DOSBase, file, 0, 0);
}

ULONG _dos_GetSegListInfo ( register struct DosLibrary * __dos_a6 __asm("a6"),
                            register BPTR seglist __asm("d0"),
                            register const struct TagItem * taglist __asm("a0"))
{
    ULONG count = 0;
    struct TagItem *tags = (struct TagItem *)taglist;
    struct TagItem *tag;

    (void)DOSBase;

    if (!seglist || !taglist)
        return 0;

    while ((tag = NextTagItem(&tags)) != NULL)
    {
        switch (tag->ti_Tag)
        {
            case GSLI_68KHUNK_TAG:
                if (tag->ti_Data)
                {
                    *((ULONG *)tag->ti_Data) = seglist;
                    count++;
                }
                break;

            default:
                break;
        }
    }

    return count;
}

LONG _dos_AddSegment ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register BPTR seg __asm("d2"),
                                                        register LONG system __asm("d3"))
{
    struct RootNode *root;
    struct DosInfo *dos_info;
    struct Segment *segment;
    ULONG name_len = 0;
    ULONG copy_len;
    ULONG alloc_size;

    (void)DOSBase;

    system = (LONG)(WORD)system; /* sign-extend: GCC m68k move.w workaround */

    if (!name || !seg)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return DOSFALSE;
    }

    root = initRootNode();
    if (!root)
        return DOSFALSE;

    dos_info = (struct DosInfo *)BADDR(root->rn_Info);
    if (!dos_info)
        return DOSFALSE;

    while (name[name_len] != '\0')
        name_len++;

    copy_len = name_len;
    if (copy_len > 255)
        copy_len = 255;

    alloc_size = offsetof(struct Segment, seg_Name) + copy_len + 2;

    /* AmigaOS 3.1 neither checks for duplicates nor interprets 'system':
     * it becomes seg_UC as given (0/1 user, CMD_SYSTEM, CMD_INTERNAL) and
     * the entry is prepended to the resident list in di_NetHand. */
    Forbid();

    segment = (struct Segment *)AllocVec(alloc_size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!segment)
    {
        Permit();
        SetIoErr(ERROR_NO_FREE_STORE);
        return DOSFALSE;
    }

    segment->seg_UC = system;
    segment->seg_Seg = seg;
    segment->seg_Name[0] = (UBYTE)copy_len;
    if (copy_len > 0)
        CopyMem((APTR)name, &segment->seg_Name[1], copy_len);
    segment->seg_Name[copy_len + 1] = '\0';

    segment->seg_Next = (BPTR)dos_info->di_NetHand;
    dos_info->di_NetHand = (APTR)MKBADDR(segment);

    Permit();
    SetIoErr(0);
    return DOSTRUE;
}

static struct DosInfo *lxa_dos_info(void)
{
    struct RootNode *root = initRootNode();

    return root ? (struct DosInfo *)BADDR(root->rn_Info) : NULL;
}

struct Segment * _dos_FindSegment ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register const struct Segment * seg __asm("d2"),
                                                        register LONG system __asm("d3"))
{
    /*
     * Resident list search (behaviour verified on AmigaOS 3.1):
     *  - starts after 'seg' (or at the head of the list in di_NetHand),
     *  - names compare case-insensitively,
     *  - system == FALSE matches user segments (seg_UC > 0; an entry with
     *    seg_UC == 0 is not found), system != FALSE matches seg_UC < 0
     *    (CMD_SYSTEM and CMD_INTERNAL),
     *  - the use count is not changed.
     */
    struct DosInfo *dos_info;
    struct Segment *current;

    (void)DOSBase;

    DPRINTF (LOG_DEBUG, "_dos: FindSegment() called, name=%s, seg=0x%08lx, system=%ld\n",
             STRORNULL(name), seg, system);

    if (!name)
        return NULL;

    dos_info = lxa_dos_info();
    if (!dos_info)
        return NULL;

    Forbid();
    current = seg ? (struct Segment *)BADDR(seg->seg_Next)
                  : (struct Segment *)BADDR((BPTR)dos_info->di_NetHand);
    while (current)
    {
        if ((system ? current->seg_UC < 0 : current->seg_UC > 0) &&
            lxa_dos_bstr_cstr_case_equal(current->seg_Name, name))
            break;
        current = (struct Segment *)BADDR(current->seg_Next);
    }
    Permit();

    return current;
}

LONG _dos_RemSegment ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct Segment * seg __asm("d1"))
{
    /*
     * Removes an unused resident segment (seg_UC 0 or 1) from the list and
     * unloads it.  Segments in use (seg_UC > 1) and system/internal
     * segments (seg_UC < 0) fail with ERROR_OBJECT_IN_USE (AmigaOS 3.1).
     */
    struct DosInfo *dos_info;
    BPTR *link;

    DPRINTF (LOG_DEBUG, "_dos: RemSegment() called, seg=0x%08lx\n", seg);

    if (!seg)
        return DOSFALSE;

    dos_info = lxa_dos_info();
    if (!dos_info)
        return DOSFALSE;

    Forbid();
    if (seg->seg_UC != 0 && seg->seg_UC != 1)
    {
        Permit();
        SetIoErr(ERROR_OBJECT_IN_USE);
        return DOSFALSE;
    }

    /* the NDK declares di_NetHand as APTR; AmigaOS 3.1 keeps the BPTR to
     * the resident segment list there */
    link = (BPTR *)&dos_info->di_NetHand;
    while (*link && (struct Segment *)BADDR(*link) != seg)
        link = &((struct Segment *)BADDR(*link))->seg_Next;

    if (!*link)
    {
        Permit();
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        return DOSFALSE;
    }

    *link = seg->seg_Next;
    Permit();

    if (seg->seg_Seg)
        UnLoadSeg(seg->seg_Seg);
    FreeVec(seg);
    return DOSTRUE;
}

LONG _dos_CheckSignal ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register LONG mask __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: CheckSignal() called, mask=0x%08lx\n", mask);

    /* CheckSignal returns and clears the specified signals that are set */
    struct Task *task = FindTask(NULL);
    ULONG sigs = task->tc_SigRecvd & mask;

    /* Clear the signals we're returning */
    task->tc_SigRecvd &= ~sigs;

    DPRINTF (LOG_DEBUG, "_dos: CheckSignal() returning 0x%08lx\n", sigs);

    return sigs;
}

LONG _dos_StrToLong ( register struct DosLibrary * DOSBase __asm("a6"),
                      register CONST_STRPTR string __asm("d1"),
                      register LONG * value __asm("d2"));

/* Template item flags */
#define TEMPLATE_REQUIRED  0x01  /* /A */
#define TEMPLATE_KEYWORD   0x02  /* /K */
#define TEMPLATE_SWITCH    0x04  /* /S */
#define TEMPLATE_NUMERIC   0x08  /* /N */
#define TEMPLATE_MULTIPLE  0x10  /* /M */
#define TEMPLATE_REST      0x20  /* /F */
#define TEMPLATE_TOGGLE    0x40  /* /T */

#ifndef RDAF_ALLOCATED_BY_READARGS
#define RDAF_ALLOCATED_BY_READARGS 0x80
#endif

/* Allocations made by ReadArgs(), freed by FreeArgs(): each DANode is
 * either followed by its data (memory == NULL) or points to a block. */
typedef struct DANode {
    struct DANode *next;
    APTR memory;
} DANode;

#define RA_MAX_ITEMS   MAX_TEMPLATE_ITEMS
#define RA_MAX_MULTI   MAX_MULTIARGS
#define RA_NAMES_LEN   64
#define RA_ITEM_LEN    1024

typedef struct {
    char  names[RA_NAMES_LEN];  /* "NAME=ALIAS=..." without blanks */
    ULONG flags;
} TemplateItem;

static LONG _parse_template(CONST_STRPTR tmpl, TemplateItem *items, LONG max_items)
{
    /* "NAME=ALIAS/A/K,..." - items are separated by single commas (an
     * empty item has an empty name and "" is a template of one such item),
     * any number of '='-separated names, modifiers case-insensitive and
     * unknown ones ignored (AmigaOS 3.1, Tests/Probes/dos/readargs). */
    LONG num_items = 0;
    CONST_STRPTR p = tmpl;

    for (;;) {
        TemplateItem *it;
        LONG i = 0;

        if (num_items >= max_items)
            break;
        it = &items[num_items];
        it->flags = 0;
        while (*p && *p != ',' && *p != '/') {
            if (*p != ' ' && *p != '\t' && i < RA_NAMES_LEN - 1)
                it->names[i++] = *p;
            p++;
        }
        it->names[i] = '\0';

        while (*p == '/') {
            p++;
            switch (*p) {
                case 'A': case 'a': it->flags |= TEMPLATE_REQUIRED; break;
                case 'K': case 'k': it->flags |= TEMPLATE_KEYWORD; break;
                case 'S': case 's': it->flags |= TEMPLATE_SWITCH; break;
                case 'N': case 'n': it->flags |= TEMPLATE_NUMERIC; break;
                case 'M': case 'm': it->flags |= TEMPLATE_MULTIPLE; break;
                case 'F': case 'f': it->flags |= TEMPLATE_REST; break;
                case 'T': case 't': it->flags |= TEMPLATE_TOGGLE; break;
            }
            if (*p) p++;
            while (*p && *p != ',' && *p != '/')
                p++;
        }

        num_items++;
        if (*p != ',')
            break;
        p++;
    }

    return num_items;
}

static int _stricmp(const char *s1, const char *s2)
{
    while (*s1 && *s2) {
        char c1 = *s1;
        char c2 = *s2;
        if (c1 >= 'A' && c1 <= 'Z') c1 += 32;
        if (c2 >= 'A' && c2 <= 'Z') c2 += 32;
        if (c1 != c2)
            return c1 - c2;
        s1++;
        s2++;
    }
    return *s1 - *s2;
}

/* does 'kw' equal one of the '='-separated names (case-insensitive)? */
static BOOL _ra_name_match(const char *names, const char *kw)
{
    const char *n = names;

    if (!*kw)
        return FALSE;
    while (*n) {
        const char *k = kw;
        while (*n && *n != '=' && *k) {
            char c1 = *n, c2 = *k;
            if (c1 >= 'A' && c1 <= 'Z') c1 += 32;
            if (c2 >= 'A' && c2 <= 'Z') c2 += 32;
            if (c1 != c2)
                break;
            n++;
            k++;
        }
        if (!*k && (!*n || *n == '='))
            return TRUE;
        while (*n && *n != '=')
            n++;
        if (*n == '=')
            n++;
    }
    return FALSE;
}

/* Character source of ReadItem()/ReadArgs(): a CSource, else buffered
 * Input() (ReadChar/UnReadChar).  As in the NDK's CS_ReadChar /
 * CS_UnReadChar: reading at the end returns ENDSTREAMCHAR without
 * advancing, and unreading never goes below 0 - so an unquoted item at the
 * very end of a buffer without '\n' is read again (AmigaOS 3.1). */
struct ra_src {
    struct DosLibrary *dosbase;
    struct CSource *cs;
    BPTR fh;
};

static LONG _ra_getc(struct ra_src *s)
{
    if (s->cs) {
        if (s->cs->CS_CurChr >= s->cs->CS_Length)
            return -1;
        return (UBYTE)s->cs->CS_Buffer[s->cs->CS_CurChr++];
    }
    if (!s->fh)
        return -1;
    return _dos_FGetC(s->dosbase, s->fh);
}

static void _ra_ungetc(struct ra_src *s)
{
    if (s->cs) {
        if (s->cs->CS_CurChr > 0)
            s->cs->CS_CurChr--;
    } else if (s->fh) {
        _dos_UnGetC(s->dosbase, s->fh, -1);
    }
}

/* ReadItem() on a source; *term is the character that ended an unquoted
 * item if it was consumed (' ', '\t', '='), else 0 */
static LONG _ra_read_item(struct ra_src *s, STRPTR buffer, LONG maxchars, LONG *term)
{
    STRPTR cursor = buffer;
    LONG ch;

    if (term)
        *term = 0;

    do {
        ch = _ra_getc(s);
    } while (ch == ' ' || ch == '\t');

    if (!ch || ch == '\n' || ch == -1 || ch == ';') {
        *cursor = '\0';
        _ra_ungetc(s);
        return ITEM_NOTHING;
    }
    if (ch == '=') {
        *cursor = '\0';
        return ITEM_EQUAL;
    }
    if (ch == '"') {
        for (;;) {
            if (!maxchars) {
                if (cursor > buffer) cursor[-1] = '\0'; else *cursor = '\0';
                return ITEM_NOTHING;
            }
            maxchars--;
            ch = _ra_getc(s);
            if (ch == '*') {
                ch = _ra_getc(s);
                if (!ch || ch == '\n' || ch == -1) {
                    _ra_ungetc(s);
                    *cursor = '\0';
                    return ITEM_ERROR;
                } else if (ch == 'n' || ch == 'N') {
                    ch = '\n';
                } else if (ch == 'e' || ch == 'E') {
                    ch = 0x1b;
                }
            } else if (!ch || ch == '\n' || ch == -1) {
                _ra_ungetc(s);
                *cursor = '\0';
                return ITEM_ERROR;
            } else if (ch == '"') {
                *cursor = '\0';
                return ITEM_QUOTED;
            }
            *cursor++ = (UBYTE)ch;
        }
    }

    if (!maxchars) {
        if (cursor > buffer) cursor[-1] = '\0'; else *cursor = '\0';
        return ITEM_ERROR;
    }
    maxchars--;
    *cursor++ = (UBYTE)ch;
    for (;;) {
        if (!maxchars) {
            if (cursor > buffer) cursor[-1] = '\0'; else *cursor = '\0';
            return ITEM_ERROR;
        }
        maxchars--;
        ch = _ra_getc(s);
        if (!ch || ch == ' ' || ch == '\t' || ch == '\n' || ch == '=' || ch == ';' || ch == -1) {
            if (ch == '=' || ch == ' ' || ch == '\t') {
                if (term)
                    *term = ch;
            } else {
                _ra_ungetc(s);
            }
            *cursor = '\0';
            return ITEM_UNQUOTED;
        }
        *cursor++ = (UBYTE)ch;
    }
}

/* the rest of the line (up to '\n', which is left unread) appended to
 * buf[len..]; returns the new length */
static LONG _ra_read_rest(struct ra_src *s, STRPTR buf, LONG len, LONG max)
{
    for (;;) {
        LONG c = _ra_getc(s);
        if (c == -1 || c == 0 || c == '\n') {
            if (c != -1)
                _ra_ungetc(s);
            break;
        }
        if (len < max - 1)
            buf[len++] = (char)c;
    }
    while (len > 0 && (buf[len - 1] == ' ' || buf[len - 1] == '\t'))
        len--;
    buf[len] = '\0';
    return len;
}

/* string space for ReadArgs(): RDA_Buffer first, then DANode blocks */
struct ra_mem {
    DANode *list;
    STRPTR ubuf;
    LONG ufree;
    BOOL noalloc;
};

static APTR _ra_alloc(struct ra_mem *m, LONG size)
{
    DANode *node;

    size = (size + 3) & ~3;
    if (m->ubuf && m->ufree >= size) {
        APTR p = m->ubuf;
        m->ubuf += size;
        m->ufree -= size;
        return p;
    }
    if (m->noalloc)
        return NULL;
    node = (DANode *)AllocVec(sizeof(DANode) + size, MEMF_ANY | MEMF_CLEAR);
    if (!node)
        return NULL;
    node->memory = NULL;
    node->next = m->list;
    m->list = node;
    return (APTR)(node + 1);
}

static void _ra_free_list(DANode *node)
{
    while (node) {
        DANode *next = node->next;
        if (node->memory)
            FreeVec(node->memory);
        FreeVec(node);
        node = next;
    }
}

static STRPTR _ra_strdup(struct ra_mem *m, CONST_STRPTR str)
{
    LONG n = strlen((const char *)str);
    STRPTR d = (STRPTR)_ra_alloc(m, n + 1);
    if (d)
        CopyMem((APTR)str, d, n + 1);
    return d;
}

/* /N value: the whole item must be a number (StrToLong) */
static LONG *_ra_number(struct DosLibrary *DOSBase, struct ra_mem *m, CONST_STRPTR str, LONG *err)
{
    LONG v = 0, n = _dos_StrToLong(DOSBase, str, &v);
    LONG *p;
    if (n <= 0 || n != (LONG)strlen((const char *)str)) {
        *err = ERROR_BAD_NUMBER;
        return NULL;
    }
    p = (LONG *)_ra_alloc(m, sizeof(LONG));
    if (!p) {
        *err = ERROR_NO_FREE_STORE;
        return NULL;
    }
    *p = v;
    return p;
}

static void _ra_prompt(struct DosLibrary *DOSBase, CONST_STRPTR text)
{
    BPTR out = Output();
    if (!out)
        return;
    FPuts(out, (STRPTR)text);
    FPuts(out, (STRPTR)": ");
    Flush(out);
}

struct RDArgs * _dos_ReadArgs ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                         register CONST_STRPTR arg_template __asm("d1"),
                                                         register LONG * array __asm("d2"),
                                                         register struct RDArgs * args __asm("d3"))
{
    /*
     * AmigaOS 3.1 semantics (reference-verified, Tests/Probes/dos/readargs):
     *  - items are read with ReadItem() from the RDArgs' CSource, else from
     *    buffered Input() (where a command's argument line is);
     *  - ITEM_NOTHING ends the line, and the character that ended it ('\n'
     *    or ';' - a comment) is consumed; ITEM_EQUAL or ITEM_ERROR where an
     *    item is expected fails with ERROR_LINE_TOO_LONG;
     *  - an unquoted item equal to a name of an item is a keyword, unless
     *    that item already has a value (switches excepted); "KEY=v",
     *    "KEY = v" and "KEY v" give values; /S sets DOSTRUE, /T needs a
     *    value YES/NO/ON/OFF;
     *  - other items fill the first empty non-keyword item; /M collects
     *    them; a /F item takes the item plus the rest of the line (quotes
     *    of the first item removed, its separator becomes a blank, trailing
     *    blanks dropped); after a /F keyword the rest of the line is raw;
     *  - /N: the whole item must be a number (StrToLong);
     *  - at the end, required items after the /M item take the last /M
     *    values while the /M item keeps at least one (strings, unconverted);
     *  - /A is satisfied only by a value (a /S item never is).
     */
    TemplateItem *items;
    LONG num_items, err = 0, i;
    struct ra_src src;
    struct ra_mem mem;
    STRPTR tmp;
    UBYTE *filled;
    LONG *saved;
    APTR *multi;
    LONG nmulti = 0, multi_item = -1;
    BOOL prompted = FALSE;
    struct Process *me = (struct Process *)FindTask(NULL);

    DPRINTF (LOG_DEBUG, "_dos: ReadArgs() called, template='%s'\n", STRORNULL(arg_template));

    if (!arg_template || !array || !me) {
        SetIoErr(ERROR_BAD_NUMBER);
        return NULL;
    }

    items = (TemplateItem *)AllocVec(RA_MAX_ITEMS * sizeof(TemplateItem) + RA_ITEM_LEN +
                                     RA_MAX_ITEMS + (RA_MAX_MULTI + 1) * sizeof(APTR) +
                                     RA_MAX_ITEMS * sizeof(LONG),
                                     MEMF_ANY | MEMF_CLEAR);
    if (!items) {
        SetIoErr(ERROR_NO_FREE_STORE);
        return NULL;
    }
    tmp = (STRPTR)(items + RA_MAX_ITEMS);
    filled = (UBYTE *)(tmp + RA_ITEM_LEN);
    multi = (APTR *)(((ULONG)(filled + RA_MAX_ITEMS) + 3) & ~3UL);
    saved = (LONG *)(multi + RA_MAX_MULTI + 1);

    num_items = _parse_template(arg_template, items, RA_MAX_ITEMS);
    /* the entries of arguments that are not given stay as the caller set
     * them - programs put their defaults there (AmigaOS 3.1, probe
     * dos/readargsdef; Fish Leggi's PortName); /M ones become NULL */
    for (i = 0; i < num_items; i++)
        saved[i] = array[i];
    for (i = 0; i < num_items; i++)
        if (items[i].flags & TEMPLATE_MULTIPLE) {
            multi_item = i;
            break;
        }

    mem.list = NULL;
    mem.ubuf = (args && args->RDA_Buffer && args->RDA_BufSiz > 0) ? args->RDA_Buffer : NULL;
    mem.ufree = mem.ubuf ? args->RDA_BufSiz : 0;
    mem.noalloc = (args && (args->RDA_Flags & RDAF_NOALLOC)) ? TRUE : FALSE;

    src.dosbase = DOSBase;
    src.cs = (args && args->RDA_Source.CS_Buffer) ? &args->RDA_Source : NULL;
    src.fh = src.cs ? 0 : Input();

restart:
    for (i = 0; i < num_items; i++) {
        array[i] = saved[i];
        filled[i] = 0;
    }
    nmulti = 0;

    for (BOOL first = TRUE;; first = FALSE) {
        LONG term, r, kw = -1, target;

        r = _ra_read_item(&src, tmp, RA_ITEM_LEN, &term);
        if (r == ITEM_NOTHING) {
            _ra_getc(&src);         /* the '\n' (or ';') that ended the line */
            break;
        }
        if (r == ITEM_ERROR || r == ITEM_EQUAL) {
            err = ERROR_LINE_TOO_LONG;
            break;
        }

        /* "?" alone: show the template (then RDA_ExtHelp) and read the
         * arguments from Input() */
        if (first && r == ITEM_UNQUOTED && tmp[0] == '?' && !tmp[1] && !term &&
            !(args && (args->RDA_Flags & RDAF_NOPROMPT)) &&
            !(src.cs && src.cs->CS_CurChr < src.cs->CS_Length &&
              src.cs->CS_Buffer[src.cs->CS_CurChr] != '\n')) {
            BPTR in = Input();
            _ra_getc(&src);
            if (!in)
                break;
            _ra_prompt(DOSBase, (prompted && args && args->RDA_ExtHelp)
                       ? (CONST_STRPTR)args->RDA_ExtHelp : arg_template);
            prompted = TRUE;
            src.cs = NULL;
            src.fh = in;
            goto restart;
        }

        if (r == ITEM_UNQUOTED) {
            for (i = 0; i < num_items; i++) {
                if (_ra_name_match(items[i].names, (const char *)tmp) &&
                    (!filled[i] || (items[i].flags & (TEMPLATE_SWITCH | TEMPLATE_MULTIPLE)))) {
                    kw = i;
                    break;
                }
            }
        }

        if (kw >= 0) {
            ULONG f = items[kw].flags;
            STRPTR val;

            if (f & TEMPLATE_SWITCH) {
                array[kw] = DOSTRUE;
                continue;
            }
            if (f & TEMPLATE_REST) {
                LONG c, len;
                do {
                    c = _ra_getc(&src);
                } while (c == ' ' || c == '\t');
                if (c != -1)
                    _ra_ungetc(&src);
                len = _ra_read_rest(&src, tmp, 0, RA_ITEM_LEN);
                if (!len) {
                    err = ERROR_KEY_NEEDS_ARG;
                    break;
                }
                val = _ra_strdup(&mem, tmp);
                if (!val) {
                    err = ERROR_NO_FREE_STORE;
                    break;
                }
                array[kw] = (LONG)val;
                filled[kw] = 1;
                continue;
            }

            r = _ra_read_item(&src, tmp, RA_ITEM_LEN, &term);
            if (r == ITEM_EQUAL)
                r = _ra_read_item(&src, tmp, RA_ITEM_LEN, &term);
            if (r == ITEM_ERROR) {
                err = ERROR_LINE_TOO_LONG;
                break;
            }
            if (r != ITEM_QUOTED && r != ITEM_UNQUOTED) {
                err = ERROR_KEY_NEEDS_ARG;
                break;
            }
            if (f & TEMPLATE_TOGGLE) {
                if (!_stricmp((const char *)tmp, "yes") || !_stricmp((const char *)tmp, "on"))
                    array[kw] = DOSTRUE;
                else if (!_stricmp((const char *)tmp, "no") || !_stricmp((const char *)tmp, "off"))
                    array[kw] = 0;
                else {
                    err = ERROR_KEY_NEEDS_ARG;
                    break;
                }
                filled[kw] = 1;
                continue;
            }
            target = kw;
        } else {
            target = -1;
            for (i = 0; i < num_items; i++) {
                ULONG f = items[i].flags;
                if (f & (TEMPLATE_KEYWORD | TEMPLATE_SWITCH | TEMPLATE_TOGGLE))
                    continue;
                if ((f & TEMPLATE_MULTIPLE) || !filled[i]) {
                    target = i;
                    break;
                }
            }
            if (target < 0) {
                err = ERROR_TOO_MANY_ARGS;
                break;
            }
            if (items[target].flags & TEMPLATE_REST) {
                LONG len = strlen((const char *)tmp);
                STRPTR val;
                if (term && len < RA_ITEM_LEN - 1)
                    tmp[len++] = ' ';
                _ra_read_rest(&src, tmp, len, RA_ITEM_LEN);
                val = _ra_strdup(&mem, tmp);
                if (!val) {
                    err = ERROR_NO_FREE_STORE;
                    break;
                }
                array[target] = (LONG)val;
                filled[target] = 1;
                continue;
            }
        }

        /* store the value in item 'target' */
        {
            ULONG f = items[target].flags;
            APTR v;
            if (f & TEMPLATE_NUMERIC)
                v = _ra_number(DOSBase, &mem, (CONST_STRPTR)tmp, &err);
            else {
                v = _ra_strdup(&mem, tmp);
                if (!v)
                    err = ERROR_NO_FREE_STORE;
            }
            if (err)
                break;
            if (f & TEMPLATE_MULTIPLE) {
                if (target != multi_item || nmulti >= RA_MAX_MULTI) {
                    err = ERROR_LINE_TOO_LONG;
                    break;
                }
                multi[nmulti++] = v;
            } else {
                array[target] = (LONG)v;
            }
            filled[target] = 1;
        }
    }

    /* an error inside the line: the rest of the line is skipped (AmigaOS
     * 3.1, Tests/Probes/dos/cmdline: the next FGets(Input()) returns the
     * following line) */
    if (err) {
        LONG c;
        do {
            c = _ra_getc(&src);
        } while (c != -1 && c != '\n');
    }

    if (!err && multi_item >= 0) {
        /* required items after the /M item take its last values */
        for (i = multi_item + 1; i < num_items && nmulti > 1; i++) {
            ULONG f = items[i].flags;
            if ((f & TEMPLATE_REQUIRED) && !filled[i] &&
                !(f & (TEMPLATE_KEYWORD | TEMPLATE_SWITCH | TEMPLATE_TOGGLE | TEMPLATE_MULTIPLE))) {
                array[i] = (LONG)multi[--nmulti];
                filled[i] = 1;
            }
        }
        if (nmulti) {
            APTR *m = (APTR *)_ra_alloc(&mem, (nmulti + 1) * sizeof(APTR));
            if (!m)
                err = ERROR_NO_FREE_STORE;
            else {
                for (i = 0; i < nmulti; i++)
                    m[i] = multi[i];
                m[nmulti] = NULL;
                array[multi_item] = (LONG)m;
                filled[multi_item] = 1;
            }
        }
    }

    if (!err) {
        for (i = 0; i < num_items; i++)
            if ((items[i].flags & TEMPLATE_REQUIRED) && !filled[i]) {
                err = ERROR_REQUIRED_ARG_MISSING;
                break;
            }
    }
    if (!err)
        for (i = 0; i < num_items; i++)
            if ((items[i].flags & TEMPLATE_MULTIPLE) && !filled[i])
                array[i] = 0;

    FreeVec(items);

    if (err) {
        _ra_free_list(mem.list);
        for (i = 0; i < num_items; i++)
            array[i] = 0;
        SetIoErr(err);
        return NULL;
    }

    /* the RDArgs owns the string space (freed by FreeArgs()) */
    {
        struct RDArgs *result = args;
        if (!result) {
            result = (struct RDArgs *)AllocVec(sizeof(struct RDArgs), MEMF_ANY | MEMF_CLEAR);
            if (!result) {
                _ra_free_list(mem.list);
                for (i = 0; i < num_items; i++)
                    array[i] = 0;
                SetIoErr(ERROR_NO_FREE_STORE);
                return NULL;
            }
            result->RDA_Flags |= RDAF_ALLOCATED_BY_READARGS;
        }
        if (mem.list) {
            DANode *last = mem.list;
            while (last->next)
                last = last->next;
            last->next = (DANode *)result->RDA_DAList;
            result->RDA_DAList = (LONG)mem.list;
        }
        return result;
    }
}

LONG _dos_FindArg ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                         register CONST_STRPTR arg_template __asm("d1"),
                                                         register CONST_STRPTR keyword __asm("d2"))
{
    /* D1 is the template, D2 the keyword (autodoc "FindArg(template,
     * keyword)"; the NDK fd names them the other way round).  A keyword
     * matches any of an item's '='-separated names, case-insensitively and
     * never abbreviated (AmigaOS 3.1, Tests/Probes/dos/argparse). */
    CONST_STRPTR p = arg_template;
    LONG index = 0;

    DPRINTF (LOG_DEBUG, "_dos: FindArg() called, template='%s', keyword='%s'\n",
             STRORNULL(arg_template), STRORNULL(keyword));

    if (!keyword || !arg_template)
        return -1;

    for (;;) {
        char names[RA_NAMES_LEN];
        LONG i = 0;
        while (*p && *p != ',' && *p != '/') {
            if (*p != ' ' && *p != '\t' && i < RA_NAMES_LEN - 1)
                names[i++] = *p;
            p++;
        }
        names[i] = '\0';
        if (_ra_name_match(names, (const char *)keyword))
            return index;
        while (*p && *p != ',')
            p++;
        if (!*p)
            break;
        p++;
        index++;
    }

    return -1;
}

LONG _dos_ReadItem ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                         register CONST_STRPTR name __asm("d1"),
                                                         register LONG maxchars __asm("d2"),
                                                         register struct CSource * cSource __asm("d3"))
{
    /* maxchars == 0 is not special-cased: AmigaOS 3.1 consumes the first
     * character of an item and reports ITEM_ERROR with an empty buffer.
     * ';' ends an unquoted item (a comment follows), and reading past the
     * end of a CSource is undone by the unread that follows it
     * (Tests/Probes/dos/argparse). */
    struct ra_src src;

    maxchars = (LONG)(WORD)maxchars; /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_dos: ReadItem(buffer=%p, maxchars=%ld, cSource=%p) called.\n",
             name, maxchars, cSource);

    if (!name)
        return ITEM_NOTHING;

    src.dosbase = DOSBase;
    src.cs = cSource;
    src.fh = cSource ? 0 : Input();
    return _ra_read_item(&src, (STRPTR)name, maxchars, NULL);
}

LONG _dos_StrToLong ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                         register CONST_STRPTR string __asm("d1"),
                                                         register LONG * value __asm("d2"))
{
    /* AmigaOS 3.1 (reference-verified, Tests/Probes/dos/argparse): skips
     * blanks and tabs, takes an optional '-' (not '+'), converts digits up
     * to the first non-digit and returns the number of characters used
     * (blanks and sign included), or -1 without digits.  *value is 0 on
     * failure.  A digit that would carry out of 32 bits ends the number
     * (left at the partial product value * 8). */
    CONST_STRPTR p = string;
    BOOL negative = FALSE;
    ULONG v = 0;
    LONG digits = 0;

    DPRINTF (LOG_DEBUG, "_dos: StrToLong() called, string='%s'\n", STRORNULL(string));

    if (!string || !value)
        return -1;

    while (*p == ' ' || *p == '\t')
        p++;
    if (*p == '-')
    {
        negative = TRUE;
        p++;
    }
    while (*p >= '0' && *p <= '9')
    {
        ULONG v8 = v << 3, v2 = v << 1, sum = v8 + v2, next = sum + (ULONG)(*p - '0');
        if (v > 0x1FFFFFFFUL || sum < v8 || next < sum)
        {
            v = v8;
            break;
        }
        v = next;
        digits++;
        p++;
    }

    if (!digits)
    {
        *value = 0;
        return -1;
    }

    *value = negative ? -(LONG)v : (LONG)v;
    return (LONG)(p - string);
}

/*
 * MatchFirst()/MatchNext()/MatchEnd() (AmigaOS 3.1 behaviour, verified with
 * Tests/Probes/dos/patterns):
 *  - every path component may hold wildcards ("#?/#?.c" walks all
 *    subdirectories); one AChain per directory level, ap_Current is the
 *    level whose directory holds the reported object;
 *  - a pattern without wildcards names one object, reported with the name
 *    as typed (case preserved); a missing object fails with its IoErr()
 *    (ERROR_OBJECT_NOT_FOUND);
 *  - ap_Buf receives the directory part of the pattern as typed plus the
 *    names found below it;
 *  - an application that sets APF_DODIR after a directory match makes
 *    MatchNext() enter it (with the last component's pattern); when that
 *    directory is exhausted it is reported again with APF_DIDDIR set.
 */
#define MATCH_PATHMAX 256

struct lxa_match_level
{
    struct AChain  ac;              /* public part (an_String unused) */
    UBYTE          pad[4];
    UBYTE          token[128];      /* parsed pattern of this level */
    UBYTE          path[MATCH_PATHMAX]; /* directory part as reported in ap_Buf */
    WORD           comp;            /* index of the pattern component */
    BOOL           entered;         /* entered through APF_DODIR */
};

struct lxa_match_root
{
    struct lxa_match_level lv;      /* level 0 */
    UBYTE  comps[8][108];           /* pattern components (source form) */
    WORD   ncomps;
};

static struct lxa_match_root *match_root(struct AnchorPath *ap)
{
    return (struct lxa_match_root *)ap->ap_Base;
}

static void match_set_buf(struct AnchorPath *ap, const UBYTE *path, CONST_STRPTR name)
{
    LONG n = 0, max = ap->ap_Strlen;
    if (max <= 0)
        return;
    while (*path && n < max - 1)
        ap->ap_Buf[n++] = *path++;
    while (name && *name && n < max - 1)
        ap->ap_Buf[n++] = *name++;
    ap->ap_Buf[n] = '\0';
}

static struct lxa_match_level *match_push(struct DosLibrary *DOSBase, struct AnchorPath *ap,
                                          struct lxa_match_level *parent, CONST_STRPTR name, WORD comp)
{
    struct lxa_match_root *root = match_root(ap);
    struct lxa_match_level *lv = AllocVec(sizeof(*lv), MEMF_PUBLIC | MEMF_CLEAR);
    BPTR old;
    LONG n = 0;
    const UBYTE *s;

    if (!lv)
    {
        ap->ap_Flags |= APF_NOMEMERR;
        return NULL;
    }
    old = CurrentDir(parent->ac.an_Lock);
    lv->ac.an_Lock = Lock(name, SHARED_LOCK);
    CurrentDir(old);
    if (!lv->ac.an_Lock || !Examine(lv->ac.an_Lock, &lv->ac.an_Info))
    {
        if (lv->ac.an_Lock)
            UnLock(lv->ac.an_Lock);
        FreeVec(lv);
        return NULL;
    }
    lv->ac.an_Flags = DDF_ExaminedBit | DDF_PatternBit;
    lv->comp = comp;
    ParsePatternNoCase((CONST_STRPTR)root->comps[comp], (STRPTR)lv->token, sizeof(lv->token));
    for (s = parent->path; *s && n < MATCH_PATHMAX - 2; s++)
        lv->path[n++] = *s;
    for (s = (const UBYTE *)name; *s && n < MATCH_PATHMAX - 2; s++)
        lv->path[n++] = *s;
    lv->path[n++] = '/';
    lv->path[n] = '\0';

    lv->ac.an_Parent = &parent->ac;
    parent->ac.an_Child = &lv->ac;
    ap->ap_Last = &lv->ac;
    ap->ap_Flags |= APF_DirChanged;
    return lv;
}

LONG _dos_MatchFirst ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR pat __asm("d1"),
                                                        register struct AnchorPath * anchor __asm("d2"))
{
    struct lxa_match_root *root;
    const UBYTE *p, *first_wild_comp = NULL, *comp_start;
    UBYTE tok[256];
    LONG err;

    DPRINTF (LOG_DEBUG, "_dos: MatchFirst() called, pat='%s', anchor=0x%08lx\n",
             pat ? (char *)pat : "NULL", anchor);

    if (!pat || !anchor)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return ERROR_REQUIRED_ARG_MISSING;
    }

    anchor->ap_Base = NULL;
    anchor->ap_Last = NULL;
    anchor->ap_FoundBreak = 0;
    anchor->ap_Flags &= ~(APF_ITSWILD | APF_DODIR | APF_DIDDIR | APF_NOMEMERR | APF_DirChanged);

    root = AllocVec(sizeof(*root), MEMF_PUBLIC | MEMF_CLEAR);
    if (!root)
    {
        anchor->ap_Flags |= APF_NOMEMERR;
        SetIoErr(ERROR_NO_FREE_STORE);
        return ERROR_NO_FREE_STORE;
    }
    anchor->ap_Base = &root->lv.ac;
    anchor->ap_Last = &root->lv.ac;

    /* the first component that holds a wildcard; everything before it is
     * the fixed directory part */
    p = (const UBYTE *)pat;
    for (comp_start = p; *comp_start && *comp_start != ':'; comp_start++)
        ;
    comp_start = *comp_start ? comp_start + 1 : p;
    for (p = comp_start; ; p++)
    {
        if (*p == '/' || !*p)
        {
            LONG len = p - comp_start, i;
            if (len > 0 && len < (LONG)sizeof(tok) / 2 - 2)
            {
                for (i = 0; i < len; i++)
                    tok[i] = comp_start[i];
                tok[len] = 0;
                if (ParsePatternNoCase((CONST_STRPTR)tok, (STRPTR)tok + 128, 128) > 0)
                {
                    first_wild_comp = comp_start;
                    break;
                }
            }
            if (!*p)
                break;
            comp_start = p + 1;
        }
    }

    if (!first_wild_comp)
    {
        /* one object, reported as typed */
        LONG len = strlen((const char *)pat), dl;
        const UBYTE *fp = (const UBYTE *)FilePart(pat);
        BPTR obj = Lock(pat, SHARED_LOCK);
        if (!obj)
        {
            err = IoErr();
            if (!err)
                err = ERROR_OBJECT_NOT_FOUND;
            MatchEnd(anchor);
            SetIoErr(err);
            return err;
        }
        if (!Examine(obj, &anchor->ap_Info))
        {
            err = IoErr();
            UnLock(obj);
            MatchEnd(anchor);
            SetIoErr(err);
            return err;
        }
        root->lv.ac.an_Lock = ParentDir(obj);
        UnLock(obj);
        CopyMem(&anchor->ap_Info, &root->lv.ac.an_Info, sizeof(struct FileInfoBlock));
        root->lv.ac.an_Flags = DDF_Single | DDF_Completed;
        dl = fp - (const UBYTE *)pat;
        if (dl > MATCH_PATHMAX - 1)
            dl = MATCH_PATHMAX - 1;
        CopyMem((APTR)pat, root->lv.path, dl);
        root->lv.path[dl] = 0;
        match_set_buf(anchor, (const UBYTE *)"", pat);
        (void)len;
        SetIoErr(0);
        return 0;
    }

    /* components from the first wild one on */
    {
        const UBYTE *c = first_wild_comp;
        LONG dl = first_wild_comp - (const UBYTE *)pat;
        root->ncomps = 0;
        while (root->ncomps < 8)
        {
            LONG n = 0;
            while (*c && *c != '/' && n < 107)
                root->comps[root->ncomps][n++] = *c++;
            root->comps[root->ncomps][n] = 0;
            root->ncomps++;
            if (*c != '/')
                break;
            c++;
        }
        if (dl > MATCH_PATHMAX - 1)
            dl = MATCH_PATHMAX - 1;
        CopyMem((APTR)pat, root->lv.path, dl);
        root->lv.path[dl] = 0;
    }

    /* lock the fixed directory part */
    {
        UBYTE dir[MATCH_PATHMAX];
        LONG dl = strlen((const char *)root->lv.path);
        CopyMem(root->lv.path, dir, dl + 1);
        if (dl > 0 && dir[dl - 1] == '/' && (dl < 2 || (dir[dl - 2] != '/' && dir[dl - 2] != ':')))
            dir[dl - 1] = 0;
        root->lv.ac.an_Lock = Lock((CONST_STRPTR)dir, SHARED_LOCK);
    }
    if (!root->lv.ac.an_Lock || !Examine(root->lv.ac.an_Lock, &root->lv.ac.an_Info))
    {
        err = IoErr();
        if (!err)
            err = ERROR_OBJECT_NOT_FOUND;
        MatchEnd(anchor);
        SetIoErr(err);
        return err;
    }
    root->lv.ac.an_Flags = DDF_ExaminedBit | DDF_PatternBit;
    root->lv.comp = 0;
    ParsePatternNoCase((CONST_STRPTR)root->comps[0], (STRPTR)root->lv.token, sizeof(root->lv.token));
    anchor->ap_Flags |= APF_ITSWILD;

    return MatchNext(anchor);
}

LONG _dos_MatchNext ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct AnchorPath * anchor __asm("d1"))
{
    struct lxa_match_root *root;
    struct lxa_match_level *cur;

    DPRINTF (LOG_DEBUG, "_dos: MatchNext() called, anchor=0x%08lx\n", anchor);

    if (!anchor || !anchor->ap_Last)
    {
        SetIoErr(ERROR_NO_MORE_ENTRIES);
        return ERROR_NO_MORE_ENTRIES;
    }
    root = match_root(anchor);
    cur = (struct lxa_match_level *)anchor->ap_Last;
    anchor->ap_Flags &= ~APF_DirChanged;

    /* the application asked to enter the directory just reported */
    if ((anchor->ap_Flags & APF_DODIR) && !(anchor->ap_Flags & APF_DIDDIR) &&
        anchor->ap_Info.fib_DirEntryType > 0 && !(cur->ac.an_Flags & DDF_Single))
    {
        struct lxa_match_level *child;
        anchor->ap_Flags &= ~APF_DODIR;
        child = match_push(DOSBase, anchor, cur, (CONST_STRPTR)cur->ac.an_Info.fib_FileName, cur->comp);
        if (child)
        {
            child->entered = TRUE;
            cur = child;
        }
    }
    anchor->ap_Flags &= ~(APF_DODIR | APF_DIDDIR);

    for (;;)
    {
        if (anchor->ap_BreakBits)
        {
            LONG sigs = CheckSignal(anchor->ap_BreakBits);
            if (sigs)
            {
                anchor->ap_FoundBreak = sigs;
                SetIoErr(ERROR_BREAK);
                return ERROR_BREAK;
            }
        }

        if ((cur->ac.an_Flags & DDF_Single) || !ExNext(cur->ac.an_Lock, &cur->ac.an_Info))
        {
            struct lxa_match_level *parent = (struct lxa_match_level *)cur->ac.an_Parent;
            BOOL entered = cur->entered;

            if (!parent)
            {
                SetIoErr(ERROR_NO_MORE_ENTRIES);
                return ERROR_NO_MORE_ENTRIES;
            }
            parent->ac.an_Child = NULL;
            UnLock(cur->ac.an_Lock);
            FreeVec(cur);
            cur = parent;
            anchor->ap_Last = &cur->ac;
            anchor->ap_Flags |= APF_DirChanged;
            if (entered)
            {
                /* report the directory again on the way out */
                CopyMem(&cur->ac.an_Info, &anchor->ap_Info, sizeof(struct FileInfoBlock));
                match_set_buf(anchor, cur->path, (CONST_STRPTR)cur->ac.an_Info.fib_FileName);
                anchor->ap_Flags |= APF_DIDDIR;
                SetIoErr(0);
                return 0;
            }
            continue;
        }

        if (!MatchPatternNoCase((CONST_STRPTR)cur->token, (STRPTR)cur->ac.an_Info.fib_FileName))
            continue;

        if (cur->comp < root->ncomps - 1 && !cur->entered)
        {
            /* an intermediate component: descend into matching directories */
            if (cur->ac.an_Info.fib_DirEntryType > 0)
            {
                struct lxa_match_level *child =
                    match_push(DOSBase, anchor, cur, (CONST_STRPTR)cur->ac.an_Info.fib_FileName, cur->comp + 1);
                if (child)
                    cur = child;
            }
            continue;
        }

        CopyMem(&cur->ac.an_Info, &anchor->ap_Info, sizeof(struct FileInfoBlock));
        match_set_buf(anchor, cur->path, (CONST_STRPTR)cur->ac.an_Info.fib_FileName);
        SetIoErr(0);
        return 0;
    }
}

VOID _dos_MatchEnd ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct AnchorPath * anchor __asm("d1"))
{
    struct AChain *ac, *next;

    DPRINTF (LOG_DEBUG, "_dos: MatchEnd() called, anchor=0x%08lx\n", anchor);

    if (!anchor)
        return;

    for (ac = anchor->ap_Base; ac; ac = next)
    {
        next = ac->an_Child;
        if (ac->an_Lock)
            UnLock(ac->an_Lock);
        FreeVec(ac);
    }
    anchor->ap_Base = NULL;
    anchor->ap_Last = NULL;
}

/*
 * Pattern Matching Implementation for AmigaDOS compatibility
 * 
 * AmigaDOS pattern syntax:
 *   ?      - matches any single character
 *   #      - wildcard multiplier (zero or more of next char/wildcard)
 *   #?     - matches any sequence of characters (like "*" in other systems)
 *   %      - escape character (treat next char literally)
 *   ''     - quote characters (treat everything inside literally)
 *   [abc]  - character class (matches any character in brackets)
 *   [a-z]  - character range (matches any character in range)
 *   [~abc] - negated character class (matches any character NOT in brackets)
 */

/* Helper to convert character to lowercase (for case-insensitive matching) */
static UBYTE _to_lower(UBYTE c)
{
    if (c >= 'A' && c <= 'Z')
        return c + ('a' - 'A');
    return c;
}

/*
 * AmigaDOS pattern matcher over the token form lxa_dos_parse_pattern()
 * stores (the source pattern, literal '*' escaped).  Behaviour verified
 * on AmigaOS 3.1 (Tests/Probes/dos/patterns):
 *   ?        one character
 *   #x       zero or more of the element x (character, ?, [class], (group))
 *   ~        the rest of the (sub)pattern must NOT match ("~a#?" = every
 *            name that does not start with "a")
 *   (a|b)    alternatives, may be empty
 *   [a-z]    class, [~...] negated
 *   %        the empty string
 *   'x       x literally
 *   *        like #? (only present unescaped when RNF_WILDSTAR is set)
 * Segments are bounded by end pointers, so groups and repetitions need no
 * temporary copies.
 */
static BOOL _pm(const UBYTE *p, const UBYTE *pe, const UBYTE *s, const UBYTE *se, BOOL nc);

static UBYTE _pm_fold(UBYTE c, BOOL nc)
{
    return nc ? _to_lower(c) : c;
}

/* end of the group starting at p ('('), or pe if unbalanced */
static const UBYTE *_pm_group_end(const UBYTE *p, const UBYTE *pe)
{
    LONG depth = 0;
    while (p < pe)
    {
        if (*p == '\'' && p + 1 < pe)
            p++;
        else if (*p == '[')
        {
            while (p < pe && *p != ']')
                p++;
        }
        else if (*p == '(')
            depth++;
        else if (*p == ')' && --depth == 0)
            return p;
        p++;
    }
    return pe;
}

/* end of the single element starting at p */
static const UBYTE *_pm_elem_end(const UBYTE *p, const UBYTE *pe)
{
    if (p >= pe)
        return pe;
    switch (*p)
    {
        case '\'':
            return p + 2 <= pe ? p + 2 : pe;
        case '[':
            while (p < pe && *p != ']')
                p++;
            return p < pe ? p + 1 : pe;
        case '(':
        {
            const UBYTE *e = _pm_group_end(p, pe);
            return e < pe ? e + 1 : pe;
        }
        case '#':
            return _pm_elem_end(p + 1, pe);
    }
    return p + 1;
}

/* does the class at p ('[') contain c? */
static BOOL _pm_class(const UBYTE *p, const UBYTE *pe, UBYTE c, BOOL nc)
{
    BOOL neg = FALSE, found = FALSE;
    UBYTE tc = _pm_fold(c, nc);

    p++;
    if (p < pe && *p == '~')
    {
        neg = TRUE;
        p++;
    }
    while (p < pe && *p != ']')
    {
        UBYTE a = _pm_fold(*p, nc);
        if (p + 2 < pe && p[1] == '-' && p[2] != ']')
        {
            UBYTE b = _pm_fold(p[2], nc);
            if (a > b)
            {
                UBYTE t = a;
                a = b;
                b = t;
            }
            if (tc >= a && tc <= b)
                found = TRUE;
            p += 3;
        }
        else
        {
            if (tc == a)
                found = TRUE;
            p++;
        }
    }
    return neg ? !found : found;
}

static BOOL _pm(const UBYTE *p, const UBYTE *pe, const UBYTE *s, const UBYTE *se, BOOL nc)
{
    while (p < pe)
    {
        switch (*p)
        {
            case '?':
                if (s >= se)
                    return FALSE;
                p++;
                s++;
                break;

            case '%':
                p++;
                break;

            case '~':
                return !_pm(p + 1, pe, s, se, nc);

            case '*':
            case '#':
            {
                const UBYTE *t, *te, *m;
                if (*p == '*')
                {
                    t = (const UBYTE *)"?";
                    te = t + 1;
                }
                else
                {
                    t = p + 1;
                    te = _pm_elem_end(t, pe);
                    if (t >= pe)
                        return FALSE;
                }
                /* zero repetitions, or one non-empty repetition and again */
                if (_pm(*p == '*' ? p + 1 : te, pe, s, se, nc))
                    return TRUE;
                for (m = s + 1; m <= se; m++)
                    if (_pm(t, te, s, m, nc) && _pm(p, pe, m, se, nc))
                        return TRUE;
                return FALSE;
            }

            case '(':
            {
                const UBYTE *ge = _pm_group_end(p, pe), *b = p + 1, *q, *m;
                LONG depth = 0;
                if (ge >= pe)
                    return FALSE;
                for (q = b; ; q++)
                {
                    if (q < ge)
                    {
                        if (*q == '\'' && q + 1 < ge)
                        {
                            q++;
                            continue;
                        }
                        if (*q == '[')
                        {
                            while (q < ge && *q != ']')
                                q++;
                            continue;
                        }
                        if (*q == '(')
                            depth++;
                        else if (*q == ')')
                            depth--;
                    }
                    if (q == ge || (*q == '|' && depth == 0))
                    {
                        for (m = s; m <= se; m++)
                            if (_pm(b, q, s, m, nc) && _pm(ge + 1, pe, m, se, nc))
                                return TRUE;
                        if (q == ge)
                            return FALSE;
                        b = q + 1;
                    }
                }
            }

            case '[':
                if (s >= se || !_pm_class(p, pe, *s, nc))
                    return FALSE;
                p = _pm_elem_end(p, pe);
                s++;
                break;

            case '\'':
                if (p + 1 < pe)
                    p++;
                /* fall through: literal */
            default:
                if (s >= se || _pm_fold(*s, nc) != _pm_fold(*p, nc))
                    return FALSE;
                p++;
                s++;
                break;
        }
    }
    return s == se;
}

static BOOL _match_pattern_internal(const UBYTE *pat, const UBYTE *str)
{
    return _pm(pat, pat + strlen((const char *)pat), str, str + strlen((const char *)str), FALSE);
}

static BOOL _match_pattern_internal_nocase(const UBYTE *pat, const UBYTE *str)
{
    return _pm(pat, pat + strlen((const char *)pat), str, str + strlen((const char *)str), TRUE);
}

/*
 * ParsePattern()/ParsePatternNoCase() (AmigaOS 3.1 semantics, verified on the
 * reference machine):
 *   returns 1 if the pattern contains wildcards, 0 if not, -1 on error
 *   (IoErr ERROR_LINE_TOO_LONG: buffer too small, ERROR_BAD_TEMPLATE:
 *   unbalanced parentheses, '|' outside a group, unterminated '[').
 *   '*' is a wildcard only when RNF_WILDSTAR is set in the RootNode;
 *   "'" escapes the next character (and counts as "wild"); '%' (the empty
 *   string) does not.
 * The parsed form lxa stores is the source pattern with a literal '*'
 * escaped, which the internal matcher understands.
 */
static LONG lxa_dos_parse_pattern(struct DosLibrary *DOSBase, CONST_STRPTR pat,
                                  UBYTE *buf, LONG buflen)
{
    const UBYTE *p = (const UBYTE *)pat;
    BOOL wildstar = FALSE;
    BOOL wild = FALSE;
    LONG depth = 0;
    LONG tokens = 0;
    LONG out = 0;

    if (!pat || !buf || buflen <= 0)
    {
        SetIoErr(ERROR_LINE_TOO_LONG);
        return -1;
    }

    if (DOSBase && DOSBase->dl_Root &&
        (((struct RootNode *)DOSBase->dl_Root)->rn_Flags & RNF_WILDSTAR))
        wildstar = TRUE;

    /* syntax check and size of the token form */
    while (*p)
    {
        switch (*p)
        {
            case '\'':
                wild = TRUE;
                if (p[1])
                    p++;
                break;
            case '#':
                wild = TRUE;
                if (p[1] == '?')
                    p++;
                break;
            case '?':
            case '~':
                wild = TRUE;
                break;
            case '*':
                if (wildstar)
                    wild = TRUE;
                break;
            case '(':
                wild = TRUE;
                depth++;
                break;
            case ')':
                if (--depth < 0)
                {
                    SetIoErr(ERROR_BAD_TEMPLATE);
                    return -1;
                }
                break;
            case '|':
                if (depth == 0)
                {
                    SetIoErr(ERROR_BAD_TEMPLATE);
                    return -1;
                }
                break;
            case '[':
                wild = TRUE;
                while (*p && *p != ']')
                    p++;
                if (!*p)
                {
                    SetIoErr(ERROR_BAD_TEMPLATE);
                    return -1;
                }
                break;
        }
        tokens++;
        p++;
    }

    if (depth != 0)
    {
        SetIoErr(ERROR_BAD_TEMPLATE);
        return -1;
    }

    /* token form + end marker + terminator */
    if (tokens + 2 > buflen)
    {
        SetIoErr(ERROR_LINE_TOO_LONG);
        return -1;
    }

    for (p = (const UBYTE *)pat; *p; p++)
    {
        if (*p == '*' && !wildstar)
        {
            if (out + 2 >= buflen)
            {
                SetIoErr(ERROR_LINE_TOO_LONG);
                return -1;
            }
            buf[out++] = '\'';
        }
        if (out + 1 >= buflen)
        {
            SetIoErr(ERROR_LINE_TOO_LONG);
            return -1;
        }
        buf[out++] = *p;
    }
    buf[out] = '\0';

    return wild ? 1 : 0;
}

LONG _dos_ParsePattern ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                         register CONST_STRPTR pat __asm("d1"),
                                                         register STRPTR buf __asm("d2"),
                                                         register LONG buflen __asm("d3"))
{
    DPRINTF (LOG_DEBUG, "_dos: ParsePattern() called, pat='%s'\n", pat ? pat : (CONST_STRPTR)"NULL");

    return lxa_dos_parse_pattern(DOSBase, pat, (UBYTE *)buf, buflen);
}

LONG _dos_MatchPattern ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                         register CONST_STRPTR pat __asm("d1"),
                                                         register STRPTR str __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: MatchPattern() called, pat='%s', str='%s'\n", 
             pat ? pat : (CONST_STRPTR)"NULL", str ? str : (STRPTR)"NULL");
    
    if (!pat || !str)
        return FALSE;
    
    /* Empty pattern matches empty string only */
    if (pat[0] == '\0')
        return (str[0] == '\0');
    
    return _match_pattern_internal((const UBYTE *)pat, (const UBYTE *)str);
}

VOID _dos_private3 ( register struct DosLibrary * __dos_a6 __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_dos", "private3");
}

VOID _dos_FreeArgs ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                         register struct RDArgs * args __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: FreeArgs() called, args=0x%08lx\n", args);

    if (!args)
        return;

    /* Free all allocations tracked in RDA_DAList */
    DANode *node = (DANode *)args->RDA_DAList;
    while (node) {
        DANode *next = node->next;
        if (node->memory) {
            FreeVec(node->memory);
        }
        FreeVec(node);
        node = next;
    }
    args->RDA_DAList = 0;

    /* Free if allocated by ReadArgs */
    if (args->RDA_Flags & RDAF_ALLOCATED_BY_READARGS) {
        FreeVec(args);
    }
}

VOID _dos_private4 ( register struct DosLibrary * __dos_a6 __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_dos", "private4");
}

STRPTR _dos_FilePart ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR path __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: FilePart() called, path='%s'\n", STRORNULL(path));
    
    if (!path)
        return (STRPTR)path;  /* Return NULL for NULL input */
    
    /* AmigaOS 3.1 (reference-verified, Tests/Probes/dos/paths): the name
     * starts after the last '/', or else after the first ':' ("a:b:c" ->
     * "b:c"), or else at the start. */
    CONST_STRPTR last_slash = NULL, first_colon = NULL, p;

    for (p = path; *p; p++)
    {
        if (*p == '/')
            last_slash = p;
        else if (*p == ':' && !first_colon)
            first_colon = p;
    }

    if (last_slash)
        return (STRPTR)(last_slash + 1);
    if (first_colon)
        return (STRPTR)(first_colon + 1);
    return (STRPTR)path;
}

STRPTR _dos_PathPart ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR path __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: PathPart() called, path='%s'\n", STRORNULL(path));
    
    if (!path)
        return (STRPTR)path;  /* Return NULL for NULL input */
    
    /* AmigaOS 3.1 (reference-verified, Tests/Probes/dos/paths): PathPart
     * points at the '/' that separates the name, but a '/' that is itself
     * a parent reference (at the start, after ':' or after another '/')
     * belongs to the path: "dir/file" -> "/file", "dir//file" -> "file",
     * "/file" -> "file". */
    STRPTR fp = FilePart(path);

    if (fp > (STRPTR)path && fp[-1] == '/')
    {
        if (fp - 1 == (STRPTR)path || fp[-2] == '/' || fp[-2] == ':')
            return fp;
        return fp - 1;
    }
    return fp;
}

LONG _dos_AddPart ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register STRPTR dirname __asm("d1"),
                                                        register CONST_STRPTR filename __asm("d2"),
                                                        register ULONG size __asm("d3"))
{
    DPRINTF (LOG_DEBUG, "_dos: AddPart() called, dirname='%s', filename='%s', size=%lu\n", 
             STRORNULL(dirname), STRORNULL(filename), size);
    
    if (!dirname || !filename || size == 0)
    {
        SetIoErr(ERROR_BAD_NUMBER);
        return FALSE;
    }
    
    /* Find end of dirname */
    STRPTR p = dirname;
    ULONG dirlen = 0;
    while (*p)
    {
        p++;
        dirlen++;
    }
    
    /* Find length of filename */
    CONST_STRPTR f = filename;
    ULONG filelen = 0;
    while (*f)
    {
        f++;
        filelen++;
    }
    
    /* A filename with a volume or root part (':') replaces dirname
     * (AmigaOS 3.1, reference-verified) */
    for (f = filename; *f; f++)
    {
        if (*f == ':')
        {
            if (filelen + 1 > size)
            {
                SetIoErr(ERROR_LINE_TOO_LONG);
                return FALSE;
            }
            for (f = filename, p = dirname; (*p++ = *f++) != 0;)
                ;
            return TRUE;
        }
    }

    /* Determine if we need to add a separator */
    BOOL need_sep = FALSE;
    if (dirlen > 0)
    {
        UBYTE last_char = dirname[dirlen - 1];
        /* Don't add separator if dirname already ends with '/' or ':' */
        if (last_char != '/' && last_char != ':')
            need_sep = TRUE;
    }
    
    /* Check if result fits in buffer */
    ULONG total = dirlen + (need_sep ? 1 : 0) + filelen + 1;  /* +1 for null terminator */
    if (total > size)
    {
        SetIoErr(ERROR_LINE_TOO_LONG);
        return FALSE;
    }
    
    /* Append separator if needed */
    if (need_sep)
    {
        dirname[dirlen] = '/';
        dirlen++;
    }
    
    /* Append filename */
    f = filename;
    while (*f)
    {
        dirname[dirlen++] = *f++;
    }
    dirname[dirlen] = '\0';
    
    DPRINTF (LOG_DEBUG, "_dos: AddPart() result='%s'\n", dirname);
    return TRUE;
}

LONG _dos_StartNotify ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct NotifyRequest * notify __asm("d1"))
{
    char resolved_name[256];
    const char *name_to_use;

    if (!notify || !notify->nr_Name)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return FALSE;
    }

    if (!(notify->nr_Flags & (NRF_SEND_MESSAGE | NRF_SEND_SIGNAL)))
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return FALSE;
    }

    notify->nr_MsgCount = 0;
    notify->nr_Handler = NULL;
    notify->nr_FullName = NULL;

    name_to_use = resolve_amiga_path((const char *)notify->nr_Name, resolved_name);

    if (notify->nr_Flags & NRF_SEND_MESSAGE)
    {
        if (!notify->nr_stuff.nr_Msg.nr_Port)
        {
            SetIoErr(ERROR_REQUIRED_ARG_MISSING);
            return FALSE;
        }
    }
    else if (!notify->nr_stuff.nr_Signal.nr_Task)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return FALSE;
    }

    notify->nr_FullName = AllocVec(strlen(name_to_use) + 1, MEMF_PUBLIC);
    if (!notify->nr_FullName)
    {
        SetIoErr(ERROR_NO_FREE_STORE);
        return FALSE;
    }

    strcpy((char *)notify->nr_FullName, name_to_use);

    if (!emucall3(EMU_CALL_DOS_NOTIFY_START, (ULONG)notify, (ULONG)notify->nr_FullName, notify->nr_Flags))
    {
        FreeVec(notify->nr_FullName);
        notify->nr_FullName = NULL;
        SetIoErr(ERROR_NO_FREE_STORE);
        return FALSE;
    }

    notify->nr_Handler = (struct MsgPort *)DOSBase;
    notify->nr_Flags |= NRF_MAGIC;
    SetIoErr(0);
    return TRUE;
}

VOID _dos_EndNotify ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct NotifyRequest * notify __asm("d1"))
{
    if (!notify)
        return;

    emucall1(EMU_CALL_DOS_NOTIFY_END, (ULONG)notify);

    if (notify->nr_FullName)
    {
        FreeVec(notify->nr_FullName);
        notify->nr_FullName = NULL;
    }

    notify->nr_Handler = NULL;
    notify->nr_MsgCount = 0;
    notify->nr_Flags &= ~NRF_MAGIC;
}

static BOOL lxa_dos_is_host_console(BPTR file)
{
    struct FileHandle *fh = (struct FileHandle *)BADDR(file);

    return fh && fh->fh_Func3 == FILE_KIND_CONSOLE;
}

/* Ctrl-C at the terminal: a break for the CLI processes that use it, as
 * from a 3.1 console window.  What was started with Run has NIL:. */
static VOID lxa_dos_break(void)
{
    struct RootNode *root = DOSBase ? DOSBase->dl_Root : NULL;
    ULONG *tasks = root ? (ULONG *)BADDR(root->rn_TaskArray) : NULL;
    ULONG i;

    for (i = 1; tasks && i <= tasks[0]; i++)
    {
        struct Process *p;
        struct CommandLineInterface *cli;

        if (!tasks[i])
            continue;
        p = (struct Process *)(tasks[i] - (ULONG)&((struct Process *)0)->pr_MsgPort);
        cli = (struct CommandLineInterface *)BADDR(p->pr_CLI);
        if (lxa_dos_is_host_console(p->pr_CIS) || lxa_dos_is_host_console(p->pr_COS) ||
            /* a command whose input and output the shell has redirected */
            (cli && lxa_dos_is_host_console(cli->cli_StandardInput)))
            Signal(&p->pr_Task, SIGBREAKF_CTRL_C);
    }
}

VOID _dos_NotifyVBlankHook(void)
{
    struct NotifyRequest *notify;

    while ((notify = (struct NotifyRequest *)emucall0(EMU_CALL_DOS_NOTIFY_POLL)) != NULL)
    {
        if ((ULONG)notify == LXA_NOTIFY_BREAK)
        {
            lxa_dos_break();
            continue;
        }
        if (notify->nr_Flags & NRF_SEND_MESSAGE)
        {
            struct NotifyMessage *msg = (struct NotifyMessage *)AllocMem(sizeof(struct NotifyMessage), MEMF_PUBLIC | MEMF_CLEAR);
            if (!msg)
                continue;

            msg->nm_ExecMessage.mn_Length = sizeof(struct NotifyMessage);
            msg->nm_ExecMessage.mn_ReplyPort = NULL;
            msg->nm_Class = NOTIFY_CLASS;
            msg->nm_Code = NOTIFY_CODE;
            msg->nm_NReq = notify;
            notify->nr_MsgCount++;
            PutMsg(notify->nr_stuff.nr_Msg.nr_Port, (struct Message *)msg);
        }
        else if (notify->nr_Flags & NRF_SEND_SIGNAL)
        {
            Signal((struct Task *)notify->nr_stuff.nr_Signal.nr_Task,
                   1UL << notify->nr_stuff.nr_Signal.nr_SignalNum);
        }
    }
}

LONG _dos_SetVar ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register CONST_STRPTR buffer __asm("d2"),
                                                        register LONG size __asm("d3"),
                                                        register LONG flags __asm("d4"))
{
    size = (LONG)(WORD)size; /* sign-extend: GCC m68k move.w workaround */
    flags = (LONG)(WORD)flags;

    DPRINTF(LOG_DEBUG, "_dos: SetVar() name='%s', buffer=0x%08lx, size=%ld, flags=0x%lx\n", 
            name, buffer, size, flags);
    
    /* If size is -1, treat buffer as null-terminated string */
    if (size < 0)
    {
        size = 0;
        if (buffer)
        {
            CONST_STRPTR p = buffer;
            while (*p++) size++;
        }
    }
    
    /* Get the variable type */
    UBYTE varType = flags & 0xFF;  /* LV_VAR or LV_ALIAS */
    
    /* Handle global variables (ENV:) */
    if (!(flags & GVF_LOCAL_ONLY))
    {
        /* For global variables, create/update a file in ENV: */
        char envPath[256];
        char *p = envPath;
        const char *src = "ENV:";
        while (*src) *p++ = *src++;
        src = (const char *)name;
        while (*src && p < envPath + 250) *p++ = *src++;
        *p = '\0';
        
        BPTR fh = Open((STRPTR)envPath, MODE_NEWFILE);
        if (fh)
        {
            if (buffer && size > 0)
            {
                Write(fh, (APTR)buffer, size);
            }
            Close(fh);
            DPRINTF(LOG_DEBUG, "_dos: SetVar() wrote to %s\n", envPath);
            
            /* Also save to ENVARC: if GVF_SAVE_VAR is set */
            if (flags & GVF_SAVE_VAR)
            {
                p = envPath;
                src = "ENVARC:";
                while (*src) *p++ = *src++;
                src = (const char *)name;
                while (*src && p < envPath + 250) *p++ = *src++;
                *p = '\0';
                
                fh = Open((STRPTR)envPath, MODE_NEWFILE);
                if (fh)
                {
                    if (buffer && size > 0)
                    {
                        Write(fh, (APTR)buffer, size);
                    }
                    Close(fh);
                    DPRINTF(LOG_DEBUG, "_dos: SetVar() wrote to %s\n", envPath);
                }
            }
        }
        else
        {
            DPRINTF(LOG_DEBUG, "_dos: SetVar() failed to open %s\n", envPath);
        }
        
        /* If only global, we're done */
        if (flags & GVF_GLOBAL_ONLY)
            return DOSTRUE;
    }
    
    /* Handle local variables */
    struct Process *proc = (struct Process *)FindTask(NULL);
    if (!IS_PROCESS(proc))
    {
        DPRINTF(LOG_DEBUG, "_dos: SetVar() not a process\n");
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return FALSE;
    }
    
    /* Find existing variable */
    struct LocalVar *lv = _dos_FindVar(DOSBase, name, varType);
    
    if (lv)
    {
        /* Update existing variable - free old value */
        if (lv->lv_Value)
        {
            FreeMem(lv->lv_Value, lv->lv_Len + 1);
        }
    }
    else
    {
        /* Create new variable */
        LONG nameLen = 0;
        CONST_STRPTR p = name;
        while (*p++) nameLen++;
        nameLen++;  /* Include null terminator */
        
        lv = (struct LocalVar *)AllocMem(sizeof(struct LocalVar), MEMF_CLEAR | MEMF_PUBLIC);
        if (!lv)
        {
            SetIoErr(ERROR_NO_FREE_STORE);
            return FALSE;
        }
        
        lv->lv_Node.ln_Name = (char *)AllocMem(nameLen, MEMF_PUBLIC);
        if (!lv->lv_Node.ln_Name)
        {
            FreeMem(lv, sizeof(struct LocalVar));
            SetIoErr(ERROR_NO_FREE_STORE);
            return FALSE;
        }
        
        /* Copy name */
        char *dst = lv->lv_Node.ln_Name;
        p = name;
        while (*p) *dst++ = *p++;
        *dst = '\0';
        
        lv->lv_Node.ln_Type = varType;
        
        /* Insert into list (alphabetically) */
        struct MinList *list = &proc->pr_LocalVars;
        struct LocalVar *insertAfter = NULL;
        struct LocalVar *curr;
        
        for (curr = (struct LocalVar *)list->mlh_Head;
             curr->lv_Node.ln_Succ != NULL;
             curr = (struct LocalVar *)curr->lv_Node.ln_Succ)
        {
            /* Compare names for alphabetical ordering */
            if (curr->lv_Node.ln_Name)
            {
                CONST_STRPTR a = name;
                char *b = curr->lv_Node.ln_Name;
                while (*a && *b)
                {
                    char ca = *a, cb = *b;
                    if (ca >= 'A' && ca <= 'Z') ca += 32;
                    if (cb >= 'A' && cb <= 'Z') cb += 32;
                    if (ca < cb) break;
                    if (ca > cb) { insertAfter = curr; break; }
                    a++; b++;
                }
                if (*a == '\0' && *b != '\0') break;  /* name is shorter */
                if (*a != '\0' && *b == '\0') insertAfter = curr;  /* name is longer */
            }
        }
        
        if (insertAfter)
        {
            Insert((struct List *)list, (struct Node *)lv, (struct Node *)insertAfter);
        }
        else
        {
            AddHead((struct List *)list, (struct Node *)lv);
        }
    }
    
    lv->lv_Flags = flags & GVF_BINARY_VAR;      /* as on 3.1 (probe dos/copyvars) */

    /* Set the new value */
    if (size > 0 && buffer)
    {
        /* lv_Len is the value's length without a terminator (AmigaOS 3.1,
         * reference-verified); lxa keeps a NUL behind the value */
        LONG allocSize = size + 1;
        lv->lv_Value = (STRPTR)AllocMem(allocSize, MEMF_PUBLIC);
        if (!lv->lv_Value)
        {
            SetIoErr(ERROR_NO_FREE_STORE);
            return FALSE;
        }
        
        /* Copy value */
        STRPTR dst = lv->lv_Value;
        CONST_STRPTR src = buffer;
        LONG i;
        for (i = 0; i < size; i++)
            *dst++ = *src++;
        
        *dst = '\0';

        lv->lv_Len = size;
    }
    else
    {
        lv->lv_Value = NULL;
        lv->lv_Len = 0;
    }
    
    DPRINTF(LOG_DEBUG, "_dos: SetVar() success, lv=0x%08lx\n", lv);
    return DOSTRUE;
}

LONG _dos_GetVar ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register STRPTR buffer __asm("d2"),
                                                        register LONG size __asm("d3"),
                                                        register LONG flags __asm("d4"))
{
    /* what is copied and returned for each size and kind of value: probe dos/getvar */
    BOOL binary = (flags & GVF_BINARY_VAR) != 0;
    BOOL terminate = !(flags & GVF_DONT_NULL_TERM);
    LONG total, len;

    DPRINTF(LOG_DEBUG, "_dos: GetVar() name='%s', buffer=0x%08lx, size=%ld, flags=0x%lx\n",
            name, buffer, size, flags);

    if (!size)
    {
        SetIoErr(ERROR_BAD_NUMBER);
        return -1;
    }

    /* Try local variables first (unless GLOBAL_ONLY) */
    if (!(flags & GVF_GLOBAL_ONLY))
    {
        struct LocalVar *lv = _dos_FindVar(DOSBase, name, flags & 0xFF);
        if (lv)
        {
            const UBYTE *value = (const UBYTE *)lv->lv_Value;

            total = value ? (LONG)lv->lv_Len : 0;
            len = 0;
            if (binary)
                len = total;
            else
                while (len < total && value[len] && value[len] != '\n' && value[len] != '\r')
                    len++;
            if ((ULONG)len > (ULONG)size - 1)       /* a size below 0 is a large one */
                len = size - 1;
            CopyMem((APTR)value, buffer, len);
            if (binary && !terminate)
            {
                /* one byte more than asked for; on 3.1 behind the value's end it is
                 * whatever lies in memory there */
                buffer[len] = len < total ? value[len] : 0;
                len++;
            }
            else
                buffer[len] = '\0';     /* a text is always terminated */

            SetIoErr(total);
            return len;
        }

        /* If LOCAL_ONLY and not found, return error */
        if (flags & GVF_LOCAL_ONLY)
        {
            SetIoErr(ERROR_OBJECT_NOT_FOUND);
            return -1;
        }
    }

    /* Try global variable (ENV: file) */
    char envPath[256];
    char *p = envPath;
    const char *src = "ENV:";
    while (*src) *p++ = *src++;
    src = (const char *)name;
    while (*src && p < envPath + 250) *p++ = *src++;
    *p = '\0';

    BPTR fh = Open((STRPTR)envPath, MODE_OLDFILE);
    if (fh)
    {
        LONG got = size > 0 ? Read(fh, buffer, terminate ? size - 1 : size) : 0;

        if (got < 0)
        {
            LONG err = IoErr();

            Close(fh);
            SetIoErr(err);
            return -1;
        }
        Seek(fh, 0, OFFSET_END);
        total = Seek(fh, 0, OFFSET_CURRENT);
        Close(fh);

        if (terminate || got == 0)
            buffer[got] = '\0';
        len = got;
        if (!binary)
        {
            /* the first line feed becomes the end; what was read behind it stays */
            for (len = 0; len < got && buffer[len] != '\n'; len++)
                ;
            if (len < got)
                buffer[len] = '\0';
            for (len = 0; len < got && buffer[len]; len++)
                ;
        }
        SetIoErr(total);
        return len;
    }

    DPRINTF(LOG_DEBUG, "_dos: GetVar() not found\n");
    return -1;      /* with Open()'s error */
}

/* takes a local variable or alias out of its list */
static void lxa_dos_free_var(struct LocalVar *lv)
{
    Remove((struct Node *)lv);
    if (lv->lv_Node.ln_Name)
        FreeMem(lv->lv_Node.ln_Name, strlen(lv->lv_Node.ln_Name) + 1);
    if (lv->lv_Value)
        FreeMem(lv->lv_Value, lv->lv_Len + 1);
    FreeMem(lv, sizeof(struct LocalVar));
}

static void lxa_dos_free_vars(struct MinList *vars)
{
    while (vars->mlh_Head && vars->mlh_Head->mln_Succ)
        lxa_dos_free_var((struct LocalVar *)vars->mlh_Head);
}

/* the variables and aliases of a new process, allocated as SetVar() does it;
 * FALSE: no memory, and `to` is empty */
static BOOL lxa_dos_copy_vars(const struct MinList *from, struct MinList *to)
{
    const struct LocalVar *lv;

    for (lv = (const struct LocalVar *)from->mlh_Head; lv->lv_Node.ln_Succ;
         lv = (const struct LocalVar *)lv->lv_Node.ln_Succ)
    {
        struct LocalVar *copy = (struct LocalVar *)AllocMem(sizeof(*copy), MEMF_CLEAR | MEMF_PUBLIC);
        BOOL ok = copy != NULL;

        if (copy)
        {
            copy->lv_Node.ln_Type = lv->lv_Node.ln_Type;
            copy->lv_Flags = lv->lv_Flags;
            AddTail((struct List *)to, &copy->lv_Node);
            if (lv->lv_Node.ln_Name)
            {
                ULONG size = strlen(lv->lv_Node.ln_Name) + 1;

                copy->lv_Node.ln_Name = (char *)AllocMem(size, MEMF_PUBLIC);
                if (copy->lv_Node.ln_Name)
                    CopyMem(lv->lv_Node.ln_Name, copy->lv_Node.ln_Name, size);
                else
                    ok = FALSE;
            }
            if (ok && lv->lv_Value && lv->lv_Len)
            {
                copy->lv_Len = lv->lv_Len;
                copy->lv_Value = (STRPTR)AllocMem(lv->lv_Len + 1, MEMF_PUBLIC);
                if (copy->lv_Value)
                {
                    CopyMem(lv->lv_Value, copy->lv_Value, lv->lv_Len);
                    copy->lv_Value[lv->lv_Len] = '\0';
                }
                else
                    ok = FALSE;
            }
        }
        if (!ok)
        {
            lxa_dos_free_vars(to);
            return FALSE;
        }
    }
    return TRUE;
}

LONG _dos_DeleteVar ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register ULONG flags __asm("d2"))
{
    DPRINTF(LOG_DEBUG, "_dos: DeleteVar() name='%s', flags=0x%lx\n", name, flags);
    
    BOOL deleted = FALSE;
    
    /* Get the variable type */
    UBYTE varType = flags & 0xFF;  /* LV_VAR or LV_ALIAS */
    
    /* Delete local variable (unless GLOBAL_ONLY) */
    if (!(flags & GVF_GLOBAL_ONLY))
    {
        struct LocalVar *lv = _dos_FindVar(DOSBase, name, varType);
        if (lv)
        {
            lxa_dos_free_var(lv);
            deleted = TRUE;
            DPRINTF(LOG_DEBUG, "_dos: DeleteVar() deleted local var\n");
        }
    }
    
    /* Delete global variable (ENV: file) unless LOCAL_ONLY */
    if (!(flags & GVF_LOCAL_ONLY))
    {
        char envPath[256];
        char *p = envPath;
        const char *src = "ENV:";
        while (*src) *p++ = *src++;
        src = (const char *)name;
        while (*src && p < envPath + 250) *p++ = *src++;
        *p = '\0';
        
        if (DeleteFile((STRPTR)envPath))
        {
            deleted = TRUE;
            DPRINTF(LOG_DEBUG, "_dos: DeleteVar() deleted %s\n", envPath);
        }
        
        /* Also delete from ENVARC: if GVF_SAVE_VAR */
        if (flags & GVF_SAVE_VAR)
        {
            p = envPath;
            src = "ENVARC:";
            while (*src) *p++ = *src++;
            src = (const char *)name;
            while (*src && p < envPath + 250) *p++ = *src++;
            *p = '\0';
            
            if (DeleteFile((STRPTR)envPath))
            {
                DPRINTF(LOG_DEBUG, "_dos: DeleteVar() deleted %s\n", envPath);
            }
        }
    }
    
    if (!deleted)
    {
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
    }
    
    return deleted ? DOSTRUE : DOSFALSE;
}

struct LocalVar * _dos_FindVar ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register ULONG type __asm("d2"))
{
    DPRINTF(LOG_DEBUG, "_dos: FindVar() name='%s', type=0x%lx\n", name, type);
    
    struct Process *proc = (struct Process *)FindTask(NULL);
    if (!IS_PROCESS(proc))
    {
        DPRINTF(LOG_DEBUG, "_dos: FindVar() not a process\n");
        return NULL;
    }
    
    /* Get the type to search for (mask off the flags) */
    UBYTE searchType = type & 0x7F;  /* LV_VAR or LV_ALIAS */
    
    /* Search the local variable list */
    struct MinList *list = &proc->pr_LocalVars;
    struct LocalVar *lv;
    
    for (lv = (struct LocalVar *)list->mlh_Head;
         lv->lv_Node.ln_Succ != NULL;
         lv = (struct LocalVar *)lv->lv_Node.ln_Succ)
    {
        /* Check type matches */
        if ((lv->lv_Node.ln_Type & 0x7F) != searchType)
            continue;
        
        /* Skip if LVF_IGNORE is set and we're not looking for ignored vars */
        if ((lv->lv_Node.ln_Type & LVF_IGNORE) && !(type & LVF_IGNORE))
            continue;
        
        /* Compare names (case-insensitive) */
        if (lv->lv_Node.ln_Name && name)
        {
            CONST_STRPTR a = name;
            char *b = lv->lv_Node.ln_Name;
            BOOL match = TRUE;
            
            while (*a && *b)
            {
                char ca = *a, cb = *b;
                if (ca >= 'A' && ca <= 'Z') ca += 32;
                if (cb >= 'A' && cb <= 'Z') cb += 32;
                if (ca != cb) { match = FALSE; break; }
                a++; b++;
            }
            if (*a != *b) match = FALSE;
            
            if (match)
            {
                DPRINTF(LOG_DEBUG, "_dos: FindVar() found lv=0x%08lx\n", lv);
                return lv;
            }
        }
    }
    
    DPRINTF(LOG_DEBUG, "_dos: FindVar() not found\n");
    return NULL;
}

VOID _dos_private5 ( register struct DosLibrary * __dos_a6 __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_dos", "private5");
}

LONG _dos_CliInitNewcli ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct DosPacket * dp __asm("a0"))
{
    struct Process *me;
    struct CommandLineInterface *cli;
    BPTR current_dir;
    BPTR std_input;
    BPTR std_output;
    BPTR current_input;

    DPRINTF(LOG_DEBUG, "_dos: CliInitNewcli(dp=0x%08lx) called.\n", dp);

    if (!dp)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return 0;
    }

    me = (struct Process *)FindTask(NULL);
    if (!me || !IS_PROCESS(me))
    {
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return 0;
    }

    cli = me->pr_CLI ? (struct CommandLineInterface *)BADDR(me->pr_CLI) : NULL;
    if (!cli)
    {
        cli = (struct CommandLineInterface *)AllocDosObject(DOS_CLI, NULL);
        if (!cli)
            return 0;

        me->pr_CLI = MKBADDR(cli);
        me->pr_Flags |= PRF_FREECLI;
    }

    current_dir = (BPTR)dp->dp_Arg1;
    std_input = (BPTR)dp->dp_Arg2;
    std_output = (BPTR)dp->dp_Arg3;
    current_input = (BPTR)dp->dp_Arg4;

    if (!std_input)
        std_input = current_input;

    if (!std_input)
    {
        SetIoErr((LONG)me);
        return 0;
    }

    if (!current_input)
        current_input = std_input;

    if (!std_output)
    {
        if (IsInteractive(std_input))
            std_output = Open((CONST_STRPTR)"*", MODE_NEWFILE);
        else
            std_output = Open((CONST_STRPTR)"NIL:", MODE_NEWFILE);

        if (!std_output)
        {
            SetIoErr((LONG)me);
            return 0;
        }
    }

    CurrentDir(current_dir);

    cli->cli_StandardInput = std_input;
    cli->cli_CurrentInput = current_input;
    cli->cli_StandardOutput = std_output;
    cli->cli_CurrentOutput = std_output;
    cli->cli_Interactive = IsInteractive(std_input) ? DOSTRUE : DOSFALSE;
    cli->cli_Background = DOSFALSE;
    cli->cli_FailLevel = RETURN_ERROR;
    cli->cli_Module = 0;

    if (cli->cli_DefaultStack <= 0)
    {
        cli->cli_DefaultStack = (me->pr_StackSize + 3) / 4;
        if (cli->cli_DefaultStack < 1024)
            cli->cli_DefaultStack = 1024;
    }

    lxa_dos_clear_bstr(cli->cli_CommandFile);
    lxa_dos_clear_bstr(cli->cli_CommandName);
    bstr_set_from_cstr(cli->cli_Prompt, (CONST_STRPTR)"%N> ");
    sync_cli_setname_from_lock(cli, current_dir);

    me->pr_CIS = current_input;
    me->pr_COS = std_output;
    me->pr_CES = std_output;

    if (IsInteractive(std_input))
        SetConsoleTask(((struct FileHandle *)BADDR(std_input))->fh_Type);

    SetIoErr(0);
    return 0;
}

LONG _dos_CliInitRun ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register struct DosPacket * dp __asm("a0"))
{
    struct Process *me;
    struct CommandLineInterface *cli;
    struct CommandLineInterface *old_cli;
    BPTR current_dir;
    BPTR std_input;
    BPTR std_output;
    BPTR current_input;
    LONG flags = (LONG)0x80000000UL;

    DPRINTF(LOG_DEBUG, "_dos: CliInitRun(dp=0x%08lx) called.\n", dp);

    if (!dp)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return 0;
    }

    me = (struct Process *)FindTask(NULL);
    if (!me || !IS_PROCESS(me))
    {
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
        return 0;
    }

    cli = me->pr_CLI ? (struct CommandLineInterface *)BADDR(me->pr_CLI) : NULL;
    if (!cli)
    {
        cli = (struct CommandLineInterface *)AllocDosObject(DOS_CLI, NULL);
        if (!cli)
            return 0;

        me->pr_CLI = MKBADDR(cli);
        me->pr_Flags |= PRF_FREECLI;
    }

    old_cli = dp->dp_Arg1 ? (struct CommandLineInterface *)BADDR((BPTR)dp->dp_Arg1) : NULL;
    current_dir = (BPTR)dp->dp_Arg5;
    std_input = (BPTR)dp->dp_Arg2;
    std_output = (BPTR)dp->dp_Arg3;
    current_input = (BPTR)dp->dp_Arg4;

    if (dp->dp_Arg6)
        flags |= (1 << 1);

    if (!std_input)
        std_input = current_input;

    if (!std_input)
    {
        SetIoErr((LONG)me);
        return 0;
    }

    if (!current_input)
        current_input = std_input;

    if (IsInteractive(std_input))
        SetConsoleTask(((struct FileHandle *)BADDR(std_input))->fh_Type);

    if (!std_output)
    {
        if (GetConsoleTask())
            std_output = Open((CONST_STRPTR)"*", MODE_NEWFILE);
        else
            std_output = Open((CONST_STRPTR)"NIL:", MODE_NEWFILE);

        if (!std_output)
        {
            SetIoErr((LONG)me);
            return 0;
        }

        flags |= 1;
    }

    CurrentDir(current_dir);

    cli->cli_StandardInput = std_input;
    cli->cli_CurrentInput = current_input;
    cli->cli_StandardOutput = std_output;
    cli->cli_CurrentOutput = std_output;
    cli->cli_Interactive = IsInteractive(std_input) ? DOSTRUE : DOSFALSE;
    cli->cli_Background = DOSTRUE;
    cli->cli_FailLevel = RETURN_ERROR;
    cli->cli_Module = 0;

    if (cli->cli_DefaultStack <= 0)
    {
        cli->cli_DefaultStack = (me->pr_StackSize + 3) / 4;
        if (cli->cli_DefaultStack < 1024)
            cli->cli_DefaultStack = 1024;
    }

    lxa_dos_clear_bstr(cli->cli_CommandFile);
    lxa_dos_clear_bstr(cli->cli_CommandName);

    if (old_cli)
    {
        char old_prompt[256];
        char old_dir_name[256];

        lxa_dos_free_path(cli->cli_CommandDir);
        cli->cli_CommandDir = lxa_dos_copy_path(old_cli->cli_CommandDir);

        if (bstr_to_cstr(old_cli->cli_Prompt, (STRPTR)old_prompt, sizeof(old_prompt)))
            bstr_set_from_cstr(cli->cli_Prompt, (CONST_STRPTR)old_prompt);
        else
            bstr_set_from_cstr(cli->cli_Prompt, (CONST_STRPTR)"%N> ");

        if (bstr_to_cstr(old_cli->cli_SetName, (STRPTR)old_dir_name, sizeof(old_dir_name)))
            bstr_set_from_cstr(cli->cli_SetName, (CONST_STRPTR)old_dir_name);
        else
            sync_cli_setname_from_lock(cli, current_dir);
    }
    else
    {
        bstr_set_from_cstr(cli->cli_Prompt, (CONST_STRPTR)"%N> ");
        sync_cli_setname_from_lock(cli, current_dir);
    }

    me->pr_CIS = current_input;
    me->pr_COS = std_output;
    me->pr_CES = std_output;

    SetIoErr(0);
    return flags;
}

LONG _dos_WriteChars ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR buf __asm("d1"),
                                                        register ULONG buflen __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: WriteChars(buf=%08lx, buflen=%lu) called.\n", buf, buflen);
    
    if (!buf || buflen == 0)
        return 0;
    
    /* Get the current output stream */
    BPTR out = _dos_Output(DOSBase);
    if (!out)
    {
        SetIoErr(ERROR_INVALID_LOCK);
        return -1;
    }
    
    /* Write the specified number of characters */
    LONG result = lxa_dos_bwrite(DOSBase, (struct FileHandle *)BADDR(out), out,
                                 (const UBYTE *)buf, (LONG)buflen);
    
    if (result < 0)
        return -1;
    
    DPRINTF (LOG_DEBUG, "_dos: WriteChars: wrote %ld chars\n", result);
    return result;
}

LONG _dos_PutStr ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR str __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_dos: PutStr(str=%08lx) called.\n", str);
    
    if (!str)
        return 0;
    
    /* Get the current output stream */
    BPTR out = _dos_Output(DOSBase);
    if (!out)
    {
        SetIoErr(ERROR_INVALID_LOCK);
        return -1;
    }
    
    /* Write the string using FPuts */
    return _dos_FPuts(DOSBase, out, str);
}

LONG _dos_VPrintf ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR format __asm("d1"),
                                                        register const APTR argarray __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: VPrintf(format='%s') called.\n", format ? format : (CONST_STRPTR)"NULL");
    
    /* VPrintf writes to Output() */
    BPTR out = _dos_Output(DOSBase);
    if (!out)
    {
        SetIoErr(ERROR_INVALID_LOCK);
        return -1;
    }
    
    return _dos_VFPrintf(DOSBase, out, format, argarray);
}

VOID _dos_private6 ( register struct DosLibrary * __dos_a6 __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_dos", "private6");
}

LONG _dos_ParsePatternNoCase ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR pat __asm("d1"),
                                                        register UBYTE * buf __asm("d2"),
                                                        register LONG buflen __asm("d3"))
{
    DPRINTF (LOG_DEBUG, "_dos: ParsePatternNoCase() called, pat='%s'\n", pat ? pat : (CONST_STRPTR)"NULL");

    /* Same token form: case-insensitivity is applied by MatchPatternNoCase */
    return lxa_dos_parse_pattern(DOSBase, pat, buf, buflen);
}

LONG _dos_MatchPatternNoCase ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR pat __asm("d1"),
                                                        register STRPTR str __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: MatchPatternNoCase() called, pat='%s', str='%s'\n", 
             pat ? pat : (CONST_STRPTR)"NULL", str ? str : (STRPTR)"NULL");
    
    if (!pat || !str)
        return FALSE;
    
    /* Empty pattern matches empty string only */
    if (pat[0] == '\0')
        return (str[0] == '\0');
    
    return _match_pattern_internal_nocase((const UBYTE *)pat, (const UBYTE *)str);
}

VOID _dos_private7 ( register struct DosLibrary * __dos_a6 __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_dos", "private7");
}

LONG _dos_SameDevice ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR lock1 __asm("d1"),
                                                        register BPTR lock2 __asm("d2"))
{
    LONG result;

    DPRINTF (LOG_DEBUG, "_dos: SameDevice() called, lock1=0x%08lx, lock2=0x%08lx\n", lock1, lock2);

    if (lock1 == 0 || lock2 == 0)
        return DOSFALSE;

    result = _dos_SameLock(DOSBase, lock1, lock2);

    return (result != LOCK_DIFFERENT) ? DOSTRUE : DOSFALSE;
}

VOID _dos_ExAllEnd ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register BPTR lock __asm("d1"),
                                                        register struct ExAllData * buffer __asm("d2"),
                                                        register LONG size __asm("d3"),
                                                        register LONG data __asm("d4"),
                                                        register struct ExAllControl * control __asm("d5"))
{
    struct InternalExAllControl *icontrol = (struct InternalExAllControl *)control;

    data = (LONG)(WORD)data; /* sign-extend: GCC m68k move.w workaround */

    (void)DOSBase;
    (void)lock;
    (void)buffer;
    (void)size;
    (void)data;

    if (!control)
        return;

    if (icontrol->fib)
    {
        FreeDosObject(DOS_FIB, icontrol->fib);
        icontrol->fib = NULL;
    }
    icontrol->pending = FALSE;

    control->eac_LastKey = 0;
    control->eac_Entries = 0;
}

LONG _dos_SetOwner ( register struct DosLibrary * __dos_a6 __asm("a6"),
                                                        register CONST_STRPTR name __asm("d1"),
                                                        register LONG owner_info __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_dos: SetOwner() called, name=%s, owner_info=0x%08lx\n",
             STRORNULL(name), (ULONG)owner_info);

    if (!name)
    {
        SetIoErr(ERROR_REQUIRED_ARG_MISSING);
        return DOSFALSE;
    }

    /* SetOwner() sends ACTION_SET_OWNER, which the AmigaOS 3.1 filesystems
     * (FFS, ram-handler) do not know -- lxa's hosted filesystem behaves
     * the same (verified on the reference: always ERROR_ACTION_NOT_KNOWN). */
    (void)owner_info;
    SetIoErr(ERROR_ACTION_NOT_KNOWN);
    return DOSFALSE;
}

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

extern APTR              __g_lxa_dos_FuncTab [];
extern struct MyDataInit __g_lxa_dos_DataTab;
extern struct InitTable  __g_lxa_dos_InitTab;
extern APTR              __g_lxa_dos_EndResident;

static struct Resident __aligned ROMTag =
{                               //                               offset
    RTC_MATCHWORD,              // UWORD rt_MatchWord;                0
    &ROMTag,                    // struct Resident *rt_MatchTag;      2
    &__g_lxa_dos_EndResident,   // APTR  rt_EndSkip;                  6
    RTF_AUTOINIT,               // UBYTE rt_Flags;                    7
    VERSION,                    // UBYTE rt_Version;                  8
    NT_LIBRARY,                 // UBYTE rt_Type;                     9
    0,                          // BYTE  rt_Pri;                     10
    &_g_dos_ExLibName[0],       // char  *rt_Name;                   14
    &_g_dos_ExLibID[0],         // char  *rt_IdString;               18
    &__g_lxa_dos_InitTab        // APTR  rt_Init;                    22
};

APTR __g_lxa_dos_EndResident;
struct Resident *__lxa_dos_ROMTag = &ROMTag;

struct InitTable __g_lxa_dos_InitTab =
{
    (ULONG)               sizeof(struct DosLibrary),    // LibBaseSize
    (APTR              *) &__g_lxa_dos_FuncTab[0],      // FunctionTable
    (APTR)                &__g_lxa_dos_DataTab,         // DataTable
    (APTR)                __g_lxa_dos_InitLib           // InitLibFn
};

/* forget the time of the file operations just done (a resident command) */
void lxa_dos_io_discard(void)
{
    ULONG end[2];

    emucall1(EMU_CALL_DOS_IOCOST_TAKE, (ULONG)end);
}

/* wait for the emulated time of the file operations just done.  A 3.1
 * task sleeps while its handler works and the other tasks run: here it
 * sleeps until that time has passed (exec wakes it: lxa_io_wake()), or,
 * when it may not give up the CPU, spends the time busy (Phase 237d,
 * probe dos/runload). */
void lxa_io_wake(ULONG idle);
extern ULONG lxa_io_sleeping;

void lxa_dos_io_settle(void)
{
    struct ExecBase *SysBase = *(struct ExecBase **)4;
    struct Task *me = SysBase->ThisTask;
    ULONG end[2];

    if (!emucall1(EMU_CALL_DOS_IOCOST_TAKE, (ULONG)end))
        return;
    if (me && SysBase->TDNestCnt < 0 && SysBase->IDNestCnt < 0 && me->tc_State == TS_RUN &&
        !emucall0(EMU_CALL_SUPERVISOR))
    {
        ULONG sigwait = me->tc_SigWait;

        Disable();
        if (emucall3(EMU_CALL_DOS_IOSLEEP, (ULONG)me, end[0], end[1]))
        {
            lxa_io_sleeping++;
            me->tc_SigWait = 0;         /* no Signal() wakes it */
            me->tc_State = TS_WAIT;
            Enqueue(&SysBase->TaskWait, &me->tc_Node);
            /* those whose time has come meanwhile, this task too: it may
             * have lost the CPU between IOCOST_TAKE and Disable().  It has
             * to be on TaskWait by now, or its wake-up is lost (probe
             * exec/loadrace). */
            lxa_io_wake(0);
            asm volatile (
                "   move.l  a5, -(a7)               \n"
                "   move.l  4, a6                   \n"
                "   move.l  #_exec_Switch, a5       \n"
                "   jsr     -30(a6)                 \n"
                "   move.l  (a7)+, a5               \n"
                : : : "cc", "d0", "d1", "a0", "a1", "a6", "memory");
            me->tc_SigWait = sigwait;
            /* woken early (a task exception): no wake-up later */
            if (emucall2(EMU_CALL_DOS_IOWAKE, 2, (ULONG)me))
                lxa_io_sleeping--;
        }
        Enable();
    }
    emucall2(EMU_CALL_DOS_IOCOST_BUSY, end[0], end[1]);
}

/*
 * The result in D1 too (Phase 237c, probe dos/retd1): AmigaOS 3.1 returns
 * these functions' result in D1 as well as in D0, and 1.x code relies on
 * it (Fish Bbm's Manx overlay loader tests D1 after Seek() and LoadSeg()).
 * The others leave something else in D1.
 */
#define DOS_RESULT_IN_D1(fn)                                   \
    extern void fn##_D1(void);                                 \
    asm(".text\n\t.even\n"                                     \
        "_" #fn "_D1:\n\t"                                      \
        "jsr _" #fn "\n\t"                                      \
        "move.l d0,d1\n\t"                                      \
        "rts\n");
/* the file operations: their AmigaOS 3.1 time is waited for after the
 * call (lxa_dos_io_settle()) - the task sleeps like a 3.1 task waiting
 * for its handler, and other tasks run (Phase 237d, probe dos/iowait:
 * Fish Wicon deletes its port while the copy it started with Run is
 * still loading) */
#define DOS_IO_RESULT_IN_D1(fn)                                \
    extern void fn##_D1(void);                                 \
    asm(".text\n\t.even\n"                                     \
        "_" #fn "_D1:\n\t"                                      \
        "jsr _" #fn "\n\t"                                      \
        "movem.l d0,-(sp)\n\t"                                  \
        "jsr _lxa_dos_io_settle\n\t"                            \
        "movem.l (sp)+,d0\n\t"                                  \
        "move.l d0,d1\n\t"                                      \
        "rts\n");
#define DOS_IO_KEEP(fn)                                        \
    extern void fn##_IO(void);                                 \
    asm(".text\n\t.even\n"                                     \
        "_" #fn "_IO:\n\t"                                      \
        "jsr _" #fn "\n\t"                                      \
        "movem.l d0-d1/a0-a1,-(sp)\n\t"                         \
        "jsr _lxa_dos_io_settle\n\t"                            \
        "movem.l (sp)+,d0-d1/a0-a1\n\t"                         \
        "rts\n");
#define DOS_OTHER_IN_D1(fn)                                    \
    extern void fn##_D1(void);                                 \
    asm(".text\n\t.even\n"                                     \
        "_" #fn "_D1:\n\t"                                      \
        "jsr _" #fn "\n\t"                                      \
        "move.l d0,d1\n\t"                                      \
        "not.l d1\n\t"                                          \
        "rts\n");
DOS_IO_RESULT_IN_D1(_dos_Open)
DOS_IO_RESULT_IN_D1(_dos_Read)
DOS_IO_RESULT_IN_D1(_dos_Write)
DOS_RESULT_IN_D1(_dos_Input)
DOS_RESULT_IN_D1(_dos_Output)
DOS_IO_RESULT_IN_D1(_dos_Seek)
DOS_IO_RESULT_IN_D1(_dos_DeleteFile)
DOS_IO_RESULT_IN_D1(_dos_LockLVO)
DOS_RESULT_IN_D1(_dos_IoErr)
DOS_IO_RESULT_IN_D1(_dos_LoadSeg)
DOS_RESULT_IN_D1(_dos_DateStamp)
DOS_RESULT_IN_D1(_dos_IsInteractive)
DOS_RESULT_IN_D1(_dos_SetIoErr)
DOS_IO_KEEP(_dos_Close)
DOS_IO_KEEP(_dos_UnLock)
DOS_OTHER_IN_D1(_dos_DupLock)
DOS_OTHER_IN_D1(_dos_Info)
DOS_OTHER_IN_D1(_dos_ParentDir)
DOS_OTHER_IN_D1(_dos_FilePart)

APTR __g_lxa_dos_FuncTab [] =

{
    __g_lxa_dos_OpenLib,
    __g_lxa_dos_CloseLib,
    __g_lxa_dos_ExpungeLib,
    __g_lxa_dos_ExtFuncLib,
    _dos_Open_D1, // offset = -30
    _dos_Close_IO, // offset = -36
    _dos_Read_D1, // offset = -42
    _dos_Write_D1, // offset = -48
    _dos_Input_D1, // offset = -54
    _dos_Output_D1, // offset = -60
    _dos_Seek_D1, // offset = -66
    _dos_DeleteFile_D1, // offset = -72
    _dos_Rename, // offset = -78
    _dos_LockLVO_D1, // offset = -84
    _dos_UnLock_IO, // offset = -90
    _dos_DupLock_D1, // offset = -96
    _dos_Examine, // offset = -102
    _dos_ExNext, // offset = -108
    _dos_Info_D1, // offset = -114
    _dos_CreateDir, // offset = -120
    _dos_CurrentDir, // offset = -126
    _dos_IoErr_D1, // offset = -132
    _dos_CreateProc, // offset = -138
    _dos_Exit, // offset = -144
    _dos_LoadSeg_D1, // offset = -150
    _dos_UnLoadSeg, // offset = -156
    _dos_private0, // offset = -162
    _dos_private1, // offset = -168
    _dos_DeviceProc, // offset = -174
    _dos_SetComment, // offset = -180
    _dos_SetProtection, // offset = -186
    _dos_DateStamp_D1, // offset = -192
    _dos_Delay, // offset = -198
    _dos_WaitForChar, // offset = -204
    _dos_ParentDir_D1, // offset = -210
    _dos_IsInteractive_D1, // offset = -216
    _dos_Execute, // offset = -222
    _dos_AllocDosObject, // offset = -228
    _dos_FreeDosObject, // offset = -234
    _dos_DoPkt, // offset = -240
    _dos_SendPkt, // offset = -246
    _dos_WaitPkt, // offset = -252
    _dos_ReplyPkt, // offset = -258
    _dos_AbortPkt, // offset = -264
    _dos_LockRecord, // offset = -270
    _dos_LockRecords, // offset = -276
    _dos_UnLockRecord, // offset = -282
    _dos_UnLockRecords, // offset = -288
    _dos_SelectInput, // offset = -294
    _dos_SelectOutput, // offset = -300
    _dos_FGetC, // offset = -306
    _dos_FPutC, // offset = -312
    _dos_UnGetC, // offset = -318
    _dos_FRead, // offset = -324
    _dos_FWrite, // offset = -330
    _dos_FGets, // offset = -336
    _dos_FPuts, // offset = -342
    _dos_VFWritef, // offset = -348
    _dos_VFPrintf, // offset = -354
    _dos_Flush, // offset = -360
    _dos_SetVBuf, // offset = -366
    _dos_DupLockFromFH, // offset = -372
    _dos_OpenFromLock, // offset = -378
    _dos_ParentOfFH, // offset = -384
    _dos_ExamineFH, // offset = -390
    _dos_SetFileDate, // offset = -396
    _dos_NameFromLock, // offset = -402
    _dos_NameFromFH, // offset = -408
    _dos_SplitName, // offset = -414
    _dos_SameLock, // offset = -420
    _dos_SetMode, // offset = -426
    _dos_ExAll, // offset = -432
    _dos_ReadLink, // offset = -438
    _dos_MakeLink, // offset = -444
    _dos_ChangeMode, // offset = -450
    _dos_SetFileSize, // offset = -456
    _dos_SetIoErr_D1, // offset = -462
    _dos_Fault, // offset = -468
    _dos_PrintFault, // offset = -474
    _dos_ErrorReport, // offset = -480
    _dos_private2, // offset = -486
    _dos_Cli, // offset = -492
    _dos_CreateNewProc, // offset = -498
    _dos_RunCommand, // offset = -504
    _dos_GetConsoleTask, // offset = -510
    _dos_SetConsoleTask, // offset = -516
    _dos_GetFileSysTask, // offset = -522
    _dos_SetFileSysTask, // offset = -528
    _dos_GetArgStr, // offset = -534
    _dos_SetArgStr, // offset = -540
    _dos_FindCliProc, // offset = -546
    _dos_MaxCli, // offset = -552
    _dos_SetCurrentDirName, // offset = -558
    _dos_GetCurrentDirName, // offset = -564
    _dos_SetProgramName, // offset = -570
    _dos_GetProgramName, // offset = -576
    _dos_SetPrompt, // offset = -582
    _dos_GetPrompt, // offset = -588
    _dos_SetProgramDir, // offset = -594
    _dos_GetProgramDir, // offset = -600
    _dos_SystemTagList, // offset = -606
    _dos_AssignLock, // offset = -612
    _dos_AssignLate, // offset = -618
    _dos_AssignPath, // offset = -624
    _dos_AssignAdd, // offset = -630
    _dos_RemAssignList, // offset = -636
    _dos_GetDeviceProc, // offset = -642
    _dos_FreeDeviceProc, // offset = -648
    _dos_LockDosList, // offset = -654
    _dos_UnLockDosList, // offset = -660
    _dos_AttemptLockDosList, // offset = -666
    _dos_RemDosEntry, // offset = -672
    _dos_AddDosEntry, // offset = -678
    _dos_FindDosEntry, // offset = -684
    _dos_NextDosEntry, // offset = -690
    _dos_MakeDosEntry, // offset = -696
    _dos_FreeDosEntry, // offset = -702
    _dos_IsFileSystem, // offset = -708
    _dos_Format, // offset = -714
    _dos_Relabel, // offset = -720
    _dos_Inhibit, // offset = -726
    _dos_AddBuffers, // offset = -732
    _dos_CompareDates, // offset = -738
    _dos_DateToStr, // offset = -744
    _dos_StrToDate, // offset = -750
    _dos_InternalLoadSeg, // offset = -756
    _dos_InternalUnLoadSeg, // offset = -762
    _dos_NewLoadSeg, // offset = -768
    _dos_AddSegment, // offset = -774
    _dos_FindSegment, // offset = -780
    _dos_RemSegment, // offset = -786
    _dos_CheckSignal, // offset = -792
    _dos_ReadArgs, // offset = -798
    _dos_FindArg, // offset = -804
    _dos_ReadItem, // offset = -810
    _dos_StrToLong, // offset = -816
    _dos_MatchFirst, // offset = -822
    _dos_MatchNext, // offset = -828
    _dos_MatchEnd, // offset = -834
    _dos_ParsePattern, // offset = -840
    _dos_MatchPattern, // offset = -846
    _dos_private3, // offset = -852
    _dos_FreeArgs, // offset = -858
    _dos_private4, // offset = -864
    _dos_FilePart_D1, // offset = -870
    _dos_PathPart, // offset = -876
    _dos_AddPart, // offset = -882
    _dos_StartNotify, // offset = -888
    _dos_EndNotify, // offset = -894
    _dos_SetVar, // offset = -900
    _dos_GetVar, // offset = -906
    _dos_DeleteVar, // offset = -912
    _dos_FindVar, // offset = -918
    _dos_private5, // offset = -924
    _dos_CliInitNewcli, // offset = -930
    _dos_CliInitRun, // offset = -936
    _dos_WriteChars, // offset = -942
    _dos_PutStr, // offset = -948
    _dos_VPrintf, // offset = -954
    _dos_private6, // offset = -960
    _dos_ParsePatternNoCase, // offset = -966
    _dos_MatchPatternNoCase, // offset = -972
    _dos_private7, // offset = -978
    _dos_SameDevice, // offset = -984
    _dos_ExAllEnd, // offset = -990
    _dos_SetOwner, // offset = -996
    _dos_private7, // offset = -1002
    _dos_private7, // offset = -1008
    _dos_private7, // offset = -1014
    _dos_private7, // offset = -1020
    _dos_private7, // offset = -1026
    _dos_private7, // offset = -1032
    _dos_private7, // offset = -1038
    _dos_private7, // offset = -1044
    _dos_private7, // offset = -1050
    _dos_private7, // offset = -1056
    _dos_private7, // offset = -1062
    _dos_private7, // offset = -1068
    _dos_private7, // offset = -1074
    _dos_private7, // offset = -1080
    _dos_private7, // offset = -1086
    _dos_private7, // offset = -1092
    _dos_private7, // offset = -1098
    _dos_private7, // offset = -1104
    _dos_private7, // offset = -1110
    _dos_private7, // offset = -1116
    _dos_private7, // offset = -1122
    _dos_private7, // offset = -1128
    _dos_private7, // offset = -1134
    _dos_private7, // offset = -1140
    _dos_private7, // offset = -1146
    _dos_private7, // offset = -1152
    _dos_private7, // offset = -1158
    _dos_private7, // offset = -1164
    _dos_private7, // offset = -1170
    _dos_GetSegListInfo, // offset = -1176
    (APTR) ((LONG)-1)
};

struct MyDataInit __g_lxa_dos_DataTab =
{
    /* ln_Type      */ INITBYTE(OFFSET(Node,         ln_Type),      NT_LIBRARY),
    /* ln_Name      */ 0x80, (UBYTE) (ULONG) OFFSET(Node,    ln_Name), (ULONG) &_g_dos_ExLibName[0],
    /* lib_Flags    */ INITBYTE(OFFSET(Library,      lib_Flags),    LIBF_SUMUSED|LIBF_CHANGED),
    /* lib_Version  */ INITWORD(OFFSET(Library,      lib_Version),  VERSION),
    /* lib_Revision */ INITWORD(OFFSET(Library,      lib_Revision), REVISION),
    /* lib_IdString */ 0x80, (UBYTE) (ULONG) OFFSET(Library, lib_IdString), (ULONG) &_g_dos_ExLibID[0],
    (ULONG) 0
};
