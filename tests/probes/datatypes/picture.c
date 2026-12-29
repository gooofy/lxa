/*
 * Probe: a picture through datatypes.library, as programs load their own:
 * NewDTObject() with an ILBM file, attributes before and after the layout,
 * with and without remapping, files with faults, and the class libraries
 * behind it.  AmigaWriter 2.20 opens its title picture this way and sends
 * DTM_PROCLAYOUT to the object itself, not through DoDTMethodA().
 */
#include "dtprobe.h"

static void classes(Object *o)
{
    struct IClass *cl;

    for (cl = OCLASS(o); cl; cl = cl->cl_Super)
        P_STR("class", cl->cl_ID ? (char *)cl->cl_ID : "(none)");
}

static void common(Object *o)
{
    LONG n;
    struct BitMapHeader *bh;
    struct ColorRegister *cr;
    ULONG *regs, i, colours;

    num(o, "NominalHoriz", DTA_NominalHoriz);
    num(o, "NominalVert", DTA_NominalVert);
    num(o, "TotalHoriz", DTA_TotalHoriz);
    num(o, "TotalVert", DTA_TotalVert);
    num(o, "VisibleHoriz", DTA_VisibleHoriz);
    num(o, "VisibleVert", DTA_VisibleVert);
    num(o, "TopHoriz", DTA_TopHoriz);
    num(o, "TopVert", DTA_TopVert);
    num(o, "HorizUnit", DTA_HorizUnit);
    num(o, "VertUnit", DTA_VertUnit);
    num(o, "TotalPHoriz", DTA_TotalPHoriz);
    num(o, "SourceType", DTA_SourceType);
    num(o, "GroupID", DTA_GroupID);
    str(o, "Title", DTA_Title);
    str(o, "ObjName", DTA_ObjName);
    str(o, "ObjAuthor", DTA_ObjAuthor);
    str(o, "ObjAnnotation", DTA_ObjAnnotation);
    str(o, "ObjCopyright", DTA_ObjCopyright);
    str(o, "ObjVersion", DTA_ObjVersion);
    str(o, "Name", DTA_Name);
    ptr(o, "Handle", DTA_Handle);
    ptr(o, "DataType", DTA_DataType);
    ptr(o, "Methods", DTA_Methods);
    ptr(o, "TriggerMethods", DTA_TriggerMethods);
    ptr(o, "TextAttr", DTA_TextAttr);
    ptr(o, "FrameInfo", DTA_FrameInfo);
    ptr(o, "Domain", DTA_Domain);
    num(o, "UserData", DTA_UserData);
    num(o, "ObjectID", DTA_ObjectID);
    num(o, "ModeID", PDTA_ModeID);
    num(o, "NumColors", PDTA_NumColors);
    num(o, "NumAlloc", PDTA_NumAlloc);
    num(o, "Remap", PDTA_Remap);
    ptr(o, "Screen", PDTA_Screen);
    num(o, "FreeSourceBitMap", PDTA_FreeSourceBitMap);
    ptr(o, "Grab", PDTA_Grab);
    ptr(o, "ColorRegisters", PDTA_ColorRegisters);
    ptr(o, "CRegs", PDTA_CRegs);
    ptr(o, "GRegs", PDTA_GRegs);
    ptr(o, "ColorTable", PDTA_ColorTable);
    ptr(o, "ColorTable2", PDTA_ColorTable2);
    ptr(o, "Allocated", PDTA_Allocated);
    ptr(o, "ClassBitMap", PDTA_ClassBitMap);
    num(o, "SourceMode", PDTA_SourceMode);
    num(o, "DestMode", PDTA_DestMode);
    num(o, "an unknown one", TAG_USER + 0x4711);

    bh = (struct BitMapHeader *)get(o, PDTA_BitMapHeader, &n);
    if (n && bh)
        P_BYTES("BitMapHeader", bh, sizeof(*bh));
    colours = get(o, PDTA_NumColors, &n);
    if (colours > 8)
        colours = 0;
    cr = (struct ColorRegister *)get(o, PDTA_ColorRegisters, &n);
    if (n && cr)
        P_BYTES("ColorRegisters", cr, colours * 3);
    regs = (ULONG *)get(o, PDTA_CRegs, &n);
    for (i = 0; n && regs && i < colours * 3; i += 3)
        P_BYTES("CRegs", regs + i, 12);
    regs = (ULONG *)get(o, PDTA_GRegs, &n);
    for (i = 0; n && regs && i < colours * 3; i += 3)
        P_BYTES("GRegs", regs + i, 12);
    bitmap("BitMap", (struct BitMap *)get(o, PDTA_BitMap, &n), IW, IH);
    bitmap("DestBitMap", (struct BitMap *)get(o, PDTA_DestBitMap, &n), IW, IH);
}

static void tables(Object *o)
{
    LONG n;
    UBYTE *t = (UBYTE *)get(o, PDTA_ColorTable, &n);

    if (n && t)
        P_BYTES("ColorTable", t, 8);
    t = (UBYTE *)get(o, PDTA_ColorTable2, &n);
    if (n && t)
        P_BYTES("ColorTable2", t, 8);
}

int main(void)
{
    static const ULONG four[] = { 4L << 16, 0xaaaaaaaa, 0xaaaaaaaa, 0xaaaaaaaa, 0, 0, 0,
        0xffffffff, 0xffffffff, 0xffffffff, 0x66666666, 0x88888888, 0xbbbbbbbb, 0 };
    Object *o;
    struct Screen *s;
    LONG n;

    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    DataTypesBase = OpenLibrary((STRPTR)"datatypes.library", 39);
    if (!GfxBase || !IntuitionBase || !DataTypesBase)
        return 20;

    P_SECTION("without remapping");
    make_ilbm("T:probe.ilbm", F_PACKED | F_TEXTS);
    if ((o = load("T:probe.ilbm", PDTA_Remap, FALSE))) {
        classes(o);
        common(o);
        P_LONG("DTM_PROCLAYOUT", layout(o, NULL));
        P_SECTION("after the layout");
        common(o);
        DisposeDTObject(o);
    }

    P_SECTION("remapped to a screen of four colours");
    {
        struct TagItem st[] = { { SA_Depth, 2 }, { SA_Colors32, (ULONG)four }, { SA_Width, 320 },
            { SA_Height, 100 }, { SA_Quiet, TRUE }, { SA_Behind, TRUE }, { SA_SharePens, TRUE }, { TAG_DONE, 0 } };
        s = OpenScreenTagList(NULL, st);
    }
    P_NULL("screen", s);
    make_ilbm("T:probe.ilbm", F_PLAIN);
    if ((o = load("T:probe.ilbm", PDTA_Remap, TRUE))) {
        struct TagItem t[2] = { { PDTA_Screen, 0 }, { TAG_DONE, 0 } };

        t[0].ti_Data = (ULONG)s;
        P_LONG("SetDTAttrs(PDTA_Screen)", SetDTAttrsA(o, NULL, NULL, t));
        P_LONG("DTM_PROCLAYOUT", layout(o, NULL));
        common(o);
        tables(o);
        DisposeDTObject(o);
    }
    if (s)
        CloseScreen(s);

    P_SECTION("no colours");
    make_ilbm("T:probe.ilbm", F_NOCMAP);
    if ((o = load("T:probe.ilbm", PDTA_Remap, FALSE))) {
        num(o, "NumColors", PDTA_NumColors);
        ptr(o, "ColorRegisters", PDTA_ColorRegisters);
        bitmap("BitMap", (struct BitMap *)get(o, PDTA_BitMap, &n), IW, IH);
        DisposeDTObject(o);
    }
    P_SECTION("no body");
    make_ilbm("T:probe.ilbm", F_NOBODY);
    if ((o = load("T:probe.ilbm", PDTA_Remap, FALSE)))
        DisposeDTObject(o);
    P_SECTION("half of the body");
    make_ilbm("T:probe.ilbm", F_SHORT);
    if ((o = load("T:probe.ilbm", PDTA_Remap, FALSE)))
        DisposeDTObject(o);
    P_SECTION("an unknown compression");
    make_ilbm("T:probe.ilbm", F_BADPACK);
    if ((o = load("T:probe.ilbm", PDTA_Remap, FALSE)))
        DisposeDTObject(o);
    P_SECTION("another group");
    make_ilbm("T:probe.ilbm", 0);
    if ((o = load("T:probe.ilbm", DTA_GroupID, GID_SOUND)))
        DisposeDTObject(o);
    {
        struct TagItem t[2] = { { DTA_GroupID, GID_SOUND }, { TAG_DONE, 0 } };

        SetIoErr(0);
        o = NewDTObjectA((APTR)"T:probe.ilbm", t);
        P_NULL("sound", o);
        P_LONG("IoErr", IoErr());
        if (o)
            DisposeDTObject(o);
    }

    P_SECTION("a picture of the program");
    {
        struct TagItem t[] = { { DTA_SourceType, DTST_RAM }, { DTA_GroupID, GID_PICTURE },
            { PDTA_NumColors, 4 }, { DTA_ObjName, (ULONG)"Mine" }, { TAG_DONE, 0 } };

        SetIoErr(0);
        o = NewDTObjectA(NULL, t);
        P_NULL("object", o);
        if (o) {
            classes(o);
            common(o);
            DisposeDTObject(o);
        }
    }
    DeleteFile((STRPTR)"T:probe.ilbm");

    CloseLibrary(DataTypesBase);
    CloseLibrary((struct Library *)IntuitionBase);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
