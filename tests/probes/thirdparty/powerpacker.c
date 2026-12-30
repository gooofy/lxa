/*
 * Probe: powerpacker.library 36.10 by Nico François, from an application's
 * drawer (on the reference it is added to LIBS: for this run).
 * rdd: app library ProTracker4.1/libs/powerpacker.library
 * - it is loaded, and changes the vector of FreeMem() (its README says so);
 * - it crunches data and loads the crunched file again, with every
 *   decrunching effect, encrypted, under the name with ".pp", and files that
 *   are not crunched; the errors of ppLoadData();
 * - the memory it hands out can be freed, and all of it comes back;
 * - it is expunged, and what becomes of the vector then.
 * It asks for a password with a function of ours: its own requester needs
 * reqtools.library.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;

#define LIBNAME "powerpacker.library"
#define SIZE    20000

/* offsets and registers: PPLib release 1.6, fd/powerpacker_lib.fd */
static struct Library *PPBase = NULL;

static LONG load(const char *name, ULONG col, UBYTE **buf, ULONG *len, APTR func)
{
    register LONG d0 __asm("d0") = (LONG)col;
    register ULONG d1 __asm("d1") = MEMF_PUBLIC;
    register const char *a0 __asm("a0") = name;
    register UBYTE **a1 __asm("a1") = buf;
    register ULONG *a2 __asm("a2") = len;
    register APTR a3 __asm("a3") = func;
    register struct Library *a6 __asm("a6") = PPBase;
    __asm volatile("jsr -30(a6)" : "+r"(d0), "+r"(d1), "+r"(a0), "+r"(a1)
                   : "r"(a2), "r"(a3), "r"(a6) : "cc", "memory");
    return d0;
}

static ULONG string_call(int key, const char *s)
{
    register ULONG d0 __asm("d0");
    register const char *a0 __asm("a0") = s;
    register struct Library *a6 __asm("a6") = PPBase;
    if (key)
        __asm volatile("jsr -48(a6)" : "=r"(d0), "+r"(a0) : "r"(a6) : "d1", "a1", "cc", "memory");
    else
        __asm volatile("jsr -42(a6)" : "=r"(d0), "+r"(a0) : "r"(a6) : "d1", "a1", "cc", "memory");
    return d0;
}
#define checksum(s) (string_call(0, s) & 0xffff)
#define passkey(s)  string_call(1, s)

static void decrypt(UBYTE *buf, ULONG len, ULONG key)
{
    register ULONG d0 __asm("d0") = len;
    register ULONG d1 __asm("d1") = key;
    register UBYTE *a0 __asm("a0") = buf;
    register struct Library *a6 __asm("a6") = PPBase;
    __asm volatile("jsr -54(a6)" : "+r"(d0), "+r"(d1), "+r"(a0) : "r"(a6) : "a1", "cc", "memory");
}

static APTR alloc_info(ULONG eff, ULONG speedup)
{
    register ULONG d0 __asm("d0") = eff;
    register ULONG d1 __asm("d1") = speedup;
    register APTR a0 __asm("a0") = NULL;
    register APTR a1 __asm("a1") = NULL;
    register struct Library *a6 __asm("a6") = PPBase;
    __asm volatile("jsr -96(a6)" : "+r"(d0), "+r"(d1), "+r"(a0), "+r"(a1) : "r"(a6) : "cc", "memory");
    return (APTR)d0;
}

static void free_info(APTR info)
{
    register APTR a0 __asm("a0") = info;
    register struct Library *a6 __asm("a6") = PPBase;
    __asm volatile("jsr -102(a6)" : "+r"(a0) : "r"(a6) : "d0", "d1", "a1", "cc", "memory");
}

static ULONG crunch(APTR info, UBYTE *buf, ULONG len)
{
    register ULONG d0 __asm("d0") = len;
    register APTR a0 __asm("a0") = info;
    register UBYTE *a1 __asm("a1") = buf;
    register struct Library *a6 __asm("a6") = PPBase;
    __asm volatile("jsr -108(a6)" : "+r"(d0), "+r"(a0), "+r"(a1) : "r"(a6) : "d1", "cc", "memory");
    return d0;
}

static ULONG write_header(BPTR fh, ULONG eff, ULONG crypt, ULONG sum)
{
    register ULONG d0 __asm("d0") = fh;
    register ULONG d1 __asm("d1") = eff;
    register ULONG d2 __asm("d2") = crypt;
    register ULONG d3 __asm("d3") = sum;
    register struct Library *a6 __asm("a6") = PPBase;
    __asm volatile("jsr -114(a6)" : "+r"(d0), "+r"(d1) : "r"(d2), "r"(d3), "r"(a6) : "a0", "a1", "cc", "memory");
    return d0;
}

static APTR error_message(LONG err)
{
    register LONG d0 __asm("d0") = err;
    register struct Library *a6 __asm("a6") = PPBase;
    __asm volatile("jsr -132(a6)" : "+r"(d0) : "r"(a6) : "d1", "a0", "a1", "cc", "memory");
    return (APTR)d0;
}

static APTR freemem_vector(void)
{
    return *(APTR *)((UBYTE *)SysBase - 210 + 2);
}

static void fill(UBYTE *b)
{
    static const char text[] = "Amiga PowerPacker data, line ";
    ULONG x = 1;
    int i;

    for (i = 0; i < SIZE; i++) {
        x = x * 1103515245UL + 12345;
        b[i] = (i / 100) % 3 ? text[i % 29] : (UBYTE)(x >> 20);
    }
}

static int same(const UBYTE *a, const UBYTE *b, ULONG n)
{
    while (n--)
        if (*a++ != *b++)
            return 0;
    return 1;
}

static void save(const char *name, const UBYTE *data, ULONG len, int crunched, ULONG eff, ULONG crypt, ULONG sum)
{
    BPTR fh = Open((STRPTR)name, MODE_NEWFILE);

    if (!fh) {
        P_STR("cannot write", name);
        return;
    }
    if (crunched)
        P_BOOL("  header written", write_header(fh, eff, crypt, sum));
    Write(fh, (APTR)data, len);
    Close(fh);
}

static UBYTE *g_plain;

static void try(const char *name, ULONG col, APTR func)
{
    UBYTE *buf = NULL;
    ULONG len = 0;
    LONG err = load(name, col, &buf, &len, func);

    P_STR("load", name);
    P_LONG("  error", err);
    if (err) {
        P_NULL("  its message", error_message(err));
        return;
    }
    P_LONG("  length", len);
    P_BOOL("  the data", len <= SIZE && same(buf, g_plain, len));
    FreeMem(buf, len);
}

/* The library asks for a password: arguments on the stack, and all registers
 * have to be kept (pplib.doc), so there is a frame around the C function. */
static LONG g_asked;
static ULONG g_sum;
LONG __stdargs password_c(char *pw, ULONG sum)
{
    static const char secret[] = "sesame";
    int i;

    g_asked++;
    g_sum = sum & 0xffff;
    for (i = 0; i < (int)sizeof(secret); i++)
        pw[i] = secret[i];
    return TRUE;
}

__asm(
"       .text\n"
"_password:\n"
"       movem.l d1-d7/a0-a6,-(sp)\n"
"       move.l  64(sp),-(sp)\n"
"       move.l  64(sp),-(sp)\n"
"       jsr     _password_c\n"
"       addq.l  #8,sp\n"
"       movem.l (sp)+,d1-d7/a0-a6\n"
"       rts\n");
extern void password(void);
__asm(
"       .text\n"
"_no_password:\n"
"       moveq   #0,d0\n"
"       rts\n");
extern void no_password(void);

int main(void)
{
    static const char *effs[] = { "fast", "mediocre", "good", "very good", "best" };
    UBYTE *work;
    APTR before = freemem_vector();
    ULONG free_before, len = 0, sum;
    ULONG i;

    P_SECTION("open");
    P_NULL("version 37", OpenLibrary((STRPTR)LIBNAME, 37));
    PPBase = OpenLibrary((STRPTR)LIBNAME, 36);
    P_NULL(LIBNAME, PPBase);
    if (!PPBase)
        return 20;
    P_LONG("version", PPBase->lib_Version);
    P_LONG("revision", PPBase->lib_Revision);
    P_BOOL("FreeMem() has another vector", freemem_vector() != before);

    g_plain = AllocMem(SIZE, MEMF_PUBLIC);
    work = AllocMem(SIZE, MEMF_PUBLIC);
    if (!g_plain || !work)
        return 20;
    fill(g_plain);
    save("T:pp.warm", g_plain, 10, 0, 0, 0, 0);        /* what the first file costs */
    free_before = AvailMem(MEMF_ANY);

    P_SECTION("crunch");
    for (i = 0; i < 5; i++) {
        APTR info = alloc_info(i, 2);

        P_STR("efficiency", effs[i]);
        P_NULL("  info", info);
        CopyMem(g_plain, work, SIZE);
        len = crunch(info, work, SIZE);
        free_info(info);
        P_LONG("  length", len);
        /* not the last bits: they are filled up at random, on 3.1 too */
        P_HEX("  hash", len > 8 && len <= SIZE ? probe_hash(work, len - 8) : 0);
        save("T:pp.file", work, len, 1, i, FALSE, 0);
        try("T:pp.file", 4, (APTR)-1);
    }

    P_SECTION("decrunching effects");
    for (i = 0; i < 4; i++)
        try("T:pp.file", i, (APTR)-1);

    P_SECTION("other names and files");
    save("T:pp.name.pp", work, len, 1, 4, FALSE, 0);
    try("T:pp.name", 4, (APTR)-1);
    save("T:pp.plain", g_plain, 1234, 0, 0, 0, 0);
    try("T:pp.plain", 4, (APTR)-1);
    save("T:pp.empty", g_plain, 0, 0, 0, 0, 0);
    try("T:pp.empty", 4, (APTR)-1);
    try("T:pp.missing", 4, (APTR)-1);

    P_SECTION("encrypted");
    sum = checksum("sesame");
    P_HEX("checksum", sum);
    P_HEX("key", passkey("sesame"));
    decrypt(work, len - 4, passkey("sesame"));
    save("T:pp.secret", work, len, 1, 4, TRUE, sum);
    try("T:pp.secret", 4, (APTR)-1);
    try("T:pp.secret", 4, (APTR)no_password);
    try("T:pp.secret", 4, (APTR)password);
    P_LONG("asked", g_asked);
    P_BOOL("for our password", g_sum == sum);

    DeleteFile((STRPTR)"T:pp.warm");
    DeleteFile((STRPTR)"T:pp.file");
    DeleteFile((STRPTR)"T:pp.name.pp");
    DeleteFile((STRPTR)"T:pp.plain");
    DeleteFile((STRPTR)"T:pp.empty");
    DeleteFile((STRPTR)"T:pp.secret");

    P_SECTION("memory and end");
    P_BOOL("all memory is back", AvailMem(MEMF_ANY) >= free_before);
    FreeMem(work, SIZE);
    FreeMem(g_plain, SIZE);
    CloseLibrary(PPBase);
    work = AllocMem(0x7ffffff0, MEMF_ANY);              /* expunges what is closed */
    P_NULL("too large", work);
    Forbid();
    PPBase = (struct Library *)FindName(&SysBase->LibList, (STRPTR)LIBNAME);
    Permit();
    P_NULL("in the list", PPBase);
    P_BOOL("FreeMem() has its old vector", freemem_vector() == before);
    work = AllocMem(100, MEMF_PUBLIC);
    if (work)
        FreeMem(work, 100);
    P_BOOL("FreeMem() works", work != NULL);
    return 0;
}
