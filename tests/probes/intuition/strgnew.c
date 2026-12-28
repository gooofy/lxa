/*
 * Probe (Task S12b): what a new strgclass object holds, with and without
 * STRINGA_MaxChars, for a number, a text, a buffer of the program and none.
 * 3.1 writes the whole value, however small MaxChars is; numbers of 10 digits
 * hang it then, so only short ones are here.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/sghooks.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase = NULL;

static void show(const char *when, struct Gadget *g)
{
    struct StringInfo *si = (struct StringInfo *)g->SpecialInfo;
    ULONG v = 0x55555555;

    probe_s(when);
    probe_s(": max "); probe_dec(si->MaxChars);
    probe_s(" \""); probe_s((char *)si->Buffer);
    probe_s("\" long "); probe_dec(si->LongInt);
    probe_s(" num "); probe_dec(si->NumChars);
    probe_s(" pos "); probe_dec(si->BufferPos); probe_ch('/'); probe_dec(si->DispPos);
    probe_s(" undo "); probe_s(si->UndoBuffer ? "yes" : "no");
    probe_s(" act "); probe_hex(g->Activation, 4);
    GetAttr(STRINGA_LongVal, (Object *)g, &v);
    probe_s(" get "); probe_dec((LONG)v);
    probe_ch('\n');
}

static void one(const char *what, ULONG t1, ULONG d1, ULONG t2, ULONG d2, ULONG st, ULONG sd)
{
    struct Gadget *g = (struct Gadget *)NewObject(NULL, (UBYTE *)"strgclass", GA_Width, 100, GA_Height, 12,
                                                  t1, d1, t2, d2, TAG_END);

    if (!g)
    {
        probe_s(what); probe_s(": no object\n");
        return;
    }
    show(what, g);
    if (st)
    {
        SetAttrs((Object *)g, st, sd, TAG_END);
        show("  set", g);
    }
    DisposeObject((Object *)g);
}

int main(void)
{
    static char buf[40], none = 0;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    if (!IntuitionBase)
        return 20;
    P_SECTION("no STRINGA_MaxChars");
    one("nothing", TAG_IGNORE, 0, TAG_IGNORE, 0, STRINGA_TextVal, (ULONG)"hello");
    one("nothing", TAG_IGNORE, 0, TAG_IGNORE, 0, STRINGA_LongVal, 1234);
    one("long 0", STRINGA_LongVal, 0, TAG_IGNORE, 0, STRINGA_LongVal, -98);
    one("long 1234", STRINGA_LongVal, 1234, TAG_IGNORE, 0, STRINGA_TextVal, (ULONG)"hello");
    one("text", STRINGA_TextVal, (ULONG)"Hello", TAG_IGNORE, 0, STRINGA_LongVal, 7);
    one("empty text", STRINGA_TextVal, (ULONG)&none, TAG_IGNORE, 0, STRINGA_TextVal, (ULONG)"hello");
    strcpy(buf, "mine");
    one("buffer", STRINGA_Buffer, (ULONG)buf, TAG_IGNORE, 0, 0, 0);
    strcpy(buf, "mine");
    one("buffer, long 5", STRINGA_Buffer, (ULONG)buf, STRINGA_LongVal, 5, 0, 0);
    P_SECTION("STRINGA_MaxChars");
    one("4, long 0", STRINGA_MaxChars, 4, STRINGA_LongVal, 0, STRINGA_LongVal, 12345);
    one("4, long 12345", STRINGA_MaxChars, 4, STRINGA_LongVal, 12345, 0, 0);
    one("4, long -123", STRINGA_MaxChars, 4, STRINGA_LongVal, -123, 0, 0);
    one("4, text", STRINGA_MaxChars, 4, STRINGA_TextVal, (ULONG)"Hello", 0, 0);
    one("2, text", STRINGA_MaxChars, 2, STRINGA_TextVal, (ULONG)"Hello", STRINGA_TextVal, (ULONG)"abc");
    one("3, text", STRINGA_MaxChars, 3, STRINGA_TextVal, (ULONG)"Hello", STRINGA_TextVal, (ULONG)"abc");
    one("5, text", STRINGA_MaxChars, 5, STRINGA_TextVal, (ULONG)"Hello", STRINGA_TextVal, (ULONG)"World");
    one("6, text", STRINGA_MaxChars, 6, STRINGA_TextVal, (ULONG)"Hello", STRINGA_TextVal, (ULONG)"World");
    one("7, text", STRINGA_MaxChars, 7, STRINGA_TextVal, (ULONG)"Hello", STRINGA_TextVal, (ULONG)"World");
    one("40, pos 3", STRINGA_MaxChars, 40, STRINGA_BufferPos, 3, STRINGA_TextVal, (ULONG)"World");
    one("40, pos 3", STRINGA_MaxChars, 40, STRINGA_BufferPos, 3, STRINGA_LongVal, 12345);
    one("40, disp 2", STRINGA_MaxChars, 40, STRINGA_DispPos, 2, STRINGA_TextVal, (ULONG)"World");
    one("128, text", STRINGA_MaxChars, 128, STRINGA_TextVal, (ULONG)"Hello", 0, 0);
    one("129, text", STRINGA_MaxChars, 129, STRINGA_TextVal, (ULONG)"Hello", 0, 0);
    one("1, long 5", STRINGA_MaxChars, 1, STRINGA_LongVal, 5, 0, 0);
    one("300, text", STRINGA_MaxChars, 300, STRINGA_TextVal, (ULONG)"Hello", 0, 0);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
