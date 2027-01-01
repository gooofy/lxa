/*
 * waitbeam.c - waitbeam()
 *
 * Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */

#include <proto/graphics.h>
#include <clib/alib_protos.h>

/* until the beam is in this line or below it */
VOID waitbeam(LONG line)
{
    while (VBeamPos() < line)
        ;
}
