/*
 * Probe (Task S12f): pictures that are not as they should be: a bitmap of the
 * program's own without colours, ILBM files with more than 8 planes, damaged
 * ones that are laid out, and objects that are disposed of while their
 * layout runs.
 */
#include "dtprobe.h"

static struct Screen *s;

static void remapped(Object *o)
{
    struct TagItem t[2] = { { PDTA_Screen, 0 }, { TAG_DONE, 0 } };

    t[0].ti_Data = (ULONG)s;
    SetDTAttrsA(o, NULL, NULL, t);
    P_LONG("DTM_PROCLAYOUT", layout(o, NULL));
}

static void save(void)
{
    BPTR fh = Open((STRPTR)"T:odd.ilbm", MODE_NEWFILE);

    Write(fh, g_file, g_len);
    Close(fh);
}

/* a file of 16x2 pixels with this many planes, all bytes 0x55 */
static void deep(LONG planes)
{
    static UBYTE bmhd[20] = { 0, 16, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 16, 0, 2 };
    LONG n = planes * 4, i;
    UBYTE b = 0x55;
    Object *o;

    P_LONG("planes", planes);
    bmhd[8] = planes;
    g_len = 0;
    put("FORM", 4); put_long(4 + 28 + 8 + n); put("ILBMBMHD", 8); put_long(20);
    put(bmhd, 20);
    put("BODY", 4); put_long(n);
    for (i = 0; i < n; i++)
        put(&b, 1);
    save();
    if ((o = load("T:odd.ilbm", PDTA_Remap, FALSE)))
        DisposeDTObject(o);
}

/* the picture of ilbmfile.h, with a fault that is only seen when it is laid out */
static void damaged(const char *label, int flags, LONG at, UBYTE value, LONG len)
{
    LONG n;
    Object *o;

    P_SECTION(label);
    make_ilbm("T:odd.ilbm", F_PLAIN | flags);
    if (at)
        g_file[at < 0 ? g_len + at : at] = value;
    if (len)
        g_len -= len;
    save();
    if ((o = load("T:odd.ilbm", PDTA_Remap, TRUE))) {
        remapped(o);
        P_LONG("a bitmap", get(o, PDTA_BitMap, &n) != 0);
        DisposeDTObject(o);
        P_LONG("disposed", 1);
    }
}

int main(void)
{
    static const ULONG four[] = { 4L << 16, 0xaaaaaaaa, 0xaaaaaaaa, 0xaaaaaaaa, 0, 0, 0,
        0xffffffff, 0xffffffff, 0xffffffff, 0x66666666, 0x88888888, 0xbbbbbbbb, 0 };
    struct TagItem st[] = { { SA_Depth, 2 }, { SA_Colors32, (ULONG)four }, { SA_Width, 320 },
        { SA_Height, 100 }, { SA_Quiet, TRUE }, { SA_Behind, TRUE }, { SA_SharePens, TRUE }, { TAG_DONE, 0 } };
    LONG i, n;
    Object *o;

    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    DataTypesBase = OpenLibrary((STRPTR)"datatypes.library", 39);
    if (!GfxBase || !IntuitionBase || !DataTypesBase || !(s = OpenScreenTagList(NULL, st)))
        return 20;
    for (i = 0; i < 4; i++)
        ObtainPen(s->ViewPort.ColorMap, i, 0, 0, 0, PEN_NO_SETCOLOR);

    P_SECTION("more than 8 planes");
    deep(8);
    deep(9);
    deep(24);

    damaged("half of the body", F_SHORT, 0, 0, 0);
    damaged("half of the body, packed", F_SHORT | F_PACKED, 0, 0, 0);
    damaged("the file ends one byte early", F_PACKED, 0, 0, 1);
    damaged("the file ends 9 bytes early", F_PACKED, 0, 0, 9);
    damaged("a FORM longer than the file, all of the body", F_PACKED, 7, 0xf0, 0);
    damaged("a FORM shorter than the body", F_PACKED, 7, 0x80, 0);
    damaged("the file ends in the body", F_PACKED, 0, 0, 201);
    damaged("the file ends in the body, not packed", 0, 0, 0, 201);
    damaged("the last run is longer than its row", F_PACKED, -7, 0x7f, 0);
    damaged("the last run repeats beyond its row", F_PACKED, -7, 0x81, 0);

    P_SECTION("disposed while the layout runs");
    make_ilbm("T:odd.ilbm", F_PLAIN | F_PACKED);
    for (i = 0; i < 6; i++) {
        struct TagItem t[2] = { { PDTA_Screen, 0 }, { TAG_DONE, 0 } };
        struct gpLayout l = { GM_LAYOUT, NULL, 1 };

        if (!(o = load("T:odd.ilbm", PDTA_Remap, TRUE)))
            break;
        t[0].ti_Data = (ULONG)s;
        SetDTAttrsA(o, NULL, NULL, t);
        P_LONG("DoAsyncLayout", DoAsyncLayout(o, &l) != 0);
        if (i & 1)
            P_LONG("again", DoAsyncLayout(o, &l) != 0);
        if (i >= 4)
            Delay(1);
        DisposeDTObject(o);
        P_LONG("disposed", i);
    }
    DeleteFile((STRPTR)"T:odd.ilbm");

    P_SECTION("a bitmap of the program");
    for (i = 0; i < 11; i++) {
        /* 0, 1: with NewDTObject(), 2, 3: later, 4, 5: later, for a layout without a screen;
         * 7: colours that differ, 9: also in use;
         * 10: only the first and the third in use */
        struct TagItem t[] = { { DTA_SourceType, DTST_RAM }, { DTA_GroupID, GID_PICTURE },
            { DTA_NominalHoriz, IW }, { DTA_NominalVert, IH }, { (i & 1) || i >= 8 ? PDTA_NumColors : TAG_IGNORE, 4 },
            { i < 2 ? PDTA_BitMap : TAG_IGNORE, 0 }, { TAG_DONE, 0 } };
        struct BitMap *bm = AllocBitMap(IW, IH, 2, BMF_CLEAR, NULL);
        struct BitMapHeader *bh;

        if (i >= 8) {
            bm->Planes[0][0] = i < 10 ? 0x55 : 0;       /* pens 0 to 3 */
            bm->Planes[1][0] = 0x33;
        }
        P_LONG("case", i);
        t[5].ti_Data = (ULONG)bm;
        o = NewDTObjectA(NULL, t);
        P_NULL("object", o);
        if (!o)
            continue;
        if (i >= 2) {
            struct TagItem u[] = { { PDTA_BitMap, 0 }, { TAG_DONE, 0 } };

            u[0].ti_Data = (ULONG)bm;
            P_LONG("SetDTAttrs", SetDTAttrsA(o, NULL, NULL, u) != 0);
        }
        bh = (struct BitMapHeader *)get(o, PDTA_BitMapHeader, &n);
        bh->bmh_Width = IW;
        bh->bmh_Height = IH;
        bh->bmh_Depth = 2;
        num(o, "NumColors", PDTA_NumColors);
        ptr(o, "ColorTable", PDTA_ColorTable);
        ptr(o, "BitMap", PDTA_BitMap);
        P_LONG("the same", get(o, PDTA_BitMap, &n) == (ULONG)bm);
        if (i >= 7) {
            ULONG *c = (ULONG *)get(o, PDTA_CRegs, &n);
            LONG k;

            for (k = 0; k < 12; k++)
                c[k] = four[1 + k];
        }
        if (i < 4 || i > 5)
            remapped(o);
        else
            P_LONG("DTM_PROCLAYOUT", layout(o, NULL));
        num(o, "NumAlloc", PDTA_NumAlloc);
        if (get(o, PDTA_NumAlloc, &n)) {
            P_BYTES("Allocated", (UBYTE *)get(o, PDTA_Allocated, &n), 4);
            P_BYTES("ColorTable", (UBYTE *)get(o, PDTA_ColorTable, &n), 4);
            P_BYTES("GRegs", (UBYTE *)get(o, PDTA_GRegs, &n), 48);
        }
        ptr(o, "BitMap", PDTA_BitMap);
        P_LONG("the same", get(o, PDTA_BitMap, &n) == (ULONG)bm);
        ptr(o, "DestBitMap", PDTA_DestBitMap);
        DisposeDTObject(o);
        P_LONG("disposed", i);
    }
    for (i = 0; i < 4; i++)
        ReleasePen(s->ViewPort.ColorMap, i);
    CloseScreen(s);
    CloseLibrary(DataTypesBase);
    CloseLibrary((struct Library *)IntuitionBase);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
