/*
 * lxa datatypes.library, a disk library
 *
 * datatypesclass, the class above all classes of types, and the functions
 * programs use with its objects.  The classes of the types are libraries of
 * their own (LIBS:datatypes/<name>.datatype, src/rom/datatypes/): so far
 * picture and ilbm.  The types themselves are built in; descriptors in
 * DEVS:DataTypes, the text and sound classes, and printing are in roadmap
 * Phase 253.
 *
 * Function biases follow the official AmigaOS NDK datatypes_lib.fd.
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <exec/initializers.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>

#include <datatypes/datatypes.h>
#include <datatypes/datatypesclass.h>
#include <utility/tagitem.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <clib/dos_protos.h>
#include <inline/dos.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <libraries/iffparse.h>
#include <clib/intuition_protos.h>
#include <inline/intuition.h>
#include <clib/utility_protos.h>
#include <inline/utility.h>
#include <clib/iffparse_protos.h>
#include <inline/iffparse.h>

#include "util.h"

#define VERSION    40
#define REVISION   6
#define EXLIBNAME  "datatypes"
#define EXLIBVER   " 40.6 (25.8.93)\r\n"

char __aligned _g_datatypes_ExLibName [] = EXLIBNAME ".library";
char __aligned _g_datatypes_ExLibID   [] = "DataTypes" EXLIBVER;   /* as on AmigaOS 3.1 */
char __aligned _g_datatypes_Copyright [] = "(C)opyright 2026 by G. Bartsch. Licensed under the MIT License.";

char __aligned _g_datatypes_VERSTRING [] = "\0$VER: " EXLIBNAME EXLIBVER;

struct ExecBase *SysBase = NULL;
struct DosLibrary *DOSBase = NULL;
struct IntuitionBase *IntuitionBase = NULL;
struct UtilityBase *UtilityBase = NULL;
struct Library *IFFParseBase = NULL;
static BPTR g_seglist = 0;

/* sys/Libs/disklib_support.c */
void disklib_free_base(struct Library *lib);
BOOL disklib_begin_expunge(struct Library *lib);

/*---------------------------------------------------------------------------
 * Error strings (DTERROR_* constants from datatypes.h)
 *---------------------------------------------------------------------------*/

/* AmigaOS 3.1 texts (reference-verified, Phase 220); 2009 is V44. */
static const char * const _dt_error_strings[] =
{
    /* 2000 */ "Unknown data type for %s",
    /* 2001 */ "Couldn't save %s",
    /* 2002 */ "Couldn't open %s",
    /* 2003 */ "Couldn't send message",
    /* 2004 */ "Couldn't open clipboard",
    /* 2005 */ "Unknown data type",
    /* 2006 */ "Unknown compression type",
    /* 2007 */ "Not enough data",
    /* 2008 */ "Invalid data",
    /* 2009 */ "Not available",
};

#define DT_ERROR_BASE   2000
#define DT_ERROR_MAX    2009

/*---------------------------------------------------------------------------
 * Built-in DataType descriptors
 *
 * We provide entries for ILBM, 8SVX, FTXT, and a generic binary type.
 * Apps that scan SYS:Classes/DataTypes/ will get these from memory.
 *---------------------------------------------------------------------------*/

/*
 * Descriptors as AmigaOS 3.1 reports them (reference-verified, Phase 220):
 * the IFF types carry a 12-byte "FORM????<type>" mask (-1 = any byte),
 * plain files fall back to the built-in "binary" type and directories to
 * "directory" (both GID_SYSTEM, no pattern).
 */
static WORD _dt_mask_ilbm[12] = { 'F','O','R','M',-1,-1,-1,-1,'I','L','B','M' };
static WORD _dt_mask_8svx[12] = { 'F','O','R','M',-1,-1,-1,-1,'8','S','V','X' };
static WORD _dt_mask_ftxt[12] = { 'F','O','R','M',-1,-1,-1,-1,'F','T','X','T' };

static struct DataTypeHeader _dt_hdr_ilbm =
{
    (STRPTR)"ILBM", (STRPTR)"ilbm", (STRPTR)"#?", _dt_mask_ilbm,
    GID_PICTURE, MAKE_ID('i','l','b','m'), 12, 0, DTF_IFF, 0,
};

static struct DataTypeHeader _dt_hdr_8svx =
{
    (STRPTR)"8SVX", (STRPTR)"8svx", (STRPTR)"#?", _dt_mask_8svx,
    GID_SOUND, MAKE_ID('8','s','v','x'), 12, 0, DTF_IFF, 0,
};

static struct DataTypeHeader _dt_hdr_ftxt =
{
    (STRPTR)"FTXT", (STRPTR)"ascii", (STRPTR)"#?", _dt_mask_ftxt,
    GID_TEXT, MAKE_ID('f','t','x','t'), 12, 0, DTF_IFF, 0,
};

static struct DataTypeHeader _dt_hdr_binary =
{
    (STRPTR)"binary", (STRPTR)"binary", NULL, NULL,
    GID_SYSTEM, MAKE_ID('b','i','n','a'), 0, 0, DTF_BINARY, 0,
};

static struct DataTypeHeader _dt_hdr_directory =
{
    (STRPTR)"directory", (STRPTR)"directory", NULL, NULL,
    GID_SYSTEM, MAKE_ID('d','i','r','e'), 0, 0, DTF_MISC, 0,
};

/*---------------------------------------------------------------------------
 * Internal DataType node (wraps DataTypeHeader in an allocated struct DataType)
 *---------------------------------------------------------------------------*/

struct LXADataType
{
    struct DataType          ldt_DT;       /* Public part (must be first) */
    struct DataTypeHeader   *ldt_HdrPtr;   /* Points into ldt_HdrCopy */
    struct DataTypeHeader    ldt_HdrCopy;  /* Local copy of header */
};

/*---------------------------------------------------------------------------
 * datatypesclass: a gadgetclass gadget that holds data of some type.  The
 * classes of the types ("picture.datatype", "ilbm.datatype") are class
 * libraries in LIBS:datatypes/ (src/rom/datatypes/).  Behaviour from
 * AmigaOS 3.1: probes datatypes/picture and datatypes/window.
 *---------------------------------------------------------------------------*/

#define N_STRINGS 6     /* DTA_ObjName ... DTA_ObjVersion, and DTA_Name */

struct DTObj
{
    struct DTSpecialInfo  o_SI;             /* the gadget's SpecialInfo */
    struct IBox           o_Domain;
    struct Rectangle      o_Select;
    struct FrameInfo      o_FrameInfo;
    STRPTR                o_String[N_STRINGS];
    LONG                  o_ObjectID;
    ULONG                 o_UserData;
    ULONG                 o_SourceType;
    struct DataType      *o_DataType;       /* released with the object */
    APTR                  o_Handle;         /* IFFHandle, file handle or lock */
    LONG                  o_TotalPVert, o_TotalPHoriz;
    LONG                  o_NominalVert, o_NominalHoriz;
    struct Library       *o_ClassLib;       /* open while the object exists */

    /* DoAsyncLayout() */
    struct Process       *o_LayoutProc;     /* until it ends */
    struct Process       *o_ShownProc;      /* DTA_LayoutProc: until the layout is done */
    struct Task          *o_Waiter;
    BOOL                  o_Again;          /* another layout is asked for */
    struct gpLayout       o_Layout;
    struct GadgetInfo     o_GInfo;
};

static struct Library *g_DataTypesBase = NULL;
static Class *g_class = NULL;

typedef ULONG (*disp_fn)(register Class *cl __asm("a0"), register Object *o __asm("a2"),
                         register Msg msg __asm("a1"));

static ULONG coerce(Class *cl, Object *o, Msg msg)
{
    return ((disp_fn)cl->cl_Dispatcher.h_Entry)(cl, o, msg);
}

static ULONG do_method(Object *o, Msg msg)
{
    return coerce(OCLASS(o), o, msg);
}

/* the strings of the object: DTA_ObjName to DTA_ObjVersion, DTA_Name */
static LONG string_index(ULONG tag)
{
    if (tag == DTA_Name)
        return N_STRINGS - 1;
    if (tag >= DTA_ObjName && tag <= DTA_ObjVersion)
        return tag - DTA_ObjName;
    return -1;
}

static void set_string(struct DTObj *d, LONG i, STRPTR s)
{
    STRPTR copy = NULL;

    if (s && (copy = AllocVec(strlen((char *)s) + 1, MEMF_PUBLIC)))
        strcpy((char *)copy, (char *)s);
    if (d->o_String[i])
        FreeVec(d->o_String[i]);
    d->o_String[i] = copy;
}

static void clamp_top(LONG *top, LONG visible, LONG total)
{
    if (total > 0 && *top > total - visible)
        *top = total - visible;
    if (*top < 0)
        *top = 0;
}

static void set_attrs(struct DTObj *d, struct TagItem *tags)
{
    struct DTSpecialInfo *si = &d->o_SI;
    struct TagItem *ti;
    LONG i;

    while ((ti = NextTagItem(&tags)))
    {
        switch (ti->ti_Tag)
        {
            case DTA_TopVert:       si->si_TopVert   = ti->ti_Data; break;
            case DTA_VisibleVert:   si->si_VisVert   = ti->ti_Data; break;
            case DTA_TotalVert:     si->si_TotVert   = ti->ti_Data; break;
            case DTA_VertUnit:      si->si_VertUnit  = ti->ti_Data; break;
            case DTA_TopHoriz:      si->si_TopHoriz  = ti->ti_Data; break;
            case DTA_VisibleHoriz:  si->si_VisHoriz  = ti->ti_Data; break;
            case DTA_TotalHoriz:    si->si_TotHoriz  = ti->ti_Data; break;
            case DTA_HorizUnit:     si->si_HorizUnit = ti->ti_Data; break;
            case DTA_ObjectID:      d->o_ObjectID    = ti->ti_Data; break;
            case DTA_UserData:      d->o_UserData    = ti->ti_Data; break;
            case DTA_TotalPVert:    d->o_TotalPVert  = ti->ti_Data; break;
            case DTA_TotalPHoriz:   d->o_TotalPHoriz = ti->ti_Data; break;
            case DTA_NominalVert:   d->o_NominalVert = ti->ti_Data; break;
            case DTA_NominalHoriz:  d->o_NominalHoriz = ti->ti_Data; break;
            case DTA_SelectDomain:
                if (ti->ti_Data)
                    d->o_Select = *(struct Rectangle *)ti->ti_Data;
                break;
            default:
                /* the "name" of a clipboard is its unit */
                if (ti->ti_Tag == DTA_Name && d->o_SourceType == DTST_CLIPBOARD)
                    break;
                if ((i = string_index(ti->ti_Tag)) >= 0)
                    set_string(d, i, (STRPTR)ti->ti_Data);
                break;
        }
    }
    clamp_top(&si->si_TopVert, si->si_VisVert, si->si_TotVert);
    clamp_top(&si->si_TopHoriz, si->si_VisHoriz, si->si_TotHoriz);
}

static BOOL get_attr(struct DTObj *d, struct opGet *msg)
{
    struct DTSpecialInfo *si = &d->o_SI;
    ULONG v;
    LONG i;

    switch (msg->opg_AttrID)
    {
        case DTA_TopVert:       v = si->si_TopVert; break;
        case DTA_VisibleVert:   v = si->si_VisVert; break;
        case DTA_TotalVert:     v = si->si_TotVert; break;
        case DTA_VertUnit:      v = si->si_VertUnit; break;
        case DTA_TopHoriz:      v = si->si_TopHoriz; break;
        case DTA_VisibleHoriz:  v = si->si_VisHoriz; break;
        case DTA_TotalHoriz:    v = si->si_TotHoriz; break;
        case DTA_HorizUnit:     v = si->si_HorizUnit; break;
        case DTA_SourceType:    v = d->o_SourceType; break;
        case DTA_Handle:        v = (ULONG)d->o_Handle; break;
        case DTA_DataType:      v = (ULONG)d->o_DataType; break;
        case DTA_Domain:        v = (ULONG)&d->o_Domain; break;
        case DTA_SelectDomain:  v = (ULONG)&d->o_Select; break;
        case DTA_FrameInfo:     v = (ULONG)&d->o_FrameInfo; break;
        case DTA_ObjectID:      v = d->o_ObjectID; break;
        case DTA_UserData:      v = d->o_UserData; break;
        case DTA_TotalPVert:    v = d->o_TotalPVert; break;
        case DTA_TotalPHoriz:   v = d->o_TotalPHoriz; break;
        case DTA_NominalVert:   v = d->o_NominalVert; break;
        case DTA_NominalHoriz:  v = d->o_NominalHoriz; break;
        case DTA_LayoutProc:    v = (ULONG)d->o_ShownProc; break;
        default:
            if ((i = string_index(msg->opg_AttrID)) < 0)
                return FALSE;
            v = (ULONG)d->o_String[i];
            break;
    }
    *msg->opg_Storage = v;
    return TRUE;
}

/* Open the data for the class: an IFFHandle ready to be parsed for IFF
 * types, else a file handle, or a lock for what is no file. */
static BOOL open_source(struct DTObj *d, STRPTR name)
{
    ULONG kind = d->o_DataType->dtn_Header->dth_Flags & DTF_TYPE_MASK;
    struct IFFHandle *iff;

    if (d->o_SourceType != DTST_CLIPBOARD && kind != DTF_IFF)
    {
        d->o_Handle = (APTR)(kind == DTF_MISC ? Lock(name, ACCESS_READ) : Open(name, MODE_OLDFILE));
        return d->o_Handle != NULL;
    }
    if (!(iff = AllocIFF()))
        return FALSE;
    if (d->o_SourceType == DTST_CLIPBOARD)
    {
        if ((iff->iff_Stream = (ULONG)OpenClipboard((LONG)name)))
            InitIFFasClip(iff);
    }
    else if ((iff->iff_Stream = (ULONG)Open(name, MODE_OLDFILE)))
        InitIFFasDOS(iff);
    d->o_Handle = iff;
    return iff->iff_Stream && !OpenIFF(iff, IFFF_READ);
}

static void close_source(struct DTObj *d)
{
    struct IFFHandle *iff = d->o_Handle;
    ULONG kind;

    if (!iff)
        return;
    kind = d->o_DataType->dtn_Header->dth_Flags & DTF_TYPE_MASK;
    if (d->o_SourceType == DTST_CLIPBOARD || kind == DTF_IFF)
    {
        if (iff->iff_Stream)
        {
            CloseIFF(iff);
            if (d->o_SourceType == DTST_CLIPBOARD)
                CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
            else
                Close((BPTR)iff->iff_Stream);
        }
        FreeIFF(iff);
    }
    else if (kind == DTF_MISC)
        UnLock((BPTR)iff);
    else
        Close((BPTR)iff);
    d->o_Handle = NULL;
}

/* Wait until the layout process is done; no further layout begins */
static void wait_layout(struct DTObj *d)
{
    Forbid();
    while (d->o_LayoutProc)
    {
        d->o_Again = FALSE;
        d->o_Waiter = FindTask(NULL);
        SetSignal(0, SIGF_SINGLE);
        Wait(SIGF_SINGLE);
    }
    Permit();
}

static Object *dt_new(Class *cl, Object *o, struct opSet *msg)
{
    static const struct TagItem special[] = { { GA_RelSpecial, TRUE }, { TAG_DONE, 0 } };
    struct TagItem *tags = msg->ops_AttrList;
    struct opSet set;
    struct DTObj *d;
    STRPTR name = (STRPTR)GetTagData(DTA_Name, 0, tags);

    /* the data type belongs to the object, also when there will be none */
    if (!(o = (Object *)coerce(cl->cl_Super, o, (Msg)msg)))
    {
        struct DataType *dt = (struct DataType *)GetTagData(DTA_DataType, 0, tags);

        if (dt)
            FreeMem(dt, dt->dtn_Length);
        return NULL;
    }
    set.MethodID = OM_SET;
    set.ops_AttrList = (struct TagItem *)special;
    set.ops_GInfo = NULL;
    coerce(cl->cl_Super, o, (Msg)&set);

    d = INST_DATA(cl, o);
    memset(d, 0, sizeof(*d));
    InitSemaphore(&d->o_SI.si_Lock);
    d->o_SI.si_VertUnit = d->o_SI.si_HorizUnit = 1;
    /* what is drawn: nothing yet.  GM_RENDER of the class sets it; MultiView
     * draws only when it differs from the top (probe datatypes/sync) */
    d->o_SI.si_OTopVert = d->o_SI.si_OTopHoriz = -1;
    ((struct Gadget *)o)->SpecialInfo = &d->o_SI;
    d->o_SourceType = GetTagData(DTA_SourceType, DTST_FILE, tags);
    d->o_DataType = (struct DataType *)GetTagData(DTA_DataType, 0, tags);

    if (d->o_DataType && !open_source(d, name))
    {
        ULONG method = OM_DISPOSE;

        coerce(cl, o, (Msg)&method);
        SetIoErr(DTERROR_COULDNT_OPEN);
        return NULL;
    }
    set_attrs(d, tags);
    if (!d->o_String[N_STRINGS - 1])
        set_string(d, N_STRINGS - 1, (STRPTR)"");
    return o;
}

static void dt_dispose(Class *cl, Object *o)
{
    struct DTObj *d = INST_DATA(cl, o);
    LONG i;

    close_source(d);
    if (d->o_DataType)
        FreeMem(d->o_DataType, d->o_DataType->dtn_Length);
    for (i = 0; i < N_STRINGS; i++)
        set_string(d, i, NULL);
}

static ULONG dt_dispatch(register Class *cl __asm("a0"), register Object *o __asm("a2"),
                         register Msg msg __asm("a1"))
{
    switch (msg->MethodID)
    {
        case OM_NEW:
            return (ULONG)dt_new(cl, o, (struct opSet *)msg);
        case OM_DISPOSE:
            dt_dispose(cl, o);
            break;
        case OM_SET:
        case OM_UPDATE:
            set_attrs(INST_DATA(cl, o), ((struct opSet *)msg)->ops_AttrList);
            break;
        case OM_GET:
            if (get_attr(INST_DATA(cl, o), (struct opGet *)msg))
                return TRUE;
            break;
        case GM_GOACTIVE:
        case GM_HANDLEINPUT:
            return GMR_NOREUSE;
        case DTM_FRAMEBOX:
        case DTM_PROCLAYOUT:
        case DTM_ASYNCLAYOUT:
        case DTM_REMOVEDTOBJECT:
            return 0;
    }
    return coerce(cl->cl_Super, o, msg);
}

/* the instance of an object of datatypesclass, NULL for anything else */
static struct DTObj *object_data(Object *o)
{
    Class *cl;

    if (!o)
        return NULL;
    for (cl = OCLASS(o); cl; cl = cl->cl_Super)
        if (cl == g_class)
            return INST_DATA(cl, o);
    return NULL;
}

/*---------------------------------------------------------------------------
 * Library init / open / close / expunge
 *---------------------------------------------------------------------------*/

static void close_libs(void)
{
    if (IFFParseBase)
        CloseLibrary(IFFParseBase);
    if (UtilityBase)
        CloseLibrary((struct Library *)UtilityBase);
    if (IntuitionBase)
        CloseLibrary((struct Library *)IntuitionBase);
    if (DOSBase)
        CloseLibrary((struct Library *)DOSBase);
    IFFParseBase = NULL;
    UtilityBase = NULL;
    IntuitionBase = NULL;
    DOSBase = NULL;
}

struct Library * __g_lxa_datatypes_InitLib ( register struct Library   *libbase __asm("d0"),
                                             register BPTR              seglist __asm("a0"),
                                             register struct ExecBase  *sysb __asm("a6"))
{
    SysBase = sysb;
    g_seglist = seglist;
    DOSBase       = (struct DosLibrary *)OpenLibrary((CONST_STRPTR)"dos.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((CONST_STRPTR)"intuition.library", 39);
    UtilityBase   = (struct UtilityBase *)OpenLibrary((CONST_STRPTR)"utility.library", 39);
    IFFParseBase  = OpenLibrary((CONST_STRPTR)"iffparse.library", 39);
    if (DOSBase && IntuitionBase && UtilityBase && IFFParseBase)
        g_class = MakeClass((ClassID)DATATYPESCLASS, (ClassID)"gadgetclass", NULL, sizeof(struct DTObj), 0);
    if (!g_class)
    {
        close_libs();
        disklib_free_base(libbase);
        return NULL;
    }
    g_class->cl_Dispatcher.h_Entry = (ULONG (*)())dt_dispatch;
    AddClass(g_class);
    g_DataTypesBase = libbase;
    return libbase;
}

BPTR __g_lxa_datatypes_ExpungeLib ( register struct Library *libbase __asm("a6") )
{
    BPTR seglist = g_seglist;

    if (libbase->lib_OpenCnt)
    {
        libbase->lib_Flags |= LIBF_DELEXP;
        return 0;
    }
    /* objects that a program left behind keep the class, and so the library */
    RemoveClass(g_class);
    if (!FreeClass(g_class))
    {
        AddClass(g_class);
        return 0;
    }
    g_class = NULL;
    disklib_begin_expunge(libbase);
    close_libs();
    disklib_free_base(libbase);
    return seglist;
}

struct Library * __g_lxa_datatypes_OpenLib ( register struct Library *libbase __asm("a6") )
{
    libbase->lib_OpenCnt++;
    libbase->lib_Flags &= ~LIBF_DELEXP;
    return libbase;
}

BPTR __g_lxa_datatypes_CloseLib ( register struct Library *libbase __asm("a6") )
{
    libbase->lib_OpenCnt--;
    if (!libbase->lib_OpenCnt && (libbase->lib_Flags & LIBF_DELEXP))
        return __g_lxa_datatypes_ExpungeLib(libbase);
    return 0;
}

ULONG __g_lxa_datatypes_ExtFuncLib ( void )
{
    PRIVATE_FUNCTION_ERROR("_datatypes", "ExtFuncLib");
    return 0;
}

/* Reserved / private function stub */
ULONG _datatypes_Reserved ( void )
{
    DPRINTF (LOG_DEBUG, "_datatypes: Reserved/Private function called\n");
    return 0;
}

/*---------------------------------------------------------------------------
 * Helper: select built-in DataTypeHeader for a given source type
 *---------------------------------------------------------------------------*/

static struct DataTypeHeader *
_dt_header_for_form (ULONG type)
{
    switch (type)
    {
        case MAKE_ID('I','L','B','M'):  return &_dt_hdr_ilbm;
        case MAKE_ID('8','S','V','X'):  return &_dt_hdr_8svx;
        case MAKE_ID('F','T','X','T'):  return &_dt_hdr_ftxt;
    }
    return &_dt_hdr_binary;
}

/* what the clipboard holds, NULL when it is empty or cannot be opened */
static struct DataTypeHeader *
_dt_header_for_iff (struct IFFHandle *iff)
{
    struct ContextNode *cn;

    if (ParseIFF(iff, IFFPARSE_RAWSTEP) || !(cn = CurrentChunk(iff)) || cn->cn_ID != ID_FORM)
        return NULL;
    return _dt_header_for_form(cn->cn_Type);
}

static struct DataTypeHeader *
_dt_header_for_clip (LONG unit)
{
    struct IFFHandle *iff = AllocIFF();
    struct DataTypeHeader *hdr = NULL;

    if (!iff)
        return NULL;
    if ((iff->iff_Stream = (ULONG)OpenClipboard(unit)))
    {
        InitIFFasClip(iff);
        if (!OpenIFF(iff, IFFF_READ))
        {
            hdr = _dt_header_for_iff(iff);
            CloseIFF(iff);
        }
        CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
    }
    FreeIFF(iff);
    return hdr;
}

static struct DataTypeHeader *
_dt_header_for_lock (BPTR lock)
{
    struct FileInfoBlock *fib;
    struct DataTypeHeader *hdr = &_dt_hdr_binary;
    UBYTE buf[12];
    BPTR fh;
    BPTR dup;
    LONG n;

    fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
    if (fib)
    {
        if (Examine(lock, fib) && fib->fib_DirEntryType > 0)
            hdr = &_dt_hdr_directory;
        FreeDosObject(DOS_FIB, fib);
        if (hdr == &_dt_hdr_directory)
            return hdr;
    }

    dup = DupLock(lock);
    if (!dup)
        return hdr;
    fh = OpenFromLock(dup);
    if (!fh)
    {
        UnLock(dup);
        return hdr;
    }
    n = Read(fh, buf, sizeof(buf));
    Close(fh);

    if (n == 12 && buf[0] == 'F' && buf[1] == 'O' && buf[2] == 'R' && buf[3] == 'M')
    {
        hdr = _dt_header_for_form(((ULONG)buf[8] << 24) | ((ULONG)buf[9] << 16) | ((ULONG)buf[10] << 8) | buf[11]);
    }
    return hdr;
}

static struct LXADataType *
_dt_alloc_datatype (struct DataTypeHeader *src_hdr)
{
    struct LXADataType *ldt;

    ldt = (struct LXADataType *)AllocMem(sizeof(struct LXADataType), MEMF_PUBLIC | MEMF_CLEAR);
    if (!ldt)
        return NULL;

    /* Copy header so caller has stable storage */
    ldt->ldt_HdrCopy = *src_hdr;
    ldt->ldt_HdrPtr  = &ldt->ldt_HdrCopy;

    ldt->ldt_DT.dtn_Node1.ln_Type   = NT_UNKNOWN;
    ldt->ldt_DT.dtn_Node2.ln_Type   = NT_UNKNOWN;
    ldt->ldt_DT.dtn_Header          = ldt->ldt_HdrPtr;
    ldt->ldt_DT.dtn_FunctionName    = NULL;
    ldt->ldt_DT.dtn_AttrList        = NULL;
    ldt->ldt_DT.dtn_Length          = sizeof(struct LXADataType);
    NEWLIST(&ldt->ldt_DT.dtn_ToolList);
    return ldt;
}

/*---------------------------------------------------------------------------
 * -36: ObtainDataTypeA
 *
 * Allocates a struct DataType describing the data at <source>.
 * Caller must release with ReleaseDataType().
 *---------------------------------------------------------------------------*/
APTR _datatypes_ObtainDataTypeA ( register struct Library *DataTypesBase __asm("a6"),
                                  register ULONG type __asm("d0"),
                                  register APTR source __asm("a0"),
                                  register struct TagItem *tags __asm("a1") )
{
    struct LXADataType *ldt;
    struct DataTypeHeader *src_hdr;

    DPRINTF (LOG_DEBUG, "_datatypes: ObtainDataTypeA() type=%ld source=0x%08lx\n",
             type, (ULONG)source);

    switch (type)
    {
        case DTST_FILE:
            if (!source)
            {
                SetIoErr(ERROR_REQUIRED_ARG_MISSING);
                return NULL;
            }
            src_hdr = _dt_header_for_lock((BPTR)source);
            break;
        case DTST_CLIPBOARD:
            if (!source || !(src_hdr = _dt_header_for_iff((struct IFFHandle *)source)))
            {
                SetIoErr(DTERROR_NOT_ENOUGH_DATA);
                return NULL;
            }
            break;
        default:
            /* AmigaOS 3.1: DTST_RAM (and other non-file sources) cannot be
             * examined - NULL with ERROR_NOT_IMPLEMENTED (reference-verified). */
            SetIoErr(ERROR_NOT_IMPLEMENTED);
            return NULL;
    }

    ldt = _dt_alloc_datatype(src_hdr);
    if (!ldt)
    {
        SetIoErr(ERROR_NO_FREE_STORE);
        return NULL;
    }

    DPRINTF (LOG_DEBUG, "_datatypes: ObtainDataTypeA: returns 0x%08lx (%s)\n",
             (ULONG)&ldt->ldt_DT, src_hdr->dth_Name);

    return (APTR)&ldt->ldt_DT;
}

/*---------------------------------------------------------------------------
 * -42: ReleaseDataType
 *---------------------------------------------------------------------------*/
void _datatypes_ReleaseDataType ( register struct Library *DataTypesBase __asm("a6"),
                                  register APTR dt __asm("a0") )
{
    struct LXADataType *ldt;

    DPRINTF (LOG_DEBUG, "_datatypes: ReleaseDataType() dt=0x%08lx\n", (ULONG)dt);

    if (!dt)
        return;

    ldt = (struct LXADataType *)dt;
    FreeMem(ldt, sizeof(struct LXADataType));
}

/*---------------------------------------------------------------------------
 * -48: NewDTObjectA
 *
 * AmigaOS 3.1: a file that cannot be locked fails with DTERROR_COULDNT_OPEN,
 * one of a type without a class (binary, directory) with
 * DTERROR_UNKNOWN_DATATYPE, one of another group than DTA_GroupID without an
 * error; an object of the program's own (DTST_RAM) is made by the class of
 * its group and has no DTA_DataType.
 *---------------------------------------------------------------------------*/
static const char *group_class(ULONG group)
{
    switch (group)
    {
        case GID_PICTURE:   return "picture";
        case GID_SOUND:     return "sound";
        case GID_TEXT:      return "text";
        case GID_DOCUMENT:  return "amigaguide";
        case GID_ANIMATION: return "animation";
    }
    return NULL;
}

APTR _datatypes_NewDTObjectA ( register struct Library *DataTypesBase __asm("a6"),
                               register APTR name __asm("d0"),
                               register struct TagItem *tags __asm("a0") )
{
    ULONG source = GetTagData(DTA_SourceType, DTST_FILE, tags);
    ULONG group = GetTagData(DTA_GroupID, 0, tags);
    struct TagItem own[4];
    struct DataType *dt = NULL;
    const char *base;
    char file[64];
    struct Library *lib;
    Object *o;

    if (source == DTST_FILE)
    {
        BPTR lock = Lock((CONST_STRPTR)name, ACCESS_READ);

        if (!lock)
        {
            SetIoErr(DTERROR_COULDNT_OPEN);
            return NULL;
        }
        dt = _datatypes_ObtainDataTypeA(DataTypesBase, DTST_FILE, (APTR)lock, NULL);
        UnLock(lock);
        if (!dt)
            return NULL;
    }
    else if (source == DTST_CLIPBOARD)
    {
        struct DataTypeHeader *hdr = _dt_header_for_clip((LONG)name);

        if (!hdr)
        {
            SetIoErr(DTERROR_COULDNT_OPEN_CLIPBOARD);
            return NULL;
        }
        if (!(dt = (struct DataType *)_dt_alloc_datatype(hdr)))
        {
            SetIoErr(ERROR_NO_FREE_STORE);
            return NULL;
        }
    }
    if (dt && dt->dtn_Header->dth_GroupID == GID_SYSTEM)
    {
        _datatypes_ReleaseDataType(DataTypesBase, dt);
        SetIoErr(DTERROR_UNKNOWN_DATATYPE);
        return NULL;
    }
    if (dt && group && group != dt->dtn_Header->dth_GroupID)
    {
        _datatypes_ReleaseDataType(DataTypesBase, dt);
        SetIoErr(0);
        return NULL;
    }
    if (!dt && !(base = group_class(group)))
    {
        SetIoErr(DTERROR_UNKNOWN_DATATYPE);
        return NULL;
    }
    if (dt)
        base = (const char *)dt->dtn_Header->dth_BaseName;

    strcpy(file, "datatypes/");
    strcpy(file + strlen(file), base);
    strcpy(file + strlen(file), ".datatype");

    own[0].ti_Tag = DTA_Name;           own[0].ti_Data = (ULONG)name;
    own[1].ti_Tag = DTA_SourceType;     own[1].ti_Data = source;
    own[2].ti_Tag = DTA_DataType;       own[2].ti_Data = (ULONG)dt;
    own[3].ti_Tag = tags ? TAG_MORE : TAG_DONE;
    own[3].ti_Data = (ULONG)tags;

    if ((lib = OpenLibrary((CONST_STRPTR)file, 0)))
        o = NewObjectA(((struct ClassLibrary *)lib)->cl_Class, NULL, own);
    else
    {
        LXA_UNIMPLEMENTED("datatypes", "NewDTObjectA", "partial: only pictures have a class (Phase 253)");
        o = NewObjectA(g_class, NULL, own);
    }
    if (o)
        object_data(o)->o_ClassLib = lib;
    else if (lib)
        CloseLibrary(lib);
    return o;
}

/*---------------------------------------------------------------------------
 * -54: DisposeDTObject
 *---------------------------------------------------------------------------*/
void _datatypes_DisposeDTObject ( register struct Library *DataTypesBase __asm("a6"),
                                  register APTR object __asm("a0") )
{
    struct DTObj *d = object_data(object);
    struct Library *lib;

    if (!object)
        return;
    lib = d ? d->o_ClassLib : NULL;
    if (d)
        wait_layout(d);
    DisposeObject(object);
    if (lib)
        CloseLibrary(lib);
}

/*---------------------------------------------------------------------------
 * -60: SetDTAttrsA
 *---------------------------------------------------------------------------*/
ULONG _datatypes_SetDTAttrsA ( register struct Library *DataTypesBase __asm("a6"),
                               register APTR object __asm("a0"),
                               register APTR window __asm("a1"),
                               register APTR req __asm("a2"),
                               register struct TagItem *tags __asm("a3") )
{
    if (!object || !tags)
        return 0;
    return SetGadgetAttrsA((struct Gadget *)object, window, req, tags);
}

/*---------------------------------------------------------------------------
 * -66: GetDTAttrsA: the number of attributes the object knows; the others
 * become 0.
 *---------------------------------------------------------------------------*/
ULONG _datatypes_GetDTAttrsA ( register struct Library *DataTypesBase __asm("a6"),
                               register APTR object __asm("a0"),
                               register struct TagItem *tags __asm("a2") )
{
    struct TagItem *ti, *state = tags;
    ULONG count = 0;

    if (!object)
        return 0;
    while ((ti = NextTagItem(&state)))
    {
        if (!ti->ti_Data)
            continue;
        if (GetAttr(ti->ti_Tag, object, (ULONG *)ti->ti_Data))
            count++;
        else
            *(ULONG *)ti->ti_Data = 0;
    }
    return count;
}

/*---------------------------------------------------------------------------
 * -72: AddDTObject: AddGList() sends the GM_LAYOUT that begins the layout.
 *---------------------------------------------------------------------------*/
ULONG _datatypes_AddDTObject ( register struct Library *DataTypesBase __asm("a6"),
                               register APTR window __asm("a0"),
                               register APTR requester __asm("a1"),
                               register APTR object __asm("a2"),
                               register LONG position __asm("d0") )
{
    if (!window || !object)
        return (ULONG)-1;
    return AddGList(window, object, position, 1, requester);
}

/*---------------------------------------------------------------------------
 * -78: RefreshDTObjectA
 *---------------------------------------------------------------------------*/
void _datatypes_RefreshDTObjectA ( register struct Library *DataTypesBase __asm("a6"),
                                   register APTR object __asm("a0"),
                                   register APTR window __asm("a1"),
                                   register APTR requester __asm("a2"),
                                   register struct TagItem *tags __asm("a3") )
{
    if (object && window)
        RefreshGList(object, window, requester, 1);
}

/*---------------------------------------------------------------------------
 * -84: DoAsyncLayout: DTM_ASYNCLAYOUT on a process of its own, so that
 * Intuition, which sends GM_LAYOUT, does not wait for it.  A layout that
 * runs is told to end (SIGBREAKF_CTRL_C), and the new one follows.
 *
 * What the object's target is told, by whom and in which state of the object,
 * is 3.1's (probe datatypes/sync): MultiView draws at once when DTA_Sync comes,
 * but not as long as DTSIF_LAYOUT is set.
 *---------------------------------------------------------------------------*/
static void layout_notify(Object *o, struct GadgetInfo *gi, struct TagItem *tags, BOOL in_method)
{
    struct opUpdate msg;

    msg.MethodID = OM_NOTIFY;
    msg.opu_AttrList = tags;
    msg.opu_GInfo = gi;
    msg.opu_Flags = 0;
    /* Nothing here keeps the window open, neither DoGadgetMethodA() nor anything else of
     * Intuition.  The layout process may use it because RemoveDTObject(), which comes before
     * CloseWindow(), waits for the process (wait_layout()). */
    if (!in_method && gi && gi->gi_Window)
        DoGadgetMethodA((struct Gadget *)o, gi->gi_Window, gi->gi_Requester, (Msg)&msg);
    else
        do_method(o, (Msg)&msg);
}

/* the layout is done: the object can be drawn */
static void layout_done(struct DTObj *d, Object *o, struct GadgetInfo *gi)
{
    struct DTSpecialInfo *si = &d->o_SI;
    struct TagItem t[] = { { GA_ID, 0 }, { DTA_Data, 0 }, { DTA_TopVert, 0 }, { DTA_VisibleVert, 0 },
        { DTA_TotalVert, 0 }, { DTA_TopHoriz, 0 }, { DTA_VisibleHoriz, 0 }, { DTA_TotalHoriz, 0 },
        { DTA_Sync, TRUE }, { DTA_Busy, FALSE }, { TAG_DONE, 0 } };

    t[0].ti_Data = ((struct Gadget *)o)->GadgetID;
    t[1].ti_Data = (ULONG)o;
    t[2].ti_Data = si->si_TopVert;
    t[3].ti_Data = si->si_VisVert;
    t[4].ti_Data = si->si_TotVert;
    t[5].ti_Data = si->si_TopHoriz;
    t[6].ti_Data = si->si_VisHoriz;
    t[7].ti_Data = si->si_TotHoriz;
    layout_notify(o, gi, t, FALSE);
}

static void layout_process(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    struct DTObj *d;
    struct Task *waiter;
    Object *o;

    /* DoAsyncLayout() has forbidden task switches until this is set */
    o = me->pr_Task.tc_UserData;
    d = object_data(o);
    for (;;)
    {
        struct GadgetInfo gi;
        struct gpLayout gpl;
        BOOL done;

        Forbid();
        if (!d->o_Again)
            break;
        d->o_Again = FALSE;
        gi = d->o_GInfo;
        gpl = d->o_Layout;
        d->o_Layout.gpl_Initial = FALSE;
        d->o_ShownProc = me;
        d->o_SI.si_Flags &= ~DTSIF_LAYOUT;
        SetSignal(0, SIGBREAKF_CTRL_C);
        Permit();

        gi.gi_DrInfo = gi.gi_Screen ? GetScreenDrawInfo(gi.gi_Screen) : NULL;
        gpl.MethodID = DTM_ASYNCLAYOUT;
        if (gpl.gpl_GInfo)
            gpl.gpl_GInfo = &gi;
        ObtainSemaphore(&d->o_SI.si_Lock);
        do_method(o, (Msg)&gpl);
        ReleaseSemaphore(&d->o_SI.si_Lock);

        Forbid();
        if ((done = !d->o_Again && !d->o_Waiter))
            d->o_ShownProc = NULL;
        Permit();
        if (done)
            layout_done(d, o, gpl.gpl_GInfo);
        if (gi.gi_DrInfo)
            FreeScreenDrawInfo(gi.gi_Screen, gi.gi_DrInfo);
    }
    /* Still forbidden: whoever waits may free the object and unload this
     * code, but runs only after this process is gone. */
    waiter = d->o_Waiter;
    d->o_LayoutProc = d->o_ShownProc = NULL;
    d->o_Waiter = NULL;
    d->o_SI.si_Flags &= ~(DTSIF_LAYOUT | DTSIF_LAYOUTPROC);
    if (waiter)
        Signal(waiter, SIGF_SINGLE);
}

ULONG _datatypes_DoAsyncLayout ( register struct Library *DataTypesBase __asm("a6"),
                                 register APTR object __asm("a0"),
                                 register APTR gpl __asm("a1") )
{
    struct gpLayout *msg = gpl;
    struct DTObj *d = object_data(object);
    struct TagItem tags[] = { { NP_Entry, (ULONG)layout_process }, { NP_Name, (ULONG)"AsyncLayoutDaemon" },
        { NP_Input, 0 }, { NP_Output, 0 }, { NP_CloseInput, FALSE }, { NP_CloseOutput, FALSE },
        { NP_CurrentDir, 0 }, { NP_HomeDir, 0 }, { NP_Priority, 0 }, { NP_StackSize, 8192 },
        { NP_CopyVars, FALSE }, { TAG_DONE, 0 } };
    struct TagItem nothing[] = { { DTA_Data, 0 }, { TAG_DONE, 0 } };
    struct Process *proc;
    ULONG initial, ok = TRUE;

    if (!d || !msg)
        return 0;
    Forbid();
    initial = d->o_Again && d->o_Layout.gpl_Initial;    /* of one that has not begun */
    d->o_Layout = *msg;
    d->o_Layout.gpl_Initial |= initial;
    if (msg->gpl_GInfo)
        d->o_GInfo = *msg->gpl_GInfo;
    else
        memset(&d->o_GInfo, 0, sizeof(d->o_GInfo));
    d->o_Again = TRUE;
    d->o_SI.si_Flags |= DTSIF_LAYOUT | DTSIF_LAYOUTPROC;
    if (!d->o_LayoutProc)
    {
        Permit();
        layout_notify(object, msg->gpl_GInfo, nothing, TRUE);
        Forbid();
    }
    if (d->o_LayoutProc)
        Signal(&d->o_LayoutProc->pr_Task, SIGBREAKF_CTRL_C);
    else if ((proc = CreateNewProc(tags)))
    {
        proc->pr_Task.tc_UserData = object;
        d->o_LayoutProc = d->o_ShownProc = proc;
    }
    else
    {
        ok = d->o_Again = FALSE;
        d->o_SI.si_Flags &= ~(DTSIF_LAYOUT | DTSIF_LAYOUTPROC);
    }
    Permit();
    return ok;
}

/*---------------------------------------------------------------------------
 * -90: DoDTMethodA
 *---------------------------------------------------------------------------*/
ULONG _datatypes_DoDTMethodA ( register struct Library *DataTypesBase __asm("a6"),
                               register APTR object __asm("a0"),
                               register APTR window __asm("a1"),
                               register APTR requester __asm("a2"),
                               register APTR msg __asm("a3") )
{
    if (!object || !msg)
        return 0;
    return DoGadgetMethodA(object, window, requester, msg);
}

/*---------------------------------------------------------------------------
 * -96: RemoveDTObject
 *---------------------------------------------------------------------------*/
ULONG _datatypes_RemoveDTObject ( register struct Library *DataTypesBase __asm("a6"),
                                  register APTR window __asm("a0"),
                                  register APTR object __asm("a1") )
{
    struct DTObj *d = object_data(object);
    struct dtGeneral msg;
    ULONG pos;

    if (!window || !object)
        return (ULONG)-1;
    pos = RemoveGList(window, object, 1);
    if (d)
        wait_layout(d);
    msg.MethodID = DTM_REMOVEDTOBJECT;
    msg.dtg_GInfo = NULL;
    do_method(object, (Msg)&msg);
    return pos;
}

/*---------------------------------------------------------------------------
 * -102: GetDTMethods, -108: GetDTTriggerMethods: what the class says
 *---------------------------------------------------------------------------*/
APTR _datatypes_GetDTMethods ( register struct Library *DataTypesBase __asm("a6"),
                               register APTR object __asm("a0") )
{
    ULONG methods = 0;

    if (object)
        GetAttr(DTA_Methods, object, &methods);
    return (APTR)methods;
}

APTR _datatypes_GetDTTriggerMethods ( register struct Library *DataTypesBase __asm("a6"),
                                      register APTR object __asm("a0") )
{
    ULONG methods = 0;

    if (object)
        GetAttr(DTA_TriggerMethods, object, &methods);
    return (APTR)methods;
}

/*---------------------------------------------------------------------------
 * -114: PrintDTObjectA
 *---------------------------------------------------------------------------*/
ULONG _datatypes_PrintDTObjectA ( register struct Library *DataTypesBase __asm("a6"),
                                  register APTR object __asm("a0"),
                                  register APTR window __asm("a1"),
                                  register APTR requester __asm("a2"),
                                  register struct TagItem *tags __asm("a3") )
{
    LXA_UNIMPLEMENTED("datatypes", "PrintDTObjectA", "stub: no printing (Phase 253)");

    DPRINTF (LOG_DEBUG, "_datatypes: PrintDTObjectA() object=0x%08lx\n", (ULONG)object);
    return 0;
}

/*---------------------------------------------------------------------------
 * -138: GetDTString
 *
 * Returns the localised string for a DTERROR_* constant.
 *---------------------------------------------------------------------------*/
STRPTR _datatypes_GetDTString ( register struct Library *DataTypesBase __asm("a6"),
                                register ULONG id __asm("d0") )
{
    DPRINTF (LOG_DEBUG, "_datatypes: GetDTString() id=%ld\n", id);

    if (id >= DT_ERROR_BASE && id <= (ULONG)DT_ERROR_MAX)
        return (STRPTR)_dt_error_strings[id - DT_ERROR_BASE];

    return NULL;
}


/*
 * Library structure definitions
 */

struct MyDataInit
{
    UWORD ln_Type_Init     ; UWORD ln_Type_Offset     ; UWORD ln_Type_Content     ;
    UBYTE ln_Name_Init     ; UBYTE ln_Name_Offset     ; ULONG ln_Name_Content     ;
    UWORD lib_Flags_Init   ; UWORD lib_Flags_Offset   ; UWORD lib_Flags_Content   ;
    UWORD lib_Version_Init ; UWORD lib_Version_Offset ; UWORD lib_Version_Content ;
    UWORD lib_Revision_Init; UWORD lib_Revision_Offset; UWORD lib_Revision_Content;
    UBYTE lib_IdString_Init; UBYTE lib_IdString_Offset; ULONG lib_IdString_Content;
    ULONG ENDMARK;
};

extern APTR              __g_lxa_datatypes_FuncTab [];
extern struct MyDataInit __g_lxa_datatypes_DataTab;
extern struct InitTable  __g_lxa_datatypes_InitTab;
extern APTR              __g_lxa_datatypes_EndResident;

static struct Resident __aligned ROMTag =
{
    RTC_MATCHWORD,                        // UWORD rt_MatchWord
    &ROMTag,                              // struct Resident *rt_MatchTag
    &__g_lxa_datatypes_EndResident,       // APTR  rt_EndSkip
    RTF_AUTOINIT,                         // UBYTE rt_Flags
    VERSION,                              // UBYTE rt_Version
    NT_LIBRARY,                           // UBYTE rt_Type
    0,                                    // BYTE  rt_Pri
    &_g_datatypes_ExLibName[0],           // char  *rt_Name
    &_g_datatypes_ExLibID[0],             // char  *rt_IdString
    &__g_lxa_datatypes_InitTab            // APTR  rt_Init
};

APTR __g_lxa_datatypes_EndResident;
struct Resident *__lxa_datatypes_ROMTag = &ROMTag;

struct InitTable __g_lxa_datatypes_InitTab =
{
    (ULONG)               sizeof(struct Library),
    (APTR              *) &__g_lxa_datatypes_FuncTab[0],
    (APTR)                &__g_lxa_datatypes_DataTab,
    (APTR)                __g_lxa_datatypes_InitLib
};

/*
 * Function table
 *
 * Standard library functions at -6 through -24
 * Then API functions starting at -30
 * Last entry at -138: GetDTString
 * Total: 4 standard + 19 API = 23 vectors
 */
APTR __g_lxa_datatypes_FuncTab [] =
{
    __g_lxa_datatypes_OpenLib,           // -6   Open
    __g_lxa_datatypes_CloseLib,          // -12  Close
    __g_lxa_datatypes_ExpungeLib,        // -18  Expunge
    __g_lxa_datatypes_ExtFuncLib,        // -24  Reserved
    /* API functions starting at -30 */
    _datatypes_Reserved,                 // -30  (private)
    _datatypes_ObtainDataTypeA,          // -36  ObtainDataTypeA
    _datatypes_ReleaseDataType,          // -42  ReleaseDataType
    _datatypes_NewDTObjectA,             // -48  NewDTObjectA
    _datatypes_DisposeDTObject,          // -54  DisposeDTObject
    _datatypes_SetDTAttrsA,              // -60  SetDTAttrsA
    _datatypes_GetDTAttrsA,              // -66  GetDTAttrsA
    _datatypes_AddDTObject,              // -72  AddDTObject
    _datatypes_RefreshDTObjectA,         // -78  RefreshDTObjectA
    _datatypes_DoAsyncLayout,            // -84  DoAsyncLayout
    _datatypes_DoDTMethodA,              // -90  DoDTMethodA
    _datatypes_RemoveDTObject,           // -96  RemoveDTObject
    _datatypes_GetDTMethods,             // -102 GetDTMethods
    _datatypes_GetDTTriggerMethods,      // -108 GetDTTriggerMethods
    _datatypes_PrintDTObjectA,           // -114 PrintDTObjectA
    _datatypes_Reserved,                 // -120 (private)
    _datatypes_Reserved,                 // -126 (private)
    _datatypes_Reserved,                 // -132 (private)
    _datatypes_GetDTString,              // -138 GetDTString
    (APTR) ((LONG)-1)
};

struct MyDataInit __g_lxa_datatypes_DataTab =
{
    /* ln_Type      */ INITBYTE(OFFSET(Node,         ln_Type),      NT_LIBRARY),
    /* ln_Name      */ 0x80, (UBYTE) (ULONG) OFFSET(Node,    ln_Name), (ULONG) &_g_datatypes_ExLibName[0],
    /* lib_Flags    */ INITBYTE(OFFSET(Library,      lib_Flags),    LIBF_SUMUSED|LIBF_CHANGED),
    /* lib_Version  */ INITWORD(OFFSET(Library,      lib_Version),  VERSION),
    /* lib_Revision */ INITWORD(OFFSET(Library,      lib_Revision), REVISION),
    /* lib_IdString */ 0x80, (UBYTE) (ULONG) OFFSET(Library, lib_IdString), (ULONG) &_g_datatypes_ExLibID[0],
    (ULONG) 0
};
