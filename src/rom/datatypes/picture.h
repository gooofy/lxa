/*
 * lxa - what picture.datatype and its subclasses share.
 *
 * (C) 2026 by G. Bartsch. Licensed under the MIT License.
 */
#ifndef LXA_DATATYPES_PICTURE_H
#define LXA_DATATYPES_PICTURE_H

#include <dos/dos.h>
#include <graphics/gfx.h>
#include <graphics/modeid.h>
#include <graphics/displayinfo.h>
#include <graphics/view.h>
#include <libraries/iffparse.h>
#include <datatypes/datatypes.h>
#include <datatypes/datatypesclass.h>
#include <datatypes/pictureclass.h>
#include <clib/dos_protos.h>
#include <inline/dos.h>
#include <clib/iffparse_protos.h>
#include <inline/iffparse.h>
#include <clib/datatypes_protos.h>
#include <inline/datatypes.h>

#include "../gadgets/classlib.h"

extern struct DosLibrary *DOSBase;
extern struct Library    *IFFParseBase;

/* bytes of a row of a plane in an ILBM */
#define ILBM_ROW(w) ((((ULONG)(w) + 15) >> 4) << 1)

/* one attribute of an object, 0 when it does not know it */
static inline ULONG picture_attr(Object *o, ULONG tag)
{
    ULONG v = 0;

    return GetAttr(tag, o, &v) ? v : 0;
}

/* OM_SET to the superclass */
static inline ULONG picture_super_set(Class *cl, Object *o, struct TagItem *tags)
{
    struct opSet set;

    set.MethodID = OM_SET;
    set.ops_AttrList = tags;
    set.ops_GInfo = NULL;
    return CL_DoSuperMethodA(cl, o, (Msg)&set);
}

#endif
