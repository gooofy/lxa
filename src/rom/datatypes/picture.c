/*
 * lxa - picture.datatype, the class above all classes of pictures.
 *
 * (C) 2026 by G. Bartsch. Licensed under the MIT License.
 *
 * A subclass reads a picture and hands over its header, its colours
 * (PDTA_NumColors, then PDTA_ColorRegisters and PDTA_CRegs) and its bitmap
 * (PDTA_BitMap).  A layout with a screen obtains pens for the colours and
 * makes the bitmap that is shown.  Behaviour from AmigaOS 3.1: probes
 * datatypes/picture and datatypes/window.
 */
#include "picture.h"

const char  classlib_LibName[]    = "picture.datatype";
const char  classlib_LibID[]      = "picture 40.1 (29.12.2026)\r\n";
const UWORD classlib_Version      = 40;
const UWORD classlib_Revision     = 1;
const char  classlib_SuperClass[] = DATATYPESCLASS;

struct Picture
{
    ULONG                 p_ModeID;
    struct BitMapHeader   p_Header;
    Point                 p_Grab;
    ULONG                 p_NumColors;
    ULONG                 p_NumAlloc;       /* pens obtained in p_ColorMap */
    struct ColorRegister *p_ColorRegs;      /* one block with the five below */
    ULONG                *p_CRegs, *p_GRegs;
    UBYTE                *p_Table, *p_Table2, *p_Allocated;
    struct Screen        *p_Screen;         /* PDTA_Screen */
    struct ColorMap      *p_ColorMap;       /* what p_Dest is remapped to */
    struct BitMap        *p_Source;
    struct BitMap        *p_Dest;           /* remapped */
    struct ColorMap      *p_FrameMap;       /* for DTM_FRAMEBOX */
    BOOL                  p_Remap, p_FreeSource, p_LaidOut;
};
const UWORD classlib_InstSize = sizeof(struct Picture);

/* pens are looked up by 8 bit pixels, so the pen tables have 256 entries */
#define TABLE 256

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
struct Library *DataTypesBase = NULL;

BOOL classlib_OpenOwn(void)
{
    DOSBase = (struct DosLibrary *)OpenLibrary((CONST_STRPTR)"dos.library", 39);
    IFFParseBase = OpenLibrary((CONST_STRPTR)"iffparse.library", 39);
    DataTypesBase = OpenLibrary((CONST_STRPTR)"datatypes.library", 39);
    return DOSBase && IFFParseBase && DataTypesBase;
}

void classlib_CloseOwn(void)
{
    if (DataTypesBase) CloseLibrary(DataTypesBase);
    if (IFFParseBase)  CloseLibrary(IFFParseBase);
    if (DOSBase)       CloseLibrary((struct Library *)DOSBase);
    DataTypesBase = IFFParseBase = NULL;
    DOSBase = NULL;
}

static ULONG g_methods[] =
{
    OM_NEW, OM_GET, OM_SET, OM_UPDATE, OM_DISPOSE, GM_LAYOUT, GM_HITTEST, GM_GOACTIVE, GM_HANDLEINPUT,
    GM_RENDER, DTM_FRAMEBOX, DTM_SELECT, DTM_CLEARSELECTED, DTM_COPY, DTM_PRINT, DTM_WRITE, ~0UL
};

/* --------------------------------------------------------------------------
 * colours and the remapped bitmap
 */

static void set_colours(struct Picture *p, ULONG n)
{
    UBYTE *m = NULL;

    if (n > TABLE)
        n = TABLE;
    if (n == p->p_NumColors)
        return;
    if (n && !(m = AllocVec(n * (3 + 12 + 12) + 3 * TABLE + 4, MEMF_PUBLIC | MEMF_CLEAR)))
        return;
    if (p->p_ColorRegs)
        FreeVec(p->p_ColorRegs);
    p->p_NumColors = n;
    p->p_ColorRegs = (struct ColorRegister *)m;
    p->p_CRegs     = (ULONG *)(m + ((n * 3 + 3) & ~3UL));
    p->p_GRegs     = p->p_CRegs + 3 * n;
    p->p_Table     = (UBYTE *)(p->p_GRegs + 3 * n);
    p->p_Table2    = p->p_Table + TABLE;
    p->p_Allocated = p->p_Table2 + TABLE;
}

static void free_dest(struct Picture *p)
{
    ULONG i;

    if (p->p_Dest)
    {
        WaitBlit();
        FreeBitMap(p->p_Dest);
        p->p_Dest = NULL;
    }
    for (i = 0; i < p->p_NumAlloc; i++)
        ReleasePen(p->p_ColorMap, p->p_Allocated[i]);
    p->p_NumAlloc = 0;
    p->p_ColorMap = NULL;
}

static void remap(struct Picture *p, struct Screen *scr)
{
    struct ColorMap *cm = scr->ViewPort.ColorMap;
    struct BitMap *src = p->p_Source, *temp = NULL;
    struct RastPort from, to, trp;
    ULONG width = p->p_Header.bmh_Width, height = p->p_Header.bmh_Height, i, x, y;
    ULONG depth = GetBitMapAttr(src, BMA_DEPTH), sdepth = GetBitMapAttr(scr->RastPort.BitMap, BMA_DEPTH);
    BOOL planar = (GetBitMapAttr(scr->RastPort.BitMap, BMA_FLAGS) & BMF_STANDARD) != 0;
    static const ULONG none[3] = { 0, 0, 0 };
    UBYTE used[TABLE];
    UBYTE *row;

    /* without colours there is nothing to show (probe datatypes/odd) */
    if (!p->p_NumColors)
        return;
    if (p->p_ModeID != (ULONG)INVALID_ID && (p->p_ModeID & HAM_KEY))
        LXA_UNIMPLEMENTED("picture.datatype", "DTM_PROCLAYOUT", "partial: HAM pictures are not remapped (Phase 253)");
    LXA_UNIMPLEMENTED("picture.datatype", "PDTA_ColorTable2", "partial: always the first pen, 3.1 mixes two for some colours (Phase 253)");

    if (sdepth > depth || !planar)
        depth = sdepth;
    /* on a board the picture is a friend of the screen; planar bitmaps are
     * plain ones, programs use their planes */
    p->p_Dest = AllocBitMap(width, height, depth, BMF_CLEAR, planar ? NULL : scr->RastPort.BitMap);
    row = AllocVec(((width + 15) & ~15UL) + 16, MEMF_PUBLIC);
    temp = AllocBitMap(width, 1, 8, BMF_CLEAR, NULL);
    if (!p->p_Dest || !row || !temp)
    {
        if (p->p_Dest)
            FreeBitMap(p->p_Dest);
        p->p_Dest = NULL;
        goto out;
    }

    InitRastPort(&from);
    from.BitMap = src;
    InitRastPort(&to);
    to.BitMap = p->p_Dest;
    InitRastPort(&trp);
    trp.BitMap = temp;

    /* only the colours that are in the picture get pens; those are numbered in
     * p_Allocated and p_GRegs (probe datatypes/odd) */
    memset(used, 0, sizeof(used));
    for (y = 0; y < height; y++)
    {
        ReadPixelLine8(&from, 0, y, width, row, &trp);
        for (x = 0; x < width; x++)
            used[row[x]] = 1;
    }

    p->p_ColorMap = cm;
    memset(p->p_Table, 0, TABLE);
    memset(p->p_Table2, 0, TABLE);
    for (i = 0; i < p->p_NumColors; i++)
        CopyMem((APTR)none, p->p_GRegs + 3 * i, sizeof(none));
    for (i = 0; i < p->p_NumColors; i++)
    {
        ULONG *c = p->p_CRegs + 3 * i;
        LONG pen;

        if (!used[i])
            continue;
        pen = ObtainBestPenA(cm, c[0], c[1], c[2], NULL);
        if (pen < 0)
            break;
        p->p_Table[i] = pen;
        /* 3.1 sometimes has a second pen here, which together with the
         * first one comes closer to the colour; its rule is not known
         * (roadmap Phase 253) */
        p->p_Table2[i] = pen;
        GetRGB32(cm, pen, 1, p->p_GRegs + 3 * p->p_NumAlloc);
        p->p_Allocated[p->p_NumAlloc++] = pen;
    }

    for (y = 0; y < height; y++)
    {
        ReadPixelLine8(&from, 0, y, width, row, &trp);
        for (x = 0; x < width; x++)
            row[x] = ((x + y) & 1 ? p->p_Table2 : p->p_Table)[row[x]];
        WritePixelLine8(&to, 0, y, width, row, &trp);
    }
    if (p->p_FreeSource)
    {
        FreeBitMap(src);
        p->p_Source = NULL;
    }
out:
    if (temp)
    {
        WaitBlit();
        FreeBitMap(temp);
    }
    if (row)
        FreeVec(row);
}

/* --------------------------------------------------------------------------
 * layout and drawing
 */

static void notify(Class *cl, Object *o, struct GadgetInfo *gi, struct TagItem *tags)
{
    struct opUpdate msg;

    msg.MethodID = OM_NOTIFY;
    msg.opu_AttrList = tags;
    msg.opu_GInfo = gi;
    msg.opu_Flags = 0;
    CL_DoSuperMethodA(cl, o, (Msg)&msg);
}

/* the bitmap that is shown, and PDTA_BitMap: none until it is remapped, if it is
 * to be (probe datatypes/odd) */
static struct BitMap *shown(struct Picture *p)
{
    return p->p_Remap ? p->p_Dest : p->p_Source;
}

/* DTM_PROCLAYOUT and DTM_ASYNCLAYOUT; both tell the application, when gpl_Initial is set */
static ULONG picture_layout(Class *cl, Object *o, struct gpLayout *msg)
{
    struct Picture *p = INST_DATA(cl, o);
    struct GadgetInfo *gi = msg->gpl_GInfo;
    struct Screen *scr = gi && gi->gi_Screen ? gi->gi_Screen : p->p_Screen;
    struct IBox *domain = (struct IBox *)picture_attr(o, DTA_Domain);
    struct DTSpecialInfo *si = (struct DTSpecialInfo *)((struct Gadget *)o)->SpecialInfo;
    BOOL tell = gi && gi->gi_Window && msg->gpl_Initial;
    ULONG nomv = picture_attr(o, DTA_NominalVert), nomh = picture_attr(o, DTA_NominalHoriz);
    ULONG id = ((struct Gadget *)o)->GadgetID;

    ObtainSemaphore(&si->si_Lock);
    /* pens belong to the screen of the last layout */
    if (p->p_ColorMap && (!p->p_Remap || !scr || scr->ViewPort.ColorMap != p->p_ColorMap))
        free_dest(p);
    if (p->p_Remap && scr && p->p_Source && !p->p_Dest)
        remap(p, scr);
    p->p_LaidOut = TRUE;

    classlib_GadgetBox((struct Gadget *)o, gi && gi->gi_Window ? gi : NULL, domain);
    {
        struct TagItem t[] = { { DTA_TotalVert, 0 }, { DTA_TotalHoriz, 0 }, { DTA_VisibleVert, 0 },
            { DTA_VisibleHoriz, 0 }, { TAG_DONE, 0 } };

        t[0].ti_Data = nomv;
        t[1].ti_Data = nomh;
        t[2].ti_Data = domain->Height;
        t[3].ti_Data = domain->Width;
        picture_super_set(cl, o, t);
    }
    if (tell)
    {
        struct TagItem t[] = { { GA_ID, 0 }, { DTA_NominalVert, 0 }, { DTA_NominalHoriz, 0 },
            { DTA_ErrorLevel, 0 }, { DTA_ErrorNumber, 0 }, { DTA_Title, 0 }, { TAG_DONE, 0 } };

        t[0].ti_Data = id;
        t[1].ti_Data = nomv;
        t[2].ti_Data = nomh;
        t[5].ti_Data = picture_attr(o, DTA_ObjName);
        notify(cl, o, gi, t);
    }
    ReleaseSemaphore(&si->si_Lock);
    return 2;
}

static ULONG picture_render(Object *o, struct Picture *p, struct gpRender *msg)
{
    struct DTSpecialInfo *si = (struct DTSpecialInfo *)((struct Gadget *)o)->SpecialInfo;
    struct BitMap *bm;
    struct IBox box;
    LONG w, h, left, top;

    /* while a layout runs there is nothing to draw: DTA_Sync follows it */
    if (!msg->gpr_RPort || !AttemptSemaphore(&si->si_Lock))
        return 0;
    if (p->p_LaidOut && (bm = shown(p)))
    {
        classlib_GadgetBox((struct Gadget *)o, msg->gpr_GInfo, &box);
        left = si->si_TopHoriz * si->si_HorizUnit;
        top = si->si_TopVert * si->si_VertUnit;
        w = p->p_Header.bmh_Width - left;
        h = p->p_Header.bmh_Height - top;
        if (w > box.Width)
            w = box.Width;
        if (h > box.Height)
            h = box.Height;
        if (w > 0 && h > 0)
            BltBitMapRastPort(bm, left, top, msg->gpr_RPort, box.Left, box.Top, w, h, 0xc0);
        si->si_OTopVert = si->si_TopVert;
        si->si_OTopHoriz = si->si_TopHoriz;
    }
    ReleaseSemaphore(&si->si_Lock);
    return 1;
}

static ULONG picture_framebox(Object *o, struct Picture *p, struct dtFrameBox *msg)
{
    struct FrameInfo *own = (struct FrameInfo *)picture_attr(o, DTA_FrameInfo);
    struct DisplayInfo info;
    ULONG mode = p->p_ModeID == (ULONG)INVALID_ID ? 0 : p->p_ModeID;

    if (GetDisplayInfoData(NULL, (UBYTE *)&info, sizeof(info), DTAG_DISP, mode))
    {
        own->fri_PropertyFlags = info.PropertyFlags;
        own->fri_Resolution = info.Resolution;
        own->fri_RedBits = info.RedBits;
        own->fri_GreenBits = info.GreenBits;
        own->fri_BlueBits = info.BlueBits;
    }
    if (!p->p_FrameMap && p->p_NumColors && (p->p_FrameMap = GetColorMap(p->p_NumColors)))
    {
        ULONG i, *c = p->p_CRegs;

        for (i = 0; i < p->p_NumColors; i++, c += 3)
            SetRGB32CM(p->p_FrameMap, i, c[0], c[1], c[2]);
    }
    own->fri_Dimensions.Width = (p->p_Header.bmh_Width + 63) & ~63UL;
    own->fri_Dimensions.Height = p->p_Header.bmh_Height;
    own->fri_Dimensions.Depth = p->p_Header.bmh_Depth;
    own->fri_ColorMap = p->p_FrameMap;
    /* with FRAMEF_SPECIFY nothing is written: MultiView leaves dtf_FrameInfo unset
     * then, and it may point anywhere (probe datatypes/window) */
    if (msg->dtf_FrameInfo && !(msg->dtf_FrameFlags & FRAMEF_SPECIFY))
        CopyMem(own, msg->dtf_FrameInfo,
                msg->dtf_SizeFrameInfo < sizeof(*own) ? msg->dtf_SizeFrameInfo : sizeof(*own));
    return 1;
}

/* --------------------------------------------------------------------------
 * writing: an ILBM with the picture's own colours
 */

/* ByteRun1; returns the length */
static LONG pack_row(const UBYTE *s, LONG n, UBYTE *to)
{
    UBYTE *start = to;
    LONG i = 0;

    while (i < n)
    {
        LONG run = 1, lit;

        while (i + run < n && run < 128 && s[i + run] == s[i])
            run++;
        if (run > 1)
        {
            *to++ = 1 - run;
            *to++ = s[i];
            i += run;
            continue;
        }
        /* up to the next three equal bytes */
        for (lit = 1; i + lit < n && lit < 128; lit++)
            if (i + lit + 2 < n && s[i + lit] == s[i + lit + 1] && s[i + lit] == s[i + lit + 2])
                break;
        *to++ = lit - 1;
        while (lit--)
            *to++ = s[i++];
    }
    return to - start;
}

static BOOL put_chunk(struct IFFHandle *iff, ULONG id, const void *data, LONG size)
{
    return !PushChunk(iff, 0, id, size) && WriteChunkBytes(iff, (APTR)data, size) == size && !PopChunk(iff);
}

static BOOL put_body(struct IFFHandle *iff, struct Picture *p)
{
    struct BitMap *bm = p->p_Source;
    LONG bytes = ILBM_ROW(p->p_Header.bmh_Width), n;
    UBYTE *row = AllocVec(bytes + bytes / 64 + 2, MEMF_PUBLIC);
    UWORD y;
    UBYTE plane;
    BOOL ok = row && !PushChunk(iff, 0, ID_BODY, IFFSIZE_UNKNOWN);

    for (y = 0; ok && y < p->p_Header.bmh_Height; y++)
        for (plane = 0; ok && plane < bm->Depth; plane++)
        {
            n = pack_row(bm->Planes[plane] + y * bm->BytesPerRow, bytes, row);
            ok = WriteChunkBytes(iff, row, n) == n;
        }
    if (row)
        FreeVec(row);
    return ok && !PopChunk(iff);
}

/* the picture into an IFFHandle whose stream is open */
static BOOL put_ilbm(Object *o, struct Picture *p, struct IFFHandle *iff)
{
    struct BitMapHeader bmh = p->p_Header;
    STRPTR name = (STRPTR)picture_attr(o, DTA_ObjName);
    ULONG mode = p->p_ModeID == (ULONG)INVALID_ID ? 0 : p->p_ModeID;
    BOOL ok;

    if (!p->p_Source)
        return FALSE;
    if (!(GetBitMapAttr(p->p_Source, BMA_FLAGS) & BMF_STANDARD))
    {
        LXA_UNIMPLEMENTED("picture.datatype", "DTM_WRITE", "partial: no bitmaps of the graphics board (Phase 253)");
        return FALSE;
    }
    if (OpenIFF(iff, IFFF_WRITE))
        return FALSE;
    bmh.bmh_Left = bmh.bmh_Top = 0;
    bmh.bmh_Depth = p->p_Source->Depth;
    bmh.bmh_Masking = mskNone;
    bmh.bmh_Compression = cmpByteRun1;
    ok = !PushChunk(iff, ID_ILBM, ID_FORM, IFFSIZE_UNKNOWN)
        && (!name || !name[0] || put_chunk(iff, ID_NAME, name, strlen((char *)name) + 1))
        && put_chunk(iff, ID_BMHD, &bmh, sizeof(bmh))
        && put_chunk(iff, ID_CAMG, &mode, sizeof(mode))
        && (!p->p_NumColors || put_chunk(iff, ID_CMAP, p->p_ColorRegs, 3 * p->p_NumColors))
        && put_body(iff, p)
        && !PopChunk(iff);
    CloseIFF(iff);
    return ok;
}

static ULONG picture_write(Object *o, struct Picture *p, struct dtWrite *msg)
{
    struct IFFHandle *iff;
    BOOL ok = FALSE;

    if (msg->dtw_FileHandle && (iff = AllocIFF()))
    {
        iff->iff_Stream = (ULONG)msg->dtw_FileHandle;
        InitIFFasDOS(iff);
        ok = put_ilbm(o, p, iff);
        FreeIFF(iff);
    }
    return ok;
}

static ULONG picture_copy(Object *o, struct Picture *p)
{
    struct IFFHandle *iff = AllocIFF();
    BOOL ok = FALSE;

    if (!iff)
        return FALSE;
    if ((iff->iff_Stream = (ULONG)OpenClipboard(PRIMARY_CLIP)))
    {
        InitIFFasClip(iff);
        ok = put_ilbm(o, p, iff);
        CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
    }
    FreeIFF(iff);
    return ok;
}

/* --------------------------------------------------------------------------
 * attributes
 */

static void set_attrs(struct Picture *p, struct TagItem *tags)
{
    struct TagItem *ti;

    while ((ti = NextTagItem(&tags)))
    {
        switch (ti->ti_Tag)
        {
            case PDTA_ModeID:   p->p_ModeID = ti->ti_Data; break;
            case PDTA_NumColors:
                free_dest(p);
                set_colours(p, ti->ti_Data);
                break;
            case PDTA_Remap:    p->p_Remap = ti->ti_Data != 0; break;
            case PDTA_Screen:   p->p_Screen = (struct Screen *)ti->ti_Data; break;
            case PDTA_FreeSourceBitMap: p->p_FreeSource = ti->ti_Data != 0; break;
            case PDTA_BitMap:
                if (ti->ti_Data == (ULONG)p->p_Source)
                    break;
                free_dest(p);
                if (p->p_Source)
                    FreeBitMap(p->p_Source);
                p->p_Source = (struct BitMap *)ti->ti_Data;
                break;
        }
    }
}

static BOOL get_attr(struct Picture *p, struct opGet *msg)
{
    ULONG v;

    switch (msg->opg_AttrID)
    {
        case DTA_Methods:           v = (ULONG)g_methods; break;
        case PDTA_ModeID:           v = p->p_ModeID; break;
        case PDTA_BitMapHeader:     v = (ULONG)&p->p_Header; break;
        case PDTA_Grab:             v = (ULONG)&p->p_Grab; break;
        case PDTA_NumColors:        v = p->p_NumColors; break;
        case PDTA_NumAlloc:         v = p->p_NumAlloc; break;
        case PDTA_ColorRegisters:   v = (ULONG)p->p_ColorRegs; break;
        case PDTA_CRegs:            v = (ULONG)p->p_CRegs; break;
        case PDTA_GRegs:            v = (ULONG)p->p_GRegs; break;
        case PDTA_ColorTable:       v = (ULONG)p->p_Table; break;
        case PDTA_ColorTable2:      v = (ULONG)p->p_Table2; break;
        case PDTA_Allocated:        v = (ULONG)p->p_Allocated; break;
        case PDTA_BitMap:
        case PDTA_ClassBitMap:      v = (ULONG)shown(p); break;
        case PDTA_DestBitMap:
            v = (ULONG)(p->p_Remap ? p->p_Dest : p->p_LaidOut ? p->p_Source : NULL);
            break;
        default:
            return FALSE;
    }
    *msg->opg_Storage = v;
    return TRUE;
}

/* OM_SET and OM_UPDATE: draw when the picture was scrolled, and whenever one of the
 * sizes is set, also to what it is (3.1, probe datatypes/sync).  MultiView's picture
 * comes that way: its model gives the object the notification of the layout back. */
static ULONG picture_set(Class *cl, Object *o, struct opSet *msg)
{
    struct DTSpecialInfo *si = (struct DTSpecialInfo *)((struct Gadget *)o)->SpecialInfo;
    static const Tag sizes[] = { DTA_VisibleVert, DTA_TotalVert, DTA_VisibleHoriz, DTA_TotalHoriz, TAG_DONE };
    LONG vert = si->si_TopVert, horiz = si->si_TopHoriz;
    struct TagItem *ti, *state = msg->ops_AttrList;
    BOOL draw = FALSE;
    ULONG result;

    while (!draw && (ti = NextTagItem(&state)))
        draw = TagInArray(ti->ti_Tag, (Tag *)sizes);
    set_attrs(INST_DATA(cl, o), msg->ops_AttrList);
    result = CL_DoSuperMethodA(cl, o, (Msg)msg);
    if (msg->ops_GInfo && msg->ops_GInfo->gi_Window && (draw || vert != si->si_TopVert || horiz != si->si_TopHoriz))
        classlib_Render(o, msg->ops_GInfo, GREDRAW_UPDATE);
    return result;
}

ULONG classlib_Dispatcher(register Class *cl __asm("a0"), register Object *o __asm("a2"),
                          register Msg msg __asm("a1"))
{
    struct Picture *p;

    switch (msg->MethodID)
    {
        case OM_NEW:
            if (!(o = (Object *)CL_DoSuperMethodA(cl, o, msg)))
                return 0;
            p = INST_DATA(cl, o);
            memset(p, 0, sizeof(*p));
            p->p_ModeID = INVALID_ID;
            p->p_Remap = TRUE;
            set_attrs(p, ((struct opSet *)msg)->ops_AttrList);
            return (ULONG)o;

        case OM_DISPOSE:
            /* DisposeDTObject() has waited for the layout process */
            p = INST_DATA(cl, o);
            free_dest(p);
            if (p->p_Source)
                FreeBitMap(p->p_Source);
            if (p->p_FrameMap)
                FreeColorMap(p->p_FrameMap);
            if (p->p_ColorRegs)
                FreeVec(p->p_ColorRegs);
            break;

        case OM_SET:
        case OM_UPDATE:
            return picture_set(cl, o, (struct opSet *)msg);

        case OM_GET:
            if (get_attr(INST_DATA(cl, o), (struct opGet *)msg))
                return TRUE;
            break;

        case GM_LAYOUT:
        case DTM_PROCLAYOUT:
        {
            struct gpLayout *gpl = (struct gpLayout *)msg;
            struct TagItem t[] = { { GA_ID, 0 }, { DTA_Busy, TRUE }, { TAG_DONE, 0 } };

            t[0].ti_Data = ((struct Gadget *)o)->GadgetID;
            notify(cl, o, gpl->gpl_GInfo, t);
            if (msg->MethodID == DTM_PROCLAYOUT)
                return picture_layout(cl, o, gpl);
            return DoAsyncLayout(o, gpl) ? 2 : 0;
        }

        case DTM_ASYNCLAYOUT:
            return picture_layout(cl, o, (struct gpLayout *)msg);

        case GM_RENDER:
            return picture_render(o, INST_DATA(cl, o), (struct gpRender *)msg);

        case DTM_FRAMEBOX:
            return picture_framebox(o, INST_DATA(cl, o), (struct dtFrameBox *)msg);

        case DTM_WRITE:
            return picture_write(o, INST_DATA(cl, o), (struct dtWrite *)msg);

        case DTM_COPY:
            return picture_copy(o, INST_DATA(cl, o));

        case DTM_SELECT:
        case DTM_CLEARSELECTED:
            LXA_UNIMPLEMENTED("picture.datatype", "DTM_SELECT", "stub: no part of a picture can be selected (Phase 253)");
            return 0;

        case DTM_PRINT:
            LXA_UNIMPLEMENTED("picture.datatype", "DTM_PRINT", "stub: no printing (Phase 253)");
            return 0;
    }
    return CL_DoSuperMethodA(cl, o, msg);
}
