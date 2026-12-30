/*
 * WHICH - find a command the way the shell does
 *
 * Template: FILE/A,NORES/S,RES/S,ALL/S
 *
 * Search order (as the shell): the resident list ("RES <name>"), the
 * internal commands ("INTERNAL <name>"), the current directory, the path
 * (cli_CommandDir) and C: - files are shown with their full name.  NORES
 * skips the resident list, RES searches only there, ALL shows every match.
 * Nothing found: no output, RC 5, IoErr() 205, or 0 when the last directory has
 * a drawer or a file without the protection bit e (parity cassign).
 */

#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>

#include <string.h>

extern struct DosLibrary *DOSBase;
extern struct ExecBase *SysBase;

#ifndef CMD_INTERNAL
#define CMD_INTERNAL -2
#endif
#ifndef CMD_DISABLED
#define CMD_DISABLED -999
#endif

#define TEMPLATE "FILE/A,NORES/S,RES/S,ALL/S"

enum { A_FILE, A_NORES, A_RES, A_ALL, A_COUNT };

struct PathEntry {
    BPTR next;
    BPTR lock;
};

static int found = 0;
static LONG last_err = ERROR_OBJECT_NOT_FOUND;  /* of the last directory looked at */

/* name in directory 'dir': print its full name, if the shell would run it */
static BOOL try_dir(BPTR dir, const char *name)
{
    BPTR old = CurrentDir(dir);
    BPTR lock = Lock((STRPTR)name, SHARED_LOCK);
    BOOL ok = FALSE;

    last_err = lock ? 0 : IoErr();
    CurrentDir(old);
    if (lock) {
        struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
        char full[512];
        if (fib && Examine(lock, fib) && fib->fib_DirEntryType < 0 &&
            (!(fib->fib_Protection & FIBF_EXECUTE) || (fib->fib_Protection & FIBF_SCRIPT)) &&
            NameFromLock(lock, (STRPTR)full, sizeof(full))) {
            Printf((STRPTR)"%s\n", (LONG)full);
            found++;
            ok = TRUE;
        }
        if (fib)
            FreeDosObject(DOS_FIB, fib);
        UnLock(lock);
    }
    return ok;
}

int main(void)
{
    LONG args[A_COUNT];
    struct RDArgs *rda;
    struct Process *me = (struct Process *)FindTask(NULL);
    struct CommandLineInterface *cli = Cli();
    const char *name;
    BOOL all;

    memset(args, 0, sizeof(args));
    rda = ReadArgs((STRPTR)TEMPLATE, args, NULL);
    if (!rda) {
        /* AmigaOS 3.1: RC 5 */
        PrintFault(IoErr(), NULL);
        return RETURN_WARN;
    }
    name = (char *)args[A_FILE];
    all = args[A_ALL] != 0;

    if (!args[A_NORES] && !strchr(name, ':') && !strchr(name, '/')) {
        struct Segment *seg;
        Forbid();
        seg = FindSegment((STRPTR)name, NULL, FALSE);
        if (seg) {
            Permit();
            Printf((STRPTR)"RES %s\n", (LONG)name);
            found++;
        } else {
            seg = FindSegment((STRPTR)name, NULL, TRUE);
            Permit();
            if (seg && seg->seg_UC == CMD_INTERNAL) {
                char nm[64];
                int l = seg->seg_Name[0];
                if (l > 63)
                    l = 63;
                CopyMem(&seg->seg_Name[1], nm, l);
                nm[l] = '\0';
                Printf((STRPTR)"INTERNAL %s\n", (LONG)nm);
                found++;
            }
        }
    }

    if (!args[A_RES] && (all || !found)) {
        BOOL done = FALSE;
        BOOL here = strchr(name, ':') || strchr(name, '/');     /* nowhere else */
        if (try_dir(me->pr_CurrentDir, name) && !all)
            done = TRUE;
        if (!done && !here && cli) {
            struct PathEntry *pe;
            for (pe = BADDR(cli->cli_CommandDir); pe && !done; pe = BADDR(pe->next))
                if (try_dir(pe->lock, name) && !all)
                    done = TRUE;
        }
        if (!done && !here) {
            /* the first of C:'s directories that has the name, though it may be
             * a drawer, which the shell passes over (parity cassign) */
            char in_c[260];

            if (strlen(name) < sizeof(in_c) - 2) {
                strcpy(in_c, "C:");
                strcat(in_c, name);
                try_dir(me->pr_CurrentDir, in_c);
            }
        }
    }

    FreeArgs(rda);
    if (!found) {
        SetIoErr(last_err);
        return RETURN_WARN;
    }
    return 0;
}
