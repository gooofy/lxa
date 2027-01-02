/*
 * lxa mathieeesingtrans.library
 *
 * Transcendental functions for IEEE single precision numbers.  A disk library
 * as on AmigaOS 3.1; the host computes (EMU_CALL_IEEESP_TRANS), with 3.1's
 * results for infinity, NaN and numbers outside of a function's domain (probe
 * math/singtrans).
 *
 * All numbers are in data registers: D0 the number, D1 the exponent of Pow,
 * A0 where Sincos stores the cosine.
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <exec/initializers.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>

#include "util.h"

#define VERSION    37
#define REVISION   1
#define EXLIBNAME  "mathieeesingtrans"
#define EXLIBVER   " 37.1 (2026/12/27)"

char __aligned _g_mathieeesingtrans_ExLibName [] = EXLIBNAME ".library";
char __aligned _g_mathieeesingtrans_ExLibID   [] = EXLIBNAME EXLIBVER;
char __aligned _g_mathieeesingtrans_Copyright [] = "(C)opyright 2026 by G. Bartsch. Licensed under the MIT License.";

char __aligned _g_mathieeesingtrans_VERSTRING [] = "\0$VER: " EXLIBNAME EXLIBVER;

struct ExecBase *SysBase = NULL;

static BPTR g_seglist = 0;

BOOL disklib_begin_expunge(struct Library *lib);
void disklib_free_base(struct Library *lib);
BOOL disklib_in_lxa(void);

struct Library * __g_lxa_mathieeesingtrans_InitLib(register struct Library  *lib     __asm("d0"),
                                                   register BPTR             seglist __asm("a0"),
                                                   register struct ExecBase *sysb    __asm("a6"))
{
    SysBase = sysb;
    if (!disklib_in_lxa())      /* the host calculates (TRANS() below) */
    {
        disklib_free_base(lib);
        return NULL;
    }
    g_seglist = seglist;
    return lib;
}

struct Library * __g_lxa_mathieeesingtrans_OpenLib(register struct Library *lib __asm("a6"))
{
    lib->lib_OpenCnt++;
    lib->lib_Flags &= ~LIBF_DELEXP;
    return lib;
}

BPTR __g_lxa_mathieeesingtrans_ExpungeLib(register struct Library *lib __asm("a6"))
{
    BPTR seglist = g_seglist;

    if (!disklib_begin_expunge(lib))
        return 0;
    disklib_free_base(lib);
    return seglist;
}

BPTR __g_lxa_mathieeesingtrans_CloseLib(register struct Library *lib __asm("a6"))
{
    lib->lib_OpenCnt--;
    if (!lib->lib_OpenCnt && (lib->lib_Flags & LIBF_DELEXP))
        return __g_lxa_mathieeesingtrans_ExpungeLib(lib);
    return 0;
}

ULONG __g_lxa_mathieeesingtrans_ExtFuncLib(void)
{
    return 0;
}

/* 5112 = EMU_CALL_IEEESP_TRANS (emucalls.h): D1 function, D2 number, D3 exponent */
#define TRANS(name, fn)                                  \
asm(                                                     \
"   .globl _mathieeesingtrans_" name "              \n" \
"_mathieeesingtrans_" name ":                       \n" \
"   movem.l d2-d3, -(sp)                            \n" \
"   move.l  d0, d2                                  \n" \
"   move.l  d1, d3                                  \n" \
"   moveq   #" #fn ", d1                            \n" \
"   move.l  #5112, d0                               \n" \
"   " EMU_CALL_INSTR "\n" \
"   movem.l (sp)+, d2-d3                            \n" \
"   rts                                             \n" \
)

TRANS("IEEESPAtan", 0);
TRANS("IEEESPSin", 1);
TRANS("IEEESPCos", 2);
TRANS("IEEESPTan", 3);
TRANS("IEEESPSinh", 5);
TRANS("IEEESPCosh", 6);
TRANS("IEEESPTanh", 7);
TRANS("IEEESPExp", 8);
TRANS("IEEESPLog", 9);
TRANS("IEEESPPow", 10);
TRANS("IEEESPSqrt", 11);
TRANS("IEEESPAsin", 12);
TRANS("IEEESPAcos", 13);
TRANS("IEEESPLog10", 14);

/* the sine in D0, the cosine at A0 */
asm(
"   .globl _mathieeesingtrans_IEEESPSincos          \n"
"_mathieeesingtrans_IEEESPSincos:                   \n"
"   move.l  d2, -(sp)                               \n"
"   move.l  d0, d2                                  \n"
"   moveq   #4, d1                                  \n"
"   move.l  #5112, d0                               \n"
"   " EMU_CALL_INSTR "\n"
"   move.l  d1, (a0)                                \n"
"   move.l  (sp)+, d2                               \n"
"   rts                                             \n"
);

/* to and from IEEE single precision: the number as it is */
asm(
"   .globl _mathieeesingtrans_IEEESPTieee           \n"
"   .globl _mathieeesingtrans_IEEESPFieee           \n"
"_mathieeesingtrans_IEEESPTieee:                    \n"
"_mathieeesingtrans_IEEESPFieee:                    \n"
"   rts                                             \n"
);

extern void mathieeesingtrans_IEEESPAtan(void);
extern void mathieeesingtrans_IEEESPSin(void);
extern void mathieeesingtrans_IEEESPCos(void);
extern void mathieeesingtrans_IEEESPTan(void);
extern void mathieeesingtrans_IEEESPSincos(void);
extern void mathieeesingtrans_IEEESPSinh(void);
extern void mathieeesingtrans_IEEESPCosh(void);
extern void mathieeesingtrans_IEEESPTanh(void);
extern void mathieeesingtrans_IEEESPExp(void);
extern void mathieeesingtrans_IEEESPLog(void);
extern void mathieeesingtrans_IEEESPPow(void);
extern void mathieeesingtrans_IEEESPSqrt(void);
extern void mathieeesingtrans_IEEESPTieee(void);
extern void mathieeesingtrans_IEEESPFieee(void);
extern void mathieeesingtrans_IEEESPAsin(void);
extern void mathieeesingtrans_IEEESPAcos(void);
extern void mathieeesingtrans_IEEESPLog10(void);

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

extern APTR __g_lxa_mathieeesingtrans_FuncTab [];
extern struct MyDataInit __g_lxa_mathieeesingtrans_DataTab;
extern struct InitTable __g_lxa_mathieeesingtrans_InitTab;
extern APTR __g_lxa_mathieeesingtrans_EndResident;

static struct Resident __aligned ROMTag =
{
    RTC_MATCHWORD,
    &ROMTag,
    &__g_lxa_mathieeesingtrans_EndResident,
    RTF_AUTOINIT,
    VERSION,
    NT_LIBRARY,
    0,
    &_g_mathieeesingtrans_ExLibName[0],
    &_g_mathieeesingtrans_ExLibID[0],
    &__g_lxa_mathieeesingtrans_InitTab
};

APTR __g_lxa_mathieeesingtrans_EndResident;
struct Resident *__lxa_mathieeesingtrans_ROMTag = &ROMTag;

struct InitTable __g_lxa_mathieeesingtrans_InitTab =
{
    (ULONG)               sizeof(struct Library),
    (APTR              *) &__g_lxa_mathieeesingtrans_FuncTab[0],
    (APTR)                &__g_lxa_mathieeesingtrans_DataTab,
    (APTR)                __g_lxa_mathieeesingtrans_InitLib
};

APTR __g_lxa_mathieeesingtrans_FuncTab [] =
{
    __g_lxa_mathieeesingtrans_OpenLib,
    __g_lxa_mathieeesingtrans_CloseLib,
    __g_lxa_mathieeesingtrans_ExpungeLib,
    __g_lxa_mathieeesingtrans_ExtFuncLib,
    mathieeesingtrans_IEEESPAtan,    /* -30 */
    mathieeesingtrans_IEEESPSin,     /* -36 */
    mathieeesingtrans_IEEESPCos,     /* -42 */
    mathieeesingtrans_IEEESPTan,     /* -48 */
    mathieeesingtrans_IEEESPSincos,  /* -54 */
    mathieeesingtrans_IEEESPSinh,    /* -60 */
    mathieeesingtrans_IEEESPCosh,    /* -66 */
    mathieeesingtrans_IEEESPTanh,    /* -72 */
    mathieeesingtrans_IEEESPExp,     /* -78 */
    mathieeesingtrans_IEEESPLog,     /* -84 */
    mathieeesingtrans_IEEESPPow,     /* -90 */
    mathieeesingtrans_IEEESPSqrt,    /* -96 */
    mathieeesingtrans_IEEESPTieee,   /* -102 */
    mathieeesingtrans_IEEESPFieee,   /* -108 */
    mathieeesingtrans_IEEESPAsin,    /* -114 */
    mathieeesingtrans_IEEESPAcos,    /* -120 */
    mathieeesingtrans_IEEESPLog10,   /* -126 */
    (APTR) ((LONG)-1)
};

struct MyDataInit __g_lxa_mathieeesingtrans_DataTab =
{
    /* ln_Type      */ INITBYTE(OFFSET(Node,         ln_Type),      NT_LIBRARY),
    /* ln_Name      */ 0x80, (UBYTE) (ULONG) OFFSET(Node,    ln_Name), (ULONG) &_g_mathieeesingtrans_ExLibName[0],
    /* lib_Flags    */ INITBYTE(OFFSET(Library,      lib_Flags),    LIBF_SUMUSED|LIBF_CHANGED),
    /* lib_Version  */ INITWORD(OFFSET(Library,      lib_Version),  VERSION),
    /* lib_Revision */ INITWORD(OFFSET(Library,      lib_Revision), REVISION),
    /* lib_IdString */ 0x80, (UBYTE) (ULONG) OFFSET(Library, lib_IdString), (ULONG) &_g_mathieeesingtrans_ExLibID[0],
    (ULONG) 0
};
