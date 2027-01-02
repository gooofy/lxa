/*
 * Probe: arp.library 39.1, the one of ARP 1.3 (the AmigaDOS Resource
 * Project).  lxa does not ship it; the file is that of the app vim-5.3, and
 * without it the probe is skipped (share/lxa/THIRD-PARTY.md: where to get it).
 * rdd: app library vim-5.3/libs/arp.library
 * - it is loaded, and a version it does not have is refused;
 * - texts, numbers, patterns, output, environment variables, tracked
 *   memory;
 * - SyncRun() hands a program its arguments in the buffer of Input()
 *   (probe dos/inputbuf).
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
#include <string.h>
#include "probe.h"

extern struct ExecBase *SysBase;

/* offsets and registers as in the interface files for arp.library */
static struct Library *ArpBase = NULL;

#define CALL(name, off) \
static LONG name(LONG d0_, LONG d1_, const void *a0_, const void *a1_) \
{ \
    register LONG d0 __asm("d0") = d0_; \
    register LONG d1 __asm("d1") = d1_; \
    register const void *a0 __asm("a0") = a0_; \
    register const void *a1 __asm("a1") = a1_; \
    register struct Library *a6 __asm("a6") = ArpBase; \
    __asm volatile("jsr -" #off "(a6)" : "+r"(d0), "+r"(d1), "+r"(a0), "+r"(a1) \
                   : "r"(a6) : "cc", "memory"); \
    return d0; \
}
CALL(arp_printf, 228)
CALL(arp_puts, 240)
CALL(arp_atol, 258)
CALL(arp_getenv, 282)
CALL(arp_setenv, 288)
CALL(arp_dosallocmem, 342)
CALL(arp_dosfreemem, 348)
CALL(arp_freetaskreslist, 372)
CALL(arp_allocmem, 390)
CALL(arp_patternmatch, 432)
CALL(arp_strcmp, 522)
CALL(arp_toupper, 534)
CALL(arp_syncrun, 540)
CALL(arp_preparse, 558)
CALL(arp_lmult, 600)
CALL(arp_tackon, 624)
CALL(arp_basename, 630)

int main(void)
{
    static const char *pats[] = { "#?.c", "*.[ch]", "~*.info", "a?c" };
    static const char *names[] = { "main.c", "x.h", "x.info", "abc" };
    LONG args[3] = { (LONG)"text", 42, 0x1234 };
    char buf[64];
    int p, n;

    P_SECTION("open");
    P_NULL("version 40", OpenLibrary((STRPTR)"arp.library", 40));
    ArpBase = OpenLibrary((STRPTR)"arp.library", 39);
    P_NULL("version 39", ArpBase);
    if (!ArpBase)
        return 20;
    P_LONG("version", ArpBase->lib_Version);
    P_LONG("revision", ArpBase->lib_Revision);

    P_SECTION("texts and numbers");
    P_STR("BaseName", (const char *)arp_basename(0, 0, "SYS:Tools/Commodities/Blanker", NULL));
    strcpy(buf, "RAM:drawer");
    arp_tackon(0, 0, buf, "file");
    P_STR("TackOn", buf);
    P_LONG("Atol", arp_atol(0, 0, "-1234", NULL));
    P_LONG("LMult", arp_lmult(100000, 21, NULL, NULL));
    P_LONG("ToUpper", arp_toupper('q', 0, NULL, NULL) & 0xff);
    P_BOOL("Strcmp, other case", arp_strcmp(0, 0, "Amiga", "AMIGA") != 0);
    P_BOOL("Strcmp, other text", arp_strcmp(0, 0, "Amiga", "Amigo") != 0);
    for (p = 0; p < 4; p++) {
        P_STR("pattern", pats[p]);
        P_BOOL("  has wildcards", arp_preparse(0, 0, pats[p], buf));
        for (n = 0; n < 4; n++) {
            probe_s("  ");
            P_BOOL(names[n], arp_patternmatch(0, 0, buf, names[n]));
        }
    }

    P_SECTION("output");
    arp_printf(0, 0, "%s, %ld, $%lx\n", args);
    arp_puts(0, 0, NULL, "a line");

    P_SECTION("environment");
    P_BOOL("Setenv", arp_setenv(0, 0, "lxaprobe", "a value"));
    buf[0] = 0;
    P_NULL("Getenv", (APTR)arp_getenv(sizeof(buf), 0, "lxaprobe", buf));
    P_STR("  value", buf);
    arp_setenv(0, 0, "lxaprobe", NULL);

    P_SECTION("memory");
    {
        APTR m = (APTR)arp_dosallocmem(100, 0, NULL, NULL);

        P_NULL("DosAllocMem", m);
        if (m)
            arp_dosfreemem(0, 0, NULL, m);
        P_NULL("ArpAllocMem", (APTR)arp_allocmem(1000, MEMF_CLEAR, NULL, NULL));
        arp_freetaskreslist(0, 0, NULL, NULL);
    }

    P_SECTION("SyncRun");
    {
        BPTR l;

        P_LONG("C:MakeDir", arp_syncrun(0, 0, "C:MakeDir", "T:lxaprobe_arp\n"));
        l = Lock((STRPTR)"T:lxaprobe_arp", ACCESS_READ);
        P_BOOL("the drawer is there", l);
        UnLock(l);
        P_LONG("again", arp_syncrun(0, 0, "C:MakeDir", "T:lxaprobe_arp\n"));
        P_BOOL("DeleteFile", DeleteFile((STRPTR)"T:lxaprobe_arp"));
        P_LONG("no such program", arp_syncrun(0, 0, "C:lxaprobe_none", "\n"));
    }

    CloseLibrary(ArpBase);
    return 0;
}
