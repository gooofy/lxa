/*
 * lxa - ilbm.datatype, the class of IFF ILBM pictures.
 *
 * (C) 2026 by G. Bartsch. Licensed under the MIT License.
 *
 * The file is read when the object is made; one that ends in the picture
 * itself (BODY) gives none.  The bitmap is made during the first layout that can
 * show it: with PDTA_Remap (the default) that is one with a screen.  Behaviour
 * from AmigaOS 3.1: probes datatypes/picture and datatypes/odd.
 */
#include "picture.h"

const char  classlib_LibName[]    = "ilbm.datatype";
const char  classlib_LibID[]      = "ilbm 40.1 (29.12.2026)\r\n";
const UWORD classlib_Version      = 40;
const UWORD classlib_Revision     = 1;
const char  classlib_SuperClass[] = "picture.datatype";

struct Ilbm
{
    UBYTE            *i_Body;       /* as in the file, until the bitmap is made */
    LONG              i_Size;
    struct Screen    *i_Screen;     /* PDTA_Screen */
    BOOL              i_Remap;      /* PDTA_Remap */
};
const UWORD classlib_InstSize = sizeof(struct Ilbm);

APTR classlib_FuncTab[] =
{
    (APTR)classlib_Open,
    (APTR)classlib_Close,
    (APTR)classlib_Expunge,
    (APTR)classlib_ExtFunc,
    (APTR)((LONG)-1)
};

struct DosLibrary *DOSBase = NULL;
struct Library *IFFParseBase = NULL;
static struct Library *g_picture = NULL;    /* the superclass */

BOOL classlib_OpenOwn(void)
{
    DOSBase = (struct DosLibrary *)OpenLibrary((CONST_STRPTR)"dos.library", 39);
    IFFParseBase = OpenLibrary((CONST_STRPTR)"iffparse.library", 39);
    g_picture = OpenLibrary((CONST_STRPTR)"datatypes/picture.datatype", 39);
    return DOSBase && IFFParseBase && g_picture;
}

void classlib_CloseOwn(void)
{
    if (g_picture)    CloseLibrary(g_picture);
    if (IFFParseBase) CloseLibrary(IFFParseBase);
    if (DOSBase)      CloseLibrary((struct Library *)DOSBase);
    g_picture = IFFParseBase = NULL;
    DOSBase = NULL;
}

static void note_attrs(struct Ilbm *d, struct TagItem *tags)
{
    struct TagItem *ti;

    while ((ti = NextTagItem(&tags)))
    {
        if (ti->ti_Tag == PDTA_Remap)
            d->i_Remap = ti->ti_Data != 0;
        else if (ti->ti_Tag == PDTA_Screen)
            d->i_Screen = (struct Screen *)ti->ti_Data;
    }
}

static struct StoredProperty *prop(struct IFFHandle *iff, ULONG id, LONG size)
{
    struct StoredProperty *sp = FindProp(iff, ID_ILBM, id);

    return sp && sp->sp_Size >= size ? sp : NULL;
}

/* everything but the picture; FALSE when this is none we can read */
static BOOL read_header(Object *o, struct Ilbm *d, BOOL named)
{
    static const LONG props[] = { ID_ILBM, ID_BMHD, ID_ILBM, ID_CMAP, ID_ILBM, ID_CAMG, ID_ILBM, ID_NAME,
                                  ID_ILBM, ID_GRAB };
    struct IFFHandle *iff = (struct IFFHandle *)picture_attr(o, DTA_Handle);
    struct BitMapHeader *bmh = (struct BitMapHeader *)picture_attr(o, PDTA_BitMapHeader);
    struct StoredProperty *sp;
    struct TagItem tags[6];
    char name[128];
    struct ContextNode *cn;
    ULONG colours, mode = 0;
    LONG i, n;

    if (PropChunks(iff, (LONG *)props, 5) || StopChunk(iff, ID_ILBM, ID_BODY) || ParseIFF(iff, IFFPARSE_SCAN))
        return FALSE;
    if (!(sp = prop(iff, ID_BMHD, sizeof(*bmh))))
        return FALSE;
    CopyMem(sp->sp_Data, bmh, sizeof(*bmh));
    /* 3.1's class takes no more than 8 planes either (probe datatypes/odd) */
    if (bmh->bmh_Compression > cmpByteRun1 || !bmh->bmh_Depth || bmh->bmh_Depth > 8)
        return FALSE;

    if ((sp = prop(iff, ID_CAMG, 4)))
        mode = *(ULONG *)sp->sp_Data;
    if ((sp = prop(iff, ID_GRAB, 4)))
        CopyMem(sp->sp_Data, (APTR)picture_attr(o, PDTA_Grab), sizeof(Point));

    /* the picture's own name, or else the file's */
    n = 0;
    if ((sp = prop(iff, ID_NAME, 1)))
    {
        n = sp->sp_Size < (LONG)sizeof(name) - 1 ? sp->sp_Size : (LONG)sizeof(name) - 1;
        CopyMem(sp->sp_Data, name, n);
    }
    name[n] = 0;

    colours = 1UL << bmh->bmh_Depth;
    tags[0].ti_Tag = DTA_NominalHoriz;  tags[0].ti_Data = bmh->bmh_Width;
    tags[1].ti_Tag = DTA_NominalVert;   tags[1].ti_Data = bmh->bmh_Height;
    tags[2].ti_Tag = PDTA_NumColors;    tags[2].ti_Data = colours;
    tags[3].ti_Tag = PDTA_ModeID;       tags[3].ti_Data = mode;
    tags[4].ti_Tag = named ? TAG_IGNORE : DTA_ObjName;
    tags[4].ti_Data = name[0] ? (ULONG)name : picture_attr(o, DTA_Name);
    tags[5].ti_Tag = TAG_DONE;
    SetAttrsA(o, tags);

    if ((sp = prop(iff, ID_CMAP, 3)))
    {
        struct ColorRegister *reg = (struct ColorRegister *)picture_attr(o, PDTA_ColorRegisters);
        ULONG *cregs = (ULONG *)picture_attr(o, PDTA_CRegs);
        const UBYTE *c = sp->sp_Data;

        if (!reg || !cregs)
            return FALSE;
        n = sp->sp_Size / 3;
        for (i = 0; i < (LONG)colours; i++)
        {
            UBYTE rgb[3] = { 0, 0, 0 };

            if (i < n)
                CopyMem((APTR)(c + 3 * i), rgb, 3);
            else if ((mode & EXTRA_HALFBRITE) && colours == 64 && i >= 32)
            {
                rgb[0] = reg[i - 32].red >> 1;
                rgb[1] = reg[i - 32].green >> 1;
                rgb[2] = reg[i - 32].blue >> 1;
            }
            reg[i].red = rgb[0];
            reg[i].green = rgb[1];
            reg[i].blue = rgb[2];
            *cregs++ = 0x01010101UL * rgb[0];
            *cregs++ = 0x01010101UL * rgb[1];
            *cregs++ = 0x01010101UL * rgb[2];
        }
    }
    if (!(cn = CurrentChunk(iff)) || cn->cn_Size < 0 || !(d->i_Body = AllocVec(cn->cn_Size + 1, MEMF_PUBLIC)))
        return FALSE;
    d->i_Size = cn->cn_Size;
    return ReadChunkBytes(iff, d->i_Body, d->i_Size) == d->i_Size;
}

/* one row of a plane from the packed data; FALSE when that has ended */
static BOOL unpack_row(const UBYTE **from, const UBYTE *end, UBYTE *to, LONG n)
{
    const UBYTE *p = *from;

    while (n > 0)
    {
        LONG count;
        BYTE code;

        if (p >= end)
            return FALSE;
        code = *p++;
        if (code == -128)
            continue;
        count = code >= 0 ? code + 1 : 1 - code;
        if (count > n)
            count = n;
        n -= count;
        if (code >= 0)
        {
            if (count > end - p)
                return FALSE;
            while (count--)
                *to++ = *p++;
        }
        else
        {
            if (p >= end)
                return FALSE;
            while (count--)
                *to++ = *p;
            p++;
        }
    }
    *from = p;
    return TRUE;
}

/* the bitmap; what is missing at the end of BODY stays in colour 0 */
static void make_bitmap(Object *o, struct Ilbm *d)
{
    struct BitMapHeader *bmh = (struct BitMapHeader *)picture_attr(o, PDTA_BitMapHeader);
    struct TagItem tags[2];
    struct BitMap *bm = NULL;
    LONG bytes = ILBM_ROW(bmh->bmh_Width), y;
    UBYTE *row = AllocVec(bytes, MEMF_PUBLIC);
    const UBYTE *p = d->i_Body, *end = p + d->i_Size;
    int plane, planes = bmh->bmh_Depth + (bmh->bmh_Masking == mskHasMask ? 1 : 0);

    if (row)
        bm = AllocBitMap(bmh->bmh_Width, bmh->bmh_Height, bmh->bmh_Depth, BMF_CLEAR, NULL);
    if (bm)
    {
        for (y = 0; y < bmh->bmh_Height; y++)
            for (plane = 0; plane < planes; plane++)
            {
                if (bmh->bmh_Compression == cmpByteRun1)
                {
                    if (!unpack_row(&p, end, row, bytes))
                        goto done;
                }
                else
                {
                    if (end - p < bytes)
                        goto done;
                    CopyMem((APTR)p, row, bytes);
                    p += bytes;
                }
                if (plane < bmh->bmh_Depth)
                    CopyMem(row, bm->Planes[plane] + y * bm->BytesPerRow, bytes);
            }
done:
        FreeVec(d->i_Body);
        d->i_Body = NULL;
        tags[0].ti_Tag = PDTA_BitMap;
        tags[0].ti_Data = (ULONG)bm;
        tags[1].ti_Tag = TAG_DONE;
        SetAttrsA(o, tags);
    }
    if (row)
        FreeVec(row);
}

ULONG classlib_Dispatcher(register Class *cl __asm("a0"), register Object *o __asm("a2"),
                          register Msg msg __asm("a1"))
{
    struct Ilbm *d;

    switch (msg->MethodID)
    {
        case OM_NEW:
        {
            struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList;

            if (!(o = (Object *)CL_DoSuperMethodA(cl, o, msg)))
                return 0;
            d = INST_DATA(cl, o);
            d->i_Body = NULL;
            d->i_Screen = NULL;
            d->i_Remap = TRUE;
            note_attrs(d, tags);
            /* a picture of the program's own has nothing to read */
            if (picture_attr(o, DTA_Handle) && !read_header(o, d, FindTagItem(DTA_ObjName, tags) != NULL))
            {
                ULONG method = OM_DISPOSE;

                CL_CoerceMethodA(cl, o, (Msg)&method);
                SetIoErr(0);
                return 0;
            }
            return (ULONG)o;
        }

        case OM_SET:
        case OM_UPDATE:
            note_attrs(INST_DATA(cl, o), ((struct opSet *)msg)->ops_AttrList);
            break;

        case DTM_PROCLAYOUT:
        case DTM_ASYNCLAYOUT:
        {
            struct GadgetInfo *gi = ((struct gpLayout *)msg)->gpl_GInfo;

            d = INST_DATA(cl, o);
            if (d->i_Body && (!d->i_Remap || d->i_Screen || (gi && gi->gi_Screen)))
                make_bitmap(o, d);
            break;
        }

        case OM_DISPOSE:
            d = INST_DATA(cl, o);
            if (d->i_Body)
                FreeVec(d->i_Body);
            break;
    }
    return CL_DoSuperMethodA(cl, o, msg);
}
