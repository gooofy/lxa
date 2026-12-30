/*
 * lxa_uname.h - what Oth_uname() (os_other.c) tells unx_uname() (unxfuncs.c)
 * of the system.  Not part of Regina.
 *
 * Copyright (C) 2026 by G. Bartsch. Licensed under the MIT License.
 */
#ifndef LXA_UNAME_H
#define LXA_UNAME_H

/* the longest of these texts is "standalone" */
struct regina_utsname
{
    char machine[16], nodename[16], release[16], sysname[16], version[16];
};

#endif
