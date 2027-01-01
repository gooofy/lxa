/*
 * argarray.c - ArgArrayInit(), ArgArrayDone()
 *
 * Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */

#include <workbench/startup.h>
#include <workbench/workbench.h>

#include <proto/dos.h>
#include <proto/icon.h>
#include <clib/alib_protos.h>

static struct DiskObject *s_icon;       /* whose tool types ArgArrayInit() returned */

STRPTR *ArgArrayInit(LONG argc, CONST_STRPTR *argv)
{
    struct WBArg *program;
    BPTR dir;

    if (argc)
        return (STRPTR *)argv;
    program = ((struct WBStartup *)argv)->sm_ArgList;
    dir = CurrentDir(program->wa_Lock);
    s_icon = GetDiskObject((STRPTR)program->wa_Name);
    CurrentDir(dir);
    return s_icon ? (STRPTR *)s_icon->do_ToolTypes : NULL;
}

VOID ArgArrayDone(VOID)
{
    if (s_icon)
        FreeDiskObject(s_icon);
    s_icon = NULL;
}
