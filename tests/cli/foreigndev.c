/*
 * A device that is not lxa's, for tests/cli/test_cli.py, which puts the name it
 * needs into the file.  As 1.3's printer.device does without a printer, it
 * refuses to open and leaves a task that waits for ever.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/devices.h>
#include <exec/errors.h>
#include <exec/io.h>
#include <exec/resident.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>

#define SYSBASE struct ExecBase *SysBase = *(struct ExecBase * volatile *)4

int start(void) { return -1; }

static char name[];
static const APTR inittab[];

const struct Resident romtag = {
    RTC_MATCHWORD, (struct Resident *)&romtag, (APTR)(&romtag + 1), RTF_AUTOINIT, 34,
    NT_DEVICE, 0, name, name, (APTR)inittab
};

static char name[32] = "NAME-OF-THE-DEVICE-------------";

static struct Task task;
static ULONG stack[512];

static void waits(void)
{
    SYSBASE;

    Wait(0);
}

static struct Device *init(register struct Device *dev __asm("d0"))
{
    SYSBASE;

    task.tc_Node.ln_Type = NT_TASK;
    task.tc_Node.ln_Name = name;
    task.tc_SPLower = stack;
    task.tc_SPUpper = task.tc_SPReg = stack + sizeof(stack) / sizeof(stack[0]);
    task.tc_MemEntry.lh_Head = (struct Node *)&task.tc_MemEntry.lh_Tail;
    task.tc_MemEntry.lh_TailPred = (struct Node *)&task.tc_MemEntry.lh_Head;
    AddTask(&task, (APTR)waits, NULL);
    return dev;
}

static void open(register struct IORequest *io __asm("a1"))
{
    io->io_Error = IOERR_OPENFAIL;
}

static ULONG null(void) { return 0; }

static const APTR funcs[] = { (APTR)open, (APTR)null, (APTR)null, (APTR)null, (APTR)null, (APTR)null, (APTR)-1 };
static const APTR inittab[] = { (APTR)sizeof(struct Device), (APTR)funcs, NULL, (APTR)init };
