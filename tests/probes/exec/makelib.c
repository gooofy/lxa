/*
 * Probe (Phase 282): MakeLibrary() when there is no memory for the library, and
 * what it returns of its init function.  The sizes are larger than any memory:
 *   MakeLibrary(), InitResident() with RTF_AUTOINIT, and OpenLibrary() of a disk
 *   library with such a RomTag (its code: a RomTag, an InitTable of 512 MB and
 *   vectors that return 0)
 */
#include <exec/types.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <exec/resident.h>
#include <dos/dos.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

#define TOO_LARGE 0x20000000

static const UBYTE libfile[] = {
    0x00, 0x00, 0x03, 0xf3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x14,
    0x00, 0x00, 0x03, 0xe9, 0x00, 0x00, 0x00, 0x14, 0x70, 0x00, 0x4e, 0x75,
    0x4a, 0xfc, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x1e, 0x80, 0x01,
    0x09, 0x00, 0x00, 0x00, 0x00, 0x1e, 0x00, 0x00, 0x00, 0x1e, 0x00, 0x00,
    0x00, 0x30, 0x70, 0x72, 0x6f, 0x62, 0x65, 0x62, 0x69, 0x67, 0x2e, 0x6c,
    0x69, 0x62, 0x72, 0x61, 0x72, 0x79, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xff, 0xff, 0x00, 0x0c, 0x00, 0x0c, 0x00, 0x0c, 0x00, 0x0c, 0xff, 0xff,
    0x70, 0x00, 0x4e, 0x75, 0x00, 0x00, 0x03, 0xec, 0x00, 0x00, 0x00, 0x06,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0x0a,
    0x00, 0x00, 0x00, 0x12, 0x00, 0x00, 0x00, 0x16, 0x00, 0x00, 0x00, 0x1a,
    0x00, 0x00, 0x00, 0x34, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0xf2
};

static LONG g_calls;
static struct Library *g_seen;

__attribute__((used)) struct Library *init_c(struct Library *lib)
{
    g_calls++;
    g_seen = lib;
    return lib;
}

/* d0 = library, a0 = segList, a6 = SysBase */
void init_same(void);
void init_null(void);
void init_other(void);
void vec_null(void);
__asm__("    .text\n    .even\n"
        "    .globl _init_same\n_init_same:\n    move.l d0,-(sp)\n    jsr _init_c\n    addq.l #4,sp\n    rts\n"
        "    .globl _init_null\n_init_null:\n    move.l d0,-(sp)\n    jsr _init_c\n    addq.l #4,sp\n"
        "    moveq #0,d0\n    rts\n"
        "    .globl _init_other\n_init_other:\n    move.l d0,-(sp)\n    jsr _init_c\n    addq.l #4,sp\n"
        "    moveq #77,d0\n    rts\n"
        "    .globl _vec_null\n_vec_null:\n    moveq #0,d0\n    rts\n");

static APTR g_vectors[] = { (APTR)vec_null, (APTR)vec_null, (APTR)vec_null, (APTR)vec_null, (APTR)-1 };
static char g_name[] = "probemake.library";
static struct { ULONG size; APTR *vectors; APTR data; APTR init; } g_init = { TOO_LARGE, g_vectors, NULL, (APTR)init_same };
static struct Resident g_res = { RTC_MATCHWORD, &g_res, &g_res + 1, RTF_AUTOINIT, 7, NT_LIBRARY, 0, g_name, g_name, &g_init };

static void make(const char *label, APTR init, ULONG size)
{
    struct Library *lib;

    g_calls = 0;
    g_seen = NULL;
    lib = MakeLibrary(g_vectors, NULL, (APTR)init, size, 0);
    probe_s(label);
    probe_s(": ");
    probe_s(!lib ? "NULL" : lib == g_seen ? "the library" : lib == (APTR)77 ? "77" : "a library");
    probe_s(g_calls ? ", init called\n" : ", init not called\n");
    if (g_seen || (ULONG)lib > 77) {
        lib = g_seen ? g_seen : lib;
        FreeMem((UBYTE *)lib - lib->lib_NegSize, lib->lib_NegSize + lib->lib_PosSize);
    }
}

int main(void)
{
    BPTR fh, dir, old;
    struct Library *lib;

    make("no init", NULL, sizeof(struct Library));
    make("init returns the library", (APTR)init_same, sizeof(struct Library));
    make("init returns NULL", (APTR)init_null, sizeof(struct Library));
    make("init returns 77", (APTR)init_other, sizeof(struct Library));
    make("too large", (APTR)init_same, TOO_LARGE);

    g_calls = 0;
    P_BOOL("InitResident, too large", InitResident(&g_res, 0) != NULL);
    P_LONG("init calls", g_calls);
    P_BOOL("in the list", FindName(&SysBase->LibList, (STRPTR)g_name) != NULL);

    fh = Open((STRPTR)"T:probebig.library", MODE_NEWFILE);
    if (!fh)
        return 20;
    Write(fh, (APTR)libfile, sizeof(libfile));
    Close(fh);
    dir = Lock((STRPTR)"T:", SHARED_LOCK);
    old = CurrentDir(dir);
    lib = OpenLibrary((STRPTR)"probebig.library", 0);
    P_BOOL("OpenLibrary, too large", lib != NULL);
    P_BOOL("in the list", FindName(&SysBase->LibList, (STRPTR)"probebig.library") != NULL);
    CurrentDir(old);
    UnLock(dir);
    P_BOOL("the next one opens", (lib = OpenLibrary((STRPTR)"iffparse.library", 0)) != NULL);
    if (lib)
        CloseLibrary(lib);
    P_BOOL("file deleted", DeleteFile((STRPTR)"T:probebig.library"));
    return 0;
}
