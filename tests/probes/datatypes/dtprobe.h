/* What the probes of datatypes.library share: a method sent to the object
 * itself, attributes one by one, bitmaps, and an ILBM of our own. */
#ifndef PROBE_DTPROBE_H
#define PROBE_DTPROBE_H

#include <exec/types.h>
#include <exec/execbase.h>
#include <graphics/gfx.h>
#include <graphics/gfxbase.h>
#include <graphics/view.h>
#include <intuition/intuition.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <clib/datatypes_protos.h>
#include <clib/alib_protos.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include <inline/intuition.h>
#include <inline/datatypes.h>

#include "../probe.h"
#include "ilbmfile.h"

#define UNUSED __attribute__((unused))

extern struct ExecBase *SysBase;
struct GfxBase *GfxBase = NULL;
struct IntuitionBase *IntuitionBase = NULL;
struct Library *DataTypesBase = NULL;

static ULONG method(Object *o, Msg msg)
{
    struct IClass *cl = OCLASS(o);
    typedef ULONG (*fn)(register struct IClass *cl __asm("a0"), register Object *o __asm("a2"),
                        register Msg msg __asm("a1"));
    return ((fn)cl->cl_Dispatcher.h_Entry)(cl, o, msg);
}

UNUSED static ULONG layout(Object *o, struct GadgetInfo *gi)
{
    struct gpLayout l;

    l.MethodID = DTM_PROCLAYOUT;
    l.gpl_GInfo = gi;
    l.gpl_Initial = 1;
    return method(o, (Msg)&l);
}

/* one attribute: how many GetDTAttrs() got, and the value */
static ULONG get(Object *o, ULONG tag, LONG *n)
{
    ULONG v = 0x12345678;
    struct TagItem t[2];

    t[0].ti_Tag = tag; t[0].ti_Data = (ULONG)&v;
    t[1].ti_Tag = TAG_DONE;
    *n = GetDTAttrsA(o, t);
    return v;
}

UNUSED static void num(Object *o, const char *label, ULONG tag)
{
    LONG n;
    ULONG v = get(o, tag, &n);

    probe_s(label);
    if (!n)
        probe_s(" (not got)");
    if (v == 0x12345678) {
        probe_s(" untouched\n");
        return;
    }
    P_LONG("", v);
}

UNUSED static void ptr(Object *o, const char *label, ULONG tag)
{
    LONG n;
    ULONG v = get(o, tag, &n);

    probe_s(label);
    if (!n)
        probe_s(" (not got)");
    P_NULL("", v == 0x12345678 ? NULL : (void *)v);
}

UNUSED static void str(Object *o, const char *label, ULONG tag)
{
    LONG n;
    ULONG v = get(o, tag, &n);

    probe_s(label);
    if (!n)
        probe_s(" (not got)");
    P_STR("", v == 0x12345678 ? "?" : (char *)v);
}

UNUSED static void bitmap(const char *label, struct BitMap *bm, LONG w, LONG h)
{
    struct RastPort rp;
    ULONG hash = 2166136261UL;
    LONG x, y;

    probe_s(label);
    if (!bm) {
        probe_s(": none\n");
        return;
    }
    P_LONG(": depth", GetBitMapAttr(bm, BMA_DEPTH));
    InitRastPort(&rp);
    rp.BitMap = bm;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            hash ^= ReadPixel(&rp, x, y);
            hash *= 16777619UL;
        }
    P_HEX("  pixels", hash);
    probe_s("  row 0:");
    for (x = 0; x < w; x++) {
        probe_ch(' ');
        probe_dec(ReadPixel(&rp, x, 0));
    }
    probe_ch('\n');
}

static Object *load(const char *name, ULONG tag, ULONG data)
{
    struct TagItem t[4];
    Object *o;

    t[0].ti_Tag = DTA_GroupID; t[0].ti_Data = GID_PICTURE;
    t[1].ti_Tag = tag; t[1].ti_Data = data;
    t[2].ti_Tag = TAG_DONE;
    SetIoErr(0);
    o = NewDTObjectA((APTR)name, t);
    P_NULL("object", o);
    if (!o)
        P_LONG("IoErr", IoErr());
    return o;
}

#endif
