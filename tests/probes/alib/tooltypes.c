/*
 * Probe: amiga.lib ArgArrayInit(), ArgArrayDone(), ArgString() and ArgInt(), for
 * a program from the command line and for one from Workbench with an icon.
 */
#include <workbench/startup.h>
#include <workbench/workbench.h>
#include <clib/icon_protos.h>
#include <inline/icon.h>
#include "alibprobe.h"

struct Library *IconBase = NULL;

static void show(STRPTR *types)
{
    static const char *const entries[] = {"PRI", "pri", "HEX", "NEGATIVE", "TEXT", "EMPTY", "SWITCH", "MIXED", "SPACE",
                                          "MISSING", "PR", NULL};
    int i;

    for (i = 0; entries[i]; i++) {
        probe_s(entries[i]);
        probe_s(": ");
        probe_dec(ArgInt((CONST_STRPTR *)types, (STRPTR)entries[i], -99));
        probe_s(", ");
        P_STR("", (char *)ArgString((CONST_STRPTR *)types, (STRPTR)entries[i], (STRPTR)"(default)"));
    }
    P_NULL("default NULL", ArgString((CONST_STRPTR *)types, (STRPTR)"MISSING", NULL));
}

int main(void)
{
    static char *cli[] = {"program", "PRI=5", "HEX=$10", "NEGATIVE=-7", "TEXT=some text", "EMPTY=", "SWITCH", "MIXED=12abc",
                          "SPACE= 8", NULL};
    static char *types[] = {"PRI=6", "HEX=0x10", "NEGATIVE=-8", "TEXT=of the icon", "EMPTY=", "SWITCH", "MIXED=13abc",
                            "SPACE= 9", "(PR=1)", NULL};
    static char *alone[] = {"program", NULL};
    struct DiskObject *icon;
    struct WBStartup startup = {{{0}}};
    struct WBArg arg[2];
    STRPTR *got;
    BPTR dir, before;

    IconBase = OpenLibrary((STRPTR)"icon.library", 37);

    P_SECTION("command line");
    all_from_here();
    got = ArgArrayInit(9, (CONST_STRPTR *)cli);
    P_BOOL("the arguments", got && (got[0] == (STRPTR)cli[1] || got[1] == (STRPTR)cli[1]));
    show(got);
    ArgArrayDone();
    all_back("ArgArrayDone");
    got = ArgArrayInit(1, (CONST_STRPTR *)alone);
    P_LONG("without arguments, ArgInt", ArgInt((CONST_STRPTR *)got, (STRPTR)"PRI", 3));
    ArgArrayDone();

    P_SECTION("no array");
    P_LONG("ArgInt", ArgInt(NULL, (STRPTR)"PRI", 4));
    P_STR("ArgString", (char *)ArgString(NULL, (STRPTR)"PRI", (STRPTR)"(default)"));

    P_SECTION("Workbench");
    icon = GetDefDiskObject(WBTOOL);
    got = (STRPTR *)icon->do_ToolTypes;
    icon->do_ToolTypes = (STRPTR *)types;
    P_BOOL("PutDiskObject", PutDiskObject((STRPTR)"T:alibprobe_tool", icon));
    icon->do_ToolTypes = got;
    FreeDiskObject(icon);

    dir = Lock((STRPTR)"T:", SHARED_LOCK);
    arg[0].wa_Lock = dir;
    arg[0].wa_Name = (STRPTR)"alibprobe_tool";
    arg[1].wa_Lock = dir;
    arg[1].wa_Name = (STRPTR)"project";
    startup.sm_NumArgs = 2;
    startup.sm_ArgList = arg;
    before = CurrentDir(dir);
    CurrentDir(before);
    got = ArgArrayInit(0, (CONST_STRPTR *)&startup);
    P_NULL("array", got);
    P_BOOL("current directory as before", CurrentDir(before) == before);
    if (got)
        show(got);
    ArgArrayDone();
    arg[0].wa_Name = (STRPTR)"noicon";
    got = ArgArrayInit(0, (CONST_STRPTR *)&startup);
    P_NULL("without an icon", got);
    P_LONG("ArgInt", ArgInt((CONST_STRPTR *)got, (STRPTR)"PRI", 4));
    ArgArrayDone();

    UnLock(dir);
    P_BOOL("icon deleted", DeleteFile((STRPTR)"T:alibprobe_tool.info"));
    CloseLibrary(IconBase);
    return 0;
}
