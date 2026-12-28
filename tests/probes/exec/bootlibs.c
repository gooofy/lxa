/*
 * Probe (Phase 281): the libraries AmigaOS 3.1 loads from LIBS: right after
 * boot.  None is a ROM resident; locale.library is in memory because the
 * Startup-Sequence (IPrefs) opened it, asl, commodities and iffparse are not
 * there until a program opens them.
 *
 * Capture it on a freshly booted reference: on its own (--filter), as other
 * programs of a run leave the libraries they opened in memory.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/resident.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

int main(void)
{
    static const char *const libs[] = {
        "asl.library", "commodities.library", "iffparse.library", "locale.library",
        "diskfont.library",
    };
    int i;

    for (i = 0; i < (int)(sizeof(libs) / sizeof(libs[0])); i++) {
        struct Node *n;

        P_SECTION(libs[i]);
        P_NULL("FindResident", FindResident((STRPTR)libs[i]));
        Forbid();
        n = FindName(&SysBase->LibList, (STRPTR)libs[i]);
        Permit();
        P_BOOL("in LibList", n != NULL);
    }
    return 0;
}
