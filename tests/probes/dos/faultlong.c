/*
 * Probe (Task S12d): PrintFault() with a header that is long.
 */
#include <dos/dos.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include "probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;

int main(void)
{
    static const WORD lengths[] = {70, 79, 80, 81, 120, 200, 255, 256, 300, 600};
    static char header[601];
    int i, n;

    for (i = 0; i < (int)(sizeof(lengths) / sizeof(lengths[0])); i++) {
        BOOL ok;

        for (n = 0; n < lengths[i]; n++)
            header[n] = 'a' + n % 26;
        header[n] = 0;
        Printf((STRPTR)"%ld\n", (LONG)n);
        ok = PrintFault(ERROR_LINE_TOO_LONG, (STRPTR)header);
        Printf((STRPTR)"%s %ld\n", (LONG)(ok ? "yes" : "no"), IoErr());
    }
    return 0;
}
