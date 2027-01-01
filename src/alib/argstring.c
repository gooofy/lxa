/*
 * argstring.c - ArgString()
 *
 * Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */

#include <proto/icon.h>
#include <clib/alib_protos.h>

STRPTR ArgString(CONST_STRPTR *types, CONST_STRPTR entry, CONST_STRPTR otherwise)
{
    STRPTR value = (STRPTR)FindToolType(types, entry);

    return value ? value : (STRPTR)otherwise;
}
