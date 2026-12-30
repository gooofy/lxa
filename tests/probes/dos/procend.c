/*
 * Probe (Task S23): how a process ends.  First NP_ExitCode is called, once, with the
 * return code (all 32 bits) and NP_ExitData in D0 and D1, while the process still has
 * everything: its number, by which FindCliProc() finds it and that nobody else gets
 * meanwhile, its CLI and path, its variables, directories and open files.  Then the
 * current and the home directory are unlocked, output and input are closed, the CLI
 * goes, and the number last (that order seen on 3.1 by a handler of its own, to which
 * lxa's UnLock() and Close() send no packets).
 *
 * The shell of an asynchronous System() has only its CLI any more when NP_ExitCode is called.
 *
 * What is released is what the process has at its end, when that differs from what the
 * tags named; whether it is released is in pr_Flags, as they are before NP_ExitCode.
 *
 * The segment that is unloaded with NP_FreeSeglist is the one in pr_SegList[3].
 *
 * Exit() called by NP_ExitCode does not come back, and the process stays for ever.
 *
 * What was released is asked with DeleteFile() or an exclusive lock; a handle or a
 * lock that may be gone is not touched.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <dos/var.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

#define SysBase (*(struct ExecBase **)4)

enum { CODE, DATA, CALLS, CLI_THERE, NUMBER, FOUND, PATH, VARIABLE, CURRENT, HOME, INPUT, OUTPUT, ARGUMENTS, FLAGS, OWN_CODE, OWN_DATA, SEEN };
static const char *const what[SEEN] = {
    "the code", "data", "calls", "CLI", "its number", "FindCliProc()", "path", "variable", "current directory", "home directory",
    "input", "output", "arguments", "pr_Flags", "pr_ExitCode", "pr_ExitData"
};
static LONG saw[SEEN], number, other, code, how, action;
static BOOL wait_in_exit;
static struct Process *the_process;

/* 0: none, 1: there and in use, 2: there, but released */
static LONG dir_state(BPTR lock, const char *name)
{
    BPTR all;

    if (!lock)
        return 0;
    all = Lock((STRPTR)name, EXCLUSIVE_LOCK);
    UnLock(all);
    return all ? 2 : 1;
}

static BPTR new_path(void)
{
    struct { BPTR next, lock; } *entry = AllocVec(sizeof(*entry), MEMF_PUBLIC);

    entry->next = 0;
    entry->lock = Lock((STRPTR)"T:pe_path", SHARED_LOCK);
    return MKBADDR(entry);
}

static LONG file_state(BPTR fh, const char *name)
{
    if (!fh)
        return 0;
    return DeleteFile((STRPTR)name) ? 2 : 1;
}

/* FALSE: it is gone now */
static BOOL file_in_use(const char *name)
{
    return !DeleteFile((STRPTR)name) && IoErr() != ERROR_OBJECT_NOT_FOUND;
}

static LONG at_exit(register LONG d0 __asm("d0"), register LONG d1 __asm("d1"))
{
    struct Process *me = (struct Process *)FindTask(NULL);
    struct CommandLineInterface *cli = Cli();
    char value[8];

    if (!number)
        number = me->pr_TaskNum;
    saw[CODE] = d0;
    saw[DATA] = d1;
    saw[CALLS]++;
    saw[CLI_THERE] = cli != NULL;
    saw[NUMBER] = me->pr_TaskNum == number;
    saw[FOUND] = number > 0 && FindCliProc(number) == me;
    saw[PATH] = dir_state(cli ? cli->cli_CommandDir : 0, "T:pe_path");
    saw[VARIABLE] = GetVar((STRPTR)"procend", (STRPTR)value, sizeof(value), GVF_LOCAL_ONLY);
    saw[CURRENT] = dir_state(me->pr_CurrentDir, "T:pe_cur");
    saw[HOME] = dir_state(me->pr_HomeDir, "T:pe_home");
    saw[INPUT] = file_state(me->pr_CIS, "T:pe_in");
    saw[OUTPUT] = file_state(me->pr_COS, "T:pe_out");
    saw[ARGUMENTS] = me->pr_Arguments != NULL;
    saw[FLAGS] = me->pr_Flags;
    saw[OWN_CODE] = me->pr_ExitCode == (APTR)at_exit;
    saw[OWN_DATA] = me->pr_ExitData == d1;
    if (wait_in_exit)
        Delay(20);
    return 5;
}

static LONG child(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);

    number = me->pr_TaskNum;
    SetVar((STRPTR)"procend", (STRPTR)"abc", -1, GVF_LOCAL_ONLY | LV_VAR);
    if (how)
        Exit(code);
    return code;
}

static void second(void)
{
    other = ((struct Process *)FindTask(NULL))->pr_TaskNum;
}

static void end_seen(const char *title)
{
    int i;

    P_SECTION(title);
    for (i = 0; i < SEEN; i++) {
        if (i == FLAGS) {
            probe_s("pr_Flags = ");
            probe_hex(saw[i], 2);
            probe_ch('\n');
        } else
            P_LONG(what[i], saw[i]);
    }
    P_BOOL("the drawers and files are free afterwards", dir_state(1, "T:pe_cur") == 2 && dir_state(1, "T:pe_home") == 2
           && dir_state(1, "T:pe_path") == 2
           && !file_in_use("T:pe_in") && !file_in_use("T:pe_out"));
    P_BOOL("FindCliProc() afterwards", number > 0 && FindCliProc(number) == the_process);
}

/* `exits`: with Exit(value), not by returning */
static void full(const char *title, BOOL cli, BOOL exits, LONG value, BOOL slow)
{
    int i;

    for (i = 0; i < SEEN; i++)
        saw[i] = 0;
    code = value;
    how = exits;
    wait_in_exit = slow;
    the_process = CreateNewProcTags(NP_Entry, (ULONG)child, NP_Name, (ULONG)"procend", NP_Cli, cli,
        NP_CurrentDir, Lock((STRPTR)"T:pe_cur", SHARED_LOCK), NP_HomeDir, Lock((STRPTR)"T:pe_home", SHARED_LOCK),
        NP_Input, Open((STRPTR)"T:pe_in", MODE_NEWFILE), NP_Output, Open((STRPTR)"T:pe_out", MODE_NEWFILE),
        cli ? NP_Path : TAG_IGNORE, cli ? new_path() : 0,
        NP_Arguments, (ULONG)"x\n", NP_ExitCode, (ULONG)at_exit, NP_ExitData, 77, TAG_DONE);
    if (slow) {
        Delay(8);
        other = 0;
        CreateNewProcTags(NP_Entry, (ULONG)second, NP_Name, (ULONG)"procend 2", NP_Cli, TRUE, TAG_DONE);
        Delay(5);
        P_BOOL("another process has the number while NP_ExitCode runs", other == number);
        Delay(20);
    } else
        Delay(5);
    saw[CODE] = saw[CODE] == value;
    end_seen(title);
}

/* the shell of System(), which gives the code 0 */
static void by_system(void)
{
    int i;

    for (i = 0; i < SEEN; i++)
        saw[i] = 0;
    number = 0;
    wait_in_exit = FALSE;
    P_LONG("System()", SystemTags((STRPTR)"FailAt 5", SYS_Asynch, TRUE,
        NP_CurrentDir, Lock((STRPTR)"T:pe_cur", SHARED_LOCK),
        SYS_Input, Open((STRPTR)"T:pe_in", MODE_NEWFILE), SYS_Output, Open((STRPTR)"T:pe_out", MODE_NEWFILE),
        NP_Path, new_path(), NP_ExitCode, (ULONG)at_exit, NP_ExitData, 78, TAG_DONE));
    Delay(30);
    the_process = (struct Process *)-1;
    saw[INPUT] = saw[INPUT] == 1;           /* the fields may keep what they had */
    saw[OUTPUT] = saw[OUTPUT] == 1;
    end_seen("SYS_Asynch");
}

/* which of two sets of handles and drawers goes with the process */

static const char *const names[4] = { "T:pe_in", "T:pe_out", "T:pe_in2", "T:pe_out2" };
static const char *const dirs[4] = { "T:pe_cur", "T:pe_home", "T:pe_cur2", "T:pe_home2" };
static BPTR files[4], locks[4];
enum { NOTHING, CHANGE, ZERO, CLEAR_FLAGS, SET_FLAGS, OWN_EXIT, ACTIONS, IN_EXIT = 16 };
static const char *const actions[ACTIONS] = { "nothing", "others", "none", "clears the flags", "sets the flags", "own pr_ExitCode" };
static LONG flags_seen, own_calls;

static LONG own_exit(void)
{
    own_calls++;
    return 0;
}

static void act(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);

    switch (action & 15) {
    case CHANGE:
        SelectInput(files[2]);
        SelectOutput(files[3]);
        CurrentDir(locks[2]);
        SetProgramDir(locks[3]);
        break;
    case ZERO:
        SelectInput(0);
        SelectOutput(0);
        CurrentDir(0);
        SetProgramDir(0);
        break;
    case CLEAR_FLAGS:
        me->pr_Flags &= PRF_FREECLI;
        break;
    case SET_FLAGS:
        me->pr_Flags |= PRF_CLOSEINPUT | PRF_CLOSEOUTPUT | PRF_FREECURRDIR;
        break;
    case OWN_EXIT:
        me->pr_ExitCode = (APTR)own_exit;
        break;
    }
}

static LONG act_at_exit(void)
{
    if (action & IN_EXIT)
        act();
    return 0;
}

static void act_child(void)
{
    flags_seen = ((struct Process *)FindTask(NULL))->pr_Flags;
    if (!(action & IN_EXIT))
        act();
}

static void released(const char *name, BOOL gone)
{
    probe_ch(' ');
    probe_s(name + 5);
    probe_s(gone ? " released" : " kept");
}

static void which(LONG a, int kind)
{
    static const char *const kinds[4] = { "default", "NP_CloseInput/Output FALSE", "all 0", "CreateProc()" };
    struct TagItem tags[] = {
        { NP_Entry, (ULONG)act_child }, { NP_Name, (ULONG)"procend" }, { NP_ExitCode, (ULONG)act_at_exit },
        { NP_Input, 0 }, { NP_Output, 0 }, { NP_CurrentDir, 0 }, { NP_HomeDir, 0 },
        { kind == 1 ? NP_CloseInput : TAG_IGNORE, FALSE }, { kind == 1 ? NP_CloseOutput : TAG_IGNORE, FALSE }, { TAG_DONE, 0 }
    };
    static struct { ULONG size; BPTR next; UWORD jump; APTR to; } __attribute__((packed, aligned(4))) seg;
    int i;

    action = a;
    own_calls = 0;
    for (i = 0; i < 4; i++) {
        files[i] = Open((STRPTR)names[i], MODE_NEWFILE);
        locks[i] = Lock((STRPTR)dirs[i], SHARED_LOCK);
    }
    if (kind < 2) {
        tags[3].ti_Data = files[0];
        tags[4].ti_Data = files[1];
        tags[5].ti_Data = locks[0];
        tags[6].ti_Data = locks[1];
    }
    if (kind == 3) {
        seg.size = sizeof(seg);
        seg.next = 0;
        seg.jump = 0x4ef9;
        seg.to = (APTR)act_child;
        CacheClearU();
        CreateProc((STRPTR)"procend", ((struct Task *)FindTask(NULL))->tc_Node.ln_Pri, MKBADDR(&seg.next), 8192);
    } else
        CreateNewProc(tags);
    Delay(5);
    probe_s(kinds[kind]);
    probe_s(a & IN_EXIT ? ", NP_ExitCode: " : ", process: ");
    probe_s(actions[a & 15]);
    probe_s(", flags ");
    probe_hex(flags_seen, 2);
    probe_ch(':');
    for (i = 0; i < 4; i++) {
        BOOL gone = DeleteFile((STRPTR)names[i]) != 0;

        released(names[i], gone);
        if (!gone) {
            Close(files[i]);
            DeleteFile((STRPTR)names[i]);
        }
    }
    for (i = 0; i < 4; i++) {
        BPTR all = Lock((STRPTR)dirs[i], EXCLUSIVE_LOCK);

        released(dirs[i], all != 0);
        UnLock(all ? all : locks[i]);
    }
    if ((a & 15) == OWN_EXIT) {
        probe_s(" called ");
        probe_dec(own_calls);
    }
    probe_ch('\n');
}

/* which segment is unloaded: its memory comes back */

#define SEGMENT 100000

static LONG segment_act;
static BPTR other_segment;

static void segment_child(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    BPTR *own = (BPTR *)BADDR(me->pr_SegList) + 3;

    switch (segment_act) {
    case 1: *own = other_segment; break;
    case 2: *own = 0; break;
    case 3: me->pr_Flags &= ~PRF_FREESEGLIST; break;
    case 4: me->pr_Flags |= PRF_FREESEGLIST; break;
    }
}

static BPTR new_segment(void)
{
    struct { ULONG size; BPTR next; UWORD jump; APTR to; } __attribute__((packed)) *seg = AllocMem(SEGMENT, MEMF_PUBLIC);

    seg->size = SEGMENT;
    seg->next = 0;
    seg->jump = 0x4ef9;
    seg->to = (APTR)segment_child;
    CacheClearU();
    return MKBADDR(&seg->next);
}

static void segment(const char *title, LONG a, ULONG tag, BOOL entry)
{
    BPTR seg = new_segment();
    ULONG before;
    LONG freed;

    other_segment = new_segment();
    segment_act = a;
    before = AvailMem(MEMF_ANY);
    CreateNewProcTags(NP_Seglist, seg, tag, TRUE, entry ? NP_Entry : TAG_IGNORE, (ULONG)segment_child, TAG_DONE);
    Delay(5);
    freed = ((LONG)(AvailMem(MEMF_ANY) - before) + SEGMENT / 2) / SEGMENT;
    P_LONG(title, freed);
    if (!freed || a != 1)
        FreeMem((ULONG *)BADDR(other_segment) - 1, SEGMENT);
    if (!freed || a == 1)
        FreeMem((ULONG *)BADDR(seg) - 1, SEGMENT);
}

static volatile LONG exits;

static LONG exit_in_exit(void)
{
    if (++exits < 5)
        Exit(3);
    return 0;
}

static void nothing(void)
{
}

static void nested(BOOL cli)
{
    struct Task *t = (struct Task *)CreateNewProcTags(NP_Entry, (ULONG)nothing, NP_Name, (ULONG)"procend 3", NP_Cli, cli,
                                                      NP_ExitCode, (ULONG)exit_in_exit, TAG_DONE);

    exits = 0;
    Delay(20);
    P_BOOL("with a CLI", cli);
    P_LONG("NP_ExitCode was called", exits);
    Forbid();
    if (FindTask((STRPTR)"procend 3") == t) {
        BOOL waits = t->tc_State == TS_WAIT;

        t->tc_Node.ln_Name = "stays";
        Permit();
        P_BOOL("the process waits", waits);
    } else {
        Permit();
        probe_s("the process is gone\n");
    }
}

int main(void)
{
    LONG a, kind, i;
    ULONG before;

    for (i = 0; i < 4; i++)
        UnLock(CreateDir((STRPTR)dirs[i]));
    UnLock(CreateDir((STRPTR)"T:pe_path"));
    full("CLI, returns", TRUE, FALSE, 0x7654321, FALSE);
    full("CLI, Exit()", TRUE, TRUE, 0x12345678, FALSE);
    full("CLI, NP_ExitCode waits", TRUE, TRUE, -2, TRUE);
    full("no CLI, Exit()", FALSE, TRUE, 0x12345678, FALSE);

    by_system();

    P_SECTION("released is");
    for (kind = 0; kind < 4; kind++)
        for (a = NOTHING; a < ACTIONS; a++) {
            if (kind >= 2 && (a == ZERO || a == CLEAR_FLAGS))
                continue;           /* there is nothing to keep */
            which(a, kind);
            if (a != NOTHING && a != OWN_EXIT && kind < 2)
                which(a | IN_EXIT, kind);
        }

    P_SECTION("segments freed");
    segment("no tag", 0, TAG_IGNORE, FALSE);
    segment("NP_FreeSeglist", 0, NP_FreeSeglist, FALSE);
    segment("NP_FreeSeglist, NP_Entry", 0, NP_FreeSeglist, TRUE);
    segment("NP_FreeSeglist, another in pr_SegList", 1, NP_FreeSeglist, FALSE);
    segment("NP_FreeSeglist, none in pr_SegList", 2, NP_FreeSeglist, FALSE);
    segment("NP_FreeSeglist, flag cleared", 3, NP_FreeSeglist, FALSE);
    segment("no tag, flag set", 4, TAG_IGNORE, FALSE);

    P_SECTION("Exit() in NP_ExitCode");
    nested(TRUE);
    nested(FALSE);

    P_SECTION("memory");
    how = 0;
    which(NOTHING, 0);
    before = AvailMem(MEMF_ANY);
    for (i = 0; i < 10; i++) {
        CreateNewProcTags(NP_Entry, (ULONG)child, NP_Name, (ULONG)"procend", NP_Cli, TRUE, NP_ExitCode, (ULONG)own_exit,
                          NP_Arguments, (ULONG)"x\n", TAG_DONE);
        Delay(3);
    }
    P_BOOL("lost in ten", (LONG)(before - AvailMem(MEMF_ANY)) > 200);
    for (i = 0; i < 4; i++)
        DeleteFile((STRPTR)dirs[i]);
    DeleteFile((STRPTR)"T:pe_path");
    return 0;
}
