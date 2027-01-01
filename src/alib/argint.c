/*
 * argint.c - ArgInt()
 *
 * Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */

#include <proto/dos.h>
#include <proto/icon.h>
#include <clib/alib_protos.h>

LONG ArgInt(CONST_STRPTR *types, CONST_STRPTR entry, LONG otherwise)
{
    CONST_STRPTR value = (CONST_STRPTR)FindToolType(types, entry);
    LONG number = 0;

    if (!value)
        return otherwise;
    StrToLong(value, &number);
    return number;      /* 0 when it is none, like atoi() */
}
