/*
 * Probe: a picture object in a window, as a viewer shows it: AddDTObject(),
 * the messages of the layout, the drawing, scrolling, RemoveDTObject(), and
 * DTM_FRAMEBOX, the methods, and layouts without a screen.
 */
#include <intuition/icclass.h>
#include "dtprobe.h"

static const ULONG four[] = { 4L << 16, 0xaaaaaaaa, 0xaaaaaaaa, 0xaaaaaaaa, 0, 0, 0,
    0xffffffff, 0xffffffff, 0xffffffff, 0x66666666, 0x88888888, 0xbbbbbbbb, 0 };

static void window_pixels(struct Window *w, LONG x0, LONG y0, LONG x1, LONG y1)
{
    ULONG hash = 2166136261UL;
    LONG x, y;

    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++) {
            hash ^= ReadPixel(w->RPort, x, y);
            hash *= 16777619UL;
        }
    P_HEX("  pixels", hash);
    probe_s("  row:");
    for (x = x0; x <= x1; x++) {
        probe_ch(' ');
        probe_dec(ReadPixel(w->RPort, x, y0 + 2));
    }
    probe_ch('\n');
}

static void show_tag(struct TagItem *t)
{
    static const struct { ULONG tag; const char *name; } names[] = {
        { GA_ID, "GA_ID" }, { DTA_TopVert, "TopVert" }, { DTA_VisibleVert, "VisibleVert" },
        { DTA_TotalVert, "TotalVert" }, { DTA_VertUnit, "VertUnit" }, { DTA_TopHoriz, "TopHoriz" },
        { DTA_VisibleHoriz, "VisibleHoriz" }, { DTA_TotalHoriz, "TotalHoriz" },
        { DTA_HorizUnit, "HorizUnit" }, { DTA_NominalVert, "NominalVert" },
        { DTA_NominalHoriz, "NominalHoriz" }, { DTA_Title, "Title" }, { DTA_Busy, "Busy" },
        { DTA_Sync, "Sync" }, { DTA_ErrorLevel, "ErrorLevel" }, { DTA_ErrorNumber, "ErrorNumber" } };
    LONG i;

    for (i = 0; i < (LONG)(sizeof(names) / sizeof(names[0])); i++)
        if (names[i].tag == t->ti_Tag) {
            probe_s("  ");
            if (t->ti_Tag == DTA_Title)
                P_STR(names[i].name, (char *)t->ti_Data);
            else
                P_LONG(names[i].name, t->ti_Data);
            return;
        }
    if (t->ti_Tag == DTA_Data)
        P_NULL("  Data", (void *)t->ti_Data);
    else
        P_HEX("  tag", t->ti_Tag);
}

/* the messages of the next frames */
static void messages(struct Window *w)
{
    struct IntuiMessage *m;
    LONG i;

    for (i = 0; i < 25; i++) {
        Delay(1);
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            P_HEX("message", m->Class);
            if (m->Class == IDCMP_IDCMPUPDATE) {
                struct TagItem *t = m->IAddress;
                for (; t && t->ti_Tag != TAG_DONE; t++)
                    if (t->ti_Tag != TAG_IGNORE)
                        show_tag(t);
            }
            ReplyMsg((struct Message *)m);
        }
    }
}

static ULONG set1(Object *o, struct Window *w, ULONG tag, ULONG data)
{
    struct TagItem t[2];

    t[0].ti_Tag = tag; t[0].ti_Data = data;
    t[1].ti_Tag = TAG_DONE;
    return SetDTAttrsA(o, w, NULL, t);
}

static void frame_info(const char *label, struct FrameInfo *f)
{
    P_SECTION(label);
    P_HEX("PropertyFlags", f->fri_PropertyFlags);
    P_LONG("Resolution.x", f->fri_Resolution.x);
    P_LONG("Resolution.y", f->fri_Resolution.y);
    P_BYTES("bits", &f->fri_RedBits, 3);
    P_LONG("Width", f->fri_Dimensions.Width);
    P_LONG("Height", f->fri_Dimensions.Height);
    P_LONG("Depth", f->fri_Dimensions.Depth);
    P_NULL("Screen", f->fri_Screen);
    P_NULL("ColorMap", f->fri_ColorMap);
    P_HEX("Flags", f->fri_Flags);
}

/* DTM_WRITE: the chunks of the file */
static void written(Object *o, ULONG mode)
{
    static UBYTE buf[2048];
    struct dtWrite wr;
    BPTR fh = Open((STRPTR)"T:probe.out", MODE_NEWFILE);
    LONG len, at, i;
    ULONG size;
    char id[5];

    wr.MethodID = DTM_WRITE;
    wr.dtw_GInfo = NULL;
    wr.dtw_FileHandle = fh;
    wr.dtw_Mode = mode;
    wr.dtw_AttrList = NULL;
    P_LONG("DTM_WRITE", method(o, (Msg)&wr) != 0);
    Close(fh);
    fh = Open((STRPTR)"T:probe.out", MODE_OLDFILE);
    len = Read(fh, buf, sizeof(buf));
    Close(fh);
    if (len < 12)
        return;
    P_BYTES("  form", buf, 4);
    P_BYTES("  type", buf + 8, 4);
    P_LONG("  size fits", (LONG)(buf[4] << 24 | buf[5] << 16 | buf[6] << 8 | buf[7]) == len - 8);
    id[4] = 0;
    for (at = 12; at + 8 <= len; at += 8 + ((size + 1) & ~1UL)) {
        for (i = 0; i < 4; i++)
            id[i] = buf[at + i];
        size = (ULONG)buf[at + 4] << 24 | (ULONG)buf[at + 5] << 16 | buf[at + 6] << 8 | buf[at + 7];
        P_STR("  chunk", id);
        if (size > 48)
            continue;           /* BODY: read back below */
        P_LONG("   size", size);
        P_BYTES("   data", buf + at + 8, size);
    }
}

/* DTM_FRAMEBOX: which bytes of the program's FrameInfo it writes, and whether it
 * keeps out of what lies around that.  Filled twice with different values, so that
 * no byte looks untouched by chance. */
static void frame_written(Object *o, const char *what, ULONG size, ULONG flags, BOOL none)
{
    static struct { UBYTE before[16]; struct FrameInfo fri; UBYTE after[16]; } g[2];
    struct FrameInfo want;
    struct dtFrameBox fb;
    UBYTE *a = (UBYTE *)&g[0], *b = (UBYTE *)&g[1];
    LONG i, first = -1, last = -1, n = 0;

    for (i = 0; i < (LONG)sizeof(want); i++)
        ((UBYTE *)&want)[i] = 0;
    want.fri_Dimensions.Width = 40;
    want.fri_Dimensions.Height = 24;
    want.fri_Dimensions.Depth = 1;
    fb.MethodID = DTM_FRAMEBOX;
    fb.dtf_GInfo = NULL;
    fb.dtf_ContentsInfo = &want;
    fb.dtf_SizeFrameInfo = size;
    fb.dtf_FrameFlags = flags;
    for (i = 0; i < (LONG)sizeof(g[0]); i++) {
        a[i] = 0xa5;
        b[i] = 0x5a;
    }
    for (i = 0; i < 2; i++) {
        fb.dtf_FrameInfo = none ? NULL : &g[i].fri;
        P_BOOL(what, DoDTMethodA(o, NULL, NULL, (Msg)&fb) != 0);
    }
    for (i = 0; i < (LONG)sizeof(g[0]); i++)
        if (a[i] != 0xa5 || b[i] != 0x5a) {
            if (first < 0)
                first = i - 16;
            last = i - 16;
            n++;
        }
    P_LONG("  bytes written", n);
    P_LONG("  first", first);
    P_LONG("  last", last);
}

int main(void)
{
    static struct FrameInfo want, got;
    struct dtFrameBox fb;
    struct Screen *s;
    struct Window *w;
    Object *o;
    LONG n, i;
    ULONG *m;

    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    DataTypesBase = OpenLibrary((STRPTR)"datatypes.library", 39);
    if (!GfxBase || !IntuitionBase || !DataTypesBase)
        return 20;
    {
        struct TagItem st[] = { { SA_Depth, 2 }, { SA_Colors32, (ULONG)four }, { SA_Width, 320 },
            { SA_Height, 100 }, { SA_SharePens, TRUE }, { TAG_DONE, 0 } };
        s = OpenScreenTagList(NULL, st);
    }
    for (i = 0; i < 4; i++)
        ObtainPen(s->ViewPort.ColorMap, i, 0, 0, 0, PEN_NO_SETCOLOR);
    {
        struct TagItem wt[] = { { WA_CustomScreen, (ULONG)s }, { WA_Left, 0 }, { WA_Top, 12 }, { WA_Width, 60 },
            { WA_Height, 40 }, { WA_IDCMP, IDCMP_IDCMPUPDATE | IDCMP_REFRESHWINDOW }, { WA_Title, (ULONG)"P" },
            { WA_SimpleRefresh, TRUE }, { TAG_DONE, 0 } };
        w = OpenWindowTagList(NULL, wt);
    }
    make_ilbm("T:probe.ilbm", F_PLAIN | F_PACKED | F_TEXTS);
    if (!w || !(o = load("T:probe.ilbm", GA_ID, 7)))
        return 20;

    for (n = 0; n < (LONG)sizeof(got); n++)
        ((UBYTE *)&got)[n] = 0;
    fb.MethodID = DTM_FRAMEBOX;
    fb.dtf_GInfo = NULL;
    fb.dtf_ContentsInfo = &want;
    fb.dtf_FrameInfo = &got;
    fb.dtf_SizeFrameInfo = sizeof(got);
    fb.dtf_FrameFlags = 0;
    want.fri_Dimensions.Width = 40;
    want.fri_Dimensions.Height = 24;
    want.fri_Dimensions.Depth = 1;
    P_LONG("DTM_FRAMEBOX", DoDTMethodA(o, NULL, NULL, (Msg)&fb) != 0);
    frame_info("frame box", &got);
    /* FRAMEF_SPECIFY: nothing is written, and MultiView leaves the pointer unset then */
    frame_written(o, "whole", sizeof(struct FrameInfo), 0, FALSE);
    frame_written(o, "FRAMEF_SPECIFY", sizeof(struct FrameInfo), FRAMEF_SPECIFY, FALSE);
    frame_written(o, "12 bytes", 12, 0, FALSE);
    frame_written(o, "12 bytes, FRAMEF_SPECIFY", 12, FRAMEF_SPECIFY, FALSE);
    frame_written(o, "0 bytes", 0, 0, FALSE);
    frame_written(o, "FRAMEF_SPECIFY without a pointer", sizeof(struct FrameInfo), FRAMEF_SPECIFY, TRUE);

    P_SECTION("methods");
    if ((m = (ULONG *)GetDTMethods(o)))
        for (; *m != ~0UL; m++)
            P_HEX("method", *m);
    P_NULL("GetDTTriggerMethods", GetDTTriggerMethods(o));

    P_SECTION("added");
    {
        struct TagItem t[] = { { GA_Left, 10 }, { GA_Top, 14 }, { GA_Width, 30 }, { GA_Height, 16 },
            { ICA_TARGET, ICTARGET_IDCMP }, { TAG_DONE, 0 } };
        P_LONG("SetDTAttrs", SetDTAttrsA(o, NULL, NULL, t));
    }
    {
        /* the same attributes in a plain gadgetclass object */
        struct TagItem t[] = { { GA_Left, 11 }, { GA_Width, 31 }, { TAG_DONE, 0 } };
        Object *g = NewObjectA(NULL, (STRPTR)"gadgetclass", NULL);
        P_LONG("gadgetclass OM_SET", SetGadgetAttrsA((struct Gadget *)g, NULL, NULL, t));
        P_LONG("again", SetGadgetAttrsA((struct Gadget *)g, NULL, NULL, t));
        DisposeObject(g);
    }
    P_LONG("AddDTObject", AddDTObject(w, NULL, o, -1));
    messages(w);
    window_pixels(w, 8, 12, 44, 32);
    P_SECTION("refreshed");
    RefreshDTObjectA(o, w, NULL, NULL);
    messages(w);
    window_pixels(w, 8, 12, 44, 32);
    num(o, "TopHoriz", DTA_TopHoriz);
    num(o, "VisibleHoriz", DTA_VisibleHoriz);
    num(o, "TotalHoriz", DTA_TotalHoriz);
    num(o, "VisibleVert", DTA_VisibleVert);
    num(o, "TotalVert", DTA_TotalVert);
    P_BYTES("gadget", &((struct Gadget *)o)->LeftEdge, 8);
    P_HEX("Flags", ((struct Gadget *)o)->Flags);
    P_HEX("Activation", ((struct Gadget *)o)->Activation);
    P_HEX("GadgetType", ((struct Gadget *)o)->GadgetType);
    P_LONG("GadgetID", ((struct Gadget *)o)->GadgetID);

    P_SECTION("scrolled");
    P_LONG("TopVert 5", set1(o, w, DTA_TopVert, 5));
    messages(w);
    window_pixels(w, 8, 12, 44, 32);
    P_LONG("TopHoriz 3", set1(o, w, DTA_TopHoriz, 3));
    messages(w);
    window_pixels(w, 8, 12, 44, 32);
    P_LONG("TopVert 100", set1(o, w, DTA_TopVert, 100));
    messages(w);
    num(o, "TopVert", DTA_TopVert);
    window_pixels(w, 8, 12, 44, 32);

    P_SECTION("removed");
    P_LONG("RemoveDTObject", RemoveDTObject(w, o) >= 0);
    messages(w);
    P_LONG("again", RemoveDTObject(w, o));
    num(o, "NumAlloc", PDTA_NumAlloc);
    P_LONG("a layout after it", layout(o, NULL));
    num(o, "NumAlloc", PDTA_NumAlloc);

    P_SECTION("a box larger than the picture");
    SetAPen(w->RPort, 2);
    RectFill(w->RPort, 4, 11, 55, 37);
    {
        struct TagItem t[] = { { GA_Left, 6 }, { GA_Top, 12 }, { GA_Width, 46 }, { GA_Height, 25 },
            { DTA_TopVert, 0 }, { DTA_TopHoriz, 0 }, { TAG_DONE, 0 } };
        SetDTAttrsA(o, NULL, NULL, t);
    }
    AddDTObject(w, NULL, o, -1);
    messages(w);
    RefreshDTObjectA(o, w, NULL, NULL);
    messages(w);
    window_pixels(w, 4, 11, 55, 37);
    for (n = 34; n < 38; n++) {
        P_LONG("line", n);
        P_LONG("  at 10", ReadPixel(w->RPort, 10, n));
        P_LONG("  at 48", ReadPixel(w->RPort, 48, n));
    }
    RemoveDTObject(w, o);
    DisposeDTObject(o);

    P_SECTION("written");
    make_ilbm("T:probe.ilbm", F_PLAIN | F_PACKED | F_TEXTS);
    if ((o = load("T:probe.ilbm", PDTA_Remap, FALSE))) {
        P_LONG("DTM_PROCLAYOUT", layout(o, NULL));
        written(o, DTWM_IFF);
        written(o, DTWM_RAW);
        DisposeDTObject(o);
        if ((o = load("T:probe.out", PDTA_Remap, FALSE))) {
            str(o, "ObjName", DTA_ObjName);
            layout(o, NULL);
            bitmap("BitMap", (struct BitMap *)get(o, PDTA_BitMap, &n), IW, IH);
            DisposeDTObject(o);
        }
        DeleteFile((STRPTR)"T:probe.out");
    }

    P_SECTION("two layouts, the first one without a screen");
    make_ilbm("T:probe.ilbm", F_PLAIN | F_PACKED);
    if ((o = load("T:probe.ilbm", PDTA_Remap, TRUE))) {
        P_LONG("DTM_PROCLAYOUT", layout(o, NULL));
        num(o, "NumAlloc", PDTA_NumAlloc);
        bitmap("BitMap", (struct BitMap *)get(o, PDTA_BitMap, &n), IW, IH);
        bitmap("DestBitMap", (struct BitMap *)get(o, PDTA_DestBitMap, &n), IW, IH);
        P_LONG("SetDTAttrs", set1(o, NULL, PDTA_Screen, (ULONG)s));
        P_LONG("DTM_PROCLAYOUT", layout(o, NULL));
        num(o, "NumAlloc", PDTA_NumAlloc);
        bitmap("BitMap", (struct BitMap *)get(o, PDTA_BitMap, &n), IW, IH);
        bitmap("DestBitMap", (struct BitMap *)get(o, PDTA_DestBitMap, &n), IW, IH);
        P_LONG("DTM_PROCLAYOUT", layout(o, NULL));
        num(o, "NumAlloc", PDTA_NumAlloc);
        bitmap("DestBitMap", (struct BitMap *)get(o, PDTA_DestBitMap, &n), IW, IH);
        DisposeDTObject(o);
    }
    DeleteFile((STRPTR)"T:probe.ilbm");
    CloseWindow(w);
    for (i = 0; i < 4; i++)
        ReleasePen(s->ViewPort.ColorMap, i);
    CloseScreen(s);
    CloseLibrary(DataTypesBase);
    CloseLibrary((struct Library *)IntuitionBase);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
