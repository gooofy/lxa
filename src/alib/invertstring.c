/*
 * invertstring.c - InvertString(), FreeIEvents()
 *
 * Copyright (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */

#include <devices/inputevent.h>
#include <exec/memory.h>
#include <libraries/commodities.h>

#include <proto/commodities.h>
#include <proto/exec.h>
#include <clib/alib_protos.h>

VOID FreeIEvents(struct InputEvent *events)
{
    while (events)
    {
        struct InputEvent *next = events->ie_NextEvent;

        FreeMem(events, sizeof(*events));
        events = next;
    }
}

/* The event for what is at *str, which moves on; `text` has room for a copy. */
static BOOL invert(CONST_STRPTR *str, UBYTE *text, struct InputEvent *event, CONST struct KeyMap *km)
{
    const UBYTE *s = (const UBYTE *)*str;
    ULONG c = *s++;

    if (c == '<')
    {
        IX ix = {IX_VERSION};
        UBYTE *p = text;

        while (*s && *s != '>')
            *p++ = *s++;
        *p = 0;
        if (!*s || ParseIX((CONST_STRPTR)text, &ix) != 0)
            return FALSE;
        *str = (CONST_STRPTR)(s + 1);
        event->ie_Class = ix.ix_Class;
        event->ie_Code = ix.ix_Code;
        event->ie_Qualifier = ix.ix_Qualifier;
        return TRUE;
    }
    if (c == '\\')
        switch (*s++)
        {
            case 'n':
            case 'r':
                c = '\r';
                break;
            case 't':
                c = '\t';
                break;
            case '0':
                c = 0;
                break;
            case '\\':
                break;
            default:
                return FALSE;
        }
    *str = (CONST_STRPTR)s;
    event->ie_Class = IECLASS_RAWKEY;
    if (!InvertKeyMap(c, event, km))
        event->ie_Class = IECLASS_NULL;     /* no key makes it */
    return TRUE;
}

struct InputEvent *InvertString(CONST_STRPTR str, CONST struct KeyMap *km)
{
    struct InputEvent *events = NULL;
    BOOL ok = TRUE;
    ULONG size = 1;
    CONST_STRPTR p;
    UBYTE *text;

    for (p = str; *p; p++)
        size++;
    text = AllocMem(size, MEMF_ANY);
    if (!text)
        return NULL;
    while (ok && *str)
    {
        struct InputEvent *event = AllocMem(sizeof(*event), MEMF_PUBLIC | MEMF_CLEAR);

        ok = event && invert(&str, text, event, km);
        if (event)
        {
            event->ie_NextEvent = events;       /* the last one comes first */
            events = event;
        }
    }
    FreeMem(text, size);
    if (!ok)
    {
        FreeIEvents(events);
        return NULL;
    }
    return events;
}
