/*
 * lxaprobe.library, the library that the probes exec/liblife, disklibs,
 * libtask, libwait, libprio, libremove and the test exec/libload write to T:.
 * Each of its vectors notes itself in the public port "lxaprobe.log".
 * Rebuild liblife/lxaprobe_library.h with liblife/build.sh.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/resident.h>
#include <dos/dos.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "log.h"

int start(void) { return -1; }

struct Base {
    struct Library lib;
    UWORD pad;
    BPTR seg;
};

static const char name[];
static const APTR inittab[];

/* early in the hunk: AmigaOS 3.1 does not find one at its very end */
const struct Resident romtag = {
    RTC_MATCHWORD, (struct Resident *)&romtag, (APTR)(&romtag + 1), RTF_AUTOINIT, 3,
    NT_LIBRARY, 0, (char *)name, (char *)name, (APTR)inittab
};

static const char name[] = "lxaprobe.library";

#define SYSBASE struct ExecBase *SysBase = *(struct ExecBase * volatile *)4

static struct Log *note(char c)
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
    if (l && l->hook)
        l->hook(l, c);
    return l;
}

static void free_base(struct Base *b)
{
    SYSBASE;
    FreeMem((UBYTE *)b - b->lib.lib_NegSize, b->lib.lib_NegSize + b->lib.lib_PosSize);
}

static struct Base *init(register struct Base *b __asm("d0"), register BPTR seg __asm("a0"))
{
    SYSBASE;
    struct Log *l = note('I');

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

static struct Base *open(register struct Base *b __asm("a6"))
{
    struct Log *l = note('O');

    if (l && l->mode == LOG_OPEN_FAILS)
        return NULL;
    b->lib.lib_OpenCnt++;
    b->lib.lib_Flags &= ~LIBF_DELEXP;
    return b;
}

static BPTR expunge(register struct Base *b __asm("a6"))
{
    SYSBASE;
    BPTR seg = b->seg;

    note('E');
    if (b->lib.lib_OpenCnt)
    {
        b->lib.lib_Flags |= LIBF_DELEXP;
        return 0;
    }
    Remove(&b->lib.lib_Node);
    free_base(b);
    return seg;
}

static BPTR close(register struct Base *b __asm("a6"))
{
    note('C');
    if (--b->lib.lib_OpenCnt == 0 && (b->lib.lib_Flags & LIBF_DELEXP))
        return expunge(b);
    return 0;
}

static ULONG null(void) { return 0; }

static const APTR funcs[] = { (APTR)open, (APTR)close, (APTR)expunge, (APTR)null, (APTR)-1 };
static const APTR inittab[] = { (APTR)sizeof(struct Base), (APTR)funcs, NULL, (APTR)init };
