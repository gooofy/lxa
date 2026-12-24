/*
 * Probe (Phase 281): AppIcons and AppMenuItems outlive a failing
 * allocation while nobody has workbench.library open.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <workbench/workbench.h>
#include <clib/exec_protos.h>
#include <clib/wb_protos.h>
#include <clib/icon_protos.h>
#include <inline/exec.h>
#include <inline/wb.h>
#include <inline/icon.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct Library *WorkbenchBase = NULL, *IconBase = NULL;

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct DiskObject *dob;
    struct AppMenuItem *item;
    struct AppIcon *icon = NULL;
    APTR p;
    int i;

    WorkbenchBase = OpenLibrary((STRPTR)"workbench.library", 37);
    IconBase = OpenLibrary((STRPTR)"icon.library", 37);
    if (!port || !WorkbenchBase || !IconBase)
        return 20;
    dob = GetDefDiskObject(WBTOOL);
    item = AddAppMenuItemA(1, 2, (STRPTR)"lxaprobe", port, NULL);
    if (dob)
        icon = AddAppIconA(3, 4, (STRPTR)"lxaprobe", port, 0, dob, NULL);
    P_NULL("AddAppMenuItem", item);
    P_NULL("AddAppIcon", icon);
    CloseLibrary(WorkbenchBase);

    p = AllocMem(0x7ffffff0, MEMF_ANY);
    if (p)
        FreeMem(p, 0x7ffffff0);
    /* use memory that was freed */
    for (i = 0; i < 64; i++) {
        ULONG *q = AllocMem(64 + i * 4, MEMF_ANY);
        if (q) {
            q[4] = 0xa5a5a5a5;
            FreeMem(q, 64 + i * 4);
        }
    }

    WorkbenchBase = OpenLibrary((STRPTR)"workbench.library", 37);
    P_NULL("workbench.library again", WorkbenchBase);
    P_BOOL("RemoveAppMenuItem", (item && RemoveAppMenuItem(item)) ? 1 : 0);
    P_BOOL("RemoveAppIcon", (icon && RemoveAppIcon(icon)) ? 1 : 0);
    if (dob)
        FreeDiskObject(dob);
    CloseLibrary(IconBase);
    CloseLibrary(WorkbenchBase);
    DeleteMsgPort(port);
    return 0;
}
