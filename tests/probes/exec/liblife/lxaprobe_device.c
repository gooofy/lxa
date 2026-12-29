/*
 * lxaprobe.device, the device that the probes exec/devlife, libtask and
 * libvolreq write to T: or to a drawer of DEVS:.  Like lxaprobe.library its
 * vectors note themselves in the public port "lxaprobe.log".
 * Rebuild liblife/lxaprobe_device.h with liblife/build.sh.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/devices.h>
#include <exec/errors.h>
#include <exec/io.h>
#include <exec/resident.h>
#include <dos/dos.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "log.h"

int start(void) { return -1; }

struct Base {
    struct Device dev;
    UWORD pad;
    BPTR seg;
};

static const char name[];
static const APTR inittab[];

/* early in the hunk: AmigaOS 3.1 does not find one at its very end */
const struct Resident romtag = {
    RTC_MATCHWORD, (struct Resident *)&romtag, (APTR)(&romtag + 1), RTF_AUTOINIT, 3,
    NT_DEVICE, 0, (char *)name, (char *)name, (APTR)inittab
};

static const char name[] = "lxaprobe.device";

#define SYSBASE struct ExecBase *SysBase = *(struct ExecBase * volatile *)4

static struct Log *note(char c, struct IORequest *io)
{
    SYSBASE;
    BYTE nest = SysBase->TDNestCnt;
    struct Log *l = (struct Log *)FindPort((STRPTR)LOG_NAME);

    if (l && l->n < LOG_MAX)
    {
        l->ev[l->n].what = c;
        l->ev[l->n].forbidden = nest >= 0;
        l->ev[l->n++].byOpener = SysBase->ThisTask == l->opener;
    }
    if (l)
        l->io = io;
    if (l && l->hook)
        l->hook(l, c);
    return l;
}

static void free_base(struct Base *b)
{
    SYSBASE;
    struct Library *lib = &b->dev.dd_Library;

    FreeMem((UBYTE *)b - lib->lib_NegSize, lib->lib_NegSize + lib->lib_PosSize);
}

static struct Base *init(register struct Base *b __asm("d0"), register BPTR seg __asm("a0"))
{
    SYSBASE;
    struct Log *l = note('I', NULL);

    b->seg = seg;
    if (l && l->mode == LOG_INIT_FAILS)
    {
        free_base(b);
        return NULL;
    }
    if (l && l->mode == LOG_INIT_WAITS)
    {
        struct DosLibrary *DOSBase = (struct DosLibrary *)OpenLibrary((STRPTR)"dos.library", 0);
        Delay(20);
        CloseLibrary((struct Library *)DOSBase);
    }
    return b;
}

static void open(register struct Base *b __asm("a6"), register struct IORequest *io __asm("a1"))
{
    struct Log *l = note('O', io);

    if (l && l->mode == LOG_OPEN_FAILS)
    {
        io->io_Error = 17;
        return;
    }
    io->io_Error = 0;
    io->io_Unit = (struct Unit *)b;
    b->dev.dd_Library.lib_OpenCnt++;
    b->dev.dd_Library.lib_Flags &= ~LIBF_DELEXP;
}

static BPTR expunge(register struct Base *b __asm("a6"))
{
    SYSBASE;
    BPTR seg = b->seg;

    note('E', NULL);
    if (b->dev.dd_Library.lib_OpenCnt)
    {
        b->dev.dd_Library.lib_Flags |= LIBF_DELEXP;
        return 0;
    }
    Remove(&b->dev.dd_Library.lib_Node);
    free_base(b);
    return seg;
}

static BPTR close(register struct Base *b __asm("a6"), register struct IORequest *io __asm("a1"))
{
    note('C', io);
    if (--b->dev.dd_Library.lib_OpenCnt == 0 && (b->dev.dd_Library.lib_Flags & LIBF_DELEXP))
        return expunge(b);
    return 0;
}

static ULONG null(void) { return 0; }

static const APTR funcs[] = { (APTR)open, (APTR)close, (APTR)expunge, (APTR)null, (APTR)null, (APTR)null, (APTR)-1 };
static const APTR inittab[] = { (APTR)sizeof(struct Base), (APTR)funcs, NULL, (APTR)init };
