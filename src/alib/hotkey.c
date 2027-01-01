/*
 * hotkey.c - HotKey()
 *
 * Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */

#include <libraries/commodities.h>

#include <proto/commodities.h>
#include <clib/alib_protos.h>

CxObj *HotKey(CONST_STRPTR description, struct MsgPort *port, LONG id)
{
    CxObj *filter = CxFilter(description), *sender, *translator;

    if (CxObjError(filter))         /* NULL or a bad description */
    {
        DeleteCxObjAll(filter);
        return NULL;
    }
    sender = CxSender(port, id);
    translator = CxTranslate(NULL);
    if (sender)
        AttachCxObj(filter, sender);
    if (translator)
        AttachCxObj(filter, translator);
    if (!sender || !translator)
    {
        DeleteCxObjAll(filter);
        return NULL;
    }
    return filter;
}
