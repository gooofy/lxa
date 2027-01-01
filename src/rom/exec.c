
#include "emucalls.h"
#include <inttypes.h>
#include <hardware/cia.h>
#include <hardware/custom.h>
#include <hardware/intbits.h>

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/libraries.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <exec/initializers.h>
#include <exec/errors.h>
#include <exec/interrupts.h>
#include <exec/semaphores.h>

#include <clib/exec_protos.h>
#include <inline/exec.h>

#include <dos/dosextens.h>
#include <devices/timer.h>
#include <dos/dostags.h>
#include <clib/dos_protos.h>
#include <inline/dos.h>

#include <libraries/mathffp.h>

#include <graphics/gfxbase.h>
#include <graphics/copper.h>
#include <graphics/monitor.h>

#include <intuition/intuitionbase.h>
#include <clib/intuition_protos.h>
#include <inline/intuition.h>

#include <libraries/expansionbase.h>

#include <utility/utility.h>

#include <rexx/rxslib.h>

//#define ENABLE_DEBUG

#include <resources/battclock.h>
#include <resources/misc.h>
#include <resources/disk.h>
#include "util.h"
#include "lxa_localebase.h"
#include "lxa_locks.h"
#include "exceptions.h"

extern BOOL lxa_dos_try_handle_special_port(struct MsgPort *port,
                                            struct Message *message);
extern struct MsgPort *lxa_dos_host_console_port(void);
BOOL lxa_dos_inject_input(BPTR fh, CONST_STRPTR args, LONG len);
void lxa_dos_flush_pending(struct DosLibrary *DOSBase, BPTR fh);

#define DEFAULT_SCHED_QUANTUM 4

#define DEFAULT_STACKSIZE 1<<16

#define EXEC_FUNCTABLE_ENTRY(___off) (NUM_EXEC_FUNCS+(___off/6))

#define VERSION  40     /* exec.library 40.10 = Kickstart 3.1 (as on the reference) */
#define REVISION 10

/* Library init calling convention per RKRM:
 * D0 = Library pointer
 * A0 = Segment list (BPTR)
 * A6 = SysBase
 */
typedef struct Library * (*libInitFn_t)   ( register struct Library    *lib     __asm("d0"),
                                            register BPTR               seglist __asm("a0"),
                                            register struct ExecBase   *sysb    __asm("a6"));

typedef struct Library * (*libOpenFn_t)   ( register ULONG              version __asm("d0"),
                                            register struct Library    *lib     __asm("a6"));
typedef BPTR             (*libCloseFn_t)  ( register struct Library    *lib     __asm("a6"));
typedef BPTR             (*libExpungeFn_t)( register struct Library    *lib     __asm("a6"));

typedef void             (*devOpenFn_t)   ( register struct Library    *dev     __asm("a6"),
                                            register struct IORequest  *ioreq   __asm("a1"),
                                            register ULONG              unitn   __asm("d0"),
                                            register ULONG              flags   __asm("d1"));
typedef void             (*devCloseFn_t)  ( register struct Library    *dev     __asm("a6"),
                                            register struct IORequest  *ioreq   __asm("a1"));
typedef void             (*devBeginIOFn_t) (register struct Library    *dev     __asm("a6"),
                                            register struct IORequest  *ioreq   __asm("a1"));
typedef ULONG            (*devAbortIOFn_t) (register struct Library    *dev     __asm("a6"),
                                            register struct IORequest  *ioreq   __asm("a1"));

struct JumpVec
{
    unsigned short jmp;
    void *vec;
};

#define NUM_EXEC_FUNCS               172
#define NUM_UTILITY_FUNCS            (45+4)
#define NUM_DOS_FUNCS                (162+4)
#define NUM_MATHFFP_FUNCS            (12+4)
#define NUM_MATHTRANS_FUNCS          (17+4)
#define NUM_GRAPHICS_FUNCS           (172+4)
#define NUM_INTUITION_FUNCS          (134+4)
#define NUM_EXPANSION_FUNCS          (21+4)
#define NUM_DEVICE_INPUT_FUNCS       (0+6)
#define NUM_DEVICE_CONSOLE_FUNCS     (0+6)

#define LXA_CHIP_RESERVED            0x00010000   /* chip RAM is in use up to here */
#define LXA_CHIP_END                 0x00200000   /* 2 MB chip RAM (host: RAM_*) */
#define LXA_FASTRAM_START            0x07800000   /* 8 MB 32-bit fast RAM (host: FASTRAM_*) */
#define LXA_FASTRAM_SIZE             0x00800000
#define LXA_Z3RAM_START              0x40000000   /* Zorro III fast RAM (host: Z3RAM_*) */
#define LXA_Z3RAM_SIZE               0x01000000

/* The supervisor stack, for interrupts, traps and Supervisor(): where 3.1 has it
 * and as large, inside the fast RAM's region and never free (probe exec/memlist) */
#define SYSSTK_LOWER                 0x07800a70
#define SYSSTK_UPPER                 0x07802270
/* ExecBase, directly in front of it, with exec's jump table (probe exec/execbase) */
#define EXECBASE                     0x078007f8
#define EXEC_VECTORS                 (EXECBASE - NUM_EXEC_FUNCS * sizeof (struct JumpVec))
#define STR(x)                       #x
#define XSTR(x)                      STR(x)

extern struct Node *lxa_keymap_resource (struct Library *base);     /* lxa_keymap.c */
extern struct MemHeader lxa_chip_memory;    /* rom.ld */

extern struct Resident *__lxa_dos_ROMTag;
extern struct Resident *__lxa_utility_ROMTag;
extern struct Resident *__lxa_mathffp_ROMTag;
extern struct Resident *__lxa_mathtrans_ROMTag;
extern struct Resident *__lxa_mathieeedoubbas_ROMTag;
extern struct Resident *__lxa_mathieeedoubtrans_ROMTag;
extern struct Resident *__lxa_mathieeesingbas_ROMTag;
extern struct Resident *__lxa_graphics_ROMTag;
extern struct Resident *__lxa_intuition_ROMTag;
extern struct Resident *__lxa_layers_ROMTag;
extern struct Resident *__lxa_expansion_ROMTag;
extern struct Resident *__lxa_icon_ROMTag;
extern struct Resident *__lxa_keymap_ROMTag;
extern struct Resident *__lxa_translator_ROMTag;
extern struct Resident *__lxa_gadtools_ROMTag;
extern struct Resident *__lxa_workbench_ROMTag;
extern struct Resident *__lxa_input_ROMTag;
extern struct Resident *__lxa_console_ROMTag;
extern struct Resident *__lxa_timer_ROMTag;
extern struct Resident *__lxa_audio_ROMTag;
extern struct Resident *__lxa_gameport_ROMTag;
extern struct Resident *__lxa_keyboard_ROMTag;
extern struct Resident *__lxa_ramdrive_ROMTag;
extern struct Resident *__lxa_scsi_ROMTag;
extern struct Resident *__lxa_trackdisk_ROMTag;

#define g_ExecJumpTable ((struct JumpVec *) EXEC_VECTORS)

struct ExecIntVectorState
{
    struct List server_list;
    struct Interrupt *direct_interrupt;
    APTR direct_data;
};

static struct ExecIntVectorState g_IntVectorState[16];

struct LxaCIAResource
{
    struct Library lib;
    UBYTE enable_mask;
    UBYTE active_mask;
    UWORD intreq;                   /* its bit in INTREQ and INTENA */
    volatile UBYTE *icr;            /* its interrupt control register */
    struct Interrupt *vectors[5];
};

static struct Interrupt *_cia_AddICRVector(register struct Library *resource __asm("a6"),
                                           register LONG iCRBit __asm("d0"),
                                           register struct Interrupt *interrupt __asm("a1"));
static VOID _cia_RemICRVector(register struct Library *resource __asm("a6"),
                              register LONG iCRBit __asm("d0"),
                              register struct Interrupt *interrupt __asm("a1"));
static WORD _cia_AbleICR(register struct Library *resource __asm("a6"),
                         register LONG mask __asm("d0"));
static WORD _cia_SetICR(register struct Library *resource __asm("a6"),
                        register LONG mask __asm("d0"));
static struct Library *exec_create_cia_resource(struct ExecBase *SysBase,
                                                CONST_STRPTR name, int number);
static void exec_run_servers(LONG int_number);
/* ciaa.resource, ciab.resource */
static struct LxaCIAResource *g_cia[2];

#ifndef JMPINSTR
#define JMPINSTR 0x4ef9
#endif

static BOOL exec_interrupt_index_valid(LONG int_number)
{
    return int_number >= 0 && int_number < 16;
}

static BOOL exec_interrupt_uses_handler_node(LONG int_number)
{
    return (int_number <= 2) || (int_number >= 6 && int_number <= 12);
}

static struct ExecIntVectorState *exec_get_int_vector_state(LONG int_number)
{
    if (!exec_interrupt_index_valid(int_number))
        return NULL;

    return &g_IntVectorState[int_number];
}

static struct List *exec_get_int_server_chain(struct ExecBase *SysBase,
                                              LONG int_number)
{
    struct ExecIntVectorState *state = exec_get_int_vector_state(int_number);

    if (!SysBase || !state)
        return NULL;

    return &state->server_list;
}

static BOOL exec_interrupt_server_is_linked(struct List *server_chain,
                                            const struct Interrupt *interrupt)
{
    struct Node *node;

    if (!server_chain || !interrupt)
        return FALSE;

    for (node = server_chain->lh_Head; node && node->ln_Succ; node = node->ln_Succ)
    {
        if (node == &interrupt->is_Node)
            return TRUE;
    }

    return FALSE;
}

static BOOL cia_icr_bit_valid(LONG iCRBit)
{
    return iCRBit >= 0 && iCRBit < 5;
}

#define INTENA_REG ((volatile UWORD *)0xdff09a)
#define INTREQ_REG ((volatile UWORD *)0xdff09c)
#define INTENAR_REG ((volatile UWORD *)0xdff01c)
#define INTREQR_REG ((volatile UWORD *)0xdff01e)

/* a request that is enabled interrupts: also one the chip has given up
 * already (kept in active_mask) or that SetICR() causes */
static void cia_request(struct LxaCIAResource *cia)
{
    if (cia->active_mask & cia->enable_mask)
        *INTREQ_REG = 0x8000 | cia->intreq;
}

/* the enable mask, also the chip's: bit 7 sets the other bits, else clears */
static void cia_enable(struct LxaCIAResource *cia, UBYTE mask)
{
    if (mask & 0x80)
        cia->enable_mask |= mask & 0x1f;
    else
        cia->enable_mask &= (UBYTE)~mask;
    *cia->icr = mask;
    cia_request(cia);
}

static struct Interrupt *_cia_AddICRVector(register struct Library *resource __asm("a6"),
                                           register LONG iCRBit __asm("d0"),
                                           register struct Interrupt *interrupt __asm("a1"))
{
    struct LxaCIAResource *cia = (struct LxaCIAResource *)resource;
    struct ExecBase *SysBase = *(struct ExecBase **)4;
    struct Interrupt *old;

    iCRBit = (LONG)(WORD)iCRBit; /* sign-extend: GCC m68k move.w workaround */

    if (!cia || !interrupt || !cia_icr_bit_valid(iCRBit))
    {
        return interrupt;
    }

    Disable();
    old = cia->vectors[iCRBit];
    if (!old)
    {
        cia->vectors[iCRBit] = interrupt;
        emucall2(EMU_CALL_WAKER, (ULONG)interrupt, 1);
        cia_enable(cia, (UBYTE)(0x80 | (1U << iCRBit)));
    }
    Enable();

    return old;
}

static VOID _cia_RemICRVector(register struct Library *resource __asm("a6"),
                              register LONG iCRBit __asm("d0"),
                              register struct Interrupt *interrupt __asm("a1"))
{
    struct LxaCIAResource *cia = (struct LxaCIAResource *)resource;
    struct ExecBase *SysBase = *(struct ExecBase **)4;

    iCRBit = (LONG)(WORD)iCRBit; /* sign-extend: GCC m68k move.w workaround */

    if (!cia || !interrupt || !cia_icr_bit_valid(iCRBit))
    {
        return;
    }

    Disable();
    if (cia->vectors[iCRBit] == interrupt)
    {
        cia->vectors[iCRBit] = NULL;
        emucall2(EMU_CALL_WAKER, (ULONG)interrupt, 0);
        cia_enable(cia, (UBYTE)(1U << iCRBit));
    }
    Enable();
}

static WORD _cia_AbleICR(register struct Library *resource __asm("a6"),
                         register LONG mask __asm("d0"))
{
    struct LxaCIAResource *cia = (struct LxaCIAResource *)resource;
    struct ExecBase *SysBase = *(struct ExecBase **)4;
    UBYTE old_mask;

    mask = (LONG)(WORD)mask; /* sign-extend: GCC m68k move.w workaround */

    if (!cia)
    {
        return 0;
    }

    Disable();
    old_mask = cia->enable_mask;
    cia_enable(cia, (UBYTE)mask);
    Enable();                       /* enabling a pending request interrupts at once */

    return old_mask;
}

/*
 * The level-2 (CIA-A) and level-6 (CIA-B) interrupt, called from
 * exceptions.s with the number of the CIA: every bit that is both requested
 * and enabled runs its handler (A1 = is_Data, A5 = is_Code, A6 = SysBase),
 * then the servers of the interrupt's chain get their turn.
 */
VOID _exec_CIAInterrupt(ULONG number)
{
    struct LxaCIAResource *cia = g_cia[number];
    struct ExecBase *SysBase = *(struct ExecBase **)4;
    UBYTE run;
    LONG bit;

    cia->active_mask |= *cia->icr & 0x1f;       /* reading takes them from the chip */
    *INTREQ_REG = cia->intreq;
    run = cia->active_mask & cia->enable_mask;
    cia->active_mask &= (UBYTE)~run;

    for (bit = 0; bit < 5; bit++)
    {
        struct Interrupt *irq = cia->vectors[bit];

        if ((run & (1U << bit)) && irq && irq->is_Code)
        {
            APTR code = (APTR)irq->is_Code;
            APTR data = irq->is_Data;

            __asm volatile (
                "movem.l a5/a6,-(sp)\n\t"
                "move.l  %0,a5\n\t"
                "move.l  %1,a1\n\t"
                "move.l  %2,a6\n\t"
                "jsr     (a5)\n\t"
                "movem.l (sp)+,a5/a6"
                :
                : "r" (code), "r" (data), "r" (SysBase)
                : "a0", "a1", "d0", "d1", "memory"
            );
        }
    }
    exec_run_servers(number ? INTB_EXTER : INTB_PORTS);
}

static WORD _cia_SetICR(register struct Library *resource __asm("a6"),
                        register LONG mask __asm("d0"))
{
    struct LxaCIAResource *cia = (struct LxaCIAResource *)resource;
    struct ExecBase *SysBase = *(struct ExecBase **)4;
    UBYTE old_mask;

    mask = (LONG)(WORD)mask; /* sign-extend: GCC m68k move.w workaround */

    if (!cia)
    {
        return 0;
    }

    Disable();
    cia->active_mask |= *cia->icr & 0x1f;
    old_mask = cia->active_mask;
    if (mask & 0x80)
        cia->active_mask |= (UBYTE)(mask & 0x1f);
    else
        cia->active_mask &= (UBYTE)~mask;
    cia_request(cia);
    Enable();                       /* what is requested and enabled interrupts here */

    return old_mask;
}

/* The interrupts the system keeps for itself, as on AmigaOS 3.1 (probe
 * exec/ciatimer): AddICRVector() tells who has them.  lxa's devices use the
 * host instead, so they never occur. */
static const struct Interrupt g_cia_timer = { { NULL, NULL, NT_INTERRUPT, 0, (char *)"timer.device" }, NULL, NULL };
static const struct Interrupt g_cia_keyboard = { { NULL, NULL, NT_INTERRUPT, 0, (char *)"keyboard.device" }, NULL, NULL };
static const struct Interrupt g_cia_graphics = { { NULL, NULL, NT_INTERRUPT, 0, (char *)"graphics.library" }, NULL, NULL };
static const struct Interrupt g_cia_disk = { { NULL, NULL, NT_INTERRUPT, 0, (char *)"disk.resource" }, NULL, NULL };

static struct Library *exec_create_cia_resource(struct ExecBase *SysBase,
                                                CONST_STRPTR name, int number)
{
    APTR raw;
    struct LxaCIAResource *cia;
    struct JumpVec *jump_table;

    raw = AllocMem(sizeof(struct JumpVec) * 4 + sizeof(*cia), MEMF_CLEAR | MEMF_PUBLIC);
    if (!raw)
    {
        return NULL;
    }

    jump_table = (struct JumpVec *)raw;
    cia = (struct LxaCIAResource *)((UBYTE *)raw + sizeof(struct JumpVec) * 4);

    jump_table[0].jmp = JMPINSTR;
    jump_table[0].vec = _cia_SetICR;
    jump_table[1].jmp = JMPINSTR;
    jump_table[1].vec = _cia_AbleICR;
    jump_table[2].jmp = JMPINSTR;
    jump_table[2].vec = _cia_RemICRVector;
    jump_table[3].jmp = JMPINSTR;
    jump_table[3].vec = _cia_AddICRVector;

    cia->lib.lib_Node.ln_Type = NT_RESOURCE;
    cia->lib.lib_Node.ln_Pri = 0;
    cia->lib.lib_Node.ln_Name = (char *)name;
    cia->lib.lib_NegSize = sizeof(struct JumpVec) * 4;
    cia->lib.lib_PosSize = sizeof(*cia);

    if (number == 0)
    {
        cia->icr = (volatile UBYTE *)0xbfed01;
        cia->intreq = INTF_PORTS;
        cia->vectors[CIAICRB_TB] = cia->vectors[CIAICRB_ALRM] = (struct Interrupt *)&g_cia_timer;
        cia->vectors[CIAICRB_SP] = (struct Interrupt *)&g_cia_keyboard;
        cia->enable_mask = CIAICRF_TA | CIAICRF_TB | CIAICRF_ALRM | CIAICRF_SP;
    }
    else
    {
        cia->icr = (volatile UBYTE *)0xbfdd00;
        cia->intreq = INTF_EXTER;
        cia->vectors[CIAICRB_ALRM] = (struct Interrupt *)&g_cia_graphics;
        cia->vectors[CIAICRB_FLG] = (struct Interrupt *)&g_cia_disk;
        cia->enable_mask = CIAICRF_ALRM;
    }
    g_cia[number] = cia;
    *cia->icr = 0x80 | cia->enable_mask;
    *INTENA_REG = 0x8000 | cia->intreq;

    AddTail(&SysBase->ResourceList, (struct Node *)&cia->lib);
    return &cia->lib;
}

/*
 * misc.resource (Kickstart ROM resource, NDK resources/misc.h): ownership
 * of the serial and parallel port registers and bits.  AllocMiscResource()
 * returns NULL when the unit was free (the caller owns it now), otherwise
 * the name of the current owner; FreeMiscResource() releases it (probe
 * exec/miscres - Fish voice.library opens it during its init).
 */
struct LxaMiscResource
{
    struct Library lib;
    char *owners[MR_PARALLELBITS + 1];
};

static char g_misc_bad_unit[] = "invalid unit";

static char *_misc_AllocMiscResource(register struct LxaMiscResource *misc __asm("a6"),
                                     register ULONG unit __asm("d0"),
                                     register char *name __asm("a1"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4;
    char *owner;

    if (unit > MR_PARALLELBITS)
        return g_misc_bad_unit;
    Forbid();
    owner = misc->owners[unit];
    if (!owner)
        misc->owners[unit] = name;
    Permit();
    return owner;
}

static void _misc_FreeMiscResource(register struct LxaMiscResource *misc __asm("a6"),
                                   register ULONG unit __asm("d0"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4;

    if (unit > MR_PARALLELBITS)
        return;
    Forbid();
    misc->owners[unit] = NULL;
    Permit();
}

static struct Library *exec_create_misc_resource(struct ExecBase *SysBase)
{
    APTR raw;
    struct LxaMiscResource *misc;
    struct JumpVec *jump_table;

    raw = AllocMem(sizeof(struct JumpVec) * 2 + sizeof(*misc), MEMF_CLEAR | MEMF_PUBLIC);
    if (!raw)
        return NULL;

    jump_table = (struct JumpVec *)raw;
    misc = (struct LxaMiscResource *)((UBYTE *)raw + sizeof(struct JumpVec) * 2);

    /* LVO -6 AllocMiscResource, -12 FreeMiscResource */
    jump_table[1].jmp = JMPINSTR;
    jump_table[1].vec = _misc_AllocMiscResource;
    jump_table[0].jmp = JMPINSTR;
    jump_table[0].vec = _misc_FreeMiscResource;

    misc->lib.lib_Node.ln_Type = NT_RESOURCE;
    misc->lib.lib_Node.ln_Name = (char *)MISCNAME;
    misc->lib.lib_Flags = LIBF_SUMUSED | LIBF_CHANGED;
    misc->lib.lib_NegSize = sizeof(struct JumpVec) * 2;
    misc->lib.lib_PosSize = sizeof(*misc);
    misc->lib.lib_Version = 37;
    misc->lib.lib_Revision = 1;

    AddTail(&SysBase->ResourceList, (struct Node *)&misc->lib);
    return &misc->lib;
}

/*
 * potgo.resource (Kickstart ROM resource, NDK resources/potgo.h): the bits
 * of the POTGO register.  Only the START bit (0) and bits 8-15 exist; the
 * system keeps the bits of the mouse port (8-11) for itself.  AllocPotBits()
 * grants the free bits it is asked for and returns them, FreePotBits()
 * gives them back, WritePotgo() changes the masked bits of the register
 * (probe exec/potgores - Fish JoyDemo opens it before its window).
 */
struct LxaPotgoResource
{
    struct Library lib;
    UWORD owned;
    UWORD value;
};

static UWORD _potgo_AllocPotBits(register struct LxaPotgoResource *pr __asm("a6"),
                                 register UWORD bits __asm("d0"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4;
    UWORD got;

    Disable();
    got = bits & 0xff01 & ~pr->owned;
    pr->owned |= got;
    Enable();
    return got;
}

static void _potgo_FreePotBits(register struct LxaPotgoResource *pr __asm("a6"),
                               register UWORD bits __asm("d0"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4;

    Disable();
    pr->owned &= ~(bits & 0xf001);     /* the mouse port's bits stay the system's */
    Enable();
}

static void _potgo_WritePotgo(register struct LxaPotgoResource *pr __asm("a6"),
                              register UWORD word __asm("d0"),
                              register UWORD mask __asm("d1"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4;

    Disable();
    pr->value = (pr->value & ~mask) | (word & mask);
    ((volatile struct Custom *)0xdff000)->potgo = pr->value;
    Enable();
}

static struct Library *exec_create_potgo_resource(struct ExecBase *SysBase)
{
    APTR raw;
    struct LxaPotgoResource *pr;
    struct JumpVec *jt;

    /* 20 bytes of jump table for three vectors, as on 3.1 */
    raw = AllocMem(sizeof(struct JumpVec) * 3 + 2 + sizeof(*pr), MEMF_CLEAR | MEMF_PUBLIC);
    if (!raw)
        return NULL;
    jt = (struct JumpVec *)((UBYTE *)raw + 2);
    pr = (struct LxaPotgoResource *)((UBYTE *)raw + sizeof(struct JumpVec) * 3 + 2);

    /* LVO -6 AllocPotBits, -12 FreePotBits, -18 WritePotgo */
    jt[2].jmp = JMPINSTR; jt[2].vec = _potgo_AllocPotBits;
    jt[1].jmp = JMPINSTR; jt[1].vec = _potgo_FreePotBits;
    jt[0].jmp = JMPINSTR; jt[0].vec = _potgo_WritePotgo;

    pr->owned = 0x0f00;
    pr->value = 0xff00;
    pr->lib.lib_Node.ln_Type = NT_RESOURCE;
    pr->lib.lib_Node.ln_Name = (char *)"potgo.resource";
    pr->lib.lib_Flags = LIBF_SUMUSED | LIBF_CHANGED;
    pr->lib.lib_NegSize = sizeof(struct JumpVec) * 3 + 2;
    pr->lib.lib_PosSize = sizeof(*pr);
    pr->lib.lib_Version = 37;
    pr->lib.lib_IdString = (APTR)"potgo 37.4 (28.1.91)\r\n";

    AddTail(&SysBase->ResourceList, (struct Node *)&pr->lib);
    return &pr->lib;
}

/*
 * disk.resource (Kickstart ROM resource, NDK resources/disk.h) for the two
 * floppy drives of the reference machine: units 0 and 1 are 3.5" DD drives
 * (DRT_AMIGA) owned by trackdisk.device, 2 and 3 are empty (probe
 * exec/diskres - Fish SuperDuper opens it before its window).  The disk
 * hardware is not emulated: GetUnit() always gets the controller.
 */
struct LxaDiskResource
{
    struct DiscResource dr;
    UBYTE owned[4];
    struct DiscResourceUnit trackdisk_dru;  /* trackdisk.device's unit */
};

static UBYTE _disk_AllocUnit(register struct LxaDiskResource *disk __asm("a6"),
                             register ULONG unit __asm("d0"))
{
    struct ExecBase *SysBase = *(struct ExecBase **)4;
    UBYTE ok = 0;

    if (unit > 3)
        return 0;
    Forbid();
    if (!disk->owned[unit])
    {
        disk->owned[unit] = 1;
        ok = 0xff;
    }
    Permit();
    return ok;
}

static void _disk_FreeUnit(register struct LxaDiskResource *disk __asm("a6"),
                           register ULONG unit __asm("d0"))
{
    if (unit <= 3)
        disk->owned[unit] = 0;
}

static struct DiscResourceUnit *_disk_GetUnit(register struct LxaDiskResource *disk __asm("a6"),
                                              register struct DiscResourceUnit *dru __asm("a1"))
{
    /* the unit that last had the controller (trackdisk's at first) */
    struct DiscResourceUnit *last = disk->dr.dr_Current ? disk->dr.dr_Current : &disk->trackdisk_dru;

    disk->dr.dr_Current = dru;
    disk->dr.dr_CurrTask = (*(struct ExecBase **)4)->ThisTask;
    return last;
}

static void _disk_GiveUnit(register struct LxaDiskResource *disk __asm("a6"))
{
    disk->dr.dr_CurrTask = NULL;
}

static ULONG _disk_GetUnitID(register struct LxaDiskResource *disk __asm("a6"),
                             register ULONG unit __asm("d0"))
{
    return unit <= 3 ? disk->dr.dr_UnitID[unit] : DRT_EMPTY;
}

/* reads the drive's id again; lxa's drives are always the same */
static ULONG _disk_ReadUnitID(register struct LxaDiskResource *disk __asm("a6"),
                              register ULONG unit __asm("d0"))
{
    return _disk_GetUnitID(disk, unit);
}

static struct Library *exec_create_disk_resource(struct ExecBase *SysBase)
{
    APTR raw;
    struct LxaDiskResource *disk;
    struct JumpVec *jt;

    raw = AllocMem(sizeof(struct JumpVec) * 6 + sizeof(*disk), MEMF_CLEAR | MEMF_PUBLIC);
    if (!raw)
        return NULL;
    jt = (struct JumpVec *)raw;
    disk = (struct LxaDiskResource *)((UBYTE *)raw + sizeof(struct JumpVec) * 6);

    /* LVO -6 AllocUnit ... -36 ReadUnitID: jt[5] is LVO -6 */
    jt[5].jmp = JMPINSTR; jt[5].vec = _disk_AllocUnit;
    jt[4].jmp = JMPINSTR; jt[4].vec = _disk_FreeUnit;
    jt[3].jmp = JMPINSTR; jt[3].vec = _disk_GetUnit;
    jt[2].jmp = JMPINSTR; jt[2].vec = _disk_GiveUnit;
    jt[1].jmp = JMPINSTR; jt[1].vec = _disk_GetUnitID;
    jt[0].jmp = JMPINSTR; jt[0].vec = _disk_ReadUnitID;

    disk->dr.dr_Library.lib_Node.ln_Type = NT_RESOURCE;
    disk->dr.dr_Library.lib_Node.ln_Name = (char *)DISKNAME;
    disk->dr.dr_Library.lib_Flags = LIBF_SUMUSED | LIBF_CHANGED;
    disk->dr.dr_Library.lib_NegSize = sizeof(struct JumpVec) * 6;
    disk->dr.dr_Library.lib_PosSize = sizeof(*disk);
    disk->dr.dr_Library.lib_Version = 37;
    disk->dr.dr_Library.lib_Revision = 2;
    disk->dr.dr_SysLib = (struct Library *)SysBase;
    disk->dr.dr_UnitID[0] = DRT_AMIGA;
    disk->dr.dr_UnitID[1] = DRT_AMIGA;
    disk->dr.dr_UnitID[2] = DRT_EMPTY;
    disk->dr.dr_UnitID[3] = DRT_EMPTY;
    NEWLIST(&disk->dr.dr_Waiting);
    disk->owned[0] = disk->owned[1] = 1;    /* trackdisk.device's drives */

    AddTail(&SysBase->ResourceList, (struct Node *)&disk->dr.dr_Library);
    return &disk->dr.dr_Library;
}

/*
 * battclock.resource (Kickstart ROM resource, NDK resources/battclock.h): the
 * clock that runs on a battery, in seconds since 1978.  It is the host's clock,
 * or the virtual one, as timer.device's.  ResetBattClock() and WriteBattClock()
 * set it for this run of lxa only: no Amiga program sets the host's clock.  As
 * on an Amiga the system time does not follow: there C:SetClock copies between
 * the two (probes exec/battclock, resourcelist; test exec/battclock).
 */
struct LxaBattClockResource
{
    struct Library lib;
    ULONG offset;                   /* what was written, relative to the host */
};

static ULONG battclock_host(void)
{
    struct timeval tv;

    U_getSysTime(&tv);
    return tv.tv_secs;
}

static ULONG _battclock_ReadBattClock(register struct LxaBattClockResource *bc __asm("a6"))
{
    return battclock_host() + bc->offset;
}

static void _battclock_WriteBattClock(register struct LxaBattClockResource *bc __asm("a6"),
                                      register ULONG secs __asm("d0"))
{
    bc->offset = secs - battclock_host();
}

static void _battclock_ResetBattClock(register struct LxaBattClockResource *bc __asm("a6"))
{
    bc->offset = -battclock_host();     /* 1 January 1978 */
}

static ULONG _exec_LibNull(void);

static struct Library *exec_create_battclock_resource(struct ExecBase *SysBase)
{
    APTR raw;
    struct LxaBattClockResource *bc;
    struct JumpVec *jt;
    int i;

    raw = AllocMem(sizeof(struct JumpVec) * 6 + sizeof(*bc), MEMF_CLEAR | MEMF_PUBLIC);
    if (!raw)
        return NULL;
    jt = (struct JumpVec *)raw;
    bc = (struct LxaBattClockResource *)(jt + 6);

    /* LVO -6 ResetBattClock, -12 ReadBattClock, -18 WriteBattClock; the other
     * three are private */
    for (i = 0; i < 6; i++)
    {
        jt[i].jmp = JMPINSTR;
        jt[i].vec = _exec_LibNull;
    }
    jt[5].vec = _battclock_ResetBattClock;
    jt[4].vec = _battclock_ReadBattClock;
    jt[3].vec = _battclock_WriteBattClock;

    bc->lib.lib_Node.ln_Type = NT_RESOURCE;
    bc->lib.lib_Node.ln_Name = (char *)BATTCLOCKNAME;
    bc->lib.lib_Flags = LIBF_SUMUSED | LIBF_CHANGED;
    bc->lib.lib_NegSize = sizeof(struct JumpVec) * 6;
    bc->lib.lib_PosSize = sizeof(*bc);
    bc->lib.lib_Version = 39;
    bc->lib.lib_Revision = 3;
    bc->lib.lib_IdString = (APTR)"battclock 39.3 (20.4.92)\r\n";

    AddTail(&SysBase->ResourceList, (struct Node *)&bc->lib);
    return &bc->lib;
}

static void exec_init_int_vector_state(struct ExecBase *SysBase,
                                       LONG int_number)
{
    struct ExecIntVectorState *state = exec_get_int_vector_state(int_number);

    if (!SysBase || !state)
        return;

    NEWLIST(&state->server_list);
    state->server_list.lh_Type = NT_INTERRUPT;
    state->direct_interrupt = NULL;
    state->direct_data = (APTR)~0;

    SysBase->IntVects[int_number].iv_Data = &state->server_list;
    SysBase->IntVects[int_number].iv_Code = (APTR)~0;
    SysBase->IntVects[int_number].iv_Node = NULL;
}

static struct Interrupt *exec_set_int_vector_state(struct ExecBase *SysBase,
                                                   LONG int_number,
                                                   const struct Interrupt *interrupt)
{
    struct ExecIntVectorState *state = exec_get_int_vector_state(int_number);
    struct Interrupt *old_interrupt;

    if (!SysBase || !state)
        return NULL;

    old_interrupt = state->direct_interrupt;
    state->direct_interrupt = (struct Interrupt *)interrupt;
    SysBase->IntVects[int_number].iv_Node = exec_interrupt_uses_handler_node(int_number)
                                            ? (struct Node *)interrupt
                                            : NULL;

    if (interrupt)
    {
        state->direct_data = interrupt->is_Data;
        SysBase->IntVects[int_number].iv_Code = interrupt->is_Code;
    }
    else
    {
        state->direct_data = (APTR)~0;
        SysBase->IntVects[int_number].iv_Code = (APTR)~0;
    }

    /* handler vectors carry the handler's is_Data in iv_Data (AmigaOS
     * 3.1, reference-verified); server-chain vectors keep their list */
    if (exec_interrupt_uses_handler_node(int_number))
        SysBase->IntVects[int_number].iv_Data = interrupt ? interrupt->is_Data
                                                          : (APTR)&state->server_list;

    return old_interrupt;
}

static void exec_add_interrupt_server(struct ExecBase *SysBase,
                                      LONG int_number,
                                      struct Interrupt *interrupt)
{
    struct List *server_chain = exec_get_int_server_chain(SysBase, int_number);

    if (!server_chain || !interrupt || exec_interrupt_server_is_linked(server_chain, interrupt))
        return;

    Enqueue(server_chain, &interrupt->is_Node);
}

/*
 * Run the server chain of an interrupt.  Servers are called the AmigaOS way
 * (A0 = custom chip base, A1 = is_Data, A5 = is_Code, A6 = SysBase, D1 =
 * interrupt bits) in priority order; a server that returns with the Z flag
 * clear ends the chain, whatever is in D0 (probe exec/serverchain).
 */
static void exec_run_servers(LONG int_number)
{
    struct List *chain = &g_IntVectorState[int_number].server_list;
    ULONG bits = 1UL << int_number;
    struct Node *node;
    struct Node *next;
    struct ExecBase *sysbase = *(struct ExecBase **)4;

    for (node = chain->lh_Head; node && (next = node->ln_Succ); node = next)
    {
        struct Interrupt *irq = (struct Interrupt *)node;
        register UBYTE ends __asm("d0");

        if (!irq->is_Code)
            continue;

        __asm volatile (
            "movem.l a5/a6,-(sp)\n\t"
            "move.l  %1,a5\n\t"
            "move.l  %2,a1\n\t"
            "move.l  %3,a6\n\t"
            "move.l  #0xdff000,a0\n\t"
            "move.l  %4,d1\n\t"
            "jsr     (a5)\n\t"
            "movem.l (sp)+,a5/a6\n\t"
            "sne     %0"
            : "=d" (ends)
            : "r" (irq->is_Code), "r" (irq->is_Data), "r" (sysbase), "r" (bits)
            : "a0", "a1", "d1", "memory", "cc"
        );

        if (ends)
            break;
    }
}

/* INTB_VERTB, from the level-3 interrupt handler once per frame, then
 * INTB_COPER as often as the copper's pass for this frame asked for it (probe
 * exec/copperint) */
VOID _exec_VBlankServers(void)
{
    exec_run_servers(INTB_VERTB);
    while (*INTREQR_REG & *INTENAR_REG & INTF_COPER) {
        *INTREQ_REG = INTF_COPER;
        exec_run_servers(INTB_COPER);
    }
}

/* The level-4 interrupt: runs the handler of one audio channel, which takes
 * the request back; another one that waits interrupts again.  The order is
 * 3.1's (probe exec/audiohandler). */
VOID _exec_AudioInterrupt(void)
{
    static const UBYTE order[4] = { INTB_AUD1, INTB_AUD3, INTB_AUD0, INTB_AUD2 };
    struct ExecBase *SysBase = *(struct ExecBase **)4;
    ULONG bits = *INTREQR_REG & *INTENAR_REG;
    LONG i;

    for (i = 0; i < 4; i++)
    {
        struct IntVector *iv = &SysBase->IntVects[order[i]];

        if (!(bits & (1UL << order[i])))
            continue;

        if (!iv->iv_Node || !iv->iv_Code || iv->iv_Code == (APTR)~0)
        {
            *INTREQ_REG = (UWORD)(1U << order[i]);      /* nobody else would */
            return;
        }
        __asm volatile (
            "movem.l a5/a6,-(sp)\n\t"
            "move.l  %0,a5\n\t"
            "move.l  %1,a1\n\t"
            "move.l  %2,a6\n\t"
            "move.l  #0xdff000,a0\n\t"
            "move.l  %3,d1\n\t"
            "jsr     (a5)\n\t"
            "movem.l (sp)+,a5/a6"
            :
            : "r" (iv->iv_Code), "r" (iv->iv_Data), "r" (SysBase), "r" (bits)
            : "a0", "a1", "d0", "d1", "memory", "cc"
        );
        return;
    }
}

/* The copper's interrupt is enabled while its chain has a server.  (The other
 * chains' interrupts are lxa's own, which always run.) */
static void exec_enable_server_interrupt(LONG int_number)
{
    if (int_number == INTB_COPER)
        *INTENA_REG = (IsListEmpty(&g_IntVectorState[INTB_COPER].server_list) ? 0 : INTF_SETCLR) | INTF_COPER;
}

static void exec_remove_interrupt_server(struct ExecBase *SysBase,
                                         LONG int_number,
                                         struct Interrupt *interrupt)
{
    struct List *server_chain = exec_get_int_server_chain(SysBase, int_number);

    if (!server_chain || !interrupt || !exec_interrupt_server_is_linked(server_chain, interrupt))
        return;

    Remove((struct Node *)interrupt);
    interrupt->is_Node.ln_Succ = NULL;
    interrupt->is_Node.ln_Pred = NULL;
}

static BOOL exec_begin_interrupt_dispatch(struct Interrupt *interrupt)
{
    if (!interrupt || interrupt->is_Node.ln_Type == NT_SOFTINT)
        return FALSE;

    interrupt->is_Node.ln_Type = NT_SOFTINT;
    return TRUE;
}

static void exec_finish_interrupt_dispatch(struct Interrupt *interrupt)
{
    if (interrupt)
        interrupt->is_Node.ln_Type = NT_INTERRUPT;
}

static struct Resident *g_ResidentModules[27];

/* exec's own RomTag: FindResident("exec.library") finds it on AmigaOS
 * (reference-verified, Tests/Probes/exec/libraries).  rt_Flags 0: lxa
 * initialises exec in coldstart(), never through InitCode(). */
static const char g_exec_idstring[] = "exec 40.10 (15.7.93)\r\n";
static const struct Resident g_exec_romtag = {
    RTC_MATCHWORD, (struct Resident *)&g_exec_romtag, (APTR)(&g_exec_romtag + 1),
    0, 40, NT_LIBRARY, 105, (char *)"exec.library", (char *)g_exec_idstring, NULL
};

/* exec.library's standard library vectors (Open/Close/Expunge/Reserved) */
static struct Library *_exec_LibOpen(register struct ExecBase *SysBase __asm("a6"))
{
    SysBase->LibNode.lib_OpenCnt++;
    SysBase->LibNode.lib_Flags &= ~LIBF_DELEXP;
    return &SysBase->LibNode;
}

static BPTR _exec_LibClose(register struct ExecBase *SysBase __asm("a6"))
{
    SysBase->LibNode.lib_OpenCnt--;
    return 0;
}

static BPTR _exec_LibExpunge(register struct ExecBase *SysBase __asm("a6"))
{
    /* exec is never expunged */
    return 0;
}

static ULONG _exec_LibNull(void)
{
    return 0;
}

static struct List *exec_get_resident_target_list(struct ExecBase *SysBase,
                                                  UBYTE resident_type)
{
    switch (resident_type)
    {
        case NT_LIBRARY:
            return &SysBase->LibList;
        case NT_DEVICE:
            return &SysBase->DeviceList;
        case NT_RESOURCE:
            return &SysBase->ResourceList;
    }

    return NULL;
}

/* Call a library's init function.  Foreign init code does not always keep
 * D2-D7/A2-A6 (Fred Fish midi.library's Manx C init trashes them, AmigaOS
 * 3.1 copes: probe exec/initregs), so save every register around it. */
struct Library *exec_call_lib_init(APTR fn, struct Library *lib, BPTR seglist, struct ExecBase *sysbase);
asm(
"_exec_call_lib_init:                            \n"
"       movem.l     d2-d7/a2-a6,-(sp)           \n"
"       move.l      48(sp),a1                   \n"   /* fn */
"       move.l      52(sp),d0                   \n"   /* library */
"       move.l      56(sp),a0                   \n"   /* segList */
"       move.l      60(sp),a6                   \n"   /* SysBase */
"       jsr         (a1)                        \n"
"       movem.l     (sp)+,d2-d7/a2-a6           \n"
"       rts                                     \n");

/* Call a library or device vector (Open/Close/Expunge/BeginIO/AbortIO)
 * with a6 = base, d0/d1/a1 as given.  Foreign vectors do not always keep
 * D2-D7/A2-A6 (Fred Fish voice.library's Open leaves A5 = its base), and
 * the C callers here keep their frame pointer in A5: save everything. */
ULONG exec_call_vector(APTR fn, APTR base, ULONG d0, ULONG d1, APTR a1);
asm(
"_exec_call_vector:                              \n"
"       movem.l     d2-d7/a2-a6,-(sp)           \n"
"       move.l      48(sp),a2                   \n"   /* fn */
"       move.l      52(sp),a6                   \n"   /* base */
"       move.l      56(sp),d0                   \n"
"       move.l      60(sp),d1                   \n"
"       move.l      64(sp),a1                   \n"
"       sub.l       a0,a0                       \n"
"       jsr         (a2)                        \n"
"       movem.l     (sp)+,d2-d7/a2-a6           \n"
"       rts                                     \n");

/* The same for a device's Open, *a0: what it leaves in A0 */
ULONG exec_call_open(APTR fn, APTR base, ULONG d0, ULONG d1, APTR a1, APTR *a0);
asm(
"_exec_call_open:                                \n"
"       move.l      20(sp),-(sp)                \n"   /* the five arguments again */
"       move.l      20(sp),-(sp)                \n"
"       move.l      20(sp),-(sp)                \n"
"       move.l      20(sp),-(sp)                \n"
"       move.l      20(sp),-(sp)                \n"
"       jsr         _exec_call_vector           \n"
"       lea         20(sp),sp                   \n"
"       move.l      24(sp),a1                   \n"
"       move.l      a0,(a1)                     \n"
"       rts                                     \n");

/* the end of a device's Open vector, see OPEN_LEAVES_UNIT() in util.h */
asm(
"       .globl      _exec_open_unit_a0          \n"
"       .globl      _exec_open_device_a0        \n"
"_exec_open_unit_a0:                             \n"
"       tst.b       31(a1)                      \n"   /* io_Error */
"       bne.s       _exec_open_device_a0        \n"
"       move.l      24(a1),a0                   \n"   /* io_Unit */
"       rts                                     \n"
"_exec_open_device_a0:                           \n"
"       move.l      a6,a0                       \n"
"       rts                                     \n");

static struct Library *exec_register_resident_node(struct ExecBase *SysBase,
                                                   struct List *target_list,
                                                   const struct Resident *resident,
                                                   ULONG seg_list)
{
    struct InitTable *init_tab = (struct InitTable *)resident->rt_Init;
    struct Library *lib_base = MakeLibrary(init_tab->FunctionTable,
                                           init_tab->DataTable,
                                           NULL,
                                           init_tab->LibBaseSize,
                                           seg_list);

    if (lib_base)
    {
        /*
         * AmigaOS 3.1 (probe exec/initresident): after the data table,
         * before the init function, the Resident sets ln_Type, ln_Name,
         * lib_Version and lib_IdString (overriding the data table) and
         * lib_Flags = LIBF_SUMUSED|LIBF_CHANGED; ln_Pri stays as the data
         * table left it.  The init function may change any of them (the
         * 3.1 mathieeesingbas clears its IdString) or fail (NULL); then the
         * library is added with AddLibrary/AddDevice/AddResource.
         */
        lib_base->lib_Node.ln_Type = resident->rt_Type;
        lib_base->lib_Node.ln_Name = resident->rt_Name;
        lib_base->lib_Flags        = LIBF_SUMUSED | LIBF_CHANGED;
        lib_base->lib_Version      = resident->rt_Version;
        lib_base->lib_IdString     = (APTR)resident->rt_IdString;

        if (init_tab->InitLibFn)
            lib_base = exec_call_lib_init(init_tab->InitLibFn, lib_base, (BPTR)seg_list, SysBase);

        if (lib_base && target_list)
        {
            if (target_list == &SysBase->LibList)
                AddLibrary(lib_base);
            else if (target_list == &SysBase->DeviceList)
                AddDevice((struct Device *)lib_base);
            else
                AddResource(lib_base);
        }
    }

    return lib_base;
}

struct ExecBase        *SysBase;
struct UtilityBase     *UtilityBase;
struct DosLibrary      *DOSBase;
struct Library         *MathBase;
struct Library         *MathTransBase;
struct Library         *MathIeeeDoubBasBase;
struct Library         *MathIeeeDoubTransBase;
struct Library         *MathIeeeSingBasBase;
struct GfxBase         *GfxBase;
struct IntuitionBase   *IntuitionBase;
struct Library         *LayersBase;
struct ExpansionBase   *ExpansionBase;
struct Library         *IconBase;
struct Library         *KeymapBase;
struct Library         *TranslatorBase;
struct Library         *GadToolsBase;
struct Library         *WorkbenchBase;
struct Library         *DeviceInputBase;
struct Library         *DeviceConsoleBase;
struct Library         *DeviceTimerBase;
struct Library         *DeviceAudioBase;
struct Library         *DeviceGameportBase;
struct Library         *DeviceKeyboardBase;
struct Library         *DeviceRamdriveBase;
struct Library         *DeviceScsiBase;
struct Library         *DeviceTrackdiskBase;

static struct Custom   *custom            = (struct Custom*)        0xdff000;

ULONG _exec_unimplemented_call ( register struct ExecBase  *exb __asm("a6") )
{
    /* The jump table JMPs here, so our return address is the caller's
     * instruction after its "jsr -LVO(a6)". */
    ULONG ret_addr = (ULONG)__builtin_return_address(0);
    
    /* Phase 203: identify the slot from the caller's "jsr -LVO(a6)"
     * (opcode 0x4EAE followed by the 16-bit displacement). */
    {
        static char lvo_name[16];
        UWORD *call = (UWORD *)(ret_addr - 4);
        LONG lvo = (ret_addr > 4 && call[0] == 0x4EAE) ? (LONG)(WORD)call[1] : 0;
        if (lvo)
        {
            LONG n = -lvo, d = 100000;
            char *p = lvo_name;
            *p++ = 'L'; *p++ = 'V'; *p++ = 'O'; *p++ = ' '; *p++ = '-';
            while (d > n && d > 1) d /= 10;
            for (; d; d /= 10) *p++ = (char)('0' + (n / d) % 10);
            *p = 0;
        }
        else
        {
            strcpy(lvo_name, "LVO unknown");
        }
        LXA_UNIMPLEMENTED("exec", lvo_name, "stub: empty exec.library vector (Phase 283)");
    }

    /* Get current task info */
    struct Task *me = SysBase->ThisTask;
    LPRINTF (LOG_ERROR, "_exec: UNIMPLEMENTED exec.library call!\n");
    LPRINTF (LOG_ERROR, "_exec:   ThisTask = 0x%08lx (%s)\n", 
             (ULONG)me, me ? (me->tc_Node.ln_Name ? me->tc_Node.ln_Name : "(no name)") : "(NULL)");
    LPRINTF (LOG_ERROR, "_exec:   A6 (SysBase?) = 0x%08lx\n", (ULONG)exb);
    LPRINTF (LOG_ERROR, "_exec:   return addr   = 0x%08lx\n", ret_addr);
    
    /* Phase 203: no halt - the call is recorded (and stops the run in
     * --strict-unimplemented mode); the caller sees D0 = 0. */
    return 0;
}

void _exec_InitCode ( register struct ExecBase * SysBase __asm("a6"),
                      register ULONG ___startClass  __asm("d0"),
                      register ULONG ___version  __asm("d1"))
{
#ifndef RESLIST_NEXT
#define RESLIST_NEXT 0x80000000UL
#endif

    struct Resident **list;

    DPRINTF (LOG_DEBUG, "_exec: InitCode called, startClass=0x%08lx version=%lu\n",
             ___startClass, ___version);

    list = SysBase->ResModules;
    while (list && *list)
    {
        struct Resident *resident;

        if ((ULONG)*list & RESLIST_NEXT)
        {
            list = (struct Resident **)((ULONG)*list & ~RESLIST_NEXT);
            continue;
        }

        resident = *list++;
        if (!resident)
            continue;

        if (resident->rt_MatchWord != RTC_MATCHWORD || resident->rt_MatchTag != resident)
            continue;

        if (resident->rt_Version < ___version)
            continue;

        if (!(resident->rt_Flags & ___startClass))
            continue;

        if ((resident->rt_Flags & RTF_AUTOINIT) && resident->rt_Name)
        {
                struct List *target_list;
                struct Node *node;

            target_list = exec_get_resident_target_list(SysBase, resident->rt_Type);

            if (target_list)
            {
                for (node = GETHEAD(target_list); node; node = GETSUCC(node))
                {
                    if (node->ln_Name && strcmp(node->ln_Name, resident->rt_Name) == 0)
                    {
                        resident = NULL;
                        break;
                    }
                }
            }
        }

        if (resident)
            InitResident(resident, 0);
    }
}

void _exec_InitStruct ( register struct ExecBase * SysBase __asm("a6"),
                        register const APTR        ___initTable  __asm("a1"),
                        register APTR              ___memory  __asm("a2"),
                        register ULONG             ___size  __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_exec: InitStruct called initTable=0x%08lx, memory=0x%08lx, size=%ld\n", ___initTable, ___memory, ___size);

    U_hexdump (LOG_DEBUG, ___initTable, 32);

    ULONG size = ___size & 0xffff;

    if (size)
        memset (___memory, 0x00, size);

    UBYTE *it  = (UBYTE *) ___initTable;
    UBYTE *dst = (UBYTE *) ___memory;

    ULONG off=0;
    /* AmigaOS 3.1 (reference-verified, Tests/Probes/exec/memory): every
     * command byte is fetched from an even table address, WORD/LONG data
     * follows at the next even address, and the destination is never
     * re-aligned (an odd current offset stays odd). */
    while (*(it = (UBYTE *) ALIGN ((ULONG)it, 2)))
    {
        UBYTE action = *it>>6 & 3;

        UBYTE elementSize = *it>>4 & 3;

        WORD cnt = *it & 15; // BYTE is not enough here since it will run to -1 in the code below

        DPRINTF (LOG_DEBUG, "                  action=%d, elementSize=%d, cnt=%d\n", action, elementSize, cnt);

        switch (action)
        {
            case 0:
            case 1:
                it++;
                break;
            case 2:
                it++;
                off = *it++;
                break;
            case 3: // 24 bit off
                off = *(ULONG *)it & 0xffffff;
                it += 4;
                break;
        }

        // 68k alignment
        switch (elementSize)
        {
            case 0: // LONG
            case 1: // WORD
                it  = (UBYTE*) ALIGN ((ULONG)it , 2);
                break;
            case 2: // BYTE
                break;
            case 3:
                // FIXME: alert
                assert(FALSE);
                break;
        }

        switch (action)
        {
            case 2:
            case 3:
                dst = (UBYTE *)___memory + off;

                /* fall through */
            case 0:
                switch (elementSize)
                {
                    case 0: // LONG
                        do
                        {
                            *(LONG *)dst = *(LONG *)it;
                            dst += 4;
                            it  += 4;
                        } while (--cnt>=0);
                        break;

                    case 1: // WORD
                        do
                        {
                            *(WORD *)dst = *(WORD *)it;
                            dst += 2;
                            it  += 2;
                        } while (--cnt>=0);
                        break;

                    case 2: // BYTE
                        do
                        {
                            *dst++ = *it++;
                        }
                        while (--cnt>=0);
                        break;

                    case 3:
                        // FIXME: alert
                        assert(FALSE);
                        break;
                }
                break;

            case 1:
                switch (elementSize)
                {
                    case 0: // LONG
                    {
                        LONG src = *(LONG *)it;
                        it += 4;

                        do
                        {
                            *(LONG *)dst = src;
                            dst += 4;
                        } while (--cnt>=0);
                        break;
                    }

                    case 1: // WORD
                    {
                        WORD src = *(WORD *)it;
                        it += 2;
                        do
                        {
                            *(WORD *)dst = src;
                            dst += 2;
                        } while (--cnt>=0);
                        break;
                    }

                    case 2: // BYTE
                    {
                        UBYTE src = *it++;
                        do
                            *dst++ = src;
                        while (--cnt>=0);
                        break;
                    }

                    case 3:
                        // FIXME: alert
                        assert(FALSE);
                        break;
                }
                break;
        }

        it  = (UBYTE*) ALIGN ((ULONG)it, 2);
    }
    DPRINTF (LOG_DEBUG, "_exec: InitStruct done.\n");
}

static struct Library *_makeLibrary ( struct Library *library,
                    const APTR ___funcInit,
                    const APTR ___structInit,
                    libInitFn_t ___libInitFn,
                    ULONG negsize,
                    ULONG ___dataSize,
                    BPTR ___segList)
{
    DPRINTF (LOG_DEBUG, "_exec: _makeLibrary library=0x%08lx, ___funcInit=0x%08lx, ___structInit=0x%08x, ___libInitFn=0x%08x, negsize=%ld, ___dataSize=%ld\n",
             library, ___funcInit, ___structInit, ___libInitFn, negsize, ___dataSize);

    //VOID  __stdargs MakeFunctions( APTR target, CONST_APTR functionArray, ULONG funcDispBase );

    if(*(WORD *)___funcInit==-1)
        /* Word-offset format: skip past the -1 marker (2 bytes) */
        MakeFunctions (library, (WORD *)___funcInit+1, (ULONG)___funcInit);
    else
        MakeFunctions (library, ___funcInit, 0);

    library->lib_NegSize = negsize;
    library->lib_PosSize = ___dataSize;

    if (___structInit)
    {
        DPRINTF (LOG_DEBUG, "_exec: _makeLibrary InitStruct()...\n");
        InitStruct (___structInit, library, 0);
    }
    if (___libInitFn)
    {
        DPRINTF (LOG_DEBUG, "_exec: calling ___libInitFn at 0x%08lx\n", ___libInitFn);

        library = exec_call_lib_init((APTR)___libInitFn, library, (BPTR)___segList, SysBase);
        DPRINTF (LOG_DEBUG, "_exec: ___libInitFn returned library=0x%08lx\n", library);
    }
    DPRINTF (LOG_DEBUG, "_exec: _makeLibrary done.\n");
    return library;
}

struct Library * _exec_MakeLibrary ( register struct ExecBase * SysBase __asm("a6"),
                                     register const APTR ___funcInit  __asm("a0"),
                                     register const APTR ___structInit  __asm("a1"),
                                     register libInitFn_t ___libInitFn  __asm("a2"),
                                     register ULONG ___dataSize  __asm("d0"),
                                     register BPTR ___segList  __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_exec: MakeLibrary called, ___funcInit=0x%08x, ___structInit=0x%08x, ___dataSize=%d\n", ___funcInit, ___structInit, ___dataSize);

    struct Library *library=NULL;
    ULONG negsize;
    ULONG count = 0;

    if (*(WORD *)___funcInit==-1)
    {
        WORD *fp=(WORD *)___funcInit+1;
        while (*fp++!=-1)
            count++;
    }
    else
    {
        void **fp=(void **)___funcInit;
        while (*fp++!=(void *)-1)
            count++;
    }
    DPRINTF (LOG_DEBUG, "_exec: MakeLibrary count=%d\n", count);

    /* the jump table is rounded up to a longword multiple so the base stays
     * longword aligned (AmigaOS 3.1: 5 vectors -> lib_NegSize 32) */
    negsize = (count * 6 + 3) & ~3UL;

    char *mem = AllocMem (___dataSize+negsize, MEMF_PUBLIC|MEMF_CLEAR);

    if (mem)
    {
        library = (struct Library *)(mem+negsize);

        DPRINTF (LOG_DEBUG, "_exec: MakeLibrary mem=0x%08lx, library=0x%08lx\n", mem, library);

        /* the result is the init function's (probe exec/makelib) */
        library = _makeLibrary (library, ___funcInit, ___structInit, ___libInitFn, negsize, ___dataSize, ___segList);
    }
    else
    {
        DPRINTF (LOG_DEBUG, "exec: MakeLibrary out of memory!\n");
    }

    return library;
}

ULONG _exec_MakeFunctions ( register struct ExecBase * SysBase __asm("a6"),
                           register APTR ___target  __asm("a0"),
                           register const APTR ___functionArray  __asm("a1"),
                           register const APTR ___funcDispBase  __asm("a2"))
{
    DPRINTF (LOG_DEBUG, "_exec: MakeFunctions called target=0x%08lx, functionArray=0x%08x, funcDispBase=0x%08x\n", ___target, ___functionArray, ___funcDispBase);

    /* exec.doc MakeFunctions(): one JMP vector per entry, from -6 down.
     * With funcDispBase the array holds WORD offsets from it, otherwise
     * absolute function pointers; -1 ends either kind. */
    struct JumpVec *vec = (struct JumpVec *)___target;
    const WORD *offsets = (const WORD *)___functionArray;
    const APTR *pointers = (const APTR *)___functionArray;
    ULONG n = 1;

    for (;;)
    {
        APTR entry;

        if (___funcDispBase)
        {
            if (*offsets == -1)
                break;
            entry = (APTR)((ULONG)___funcDispBase + *offsets++);
        }
        else
        {
            if (*pointers == (APTR)-1)
                break;
            entry = *pointers++;
        }

        vec--;
        vec->jmp = JMPINSTR;
        vec->vec = entry;
        n++;
    }
    DPRINTF (LOG_DEBUG, "_exec: MakeFunctions done, %d entries set.\n", n);
    /* result: size of the jump table built (reference-verified) */
    return (n - 1) * sizeof(struct JumpVec);
}

struct Resident * _exec_FindResident ( register struct ExecBase * SysBase __asm("a6"),
                                                        register CONST_STRPTR ___name  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: FindResident called, name=%s\n", ___name);
    
    /* Search through the ResModules array */
    struct Resident **res = SysBase->ResModules;
    if (res)
    {
        while (*res)
        {
            /* Handle both direct pointers and chained arrays */
            if ((ULONG)*res & 0x80000000)
            {
                /* This is a pointer to another array (negative) */
                res = (struct Resident **)((ULONG)*res & 0x7FFFFFFF);
                continue;
            }
            
            struct Resident *r = *res;
            if (r->rt_MatchWord == RTC_MATCHWORD && r->rt_MatchTag == r)
            {
                if (strcmp(r->rt_Name, (const char *)___name) == 0)
                {
                    DPRINTF (LOG_DEBUG, "_exec: FindResident found %s at 0x%08lx\n", ___name, r);
                    return r;
                }
            }
            res++;
        }
    }
    
    DPRINTF (LOG_DEBUG, "_exec: FindResident: %s not found\n", ___name);
    return NULL;
}

APTR _exec_InitResident ( register struct ExecBase * SysBase __asm("a6"),
                                                        register const struct Resident * ___resident  __asm("a1"),
                                                        register ULONG ___segList  __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_exec: InitResident called, resident=0x%08lx segList=0x%08lx\n", ___resident, ___segList);
    
    if (!___resident)
        return NULL;
    
    /* Verify the resident structure */
    if (___resident->rt_MatchWord != RTC_MATCHWORD || ___resident->rt_MatchTag != ___resident)
    {
        LPRINTF (LOG_ERROR, "_exec: InitResident: invalid resident structure\n");
        return NULL;
    }
    
    DPRINTF (LOG_DEBUG, "_exec: InitResident: name=%s type=%d flags=0x%02x\n", 
             ___resident->rt_Name, ___resident->rt_Type, ___resident->rt_Flags);
    
    APTR result = NULL;
    
    if (___resident->rt_Flags & RTF_AUTOINIT)
    {
        /* RTF_AUTOINIT: rt_Init points to an InitTable structure */
        struct InitTable *initTab = (struct InitTable *)___resident->rt_Init;
        
        DPRINTF (LOG_DEBUG, "_exec: InitResident: AUTOINIT LibBaseSize=%ld\n", initTab->LibBaseSize);
        
            struct List *target_list = exec_get_resident_target_list(SysBase, ___resident->rt_Type);
            struct Library *libBase = NULL;

            /* a type without a system list (Fish JukeBox's 0xFD player
             * modules) is made all the same and returned, not added
             * anywhere (AmigaOS 3.1, probe exec/initresident) */
            libBase = exec_register_resident_node(SysBase, target_list, ___resident, ___segList);

            result = libBase;
    }
    else
    {
        /* Non-AUTOINIT: rt_Init is a function pointer to call directly */
        typedef APTR (*initFn_t)(register BPTR segList __asm("a0"));
        initFn_t initFn = (initFn_t)___resident->rt_Init;
        
        DPRINTF (LOG_DEBUG, "_exec: InitResident: calling init function at 0x%08lx\n", initFn);
        result = initFn((BPTR)___segList);
        DPRINTF (LOG_DEBUG, "_exec: InitResident: init returned 0x%08lx\n", result);
    }
    
    DPRINTF (LOG_DEBUG, "_exec: InitResident: done, result=0x%08lx\n", result);
    return result;
}

void _exec_Alert ( register struct ExecBase *SysBase   __asm("a6"),
                            register ULONG            alertNum  __asm("d7"))
{
    LXA_UNIMPLEMENTED("exec", "Alert", "stub: no alert display or recovery (Phase 283)");

    /*
     * Alert number encoding (from exec/alerts.h):
     *   Bit 31:     AT_DeadEnd (1) or AT_Recovery (0)
     *   Bits 24-30: Subsystem (AG_NoMemory, AG_MakeLib, AG_OpenLib, etc.)
     *   Bits 16-23: General error type
     *   Bits 0-15:  Subsystem-specific object (AO_ExecLib, AO_DOSLib, etc.)
     *
     * exec.doc Alert(): AT_DeadEnd alerts do not return (the system is
     * rebooted); recovery alerts display a message and return to the caller.
     * In lxa we log the decoded alert and continue for recovery alerts.
     */
    LPRINTF (LOG_ERROR, "_exec: Alert 0x%08lx (%s)\n",
             alertNum,
             (alertNum & 0x80000000) ? "DEADEND" : "recovery");
    emucall1 (EMU_CALL_ALERT, alertNum);
}

void _exec_Debug ( register struct ExecBase * SysBase __asm("a6"),
                                                        register ULONG ___flags  __asm("d0"))
{
    LXA_UNIMPLEMENTED("exec", "Debug", "stub: no ROM debugger (Phase 283)");

    DPRINTF (LOG_DEBUG, "_exec: Debug called, flags=0x%08lx\n", ___flags);
}

/* SysFlags, see _exec_Schedule in exceptions.s */
#define LXA_SFF_SAR         (1 << 15)
#define LXA_SFF_QUANTUMOVER (1 << 14)
static void exec_schedule(struct ExecBase *SysBase);
static void exec_ask(struct ExecBase *SysBase);
void exec_reschedule(struct ExecBase *SysBase);
/* a switch was due while interrupts were off; _exec_Dispatch, which turns them on, clears it */
BOOL g_switch_at_enable;

void _exec_Disable ( register struct ExecBase * SysBase __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_exec: Disable() called.\n");

    custom->intena = 0x4000;

    SysBase->IDNestCnt++;
}

void _exec_Enable ( register struct ExecBase * SysBase __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_exec: Enable() called.\n");
    SysBase->IDNestCnt--;
    if (SysBase->IDNestCnt<0)
    {
        custom->intena = 0xc000; // 1100 0000 0000 0000
        if (g_switch_at_enable)
        {
            g_switch_at_enable = FALSE;
            if (SysBase->TDNestCnt < 0 && (SysBase->SysFlags & LXA_SFF_SAR))
                exec_schedule(SysBase);
        }
    }
}

void _exec_Forbid ( register struct ExecBase * SysBase __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_exec: Forbid(): called.\n");
    SysBase->TDNestCnt++;
    DPRINTF (LOG_DEBUG, "_exec: Forbid() --> SysBase->TDNestCnt=%d\n", SysBase->TDNestCnt);
}

void _exec_Permit ( register struct ExecBase * SysBase __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_exec: Permit() called.\n");
    SysBase->TDNestCnt--;
    DPRINTF (LOG_DEBUG, "_exec: Permit() --> SysBase->TDNestCnt=%d\n", SysBase->TDNestCnt);
    if (SysBase->TDNestCnt < 0 && SysBase->IDNestCnt < 0 && (SysBase->SysFlags & LXA_SFF_SAR))
        exec_schedule(SysBase);
}

/*
 * Disable(), Enable(), Forbid(), Permit(), ObtainSemaphore(),
 * ObtainSemaphoreShared() and ReleaseSemaphore() are "guaranteed to
 * preserve all registers" (exec autodocs), and programs rely on it:
 * AmiBlitz3's linked-list library keeps its list pointer in D0 across
 * Disable() and its result in D0 across Enable().  The C implementations
 * may use the scratch registers D0/D1/A0/A1, so the jump table points to
 * these wrappers.
 */
#define EXEC_PRESERVE_ALL(fn)                                  \
    extern void fn##_PreserveAll(void);                        \
    asm(".text\n\t.even\n"                                     \
        "_" #fn "_PreserveAll:\n\t"                            \
        "movem.l d0-d1/a0-a1,-(sp)\n\t"                        \
        "jsr _" #fn "\n\t"                                     \
        "movem.l (sp)+,d0-d1/a0-a1\n\t"                        \
        "rts\n");

void _exec_ObtainSemaphore ( register struct ExecBase * SysBase __asm("a6"),
                             register struct SignalSemaphore * ___sigSem __asm("a0"));
void _exec_ObtainSemaphoreShared ( register struct ExecBase * SysBase __asm("a6"),
                                   register struct SignalSemaphore * ___sigSem __asm("a0"));
void _exec_ReleaseSemaphore ( register struct ExecBase * SysBase __asm("a6"),
                              register struct SignalSemaphore * ___sigSem __asm("a0"));

EXEC_PRESERVE_ALL(_exec_Disable)
EXEC_PRESERVE_ALL(_exec_Enable)
EXEC_PRESERVE_ALL(_exec_Forbid)
EXEC_PRESERVE_ALL(_exec_Permit)
EXEC_PRESERVE_ALL(_exec_ObtainSemaphoreShared)

/*
 * Every drawing function locks its layer, so the usual cases do not go through
 * the C functions: the semaphore is free or belongs to the task, and nobody
 * waits for it.  All registers are kept.
 */
_Static_assert(__builtin_offsetof(struct ExecBase, ThisTask) == 276 &&
               __builtin_offsetof(struct ExecBase, SysFlags) == 292 &&
               __builtin_offsetof(struct ExecBase, TDNestCnt) == 295 && LXA_SFF_SAR == 0x8000 &&
               __builtin_offsetof(struct Task, tc_State) == 15 &&
               __builtin_offsetof(struct SignalSemaphore, ss_NestCount) == 14 &&
               __builtin_offsetof(struct SignalSemaphore, ss_Owner) == 40 &&
               __builtin_offsetof(struct SignalSemaphore, ss_QueueCount) == 44, "used below");
extern void _exec_ObtainSemaphore_PreserveAll(void);
extern void _exec_ReleaseSemaphore_PreserveAll(void);
asm(".text\n\t.even\n"
    "__exec_ObtainSemaphore_PreserveAll:\n\t"
    "movem.l d0-d1/a0-a1,-(sp)\n\t"
    "move.l a0,d0\n\t"
    "beq.s 5f\n\t"
    "move.l 276(a6),d0\n\t"        /* no task yet, or one that is being removed */
    "beq.s 5f\n\t"
    "move.l d0,a1\n\t"
    "cmp.b #6,15(a1)\n\t"
    "beq.s 5f\n\t"
    "addq.b #1,295(a6)\n\t"        /* Forbid() */
    "tst.w 44(a0)\n\t"
    "bpl.s 1f\n\t"
    "clr.w 44(a0)\n\t"             /* free */
    "move.l d0,40(a0)\n\t"
    "move.w #1,14(a0)\n\t"
    "bra.s 3f\n"
    "1:\tcmp.l 40(a0),d0\n\t"
    "bne.s 4f\n\t"
    "addq.w #1,44(a0)\n\t"         /* its own */
    "addq.w #1,14(a0)\n"
    "3:\ttst.w 292(a6)\n\t"         /* Permit(): a switch may be due */
    "bmi.s 6f\n\t"
    "subq.b #1,295(a6)\n\t"
    "movem.l (sp)+,d0-d1/a0-a1\n\t"
    "rts\n"
    "6:\tjsr -138(a6)\n\t"
    "movem.l (sp)+,d0-d1/a0-a1\n\t"
    "rts\n"
    "4:\tsubq.b #1,295(a6)\n"
    "5:\tjsr __exec_ObtainSemaphore\n\t"
    "movem.l (sp)+,d0-d1/a0-a1\n\t"
    "rts\n"
    "__exec_ReleaseSemaphore_PreserveAll:\n\t"
    "movem.l d0-d1/a0-a1,-(sp)\n\t"
    "move.l a0,d0\n\t"
    "beq.s 5f\n\t"
    "move.l 276(a6),d0\n\t"
    "beq.s 5f\n\t"
    "move.l d0,a1\n\t"
    "cmp.b #6,15(a1)\n\t"
    "beq.s 5f\n\t"
    "addq.b #1,295(a6)\n\t"
    "cmp.w #1,14(a0)\n\t"
    "bgt.s 1f\n\t"
    "blt.s 4f\n\t"
    "tst.w 44(a0)\n\t"
    "bne.s 4f\n\t"                 /* somebody waits */
    "clr.l 40(a0)\n"
    "1:\tsubq.w #1,14(a0)\n\t"
    "subq.w #1,44(a0)\n\t"
    "bra.s 3b\n"
    "4:\tsubq.b #1,295(a6)\n"
    "5:\tjsr __exec_ReleaseSemaphore\n\t"
    "movem.l (sp)+,d0-d1/a0-a1\n\t"
    "rts\n");

/* AllocMem(): AmigaOS 3.1 returns with A1 = the result and, after a
 * MEMF_CLEAR allocation, D1 = 0 (probe exec/allocregs).  Fish AskFirst
 * and SofTrack call AllocMem() a second time without setting D1. */
extern void _exec_AllocMem_Regs(void);
asm(".text\n\t.even\n"
    "__exec_AllocMem_Regs:\n\t"
    "move.l d1,-(sp)\n\t"
    "jsr __exec_AllocMem\n\t"
    "move.w ccr,-(sp)\n\t"          /* the condition codes stay as they were */
    "move.l d0,a1\n\t"
    "move.l 2(sp),d1\n\t"
    "btst #16,d1\n\t"
    "beq.s 1f\n\t"
    "moveq #0,d1\n"
    "1:\tmove.w (sp)+,ccr\n\t"
    "addq.l #4,sp\n\t"
    "rts\n");

/* InitSemaphore() keeps D0/D1/A1 on AmigaOS 3.1 - A0 not (probe
 * exec/preserveregs; Fish bsh.library's init returns the D0 it was called
 * with across it).  A0 is left pointing at the semaphore's wait queue. */
void _exec_InitSemaphore ( register struct ExecBase * SysBase __asm("a6"),
                           register struct SignalSemaphore * ___sigSem __asm("a0"));
extern void _exec_InitSemaphore_PreserveAll(void);
asm(".text\n\t.even\n"
    "__exec_InitSemaphore_PreserveAll:\n\t"
    "movem.l d0-d1/a0-a1,-(sp)\n\t"
    "jsr __exec_InitSemaphore\n\t"
    "movem.l (sp)+,d0-d1/a0-a1\n\t"
    "lea 16(a0),a0\n\t"
    "rts\n");

/*
 * SuperState(): continue in supervisor mode on the caller's stack and return
 * the old system stack pointer (NULL when already in supervisor mode);
 * UserState(sysStack) goes back to user mode (Phase 237, probe
 * exec/superstate; Fish ILBM_Killer reads the VBR in between).
 * SuperState enters supervisor mode through Supervisor(): the routine runs
 * with the exception frame on the system stack and the user stack holding
 * [return into SuperState][saved a5][caller's return address].
 */
extern APTR _exec_SuperState(void);
extern void _exec_UserState(void);
asm(
"        .text                                       \n"
"        .even                                       \n"
"        .globl  __exec_SuperState                   \n"
"__exec_SuperState:                                  \n"
"        move.l  a5,-(sp)                            \n"
"        lea     1f(pc),a5                           \n"
"        jsr     -30(a6)                             | Supervisor() \n"
"1:      btst    #5,(sp)                             | frame SR: was the caller in supervisor mode? \n"
"        bne.s   2f                                  \n"
"        lea     8(sp),a0                            | system stack without the (format 0) frame \n"
"        move.l  a0,d0                               \n"
"        move.l  usp,a0                              \n"
"        lea     4(a0),sp                            | caller's stack, minus the return into SuperState \n"
"        move.l  (sp)+,a5                            \n"
"        rts                                         \n"
"2:      addq.l  #8,sp                               | Supervisor()'s own (format 0) frame \n"
"        addq.l  #4,sp                               | return into SuperState \n"
"        move.l  (sp)+,a5                            \n"
"        moveq   #0,d0                               \n"
"        rts                                         \n"
"        .globl  __exec_UserState                    \n"
"__exec_UserState:                                   \n"
"        tst.l   d0                                  | NULL: SuperState() found supervisor mode \n"
"        beq.s   3f                                  \n"
"        move.l  (sp)+,a0                            | return address \n"
"        move.l  sp,a1                               \n"
"        move.l  d0,sp                               | system stack back \n"
"        move.l  a1,usp                              \n"
"        andi.w  #0xdfff,sr                          | user mode: sp = usp \n"
"        jmp     (a0)                                \n"
"3:      rts                                         \n"
);

struct Interrupt * _exec_SetIntVector ( register struct ExecBase * SysBase __asm("a6"),
                                                        register LONG ___intNumber  __asm("d0"),
                                                        register const struct Interrupt * ___interrupt  __asm("a1"))
{
    struct Interrupt *old_interrupt;

    ___intNumber = (LONG)(WORD)___intNumber; /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_exec: SetIntVector called, intNumber=%ld interrupt=0x%08lx\n",
             ___intNumber, (ULONG)___interrupt);

    if (!exec_interrupt_index_valid(___intNumber))
        return NULL;

    Disable();

    old_interrupt = exec_set_int_vector_state(SysBase, ___intNumber, ___interrupt);

    Enable();

    return old_interrupt;
}

/*
 * AddIntServer - Add an interrupt server to a chain
 *
 * Inserts the server into the priority-sorted server list of the given
 * interrupt (e.g. INTB_VERTB); the chain is run by the emulated interrupt
 * dispatcher.
 */
void _exec_AddIntServer ( register struct ExecBase * SysBase __asm("a6"),
                                                        register LONG ___intNumber  __asm("d0"),
                                                        register struct Interrupt * ___interrupt  __asm("a1"))
{
    ___intNumber = (LONG)(WORD)___intNumber; /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_exec: AddIntServer() called, intNumber=%ld interrupt=0x%08lx\n",
             ___intNumber, (ULONG)___interrupt);

    if (!___interrupt || !exec_interrupt_index_valid(___intNumber))
        return;

    Disable();
    exec_add_interrupt_server(SysBase, ___intNumber, ___interrupt);
    exec_enable_server_interrupt(___intNumber);
    emucall1(EMU_CALL_INT_SERVER, (ULONG)___interrupt);
    Enable();
}

/*
 * RemIntServer - Remove an interrupt server from a chain
 */
void _exec_RemIntServer ( register struct ExecBase * SysBase __asm("a6"),
                                                        register LONG ___intNumber  __asm("d0"),
                                                        register struct Interrupt * ___interrupt  __asm("a1"))
{
    ___intNumber = (LONG)(WORD)___intNumber; /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_exec: RemIntServer() called, intNumber=%ld interrupt=0x%08lx\n",
             ___intNumber, (ULONG)___interrupt);

    if (!___interrupt || !exec_interrupt_index_valid(___intNumber))
        return;

    Disable();
    exec_remove_interrupt_server(SysBase, ___intNumber, ___interrupt);
    exec_enable_server_interrupt(___intNumber);
    Enable();
}

/*
 * Cause() - Trigger a software interrupt
 *
 * This queues the interrupt structure for later execution.
 * In our simplified implementation, we execute it immediately
 * since we don't have a real interrupt system.
 */
void _exec_Cause ( register struct ExecBase * SysBase __asm("a6"),
                   register struct Interrupt * ___interrupt  __asm("a1"))
{
    LXA_UNIMPLEMENTED("exec", "Cause", "partial: runs the handler immediately in caller context, no softint queue/priority (Phase 283)");

    DPRINTF (LOG_DEBUG, "_exec: Cause called, interrupt=0x%08lx\n", ___interrupt);

    if (!exec_begin_interrupt_dispatch(___interrupt))
        return;

    /* Save interrupt pointer before inline asm — the asm block clobbers a0
     * and a1, which are registers the compiler may use to hold ___interrupt.
     * Without this explicit save, GCC may keep the pointer in a clobbered
     * register and exec_finish_interrupt_dispatch() receives garbage. */
    struct Interrupt *saved_interrupt = ___interrupt;

    APTR handler = ___interrupt->is_Code;
    APTR data = ___interrupt->is_Data;

    if (handler)
    {
        /* Use inline assembly to call the handler with proper register setup.
         * We need to save/restore A5 since the compiler uses it as frame pointer,
         * and the AmigaOS interrupt convention requires A5 = is_Code.
         *
         * The clobber list must include a0 because the called handler is a
         * normal C function that may freely modify a0 (caller-saved).
         */
        __asm volatile (
            "move.l  a5,-(sp)\n\t"      /* save frame pointer */
            "move.l  %0,a5\n\t"         /* A5 = is_Code */
            "move.l  %1,a1\n\t"         /* A1 = is_Data */
            "jsr     (a5)\n\t"          /* call handler */
            "move.l  (sp)+,a5"          /* restore frame pointer */
            :
            : "r" (handler), "r" (data)
            : "a0", "a1", "d0", "d1", "memory"
        );
    }

    exec_finish_interrupt_dispatch(saved_interrupt);
}

APTR _exec_Allocate ( register struct ExecBase * SysBase __asm("a6"),
                      register struct MemHeader * freeList  __asm("a0"),
                      register ULONG ___byteSize  __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_exec: Allocate called, freeList=0x%08lx, ___byteSize=%d\n", (ULONG)freeList, ___byteSize);
    DPRINTF (LOG_DEBUG, "       mh_First=0x%08lx, mh_Lower=0x%08lx, mh_Upper=0x%08lx, mh_Free=%ld, mh_Attributes=0x%08lx\n", 
             freeList->mh_First, freeList->mh_Lower, freeList->mh_Upper, freeList->mh_Free, freeList->mh_Attributes);

    /* AmigaOS allocates memory with 8-byte alignment (MEM_BLOCKSIZE).
     * This is important for applications that assume BPTR calculations
     * will work correctly (e.g., Directory Opus computing seglists).
     */
    ULONG byteSize = ALIGN (___byteSize, 8);

    DPRINTF (LOG_DEBUG, "       rounded up byte size is %d\n", byteSize);

    if (!byteSize)
        return NULL;

    DPRINTF (LOG_DEBUG, "       freeList->mh_Free=%ld\n", freeList->mh_Free);
    if (freeList->mh_Free < byteSize)
        return NULL;

    struct MemChunk *mc_prev = (struct MemChunk *)&freeList->mh_First;
    struct MemChunk *mc_cur  = mc_prev->mc_Next;

    while (mc_cur)
    {
        DPRINTF (LOG_DEBUG, "       looking for mem chunk that is large enough, current chunk at 0x%08lx is %d bytes\n",
                 (ULONG)mc_cur, mc_cur->mc_Bytes);
        if (mc_cur->mc_Bytes >= byteSize)
        {
            break;
        }
        mc_prev = mc_cur;
        mc_cur  = mc_cur->mc_Next;
    }

    if (mc_cur)
    {
        DPRINTF (LOG_DEBUG, "       found a chunk at 0x%08lx, mc_Bytes=%ld, prev=0x%08lx\n",
                 (ULONG)mc_cur, (ULONG)mc_cur->mc_Bytes, (ULONG)mc_prev);

        if (mc_cur->mc_Bytes == byteSize)
        {
            DPRINTF (LOG_DEBUG, "       *** EXACT MATCH ***\n");
            mc_prev->mc_Next = mc_cur->mc_Next;
        }
        else
        {
            struct MemChunk *mc_new = (struct MemChunk *)((UBYTE *)mc_cur+byteSize);
            mc_new->mc_Next  = mc_cur->mc_Next;
            mc_new->mc_Bytes = mc_cur->mc_Bytes-byteSize;

            mc_prev->mc_Next = mc_new;

            DPRINTF (LOG_DEBUG, "       created a new chunk at 0x%08lx size=%ld\n", (ULONG)mc_new, mc_new->mc_Bytes);
        }

        freeList->mh_Free -= byteSize;
    }
    else
    {
        DPRINTF (LOG_DEBUG, "       no chunk found.\n");
    }

    return mc_cur;
}

void _exec_Deallocate ( register struct ExecBase  *SysBase     __asm("a6"),
                        register struct MemHeader *freeList    __asm("a0"),
                        register APTR              memoryBlock __asm("a1"),
                        register ULONG             byteSize    __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_exec: Deallocate called, freeList=0x%08lx, memoryBlock=0x%08lx, byteSize=%ld\n", freeList, memoryBlock, byteSize);

    if(!byteSize || !memoryBlock)
        return;

    // alignment - must match Allocate (8 bytes for AmigaOS compatibility)

    byteSize = ALIGN (byteSize, 8);

    struct MemChunk *pNext     = freeList->mh_First;
    struct MemChunk *pPrev     = (struct MemChunk *)&freeList->mh_First;
    struct MemChunk *pCurStart = (struct MemChunk *)memoryBlock;
    struct MemChunk *pCurEnd   = (struct MemChunk *) ((UBYTE *)pCurStart + byteSize);

    if (!pNext) // empty list?
    {
        DPRINTF (LOG_DEBUG, "       empty list\n");
        pCurStart->mc_Bytes = byteSize;
        pCurStart->mc_Next  = NULL;
        pPrev->mc_Next      = pCurStart;

        freeList->mh_Free  += byteSize;

        return;
    }

    // not empty -> find correct spot where to insert our block
    do
    {
        if (pNext >= pCurStart)
        {
            break;
        }
        pPrev = pNext;
        pNext = pNext->mc_Next;

    } while (pNext);

    DPRINTF (LOG_DEBUG, "       will insert, pPrev=0x%08lx, pNext=0x%08lx, pCurStart=0x%08lx, pCurEnd=0x%08lx\n",
                        pPrev, pNext, pCurStart, pCurEnd);

    /*
     * Overlap / double-free detection.
     *
     * On real AmigaOS hardware a double-free silently corrupts the free list.
     * Applications like DPaint V occasionally free memory with incorrect sizes
     * or free the same block twice.  Rather than crashing (which real hardware
     * would not do), we detect the overlap and silently skip the request.
     * This matches the behaviour of the original Kickstart allocator, which
     * has no overlap validation at all.
     */
    if (pPrev != (struct MemChunk *)&freeList->mh_First)
    {
        UBYTE *prevEnd = (UBYTE *)pPrev + pPrev->mc_Bytes;
        if (prevEnd > (UBYTE *)pCurStart)
        {
            /* The block being freed overlaps with the previous free chunk.
             * This is a double-free or wrong-size free by the application. */
            LPRINTF (LOG_WARNING, "_exec: Deallocate overlap with prev free chunk "
                     "(prev=0x%08lx end=0x%08lx, block=0x%08lx size=%ld) — skipping\n",
                     (ULONG)pPrev, (ULONG)prevEnd, (ULONG)pCurStart, byteSize);
            return;
        }
    }
    if (pNext)
    {
        if ((UBYTE *)pCurEnd > (UBYTE *)pNext)
        {
            /* The block being freed overlaps with the next free chunk. */
            LPRINTF (LOG_WARNING, "_exec: Deallocate overlap with next free chunk "
                     "(block=0x%08lx end=0x%08lx, next=0x%08lx) — skipping\n",
                     (ULONG)pCurStart, (ULONG)pCurEnd, (ULONG)pNext);
            return;
        }
    }

    // if we found a prev block, see if we can merge
    if (pPrev != (struct MemChunk *)&freeList->mh_First)
    {
        if ((UBYTE *)pPrev + pPrev->mc_Bytes == (UBYTE *)pCurStart)
        {
            DPRINTF (LOG_DEBUG, "       merge with prev\n");
            pCurStart = pPrev;
        }
        else
        {
            pPrev->mc_Next = pCurStart;
        }
    }
    else
    {
        pPrev->mc_Next = pCurStart;
    }

    // if we have a next block, try to merge with it as well
    if (pNext && (pCurEnd == pNext))
    {
        DPRINTF (LOG_DEBUG, "       merge with next\n");
        pCurEnd = (struct MemChunk *) (((UBYTE*)pCurEnd) + pNext->mc_Bytes);
        pNext = pNext->mc_Next;
    }

    pCurStart->mc_Next   = pNext;
    pCurStart->mc_Bytes  = (UBYTE *)pCurEnd - (UBYTE *)pCurStart;
    freeList->mh_Free  += byteSize;
}

static APTR exec_alloc_from_memlist (struct ExecBase *SysBase, ULONG byteSize, ULONG requirements)
{
    struct MemHeader *mhCur = (struct MemHeader *)SysBase->MemList.lh_Head;
    UWORD req = (UWORD) requirements;

    while (mhCur->mh_Node.ln_Succ)
    {
        if ((mhCur->mh_Attributes & req) == req && mhCur->mh_Free >= byteSize)
        {
            APTR mem = Allocate (mhCur, byteSize);
            if (mem)
                return mem;
        }
        mhCur = (struct MemHeader *)mhCur->mh_Node.ln_Succ;
    }
    return NULL;
}

/* Low-memory handler (AddMemHandler()): A0 = MemHandlerData, A1 = is_Data,
 * A6 = ExecBase, called under Forbid(); returns MEM_DID_NOTHING,
 * MEM_ALL_DONE or MEM_TRY_AGAIN in D0. */
static LONG exec_call_mem_handler (struct ExecBase *SysBase, struct Interrupt *h,
                                   struct MemHandlerData *mhd)
{
    register LONG  result __asm("d0");
    register APTR  rcode  __asm("a2") = (APTR)h->is_Code;
    register APTR  rmhd   __asm("a0") = (APTR)mhd;
    register APTR  rdata  __asm("a1") = h->is_Data;
    register APTR  rsys   __asm("d2") = (APTR)SysBase;

    __asm volatile (
        "movem.l d2-d7/a2-a6,-(sp)\n\t"
        "move.l  d2,a6\n\t"
        "jsr     (a2)\n\t"
        "movem.l (sp)+,d2-d7/a2-a6"
        : "=r" (result), "+r" (rmhd), "+r" (rdata)
        : "r" (rcode), "r" (rsys)
        : "d1", "memory", "cc"
    );
    return result;
}

ULONG _exec_RemLibrary ( register struct ExecBase *SysBase __asm("a6"),
                         register struct Library  *library __asm("a1"));

/*
 * Libraries and devices on disk are loaded by the process "ramlib", as on
 * AmigaOS 3.1 (probes exec/libtask, libwait, libprio, devlife): it reads the
 * file and runs the init routine, one request after the other; the opener
 * waits, finds the library in LibList, or the device in DeviceList, and calls
 * its Open vector itself.  Below, "library" means both.  A request belongs to the
 * opener; once that was removed, to whoever looks at it next.  The list and
 * the requests are only touched under Forbid().
 */
enum { LOAD_QUEUED, LOAD_RUNNING, LOAD_DONE };

struct LibLoad
{
    struct Node    node;            /* in g_loads */
    struct List   *list;            /* LibList or DeviceList */
    struct Task   *opener;          /* NULL: removed while it waited */
    ULONG          size;            /* of this structure and its strings */
    ULONG          version;         /* of a library; any device will do */
    BPTR           currentDir;      /* the opener's, 0 for a plain task */
    BPTR           homeDir;
    APTR           windowPtr;
    UBYTE          state;
    char          *path;            /* room for a prefix and the name */
    char           name[1];         /* as given to OpenLibrary() or OpenDevice() */
};
#define LOAD_PREFIX_MAX 8           /* "GADGETS:" */

static struct List     g_loads;
static struct Process *g_ramlib;    /* NULL while the system starts */

static const char *exec_file_part (const char *name);

/* Is the library being loaded (last = LOAD_RUNNING), or has its opener not
 * yet called the Open vector (LOAD_DONE)?  Until then it is not expunged.
 * (On 3.1 a failing allocation at that moment expunges it, and the opener
 * gets NULL.) */
static BOOL exec_is_loading (const char *name, UBYTE last)
{
    struct LibLoad *l;
    BOOL found = FALSE;

    if (!name)
        return FALSE;
    Forbid();
    for (l = (struct LibLoad *)g_loads.lh_Head; l->node.ln_Succ && !found;
         l = (struct LibLoad *)l->node.ln_Succ)
        found = l->state != LOAD_QUEUED && l->state <= last && !strcmp (exec_file_part (l->name), name);
    Permit();
    return found;
}

static void exec_free_load (struct ExecBase *SysBase, struct LibLoad *load)
{
    Remove (&load->node);
    FreeMem (load, load->size);
}

/* A task was removed, perhaps while it waited for a library: nobody signals
 * it any more (probe exec/libremove).  Called under Forbid(). */
static void exec_forget_loads (struct ExecBase *SysBase, struct Task *task)
{
    struct LibLoad *l = (struct LibLoad *)g_loads.lh_Head;

    while (l->node.ln_Succ)
    {
        struct LibLoad *next = (struct LibLoad *)l->node.ln_Succ;

        if (l->opener == task)
        {
            if (l->state == LOAD_RUNNING)
                l->opener = NULL;       /* ramlib frees it */
            else
                exec_free_load (SysBase, l);
        }
        l = next;
    }
}

static APTR exec_expunge_list (struct ExecBase *SysBase, struct List *list, ULONG byteSize, ULONG requirements)
{
    struct Node *n = list->lh_Head;

    while (n->ln_Succ)
    {
        struct Node *next = n->ln_Succ;

        if (!((struct Library *)n)->lib_OpenCnt &&
            !exec_is_loading (n->ln_Name, LOAD_DONE) &&
            _exec_RemLibrary (SysBase, (struct Library *)n))
        {
            APTR mem = exec_alloc_from_memlist (SysBase, byteSize, requirements);
            if (mem)
                return mem;
            /* its Expunge may have closed, and so removed, others */
            next = list->lh_Head;
        }
        n = next;
    }
    return NULL;
}

/* The last resort of a failing allocation: expunge the devices nobody has
 * open, then the libraries, one after the other, until the memory is there
 * (probes exec/disklibs, devlife; C:Avail FLUSH relies on it).  Called under
 * Forbid(). */
static APTR exec_expunge_for_memory (struct ExecBase *SysBase, ULONG byteSize, ULONG requirements)
{
    APTR mem = exec_expunge_list (SysBase, &SysBase->DeviceList, byteSize, requirements);

    if (!mem)
        mem = exec_expunge_list (SysBase, &SysBase->LibList, byteSize, requirements);
    if (mem)
        return mem;
    /* a library that stays has perhaps freed something: diskfont.library its
     * closed fonts (probe diskfont/expunge) */
    return exec_alloc_from_memlist (SysBase, byteSize, requirements);
}

APTR _exec_AllocMem ( register struct ExecBase *SysBase __asm("a6"),
                      register ULONG ___byteSize  __asm("d0"),
                      register ULONG ___requirements  __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_exec: AllocMem called, byteSize=%ld, requirements=0x%08lx\n",
             ___byteSize, ___requirements);

    if (!___byteSize)
        return NULL;

    Forbid();

    APTR mem = exec_alloc_from_memlist (SysBase, ___byteSize, ___requirements);

    /* Out of memory: give the low-memory handlers (AddMemHandler()) a
     * chance to free something, in priority order, unless the caller asked
     * for MEMF_NO_EXPUNGE.  MEM_TRY_AGAIN calls the same handler again
     * (with MEMHF_RECYCLE) as long as the retry fails; MEM_ALL_DONE moves
     * on to the next handler after a failed retry. */
    if (!mem && !(___requirements & MEMF_NO_EXPUNGE))
    {
        struct MemHandlerData mhd;
        struct Node *n = (struct Node *)SysBase->ex_MemHandlers.mlh_Head;

        mhd.memh_RequestSize  = ___byteSize;
        mhd.memh_RequestFlags = ___requirements;

        while (!mem && n && n->ln_Succ)
        {
            struct Node *next = n->ln_Succ;
            mhd.memh_Flags = 0;
            for (;;)
            {
                SysBase->ex_MemHandler = (APTR)n;
                LONG r = exec_call_mem_handler (SysBase, (struct Interrupt *)n, &mhd);
                SysBase->ex_MemHandler = NULL;
                if (r == MEM_DID_NOTHING)
                    break;
                mem = exec_alloc_from_memlist (SysBase, ___byteSize, ___requirements);
                if (mem || r != MEM_TRY_AGAIN)
                    break;
                mhd.memh_Flags |= MEMHF_RECYCLE;
            }
            n = next;
        }
        if (!mem)
            mem = exec_expunge_for_memory (SysBase, ___byteSize, ___requirements);
    }

    if (mem && (___requirements & MEMF_CLEAR))
    {
        DPRINTF (LOG_DEBUG, "_exec: AllocMem -> memset %d bytes at 0x%08lx\n", ___byteSize, (ULONG)mem);
        memset(mem, 0, ___byteSize);
    }

    Permit();

    DPRINTF (LOG_DEBUG, "_exec: AllocMem returning with mem=0x%08lx\n", (ULONG)mem);

    return mem;
}

APTR _exec_AllocAbs ( register struct ExecBase * SysBase __asm("a6"),
                                                        register ULONG ___byteSize  __asm("d0"),
                                                        register APTR ___location  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: AllocAbs called, byteSize=%ld, location=0x%08lx\n", ___byteSize, (ULONG)___location);

    /* every block of 8 bytes that the memory touches */
    APTR location    = (APTR)((ULONG)___location & ~7);
    APTR endlocation = (APTR)ALIGN ((ULONG)___location + ___byteSize, 8);
    ULONG byteSize   = endlocation - location;

    DPRINTF (LOG_DEBUG, "             aligned: byteSize=%ld, location=0x%08lx, endlocation=0x%08lx\n", 
             byteSize, (ULONG)location, (ULONG)endlocation);

    Forbid();

    /* Search through all memory headers to find one containing the location */
    struct MemHeader *mh = (struct MemHeader *)SysBase->MemList.lh_Head;
    while (mh->mh_Node.ln_Succ)
    {
        DPRINTF (LOG_DEBUG, "             checking MemHeader 0x%08lx: lower=0x%08lx, upper=0x%08lx\n",
                 (ULONG)mh, (ULONG)mh->mh_Lower, (ULONG)mh->mh_Upper);

        /* Check if this memory header contains the requested range */
        if (mh->mh_Lower <= location && mh->mh_Upper >= endlocation)
        {
            DPRINTF (LOG_DEBUG, "             found matching MemHeader\n");

            /* Search through memory chunks to find one containing our location */
            struct MemChunk *mc_prev = (struct MemChunk *)&mh->mh_First;
            struct MemChunk *mc_cur  = mc_prev->mc_Next;

            while (mc_cur)
            {
                APTR chunk_start = (APTR)mc_cur;
                APTR chunk_end   = (APTR)((UBYTE *)mc_cur + mc_cur->mc_Bytes);

                DPRINTF (LOG_DEBUG, "             checking chunk 0x%08lx: start=0x%08lx, end=0x%08lx, bytes=%ld\n",
                         (ULONG)mc_cur, (ULONG)chunk_start, (ULONG)chunk_end, (ULONG)mc_cur->mc_Bytes);

                /* Check if this chunk contains the requested range */
                if (chunk_start <= location && chunk_end >= endlocation)
                {
                    DPRINTF (LOG_DEBUG, "             found matching chunk!\n");

                    /* Calculate if there's free space before the requested location */
                    ULONG size_before = (ULONG)location - (ULONG)chunk_start;
                    /* Calculate if there's free space after the requested location */
                    ULONG size_after  = (ULONG)chunk_end - (ULONG)endlocation;

                    DPRINTF (LOG_DEBUG, "             size_before=%ld, size_after=%ld\n", size_before, size_after);

                    if (size_before > 0 && size_after > 0)
                    {
                        /* Need to split into two chunks: one before, one after */
                        DPRINTF (LOG_DEBUG, "             case 1: chunk before AND after\n");
                        
                        /* Keep the chunk before as-is */
                        mc_cur->mc_Bytes = size_before;
                        
                        /* Create new chunk after */
                        struct MemChunk *mc_after = (struct MemChunk *)endlocation;
                        mc_after->mc_Next  = mc_cur->mc_Next;
                        mc_after->mc_Bytes = size_after;
                        mc_cur->mc_Next    = mc_after;
                    }
                    else if (size_before > 0)
                    {
                        /* Only space before, keep chunk but reduce size */
                        DPRINTF (LOG_DEBUG, "             case 2: chunk before only\n");
                        mc_cur->mc_Bytes = size_before;
                    }
                    else if (size_after > 0)
                    {
                        /* Only space after, create new chunk */
                        DPRINTF (LOG_DEBUG, "             case 3: chunk after only\n");
                        struct MemChunk *mc_after = (struct MemChunk *)endlocation;
                        mc_after->mc_Next  = mc_cur->mc_Next;
                        mc_after->mc_Bytes = size_after;
                        mc_prev->mc_Next   = mc_after;
                    }
                    else
                    {
                        /* Exact match - remove chunk from list */
                        DPRINTF (LOG_DEBUG, "             case 4: exact match\n");
                        mc_prev->mc_Next = mc_cur->mc_Next;
                    }

                    /* Update free memory counter */
                    mh->mh_Free -= byteSize;

                    Permit();
                    DPRINTF (LOG_DEBUG, "_exec: AllocAbs returning location=0x%08lx\n", (ULONG)location);
                    return location;
                }

                mc_prev = mc_cur;
                mc_cur  = mc_cur->mc_Next;
            }
        }

        mh = (struct MemHeader *)mh->mh_Node.ln_Succ;
    }

    Permit();
    DPRINTF (LOG_DEBUG, "_exec: AllocAbs failed - location not available\n");
    return NULL;
}

void _exec_FreeMem ( register struct ExecBase * SysBase __asm("a6"),
                     register APTR  memoryBlock  __asm("a1"),
                     register ULONG byteSize     __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_exec: FreeMem called, memoryBlock=0x%08lx, byteSize=%ld\n", memoryBlock, byteSize);

    if (!byteSize || !memoryBlock)
        return;


    APTR blockEnd = memoryBlock + byteSize;

    Forbid();

    for ( struct Node *node = SysBase->MemList.lh_Head ; node->ln_Succ != NULL ; node = node->ln_Succ )
    {
        struct MemHeader *mh = (struct MemHeader *)node;

        if (mh->mh_Lower > memoryBlock || mh->mh_Upper < blockEnd)
            continue;

        Deallocate(mh, memoryBlock, byteSize);
        break;
    }

    Permit();
}

ULONG _exec_AvailMem ( register struct ExecBase * SysBase __asm("a6"),
                                       register ULONG ___requirements  __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_exec: AvailMem called, requirements=0x%08lx\n", ___requirements);

    ULONG total = 0;
    ULONG largest = 0;

    Forbid();

    struct MemHeader *mhCur = (struct MemHeader *)SysBase->MemList.lh_Head;

    while (mhCur->mh_Node.ln_Succ)
    {
        UWORD req = (UWORD)(___requirements & ~(MEMF_LARGEST | MEMF_TOTAL));

        /* Check if this memory region matches the requirements */
        if ((mhCur->mh_Attributes & req) == req)
        {
            if (___requirements & MEMF_LARGEST)
            {
                /* Find the largest free chunk */
                struct MemChunk *mc = mhCur->mh_First;
                while (mc)
                {
                    if (mc->mc_Bytes > largest)
                        largest = mc->mc_Bytes;
                    mc = mc->mc_Next;
                }
            }
            else if (___requirements & MEMF_TOTAL)
            {
                /* the whole region, its MemHeader too */
                total += (ULONG)mhCur->mh_Upper - (ULONG)mhCur->mh_Lower + sizeof(struct MemHeader);
            }
            else
            {
                /* Sum all free memory */
                total += mhCur->mh_Free;
            }
        }

        mhCur = (struct MemHeader *)mhCur->mh_Node.ln_Succ;
    }

    Permit();

    DPRINTF (LOG_DEBUG, "_exec: AvailMem returning total=%ld, largest=%ld\n", total, largest);

    return (___requirements & MEMF_LARGEST) ? largest : total;
}

struct MemList * _exec_AllocEntry ( register struct ExecBase * SysBase __asm("a6"),
                                                    register struct MemList * entry  __asm("a0"))
{

    DPRINTF (LOG_DEBUG, "_exec: AllocEntry called, entry=0x%08lx, entry->ml_NumEntries=%d\n", entry, entry->ml_NumEntries);

    for (int i = 0; i < entry->ml_NumEntries; i++)
    {
        DPRINTF (LOG_DEBUG, "       # %3d me_Reqs=0x%08lx me_Length=%d\n", i, entry->ml_ME[i].me_Reqs, entry->ml_ME[i].me_Length);
    }

    ULONG size = sizeof(struct MemList) + sizeof(struct MemEntry) * (entry->ml_NumEntries-1);
    struct MemList *res = (struct MemList *) AllocMem (size, MEMF_PUBLIC);

    if (!res)
    {
        res =  (struct MemList*) (0x80000000 | MEMF_PUBLIC);
        return res;
    }

    res->ml_NumEntries   = entry->ml_NumEntries;
    res->ml_Node.ln_Type = 0;
    res->ml_Node.ln_Pri  = 0;
    res->ml_Node.ln_Name = NULL;

    for (int i = 0; i < entry->ml_NumEntries; i++)
    {
        if (entry->ml_ME[i].me_Length)
        {
            res->ml_ME[i].me_Addr = AllocMem(entry->ml_ME[i].me_Length, entry->ml_ME[i].me_Reqs);
            if (!res->ml_ME[i].me_Addr)
            {
                for (int j=0; j<i; j++)
                    FreeMem (res->ml_ME[j].me_Addr, res->ml_ME[j].me_Length);

                FreeMem (res, size);

                res =  (struct MemList*) (0x80000000 | entry->ml_ME[i].me_Reqs);
                return res;
            }
        }
        else
        {
            res->ml_ME[i].me_Addr = NULL;
        }

        res->ml_ME[i].me_Length = entry->ml_ME[i].me_Length;
    }

    return res;
}

void _exec_FreeEntry ( register struct ExecBase * SysBase __asm("a6"),
                       register struct MemList * entry  __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_exec: FreeEntry called, entry=0x%08lx\n", entry);

    for (ULONG i=0; i<entry->ml_NumEntries; i++)
        FreeMem (entry->ml_ME[i].me_Addr, entry->ml_ME[i].me_Length);

    FreeMem (entry, sizeof(struct MemList) - sizeof(struct MemEntry) + (sizeof(struct MemEntry)*entry->ml_NumEntries));
}

void _exec_Insert ( register struct ExecBase * SysBase __asm("a6"),
                             register struct List *list  __asm("a0"),
                             register struct Node *node  __asm("a1"),
                             register struct Node *pred  __asm("a2"))
{
    DPRINTF (LOG_DEBUG, "_exec: Insert called, list=0x%08lx, node=0x%08lx, pred=0x%08lx\n", list, node, pred);

    if (pred)
    {
		// last one?
        if (pred->ln_Succ)
        {
            node->ln_Succ          = pred->ln_Succ;
            node->ln_Pred          = pred;
            pred->ln_Succ->ln_Pred = node;
            pred->ln_Succ          = node;
        }
        else // pred is last node in this list
        {
            node->ln_Succ              = (struct Node *) &list->lh_Tail;
            node->ln_Pred              = list->lh_TailPred;
            list->lh_TailPred->ln_Succ = node;
            list->lh_TailPred          = node;
        }
    }
    else
    {
		// same as AddHead
        node->ln_Succ          = list->lh_Head;
        node->ln_Pred          = (struct Node *) &list->lh_Head;
        list->lh_Head->ln_Pred = node;
        list->lh_Head          = node;
    }
}

void _exec_AddHead ( register struct ExecBase * SysBase __asm("a6"),
                                     register struct List * list  __asm("a0"),
                                     register struct Node * node  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: AddHead called, list=0x%08lx, node=0x%08lx\n", list, node);

    node->ln_Succ = list->lh_Head;
    node->ln_Pred = (struct Node *) &list->lh_Head;

    list->lh_Head->ln_Pred = node;
    list->lh_Head          = node;
}

void _exec_AddTail ( register struct ExecBase *SysBase __asm("a6"),
                     register struct List     *list    __asm("a0"),
                     register struct Node     *node    __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: AddTail called list=0x%08lx node=0x%08lx\n", list, node);

    node->ln_Succ              = (struct Node *)&list->lh_Tail;
    node->ln_Pred              = list->lh_TailPred;

    list->lh_TailPred->ln_Succ = node;
    list->lh_TailPred          = node;
}

void _exec_Remove ( register struct ExecBase * SysBase __asm("a6"),
                                    register struct Node * node  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: Remove called, node=0x%08lx\n", node);

    assert (node);

    node->ln_Pred->ln_Succ = node->ln_Succ;
    node->ln_Succ->ln_Pred = node->ln_Pred;
}

struct Node * _exec_RemHead ( register struct ExecBase *SysBase __asm("a6"),
                                              register struct List     *list  __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_exec: RemHead called, list=0x%08lx\n", list);

    /* Validate list pointer.  A list in low memory is taken as it is:
     * GetMsg(NULL) works on the vector table at $14 (AmigaOS 3.1, probe
     * exec/getmsgnull - Fish ParM, BrowserII). */
    if (!list || (ULONG)list == 0xFFFFFFFF)
        return NULL;

    /* Validate list head pointer - check for uninitialized/corrupt list */
    struct Node *head = list->lh_Head;
    if (!head || (ULONG)head == 0xFFFFFFFF || (ULONG)head < 0x400)
        return NULL;

    struct Node *node = head->ln_Succ;
    if (node)
    {
        node->ln_Pred = (struct Node *)list;
        node          = list->lh_Head;
        list->lh_Head = node->ln_Succ;
    }

    return node;
}

struct Node * _exec_RemTail ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct List * ___list  __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_exec: RemTail called, list=0x%08lx\n", ___list);

    /* Validate list pointer */
    if (!___list || (ULONG)___list == 0xFFFFFFFF || (ULONG)___list < 0x1000)
        return NULL;

    /* Get the last node (TailPred points to it) */
    struct Node *node = ___list->lh_TailPred;

    /* Validate node pointer - check for uninitialized/corrupt list */
    if (!node || (ULONG)node == 0xFFFFFFFF || (ULONG)node < 0x400)
        return NULL;

    /* Check if list is empty (TailPred points to list head sentinel) */
    if (node->ln_Pred == NULL)
        return NULL;

    /* Remove the node from the list */
    node->ln_Pred->ln_Succ = node->ln_Succ;
    ___list->lh_TailPred   = node->ln_Pred;

    return node;
}

void _exec_Enqueue ( register struct ExecBase * SysBase __asm("a6"),
                                     register struct List * list  __asm("a0"),
                                     register struct Node * node  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: Enqueue() called: list=0x%08lx, node=0x%08lx\n", list, node);

    struct Node * next;

    for ( next = list->lh_Head ; next->ln_Succ != NULL ; next = next->ln_Succ )
    {
        if (node->ln_Pri > next->ln_Pri)
            break;
    }

    node->ln_Pred          = next->ln_Pred;
    node->ln_Succ          = next;
    next->ln_Pred->ln_Succ = node;
    next->ln_Pred          = node;
}

struct Node * _exec_FindName ( register struct ExecBase * SysBase __asm("a6"),
                                               register struct List     * list      __asm("a0"),
                                               register CONST_STRPTR      name      __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: FindName called list=0x%08lx, name=%s\n", list, name);

    /* Validate name pointer */
    if (!name || (ULONG)name == 0xFFFFFFFF)
        return NULL;

    if (!list)
        list = &SysBase->PortList;

    for (struct Node *node=list->lh_Head; node->ln_Succ; node=node->ln_Succ)
    {
        DPRINTF (LOG_DEBUG, "_exec: FindName node=0x%08lx, node->ln_Name=%s\n", node, node->ln_Name ? node->ln_Name : "(null)");
        if (node->ln_Name && (ULONG)node->ln_Name != 0xFFFFFFFF)
        {
            if (!strcmp (node->ln_Name, (char *) name))
                return node;
        }
    }

    return NULL;
}

APTR _exec_AddTask ( register struct ExecBase *SysBase __asm("a6"),
                                     register struct Task     *task    __asm("a1"),
                                     register const APTR       initPC  __asm("a2"),
                                     register const APTR       finalPC __asm("a3"))
{
    DPRINTF (LOG_DEBUG, "_exec: AddTask called task=0x%08lx, initPC=0x%08lx, finalPC=0x%08lx\n", task, initPC, finalPC);

    assert(task);

    U_prepareTask (task, initPC, finalPC, /*args=*/NULL);

    // launch it

    Disable();

    task->tc_State = TS_READY;
    Enqueue (&SysBase->TaskReady, &task->tc_Node);

    Enable();

    exec_reschedule(SysBase);

    return task;
}

/*
 * A task or process whose initial code returns lands here (the return
 * address on its initial stack).  A process ends through dos Exit() with
 * the code it returned in d0 - its return code (NP_ExitCode, System()
 * see it, as on AmigaOS); a task through RemTask().
 */
void _defaultTaskExit (void);
void _defaultTaskExitRC (LONG rc);

asm(
"        .text                                                                              \n"
"        .even                                                                              \n"
"__defaultTaskExit:                                                                         \n"
"        move.l     d0, -(sp)                       | the task's return code                \n"
"        jsr        __defaultTaskExitRC                                                     \n"
"        addq.l     #4, sp                                                                  \n"
"        rts                                                                                \n"
);

void _defaultTaskExitRC (LONG rc)
{
    DPUTS (LOG_DEBUG, "_exec: _defaultTaskExit() called\n");

    struct Task *me = FindTask(NULL);
    if (me->tc_Node.ln_Type == NT_PROCESS)
    {
        DPUTS(LOG_DEBUG, "_exec: _defaultTaskExit() -> calling Exit(rc) for process\n");
        asm(
            "    move.l  %0, a6     \n" // DOSBase -> a6
            "    move.l  %1, d1     \n" // returnCode
            "    jsr    -144(a6)    \n" // Exit() - offset -144
            : /* no outputs */
            : "a" (DOSBase), "d" (rc)
            : "cc", "d0", "d1", "a0", "a1", "a6"
        );
    }
    else
    {
        /* Regular task - use RemTask */
        asm(
            "    move.l  4, a6      \n" // SysBase -> a6
            "    suba.l  a1, a1     \n" // #0 -> a1
            "    jsr    -288(a6)    \n" // RemTask(0)
            : /* no outputs */
            : /* no inputs */
            : "cc", "d0", "d1", "a0", "a1", "a6"
        );
    }
}

extern ULONG lxa_io_sleeping;     /* tasks asleep in lxa_dos_io_settle() */

void _exec_RemTask ( register struct ExecBase * SysBase __asm("a6"),
                                     register struct Task * task  __asm("a1"))
{
    DPRINTF(LOG_DEBUG, "_exec: RemTask called, task=0x%08lx\n", task);

    struct Task    *me = SysBase->ThisTask;

    if (!task)
        task = me;

    /* Validate task pointer - it must lie in system RAM */
    if ((ULONG)task < 0x1000 || !TypeOfMem((APTR)task))
    {
        LPRINTF (LOG_ERROR, "_exec: RemTask() called with invalid task pointer 0x%08lx - ignoring\n", task);
        return;
    }

    /* Additional validation: check if this looks like a valid Task structure */
    if (task->tc_Node.ln_Type != NT_TASK && task->tc_Node.ln_Type != NT_PROCESS)
    {
        LPRINTF (LOG_ERROR, "_exec: RemTask() task 0x%08lx has invalid type %d - ignoring\n", 
                 task, task->tc_Node.ln_Type);
        return;
    }

    /*
     * If this is a Process with a task number (CLI process), we need to free
     * the task number BEFORE freeing the task memory. This is important for
     * programs that directly call RemTask() instead of Exit().
     * 
     * SystemTagList() waits for the task number slot to be cleared, so we must
     * clear it here to prevent infinite waiting.
     */
    if (task->tc_Node.ln_Type == NT_PROCESS)
    {
        struct Process *proc = (struct Process *)task;
        if (proc->pr_TaskNum > 0)
        {
            DPRINTF (LOG_DEBUG, "_exec: RemTask() freeing task number %ld for process\n", proc->pr_TaskNum);
            
            /* Access DOSBase and free the task number */
            struct Library *dosLib = (struct Library *)FindName(&SysBase->LibList, (CONST_STRPTR)"dos.library");
            if (dosLib)
            {
                struct DosLibrary *DOSBase = (struct DosLibrary *)dosLib;
                struct RootNode *rootNode = DOSBase->dl_Root;
                if (rootNode)
                {
                    ULONG *taskArray = (ULONG *)BADDR(rootNode->rn_TaskArray);
                    if (taskArray)
                    {
                        ULONG maxSlots = taskArray[0];
                        if ((ULONG)proc->pr_TaskNum <= maxSlots)
                        {
                            Disable();
                            taskArray[proc->pr_TaskNum] = 0;  /* Mark slot as free */
                            Enable();
                            DPRINTF (LOG_DEBUG, "_exec: RemTask() cleared task slot %ld\n", proc->pr_TaskNum);
                        }
                    }
                }
            }
            proc->pr_TaskNum = 0;
        }
    }

    Forbid();
    if (task == me)
        SetSR(0, 0xc000);           /* no trace exceptions from here on: tc_TrapCode goes, too */
    else
    {
        Disable();
        Remove(&task->tc_Node);
        /* asleep in a file operation: nobody may wake it (probe
         * exec/remsleep) */
        if (lxa_io_sleeping && emucall2(EMU_CALL_DOS_IOWAKE, 2, (ULONG)task))
            lxa_io_sleeping--;
        Enable();
    }

    task->tc_State = TS_REMOVED;
    exec_forget_loads (SysBase, task);
    lxa_lock_task_gone (task);
    if (task != me)
        Permit();

    /*
     * IMPORTANT: The task structure itself may be included in tc_MemEntry.
     * We must collect ALL MemList entries BEFORE freeing any of them,
     * otherwise we'd have a use-after-free when the task struct gets freed
     * but we still try to access task->tc_MemEntry in the next loop iteration.
     *
     * We use a simple approach: collect pointers to a small array, then free.
     * Most tasks have only 1-2 MemList entries (task struct + stack).
     */
    #define MAX_MEMLISTS 16
    struct MemList *memLists[MAX_MEMLISTS];
    int numMemLists = 0;
    
    struct MemList *ml;
    while ((ml = (struct MemList *) RemHead (&task->tc_MemEntry)) != NULL && numMemLists < MAX_MEMLISTS)
        memLists[numMemLists++] = ml;
    
    /* Now free all collected MemLists - safe because we're not accessing task anymore */
    for (int i = 0; i < numMemLists; i++)
        FreeEntry (memLists[i]);

    if (task == me)
    {
        /*
         * CRITICAL: Clear ThisTask before calling Dispatch!
         * 
         * If we don't clear ThisTask, the VBlank interrupt handler's Schedule()
         * function will read the old (now freed!) ThisTask pointer and may try to
         * re-add it to the TaskReady list via Enqueue(). This causes a "phantom task"
         * to appear in the ready queue after all tasks have exited.
         *
         * Setting ThisTask to NULL tells Schedule() there's no current task to
         * compare priorities with or to re-queue.
         */
        SysBase->ThisTask = NULL;
        
        DPUTS (LOG_DEBUG, "_exec: RemTask calling Dispatch() via Supervisor()\n");
        asm(
            "   move.l  a5, -(a7)               \n"     // save a5
            "   move.l  4, a6                   \n"     // SysBase -> a6
            "   move.l  #_exec_LastSwitch, a5   \n"     // drops this frame, then Dispatch
            "   jsr     -30(a6)                 \n"     // Supervisor()
            "   move.l  (a7)+, a5               \n"     // restore a5
            : /* no outputs */
            : /* no inputs */
            : "cc", "d0", "d1", "a0", "a1", "a6"
        );
    }
}

struct Task * _exec_FindTask ( register struct ExecBase *SysBase __asm("a6"),
                                               register CONST_STRPTR     name    __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: FindTask() called name=%s\n", name ? (char*) name : "NULL");

    struct Task *ret, *thisTask = SysBase->ThisTask;

    /* NULL means "return current task" */
    if (!name)
        return thisTask;
    
    /* Safety: invalid pointer (often error code -1) - treat as NULL and return current task */
    if ((ULONG)name == 0xFFFFFFFF || (ULONG)name < 0x400)
    {
        DPRINTF (LOG_DEBUG, "_exec: FindTask() called with invalid name pointer 0x%08lx, returning current task\n", name);
        return thisTask;
    }

    Disable();

    ret = (struct Task *) FindName (&SysBase->TaskReady, name);
    if (!ret)
    {
        ret = (struct Task *) FindName (&SysBase->TaskWait, name);
        if (!ret)
        {
            /* Also check if the name matches the current task */
            char       *s1 = thisTask->tc_Node.ln_Name;
            const char *s2 = (char *) name;
            /* Only compare if current task has a valid name pointer */
            if (s1 && (ULONG)s1 != 0xFFFFFFFF)
            {
                while (*s1 == *s2)
                {
                    if (!*s2)
                    {
                        ret = thisTask;
                        break;
                    }
                    s1++; s2++;
                }
            }
        }
    }

    Enable();

    return ret;
}

LONG _exec_SetTaskPri ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct Task * ___task  __asm("a1"),
                                                        register LONG ___priority  __asm("d0"))
{
    ___priority = (LONG)(WORD)___priority; /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_exec: SetTaskPri() called, task=0x%08lx '%s', priority=%ld\n",
             ___task, ___task ? ___task->tc_Node.ln_Name : "NULL", ___priority);

    if (!___task) {
        return (LONG)(BYTE)(0);
    }

    Disable();

    /* Get the old priority */
    BYTE oldPri = ___task->tc_Node.ln_Pri;

    /* the low byte is the priority (probe exec/taskprilow: 1005 -> -19) */
    ___priority = (LONG)(BYTE)___priority;

    /* Set the new priority */
    ___task->tc_Node.ln_Pri = (BYTE)___priority;

    /* A "task" in the exception vector table (Fred Fish Joey swaps the
     * arguments: SetTaskPri(127, 1005)) is on no list: 3.1 only writes the
     * byte there (probe exec/taskprilow); its tc_State byte is part of a
     * vector here and must not send lxa into the task lists */
    if ((ULONG)___task < 0x400) {
        Enable();
        return (LONG)(UBYTE)oldPri;
    }

    /* If the task is in the ready queue, we need to requeue it
     * to maintain priority ordering */
    if (___task->tc_State == TS_READY) {
        Remove(&___task->tc_Node);
        Enqueue(&SysBase->TaskReady, &___task->tc_Node);
    }

    Enable();

    exec_reschedule(SysBase);

    DPRINTF (LOG_DEBUG, "_exec: SetTaskPri() returning old priority %d\n", oldPri);
    /* AmigaOS 3.1 reference (probe exec/byteret): the old priority comes
     * back zero-extended (-5 -> 0x000000fb) */
    return (LONG)(UBYTE)oldPri;
}

ULONG _exec_SetSignal ( register struct ExecBase *SysBase     __asm("a6"),
                                        register ULONG            newSignals  __asm("d0"),
                                        register ULONG            signalSet   __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_exec: SetSignal called, newSignals=0x%08lx, signalSet=0x%08lx\n", newSignals, signalSet);
    DPRINTF(LOG_DEBUG, "_exec: SetSignal(new=0x%08lx mask=0x%08lx) task='%s'\n", newSignals, signalSet,
             SysBase->ThisTask ? SysBase->ThisTask->tc_Node.ln_Name : "?");

    struct Task *me = SysBase->ThisTask;
    ULONG oldsigs = 0;

    if (me)
    {
        Disable();

        oldsigs = me->tc_SigRecvd;
        me->tc_SigRecvd = (oldsigs & ~signalSet) | (newSignals & signalSet);

        Enable();
    }

    return oldsigs;
}

ULONG _exec_SetExcept ( register struct ExecBase * SysBase    __asm("a6"),
                                        register ULONG             newSignals __asm("d0"),
                                        register ULONG             signalSet  __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_exec: SetExcept called, newSignals=0x%08lx, signalSet=0x%08lx\n", newSignals, signalSet);

    struct Task *me = SysBase->ThisTask;
    BOOL pending;

    Disable();

    ULONG oldsigs = me->tc_SigExcept;

    /* Update tc_SigExcept: clear bits in signalSet, then set bits from newSignals */
    me->tc_SigExcept = (oldsigs & ~signalSet) | (newSignals & signalSet);

    DPRINTF (LOG_DEBUG, "_exec: SetExcept: old=0x%08lx, new=0x%08lx\n", oldsigs, me->tc_SigExcept);

    /* Check if any of the newly enabled exception signals are already received */
    pending = (me->tc_SigExcept & me->tc_SigRecvd) != 0;
    if (pending)
        me->tc_Flags |= TF_EXCEPT;

    Enable();

    if (pending)
        exec_ask(SysBase);              /* at once, if it may (probe exec/setexcept) */

    return oldsigs;
}

/*
 * Exception() - LVO -66
 *
 * Process pending task exceptions. Called by the scheduler (from Dispatch
 * in exceptions.s) when TF_EXCEPT is set on a task that is about to resume.
 *
 * Behaviour (exec.doc SetExcept(), RKRM "Exec: Exceptions"):
 * 1. Clear TF_EXCEPT flag
 * 2. Save IDNestCnt and reset it, so that the handler sees -1 (interrupts
 *    enabled); TDNestCnt stays the task's (probe exec/exceptnest)
 * 3. Loop while there are exception signals (tc_SigRecvd & tc_SigExcept):
 *    a. Clear matching bits from both tc_SigExcept and tc_SigRecvd
 *    b. Enable() interrupts
 *    c. Call tc_ExceptCode with D0=flags, A1=tc_ExceptData, A6=SysBase
 *    d. Return value is OR'd back into tc_SigExcept (re-enable those exceptions)
 *    e. Disable() interrupts
 * 4. Restore IDNestCnt
 */
void _exec_Exception ( register struct ExecBase *SysBase __asm("a6"))
{
    struct Task *task = SysBase->ThisTask;

    DPRINTF (LOG_DEBUG, "_exec: Exception() called for task '%s'\n",
             task->tc_Node.ln_Name ? task->tc_Node.ln_Name : "(null)");

    Disable();

    task->tc_Flags &= ~TF_EXCEPT;

    /* the handler runs with interrupts enabled, whatever the nesting
     * level of the interrupted task was */
    BYTE savedNest = SysBase->IDNestCnt;
    SysBase->IDNestCnt = 0;         /* the Disable() above alone */

    for (;;)
    {
        ULONG pending = task->tc_SigExcept & task->tc_SigRecvd;

        if (!pending)
            break;

        /* the signals are consumed and their exceptions switched off
         * until the handler enables them again */
        task->tc_SigExcept &= ~pending;
        task->tc_SigRecvd  &= ~pending;

        Enable();

        if (task->tc_ExceptCode)
        {
            DPRINTF (LOG_DEBUG, "_exec: Exception() calling tc_ExceptCode=0x%08lx, flags=0x%08lx\n",
                     task->tc_ExceptCode, pending);

            /* handler(D0 = signals, A1 = tc_ExceptData, A6 = SysBase);
             * D0 on return = the exception signals to enable again */
            register ULONG d0_sigs __asm("d0") = pending;
            register APTR a1_data __asm("a1") = task->tc_ExceptData;
            register struct ExecBase *a6_sysbase __asm("a6") = SysBase;

            __asm volatile (
                "   move.l  %3, %%a4    \n"
                "   jsr     (%%a4)      \n"
                : "+d" (d0_sigs)
                : "a" (a1_data), "a" (a6_sysbase), "g" (task->tc_ExceptCode)
                : "d1", "a0", "a1", "a4", "memory"
            );

            task->tc_SigExcept |= d0_sigs;
        }

        Disable();
    }

    SysBase->IDNestCnt = savedNest;

    Enable();
}

ULONG _exec_Wait ( register struct ExecBase * SysBase __asm("a6"),
                                                        register ULONG ___signalSet  __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_exec: Wait() called, signalSet=0x%08lx\n", ___signalSet);
    DPRINTF(LOG_DEBUG, "_exec: Wait() sigs=0x%08lx task='%s'\n", ___signalSet,
             SysBase->ThisTask ? SysBase->ThisTask->tc_Node.ln_Name : "?");

    struct Task *thisTask = SysBase->ThisTask;
    ULONG rcvd;

    Disable();
    SysBase->TDNestCnt++;       /* a task exception runs inside Forbid() then (3.1) */

    /* AmigaOS 3.1 records the wait mask even when a signal is already
     * pending and leaves it in tc_SigWait after Wait() returns
     * (reference-verified, Phase 220). */
    thisTask->tc_SigWait = ___signalSet;

    /* If at least one of the signals is already set do not wait. */
    while (!(thisTask->tc_SigRecvd & ___signalSet))
    {

        DPRINTF (LOG_DEBUG, "_exec: Wait() moving task '%s' @ 0x%08lx to TaskWait, SigWait=0x%08lx\n",
                 thisTask->tc_Node.ln_Name, thisTask, thisTask->tc_SigWait);

        thisTask->tc_State = TS_WAIT;

        /* Move current task to the waiting list. */
        Enqueue(&SysBase->TaskWait, &thisTask->tc_Node);

        /* And switch to the next ready task via Supervisor call: Switch()
         * keeps the nesting counts of this task (see exceptions.s) */
        asm volatile (
            "   move.l  a5, -(a7)               \n"     // save a5
            "   move.l  4, a6                   \n"     // SysBase -> a6
            "   move.l  #_exec_Switch, a5       \n"     // #exec_Switch -> a5
            "   jsr     -30(a6)                 \n"     // Supervisor()
            "   move.l  (a7)+, a5               \n"     // restore a5
            : /* no outputs */
            : /* no inputs */
            : "cc", "d0", "d1", "a0", "a1", "a6", "memory"
        );

        /*
         * OK. Somebody awakened us. This means that either the
         * signals are there or it's just a finished task exception.
         * Test again to be sure (see above).
         */
        DPRINTF (LOG_DEBUG, "_exec: Wait() task '%s' awoken\n", thisTask->tc_Node.ln_Name);
    }

    /* Get active signals. */
    rcvd = (thisTask->tc_SigRecvd & ___signalSet);

    /* And clear them. */
    thisTask->tc_SigRecvd &= ~___signalSet;

    SysBase->TDNestCnt--;
    Enable();

    DPRINTF (LOG_DEBUG, "_exec: Wait() returning rcvd=0x%08lx\n", rcvd);
    DPRINTF(LOG_DEBUG, "_exec: Wait() returning rcvd=0x%08lx task='%s'\n", rcvd,
             thisTask ? thisTask->tc_Node.ln_Name : "?");

    /* All done. */
    return rcvd;
}

/*
 * exec_schedule() - what _exec_Schedule (exceptions.s) does at the end of an
 * interrupt, for a task: the look at the ready list that LXA_SFF_SAR asks for.
 */
static void exec_schedule(struct ExecBase *SysBase)
{
    struct Task *me = SysBase->ThisTask;
    struct Node *head;

    if (!me || me->tc_State != TS_RUN || emucall0(EMU_CALL_SUPERVISOR))
        return;

    Disable();
    SysBase->SysFlags &= ~LXA_SFF_SAR;
    head = SysBase->TaskReady.lh_Head;
    if ((me->tc_Flags & TF_EXCEPT) ||
        (head->ln_Succ && (head->ln_Pri > me->tc_Node.ln_Pri ||
                           (SysBase->SysFlags & LXA_SFF_QUANTUMOVER))))
    {
        me->tc_State = TS_READY;
        Enqueue(&SysBase->TaskReady, &me->tc_Node);
        asm volatile (
            "   move.l  a5, -(a7)               \n"
            "   move.l  4, a6                   \n"
            "   move.l  #_exec_Switch, a5       \n"
            "   jsr     -30(a6)                 \n"     // Supervisor(Switch)
            "   move.l  (a7)+, a5               \n"
            : : : "cc", "d0", "d1", "a0", "a1", "a6", "memory"
        );
    }
    Enable();
}

/*
 * exec_ask() - asks for a look at the ready list, and has it at once if it may.
 *
 * Inside Forbid() it waits for Permit(), inside Disable() alone for Enable();
 * after both, with Permit() first, for the next interrupt, and so it does inside
 * Disable() when it is asked for already (probes exec/setexcept, exec/turns).
 * In interrupt code (supervisor mode) the end of the interrupt does it.
 */
static void exec_ask(struct ExecBase *SysBase)
{
    BOOL asked = (SysBase->SysFlags & LXA_SFF_SAR) != 0;

    SysBase->SysFlags |= LXA_SFF_SAR;
    if (SysBase->TDNestCnt >= 0 || emucall0(EMU_CALL_SUPERVISOR))
        return;
    if (SysBase->IDNestCnt < 0)
        exec_schedule(SysBase);
    else if (!asked)
        g_switch_at_enable = TRUE;
}

/*
 * exec_reschedule() - a task became ready or a priority changed.
 *
 * AmigaOS gives the CPU to a task of a higher priority at once (Signal,
 * AddTask, SetTaskPri; probes exec/tasks, exec/semaphores, exec/turns).
 */
void exec_reschedule(struct ExecBase *SysBase)
{
    struct Task *me = SysBase->ThisTask;
    struct Node *head;

    if (!me || me->tc_State != TS_RUN)
        return;
    head = SysBase->TaskReady.lh_Head;
    if (!head->ln_Succ || head->ln_Pri <= me->tc_Node.ln_Pri)
        return;
    exec_ask(SysBase);
}

/*
 * exec's vertical blank server (priority 0, as on AmigaOS 3.1) counts down
 * the turn of the running task, see _exec_Schedule in exceptions.s.  It
 * counts frames, not interrupts: liblxa's wait functions make more of those.
 */
__attribute__((used)) static void exec_quantum_tick(void)
{
    /* Elapsed 0 is 65535 more, as on 3.1 (probe exec/turns) */
    static ULONG last;
    struct ExecBase *SysBase = *(struct ExecBase **)4;
    ULONG frames = emucall0(EMU_CALL_TIMER_FRAMES);

    if (frames != last)
    {
        last = frames;
        if (--SysBase->Elapsed == 0)
        {
            SysBase->Elapsed = SysBase->Quantum;
            SysBase->SysFlags |= LXA_SFF_QUANTUMOVER | LXA_SFF_SAR;
        }
    }
}

extern void exec_quantum_server(void);
asm(".text\n\t.even\n"
    "_exec_quantum_server:\n\t"
    "jsr _exec_quantum_tick\n\t"
    "moveq #0,d0\n\t"              /* Z set: the chain goes on */
    "rts\n");

static struct Interrupt g_quantum_server;

/*
 * lxa_io_wake() - ready the tasks asleep in a file operation (dos.library
 * lxa_dos_io_settle()) whose emulated time has passed.  idle: no task is
 * ready, the clock may skip to the next one (exec's dispatcher, Phase 237d).
 * Returns the number of tasks made ready.  Called with interrupts off.
 */
ULONG lxa_io_sleeping;     /* tasks asleep in lxa_dos_io_settle() */

ULONG lxa_io_wake(ULONG idle)
{
    struct ExecBase *SysBase = *(struct ExecBase **)4;
    struct Task *t;
    ULONG n = 0;

    while ((t = (struct Task *)emucall1(EMU_CALL_DOS_IOWAKE, idle)) != NULL)
    {
        lxa_io_sleeping--;
        if (t->tc_State != TS_WAIT)
            continue;
        Remove(&t->tc_Node);
        t->tc_State = TS_READY;
        Enqueue(&SysBase->TaskReady, &t->tc_Node);
        idle = 0;
        n++;
    }
    if (n)
        exec_reschedule(SysBase);
    return n;
}

void _exec_Signal ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct Task * ___task  __asm("a1"),
                                                        register ULONG ___signalSet  __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_exec: Signal() called, task=0x%08lx '%s', signalSet=0x%08lx\n",
             ___task, ___task ? ___task->tc_Node.ln_Name : "(null)", ___signalSet);
    DPRINTF(LOG_DEBUG, "_exec: Signal() task=0x%08lx name='%s' sigs=0x%08lx\n",
             (ULONG)___task, ___task ? ___task->tc_Node.ln_Name : "(null)", ___signalSet);

    /* Validate task pointer before doing anything */
    if (!___task || (ULONG)___task < 0x400)
    {
        LPRINTF (LOG_ERROR, "_exec: Signal() called with invalid task pointer 0x%08lx - ignoring\n", ___task);
        return;
    }
    
    /* Check if this looks like a valid task structure */
    UBYTE nodeType = ___task->tc_Node.ln_Type;
    if (nodeType != NT_TASK && nodeType != NT_PROCESS)
    {
        LPRINTF (LOG_ERROR, "_exec: Signal() task 0x%08lx has invalid type %d (expected NT_TASK=%d or NT_PROCESS=%d) - ignoring\n",
                 ___task, nodeType, NT_TASK, NT_PROCESS);
        return;
    }
    
    /* Check if task has been removed (freed) - its state would be TS_REMOVED or garbage */
    if (___task->tc_State == TS_REMOVED)
    {
        LPRINTF (LOG_ERROR, "_exec: Signal() task 0x%08lx '%s' has state TS_REMOVED - ignoring (task likely freed)\n",
                 ___task, ___task->tc_Node.ln_Name ? ___task->tc_Node.ln_Name : "(null)");
        return;
    }
    
    /* Check for valid state range (TS_ADDED=1 through TS_EXCEPT=5) */
    if (___task->tc_State < TS_ADDED || ___task->tc_State > TS_EXCEPT)
    {
        LPRINTF (LOG_ERROR, "_exec: Signal() task 0x%08lx has invalid state %d - ignoring (possible freed memory)\n",
                 ___task, ___task->tc_State);
        return;
    }

    Disable();

    /* Set the signals in the task structure. */
    ___task->tc_SigRecvd |= ___signalSet;

    DPRINTF (LOG_DEBUG, "_exec: Signal() target task state=%d, SigRecvd=0x%08lx, SigWait=0x%08lx\n",
             ___task->tc_State, ___task->tc_SigRecvd, ___task->tc_SigWait);

    /* Do those bits raise exceptions? */
    if (___task->tc_SigRecvd & ___task->tc_SigExcept)
    {
        /* Yes. Set the exception flag. */
        ___task->tc_Flags |= TF_EXCEPT;
        DPRINTF (LOG_DEBUG, "_exec: Signal() TF_EXCEPT set\n");

        /*
         * The target task is running: it signals itself, or an interrupt does.
         */
        if (___task->tc_State == TS_RUN)
        {
            Enable();
            exec_ask(SysBase);          /* probe exec/setexcept */
            return;
        }
    }

    /* Does the target task have signals to process? */
    DPRINTF(LOG_DEBUG, "_exec: Signal() check: SigRecvd=0x%08lx SigWait=0x%08lx SigExcept=0x%08lx State=%d\n",
            ___task->tc_SigRecvd, ___task->tc_SigWait, ___task->tc_SigExcept, ___task->tc_State);
    if (___task->tc_SigRecvd & (___task->tc_SigWait | ___task->tc_SigExcept))
    {
        if (___task->tc_State == TS_WAIT)
        {
            DPRINTF(LOG_DEBUG, "_exec: Signal() waking up WAIT task '%s' SigRecvd=0x%08lx SigWait=0x%08lx\n",
                     ___task->tc_Node.ln_Name, ___task->tc_SigRecvd, ___task->tc_SigWait);

            /* Yes. Move it to the ready list. */
            Remove(&___task->tc_Node);
            ___task->tc_State = TS_READY;
            Enqueue(&SysBase->TaskReady, &___task->tc_Node);
        }
    }

    Enable();

    exec_reschedule(SysBase);

    DPRINTF (LOG_DEBUG, "_exec: Signal() done\n");
}

LONG _exec_AllocSignal ( register struct ExecBase * SysBase    __asm("a6"),
                                         register BYTE              signalNum  __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_exec: AllocSignal called, signalNum=%d\n", signalNum);
    DPRINTF(LOG_DEBUG, "_exec: AllocSignal(%d)\n", signalNum);

    struct Task *me = SysBase->ThisTask;
    ULONG newmask;

    ULONG oldmask = me->tc_SigAlloc;

    if (signalNum < 0)
    {
        /* AmigaOS 3.1 hands out the highest free signal first: the first
         * AllocSignal(-1) of a fresh process returns 31 (reference-verified,
         * Phase 220). */
        if (oldmask == 0xFFFFFFFFUL)
            return (LONG)(BYTE)(-1);

        signalNum = 31;
        while ((oldmask >> signalNum) & 1)
            signalNum--;

        DPRINTF (LOG_DEBUG, "_exec: AllocSignal -> auto selected signalNum=%d\n", signalNum);
        DPRINTF(LOG_DEBUG, "_exec: AllocSignal -> bit %d\n", signalNum);
    }
    else if (signalNum > 31)
    {
        return (LONG)(BYTE)(-1);
    }

    newmask = 1UL << signalNum;
    if (me->tc_SigAlloc & newmask)
        return (LONG)(BYTE)(-1);

    me->tc_SigAlloc  |=  newmask;
    me->tc_SigExcept &= ~newmask;
    me->tc_SigWait   &= ~newmask;

    Disable();
    me->tc_SigRecvd  &= ~newmask;
    Enable();

    return (LONG)(BYTE)(signalNum);
}

void _exec_FreeSignal ( register struct ExecBase *SysBase   __asm("a6"),
                                        register BYTE             signalNum __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_exec: FreeSignal() called.\n");

    if (signalNum != -1)
    {
        struct Task *me = SysBase->ThisTask;
        if (me && signalNum >= 0 && signalNum < 32)
            me->tc_SigAlloc &= ~(1UL << signalNum);
    }
}

/* AllocTrap()/FreeTrap(): the task's trap numbers in tc_TrapAlloc; -1
 * takes the highest free one; trap #15 is the system's (AmigaOS 3.1,
 * probe exec/alloctrap - Fish Dk, Cursor).  The TRAP instructions reach
 * tc_TrapCode with the exception number (32 + n). */
LONG _exec_AllocTrap ( register struct ExecBase * SysBase __asm("a6"),
                                                        register LONG ___trapNum  __asm("d0"))
{
    struct Task *me = SysBase->ThisTask;
    LONG n;

    ___trapNum = (LONG)(WORD)___trapNum; /* sign-extend: GCC m68k move.w workaround */

    if (!me)
        return -1;
    if (___trapNum == -1)
    {
        for (n = 15; n >= 0; n--)
            if (!(me->tc_TrapAlloc & (1 << n)))
            {
                me->tc_TrapAlloc |= (UWORD)(1 << n);
                return n;
            }
        return -1;
    }
    if (___trapNum < 0 || ___trapNum > 15 || (me->tc_TrapAlloc & (1 << ___trapNum)))
        return -1;
    me->tc_TrapAlloc |= (UWORD)(1 << ___trapNum);
    return ___trapNum;
}

void _exec_FreeTrap ( register struct ExecBase * SysBase __asm("a6"),
                                                        register LONG ___trapNum  __asm("d0"))
{
    struct Task *me = SysBase->ThisTask;

    ___trapNum = (LONG)(WORD)___trapNum; /* sign-extend: GCC m68k move.w workaround */

    if (me && ___trapNum >= 0 && ___trapNum <= 15)
        me->tc_TrapAlloc &= (UWORD)~(1 << ___trapNum);
}

void _exec_AddPort ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct MsgPort * ___port  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: AddPort() called, port=0x%08lx, name=%s\n",
             ___port, ___port->mp_Node.ln_Name ? ___port->mp_Node.ln_Name : "NULL");
    DPRINTF(LOG_DEBUG, "_exec: AddPort() port=0x%08lx name=%s\n",
             (ULONG)___port, ___port->mp_Node.ln_Name ? ___port->mp_Node.ln_Name : "NULL");

    /* Arbitrate for the list of messageports. */
    Forbid();

    /* Yes, this is a messageport */
    ___port->mp_Node.ln_Type = NT_MSGPORT;

    /* Clear the list of messages */
    NEWLIST(&___port->mp_MsgList);

    /* And add the actual port */
    Enqueue(&SysBase->PortList, &___port->mp_Node);

    /* All done */
    Permit();
}

void _exec_RemPort ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct MsgPort * ___port  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: RemPort() called, port=0x%08lx\n", ___port);

    /* Arbitrate for the list of message ports.*/
    Forbid();

    /* Remove the current port. */
    Remove(&___port->mp_Node);

    /* All done. */
    Permit();
}

void _exec_PutMsg ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct MsgPort * ___port  __asm("a0"),
                                                        register struct Message * ___message  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: PutMsg() called, port=0x%08lx, message=0x%08lx\n", ___port, ___message);
    DPRINTF(LOG_DEBUG, "_exec: PutMsg() port=0x%08lx msg=0x%08lx\n", (ULONG)___port, (ULONG)___message);

    if (___port == NULL || ___message == NULL)
    {
        DPRINTF (LOG_DEBUG, "_exec: PutMsg() ignoring NULL port/message\n");
        return;
    }

    if (lxa_dos_try_handle_special_port(___port, ___message))
    {
        DPRINTF (LOG_DEBUG, "_exec: PutMsg() handled by special DOS port\n");
        return;
    }

    /* Set the node type to NT_MESSAGE == sent message. */
    ___message->mn_Node.ln_Type = NT_MESSAGE;

    /*
     * Add a message to the ports list.
     * NB: Messages may be sent from interrupts, therefore
     * the message list of the message port must be protected
     * with Disable().
     */
    Disable();
    AddTail(&___port->mp_MsgList, &___message->mn_Node);
    Enable();

    if (___port->mp_SigTask)
    {
        /* And trigger the action. */
        switch(___port->mp_Flags & PF_ACTION)
        {
            case PA_SIGNAL:
                DPRINTF (LOG_DEBUG, "_exec: PutMsg() PA_SIGNAL\n");
                /* Send the signal */
                Signal((struct Task *)___port->mp_SigTask, (1 << ___port->mp_SigBit));
                break;

            case PA_SOFTINT:
                DPRINTF (LOG_DEBUG, "_exec: PutMsg() PA_SOFTINT\n");
                /* Raise a software interrupt */
                Cause((struct Interrupt *)___port->mp_SoftInt);
                break;

            case PA_IGNORE:
                /* Do nothing. */
                break;
        }
    }

    DPRINTF (LOG_DEBUG, "_exec: PutMsg() done\n");
}

struct Message * _exec_GetMsg ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct MsgPort * ___port  __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_exec: GetMsg() called, port=0x%08lx\n", ___port);

    struct Message *msg;

    /*
     * Protect the message list, and get the first node.
     */
    Disable();
    msg = (struct Message *)RemHead(&___port->mp_MsgList);
    Enable();

    DPRINTF (LOG_DEBUG, "_exec: GetMsg() returning msg=0x%08lx\n", msg);

    /* All done. */
    return msg;
}

void _exec_ReplyMsg ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct Message * ___message  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: ReplyMsg() called, message=0x%08lx\n", ___message);

    struct MsgPort *port;

    if (___message == NULL)
        return;

    /* Get replyport */
    port = ___message->mn_ReplyPort;

    /* Not set? Only mark the message as no longer sent. */
    if (port == NULL)
    {
        ___message->mn_Node.ln_Type = NT_FREEMSG;
    }
    else
    {
        /* Mark the message as replied */
        ___message->mn_Node.ln_Type = NT_REPLYMSG;

        /* Send it back using the same logic as PutMsg */
        Disable();
        AddTail(&port->mp_MsgList, &___message->mn_Node);
        Enable();

        if (port->mp_SigTask)
        {
            /* And trigger the action. */
            switch(port->mp_Flags & PF_ACTION)
            {
                case PA_SIGNAL:
                    DPRINTF (LOG_DEBUG, "_exec: ReplyMsg() PA_SIGNAL -> Task 0x%08lx, Signal 0x%08lx\n",
                             port->mp_SigTask, (1 << port->mp_SigBit));
                    Signal((struct Task *)port->mp_SigTask, (1 << port->mp_SigBit));
                    break;

                case PA_SOFTINT:
                    Cause((struct Interrupt *)port->mp_SoftInt);
                    break;

                case PA_IGNORE:
                    break;
            }
        }
    }

    DPRINTF (LOG_DEBUG, "_exec: ReplyMsg() done\n");
}

struct Message * _exec_WaitPort ( register struct ExecBase * SysBase __asm("a6"),
                                                  register struct MsgPort * ___port  __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_exec: WaitPort() called, port=0x%08lx\n", ___port);
    DPRINTF(LOG_DEBUG, "_exec: WaitPort(port=0x%08lx) task='%s'\n", (ULONG)___port,
             SysBase->ThisTask ? SysBase->ThisTask->tc_Node.ln_Name : "?");

    /*
     * On uniprocessor systems, Disable() is not necessary since emptiness
     * can be checked without it - and nobody is allowed to change the signal
     * bit as soon as the current task entered WaitPort().
     */

    /* Is messageport empty?  AmigaOS 3.1 tests lh_Head->ln_Succ (probe
     * exec/waitport; Fish ParM/BrowserII WaitPort(NULL) on the vector
     * table) */
    while (!___port->mp_MsgList.lh_Head->ln_Succ)
    {
        DPRINTF (LOG_DEBUG, "_exec: WaitPort() msg list empty, waiting for signal...\n");

        /*
         * Yes. Wait for the signal to arrive. Remember that signals may
         * arrive without a message so check again.
         */
        Wait(1 << ___port->mp_SigBit);

        DPRINTF (LOG_DEBUG, "_exec: WaitPort() signal received\n");
    }

    DPRINTF (LOG_DEBUG, "_exec: WaitPort() returning first message 0x%08lx\n",
             ___port->mp_MsgList.lh_Head);

    /* Return the first node in the list. */
    return (struct Message *)___port->mp_MsgList.lh_Head;
}

struct MsgPort * _exec_FindPort ( register struct ExecBase * SysBase __asm("a6"),
                                                        register CONST_STRPTR ___name  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: FindPort() called, name=%s\n", ___name ? (char *)___name : "NULL");
    DPRINTF(LOG_DEBUG, "_exec: FindPort() name=%s\n", ___name ? (char *)___name : "NULL");

    /* Nothing spectacular - just look for that name. */
    struct MsgPort *retVal = (struct MsgPort *)FindName(&SysBase->PortList, ___name);

    DPRINTF (LOG_DEBUG, "_exec: FindPort() returning 0x%08lx\n", retVal);
    DPRINTF(LOG_DEBUG, "_exec: FindPort() returning 0x%08lx\n", (ULONG)retVal);

    return retVal;
}

void _exec_AddLibrary ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct Library * ___library  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: AddLibrary called, library=0x%08lx name='%s'\n", 
             (ULONG)___library, STRORNULL(___library ? ___library->lib_Node.ln_Name : NULL));

    if (!___library)
        return;

    /* Set library type */
    ___library->lib_Node.ln_Type = NT_LIBRARY;
    /* Mark as changed so SumLibrary() will compute checksum */
    ___library->lib_Flags |= LIBF_CHANGED;

    /* Build checksum for library vectors */
    SumLibrary(___library);

    /* Add the library to the system list (Enqueue sorts by priority) */
    Forbid();
    Enqueue(&SysBase->LibList, &___library->lib_Node);
    Permit();

    DPRINTF (LOG_DEBUG, "_exec: AddLibrary complete\n");
}

ULONG _exec_RemLibrary ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct Library * ___library  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: RemLibrary called, library=0x%08lx name='%s'\n",
             (ULONG)___library, STRORNULL(___library ? ___library->lib_Node.ln_Name : NULL));

    BPTR seglist = 0;

    if (!___library)
        return 0;

    /* not before its opener has it (an init routine may remove its own) */
    if (exec_is_loading (___library->lib_Node.ln_Name, LOAD_DONE) &&
        SysBase->ThisTask != &g_ramlib->pr_Task)
        return 0;

    /* Call the library's expunge vector (LVO -18, offset 3) */
    /* This attempts to remove the library from memory */
    Forbid();
    
    /* Get the function pointer from the jump table */
    /* Libraries have negative offsets: LVO -6 (Open) at offset -6, etc. */
    /* Expunge is at LVO -18 which is the 3rd function (after Open, Close) */
    struct JumpVec *jv = &(((struct JumpVec *)(___library))[-3]);
    libExpungeFn_t expunge_fn = (libExpungeFn_t)jv->vec;
    
    if (expunge_fn)
    {
        DPRINTF (LOG_DEBUG, "_exec: Calling library expunge vector at 0x%08lx\n", (ULONG)expunge_fn);
        /* Call: BPTR Expunge(struct Library *lib __asm("d0")) */
        /* the Expunge result is RemLibrary's result (reference-verified) */
        seglist = (BPTR)exec_call_vector((APTR)expunge_fn, ___library, 0, 0, NULL);
        DPRINTF (LOG_DEBUG, "_exec: Expunge returned seglist=0x%08lx\n", (ULONG)seglist);
        /* the library is gone: free its code (probe exec/disklibs) */
        if (seglist)
            UnLoadSeg(seglist);
    }
    else
    {
        LPRINTF (LOG_ERROR, "_exec: RemLibrary - library has NULL expunge vector\n");
    }
    
    Permit();

    DPRINTF (LOG_DEBUG, "_exec: RemLibrary complete\n");
    return (ULONG)seglist;
}

struct Library * _exec_OldOpenLibrary ( register struct ExecBase *SysBase __asm("a6"),
                                                 register CONST_STRPTR     libName __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: OldOpenLibrary called, liName=%s\n", libName);
    return OpenLibrary (libName, 0);
}

/* Call the Close vector.  The last Close of a library or device with a pending
 * Expunge (LIBF_DELEXP) returns its segment list (probes exec/disklibs,
 * devlife). */
static void exec_close (struct ExecBase *SysBase, struct Library *library, struct IORequest *ioRequest)
{
    BPTR seglist;

    Forbid();
    seglist = (BPTR)exec_call_vector((APTR)((struct JumpVec *)library)[-2].vec, library, 0, 0, ioRequest);
    if (seglist)
        UnLoadSeg(seglist);
    Permit();
}

void _exec_CloseLibrary ( register struct ExecBase *SysBase  __asm("a6"),
                                          register struct Library  *library  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: CloseLibrary() called, library = 0x%08lx\n", library);

    if (library)
        exec_close (SysBase, library, NULL);
}

APTR _exec_SetFunction ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct Library * ___library  __asm("a1"),
                                                        register LONG ___funcOffset  __asm("a0"),
                                                        register VOID (*___newFunction)()  __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_exec: SetFunction called, library=0x%08lx name='%s', funcOffset=%ld, newFunction=0x%08lx\n",
             (ULONG)___library, STRORNULL(___library ? ___library->lib_Node.ln_Name : NULL),
             ___funcOffset, (ULONG)___newFunction);

    if (!___library || !___newFunction)
        return NULL;

    /* funcOffset is negative (e.g., -6, -12, -18, ...) */
    /* Each vector is 6 bytes on m68k (MOVE.W #x,-(SP); JMP addr) */
    /* We store function pointers in a table, so divide by 6 to get index */
    /* Actually in our implementation we use a JumpVec structure with a short and pointer */
    
    Forbid();

    /* Mark library as changed */
    ___library->lib_Flags |= LIBF_CHANGED;

    /* Get pointer to the jump vector table (before library base) */
    /* The jump table starts at (library - library->lib_NegSize) */
    /* Each entry is sizeof(struct JumpVec) = 6 bytes (short + ptr) */
    struct JumpVec *vectors = (struct JumpVec *)((UBYTE *)___library + ___funcOffset);
    
    /* Save old function pointer */
    APTR old_function = vectors->vec;
    
    DPRINTF (LOG_DEBUG, "_exec: SetFunction old function=0x%08lx\n", (ULONG)old_function);

    /* Set new function pointer */
    vectors->vec = (void *)___newFunction;

    Permit();

    /* Recalculate library checksum */
    SumLibrary(___library);

    DPRINTF (LOG_DEBUG, "_exec: SetFunction complete, returning old function=0x%08lx\n", (ULONG)old_function);

    return old_function;
}

void _exec_SumLibrary ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct Library * ___library  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: SumLibrary called, library=0x%08lx name='%s'\n",
             (ULONG)___library, STRORNULL(___library ? ___library->lib_Node.ln_Name : NULL));

    if (!___library)
        return;

    UBYTE oldflags;
    ULONG sum;

    Forbid();

    /* Only checksum if LIBF_SUMUSED is set and LIBF_SUMMING is not in progress */
    if ((___library->lib_Flags & LIBF_SUMUSED) && !(___library->lib_Flags & LIBF_SUMMING))
    {
        /* Loop while library is marked as changed */
        do
        {
            ULONG *lp;

            /* Memorize library flags */
            oldflags = ___library->lib_Flags;

            /* Mark summing in progress */
            ___library->lib_Flags |= LIBF_SUMMING;
            ___library->lib_Flags &= ~LIBF_CHANGED;

            /* Multitasking allowed during summing */
            Permit();

            /* Build checksum over jump table */
            sum = 0;
            /* Get start of jump table (before library base) */
            lp = (ULONG *)((UBYTE *)___library - ___library->lib_NegSize);
            /* Sum up all longs in the jump table area */
            while (lp < (ULONG *)___library)
                sum += *lp++;

            /* Summing complete, arbitrate again */
            Forbid();

            /* Remove summing flag */
            ___library->lib_Flags &= ~LIBF_SUMMING;

        } while (___library->lib_Flags & LIBF_CHANGED);

        /* Alert if checksum mismatch (library wasn't changed but sum differs) */
        if (!(oldflags & LIBF_CHANGED) && ___library->lib_Sum != sum)
        {
            LPRINTF (LOG_ERROR, "_exec: SumLibrary - checksum mismatch! lib=%s, expected=0x%08lx, actual=0x%08lx\n",
                     STRORNULL(___library->lib_Node.ln_Name), ___library->lib_Sum, sum);
            /* In real Amiga this would Alert(AT_DeadEnd|AN_LibChkSum) */
        }

        /* Set new checksum */
        ___library->lib_Sum = sum;

        DPRINTF (LOG_DEBUG, "_exec: SumLibrary computed checksum=0x%08lx\n", sum);
    }
    else
    {
        DPRINTF (LOG_DEBUG, "_exec: SumLibrary skipped (SUMUSED=%d, SUMMING=%d)\n",
                 !!(___library->lib_Flags & LIBF_SUMUSED), !!(___library->lib_Flags & LIBF_SUMMING));
    }

    Permit();
}

void _exec_AddDevice ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct Device * ___device  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: AddDevice called, device=0x%08lx name='%s'\n",
             (ULONG)___device, STRORNULL(___device ? ___device->dd_Library.lib_Node.ln_Name : NULL));

    if (!___device)
        return;

    /* Set device type */
    ___device->dd_Library.lib_Node.ln_Type = NT_DEVICE;
    /* Mark as changed so SumLibrary() will compute checksum */
    ___device->dd_Library.lib_Flags |= LIBF_CHANGED;

    /* Build checksum for device vectors */
    SumLibrary(&___device->dd_Library);

    /* Add the device to the system list (Enqueue sorts by priority) */
    Forbid();
    Enqueue(&SysBase->DeviceList, &___device->dd_Library.lib_Node);
    Permit();

    DPRINTF (LOG_DEBUG, "_exec: AddDevice complete\n");
}

void _exec_RemDevice ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct Device * ___device  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: RemDevice called, device=0x%08lx name='%s'\n",
             (ULONG)___device, STRORNULL(___device ? ___device->dd_Library.lib_Node.ln_Name : NULL));

    if (!___device)
        return;

    /* the same vector, and the same work, as with a library */
    _exec_RemLibrary (SysBase, &___device->dd_Library);

    DPRINTF (LOG_DEBUG, "_exec: RemDevice complete\n");
}

/* the name behind the last '/' or ':' of a path */
static const char *exec_file_part (const char *path)
{
    const char *part = path;

    for (; *path; path++)
        if (*path == '/' || *path == ':')
            part = path + 1;
    return part;
}

static struct Library *exec_find_loaded (struct List *list, const char *name);
static void exec_load (struct ExecBase *SysBase, struct List *list, const char *name, ULONG version);

/* What AmigaOS 3.1 leaves in the request in each case: probe exec/devlife.
 * *a0: what the device's Open left in A0 (see _exec_OpenDevice_regs) */
LONG _exec_OpenDevice ( register struct ExecBase  *SysBase    __asm("a6"),
                                        register CONST_STRPTR      devName    __asm("a0"),
                                        register ULONG             unit       __asm("d0"),
                                        register struct IORequest *ioRequest  __asm("a1"),
                                        register ULONG             flags      __asm("d1"),
                                        register APTR             *a0         __asm("a2"))
{
    struct Library *dev = NULL;

    DPRINTF (LOG_DEBUG, "_exec: OpenDevice() called, devName=%s, unit=%d\n", devName, unit);

    Forbid();

    if (devName && *devName)
    {
        dev = exec_find_loaded (&SysBase->DeviceList, (const char *)devName);
        if (!dev)
        {
            exec_load (SysBase, &SysBase->DeviceList, (const char *)devName, 0);
            dev = exec_find_loaded (&SysBase->DeviceList, (const char *)devName);
        }
    }

    ioRequest->io_Device = (struct Device *)dev;
    if (dev)
    {
        ioRequest->io_Unit = NULL;
        ioRequest->io_Error = 0;

        exec_call_open((APTR)((struct JumpVec *)dev)[-1].vec, dev, unit, flags, ioRequest, a0);

        if (ioRequest->io_Error)
            ioRequest->io_Device = NULL;
    }
    else
        ioRequest->io_Error = IOERR_OPENFAIL;

    Permit();

    if (!dev)
    {
        LPRINTF (LOG_ERROR, "_exec: OpenDevice: requested device %s was not found.\n", STRORNULL(devName));
        if (devName)
            emucall2 (EMU_CALL_LIBRARY, (ULONG)devName, 0);
    }

    return (LONG)(BYTE)(ioRequest->io_Error);
}

/* io_Device and io_Unit are left as the device's Close leaves them: NULL
 * mostly, -1 with timer, trackdisk and audio.device (probe exec/closedev) */
void _exec_CloseDevice ( register struct ExecBase  *SysBase   __asm("a6"),
                                         register struct IORequest *ioRequest __asm("a1"))
{
    struct Library *dev = (struct Library *)ioRequest->io_Device;

    DPRINTF (LOG_DEBUG, "_exec: CloseDevice() called.\n");

    /* tolerate a second CloseDevice() of a request a device set to -1 */
    if (dev && dev != (struct Library *)-1)
        exec_close (SysBase, dev, ioRequest);
}

LONG _exec_DoIO ( register struct ExecBase  *SysBase    __asm("a6"),
                                  register struct IORequest *ioRequest  __asm("a1"),
                                  register ULONG d0in __asm("d0"),
                                  register ULONG d1in __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_exec: DoIO() called, ioRequest=0x%08lx, command: %d\n", ioRequest, ioRequest->io_Command);

    if (!ioRequest || !ioRequest->io_Device)
        return (LONG)(BYTE)(-1);

    ioRequest->io_Flags                   = IOF_QUICK;
    /*
     * Mark the request as pending before calling BeginIO().
     * If the device completes asynchronously it will ReplyMsg() the
     * request, changing ln_Type to NT_REPLYMSG. WaitIO() relies on
     * this transition to block correctly.
     */
    ioRequest->io_Message.mn_Node.ln_Type = NT_MESSAGE;

    struct JumpVec *jv = &(((struct JumpVec *)(ioRequest->io_Device))[-5]);
    devBeginIOFn_t beginiofn = jv->vec;

    /* BeginIO() gets the caller's D0/D1 (AmigaOS 3.1: gameport.device
     * answers the standard commands with D0's low byte, probe exec/gpstd) */
    exec_call_vector((APTR)beginiofn, &ioRequest->io_Device->dd_Library, d0in, d1in, ioRequest);

    if (! (ioRequest->io_Flags & IOF_QUICK))
        WaitIO(ioRequest);

    return (LONG)(BYTE)(ioRequest->io_Error);
}

/*
 * SendIO - Send an I/O request asynchronously
 *
 * Starts an I/O operation without waiting for completion.
 * The I/O request's reply port will receive a message when done.
 */
void _exec_SendIO ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct IORequest * ___ioRequest  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: SendIO called, ioRequest=0x%08lx, command=%d\n",
             ___ioRequest, ___ioRequest ? ___ioRequest->io_Command : -1);

    if (!___ioRequest || !___ioRequest->io_Device)
        return;

    /* Clear all flags - don't set quick bit for async I/O. */
    ___ioRequest->io_Flags = 0;

    /* Mark the request as pending until the device replies it. */
    ___ioRequest->io_Message.mn_Node.ln_Type = NT_MESSAGE;

    /* Call the device's BeginIO vector */
    struct JumpVec *jv = &(((struct JumpVec *)(___ioRequest->io_Device))[-5]);
    devBeginIOFn_t beginiofn = jv->vec;

    exec_call_vector((APTR)beginiofn, &___ioRequest->io_Device->dd_Library, 0, 0, ___ioRequest);
}

/*
 * CheckIO - Check if an I/O request has completed
 *
 * Returns:
 *   NULL if the I/O is still in progress
 *   Pointer to the IORequest if completed (even if with error)
 */
struct IORequest * _exec_CheckIO ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct IORequest * ___ioRequest  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: CheckIO called, ioRequest=0x%08lx\n", ___ioRequest);

    if (!___ioRequest)
        return NULL;

    /*
     * Check if the request has been replied to.
     * When a device completes an I/O, it calls ReplyMsg() which sets
     * the node type to NT_REPLYMSG.
     *
     * Also check IOF_QUICK - if set, the operation completed synchronously
     * in BeginIO and there's no reply message.
     */
    if (___ioRequest->io_Flags & IOF_QUICK)
    {
        /* Quick I/O completed synchronously */
        return ___ioRequest;
    }

    if (___ioRequest->io_Message.mn_Node.ln_Type == NT_REPLYMSG)
    {
        /* I/O has been replied */
        return ___ioRequest;
    }

    /* Still in progress */
    return NULL;
}

/*
 * WaitIO - Wait for an I/O request to complete
 *
 * Waits for the I/O to complete and removes it from the reply port.
 * Returns the io_Error field.
 */
LONG _exec_WaitIO ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct IORequest * ___ioRequest  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: WaitIO called, ioRequest=0x%08lx\n", ___ioRequest);

    if (!___ioRequest)
        return (LONG)(BYTE)(IOERR_BADADDRESS);

    struct Message *msg = &___ioRequest->io_Message;

    /* exec.doc WaitIO(): a quick request never went to the reply port.
     * Otherwise sleep on the port's signal until the device has replied
     * the request (ln_Type turns NT_REPLYMSG).  The port may also receive
     * other messages, so the request itself is checked after every wake-up
     * instead of using WaitPort(). */
    while (!(___ioRequest->io_Flags & IOF_QUICK) && msg->mn_Node.ln_Type == NT_MESSAGE)
        Wait(1UL << msg->mn_ReplyPort->mp_SigBit);

    /* a replied request is still queued at the reply port: take it out */
    if (msg->mn_Node.ln_Type == NT_REPLYMSG)
    {
        Disable();
        Remove(&msg->mn_Node);
        Enable();
    }

    DPRINTF (LOG_DEBUG, "_exec: WaitIO returning error=%d\n", ___ioRequest->io_Error);
    return (LONG)(BYTE)(___ioRequest->io_Error);
}

/*
 * AbortIO - Attempt to abort an in-progress I/O request
 *
 * Calls the device's AbortIO vector to try to cancel the request.
 * The device may or may not support aborting.
 *
 * Returns 0 if abort succeeded, non-zero error code otherwise.
 */
LONG _exec_AbortIO ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct IORequest * ___ioRequest  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: AbortIO called, ioRequest=0x%08lx\n", ___ioRequest);

    if (!___ioRequest || !___ioRequest->io_Device)
        return IOERR_BADADDRESS;

    /* If already completed, nothing to abort */
    if ((___ioRequest->io_Flags & IOF_QUICK) ||
        (___ioRequest->io_Message.mn_Node.ln_Type == NT_REPLYMSG))
    {
        return 0;
    }

    /*
     * Call the device's AbortIO vector (LVO -36, entry index 6)
     * Note: Not all devices implement AbortIO meaningfully
     */
    struct JumpVec *jv = &(((struct JumpVec *)(___ioRequest->io_Device))[-6]);
    devAbortIOFn_t abortfn = (devAbortIOFn_t)jv->vec;

    if (abortfn)
    {
        return (LONG)exec_call_vector((APTR)abortfn, &___ioRequest->io_Device->dd_Library, 0, 0, ___ioRequest);
    }

    return 0;
}

void _exec_AddResource ( register struct ExecBase * SysBase __asm("a6"),
                                                        register APTR ___resource  __asm("a1"))
{
    struct Node *res_node = (struct Node *)___resource;
    
    DPRINTF (LOG_DEBUG, "_exec: AddResource called, resource=0x%08lx name='%s'\n",
             (ULONG)___resource, STRORNULL(res_node ? res_node->ln_Name : NULL));

    if (!___resource)
        return;

    /* AmigaOS 3.1 leaves ln_Type to the caller (reference-verified). */
    /* Add the resource to the system list (Enqueue sorts by priority) */
    Forbid();
    Enqueue(&SysBase->ResourceList, res_node);
    Permit();

    DPRINTF (LOG_DEBUG, "_exec: AddResource complete\n");
}

void _exec_RemResource ( register struct ExecBase * SysBase __asm("a6"),
                                                        register APTR ___resource  __asm("a1"))
{
    struct Node *res_node = (struct Node *)___resource;
    
    DPRINTF (LOG_DEBUG, "_exec: RemResource called, resource=0x%08lx name='%s'\n",
             (ULONG)___resource, STRORNULL(res_node ? res_node->ln_Name : NULL));

    if (!___resource)
        return;

    /* Remove the resource from the system list */
    Forbid();
    Remove(res_node);
    Permit();

    DPRINTF (LOG_DEBUG, "_exec: RemResource complete\n");
}

APTR _exec_OpenResource ( register struct ExecBase * SysBase __asm("a6"),
                                                        register CONST_STRPTR ___resName  __asm("a1"))
{
    /* Phase 31: Implement basic OpenResource functionality */
    LPRINTF (LOG_DEBUG, "_exec: OpenResource(\"%s\")\n", (const char *)___resName);
    
    /* Search the resource list for the requested resource */
    for (struct Node *node = SysBase->ResourceList.lh_Head; node->ln_Succ != NULL; node = node->ln_Succ)
    {
        if (strcmp((const char *)node->ln_Name, (const char *)___resName) == 0)
        {
            LPRINTF (LOG_DEBUG, "_exec: OpenResource found %s\n", (const char *)___resName);
            return (APTR)node;
        }
    }
    
    LPRINTF (LOG_DEBUG, "_exec: OpenResource: %s not found\n", (const char *)___resName);
    return NULL;
}

/*
 * RawDoFmt - Core formatting engine for Printf, etc.
 *
 * Behaviour of AmigaOS 3.1 (with locale.library running, as on every
 * booted Workbench), established by Tests/Probes/exec/rawdofmt on the
 * reference machine (Phase 222a):
 *
 *   %[n$][flags][width][.limit][l...]conv
 *
 *   flags   any sequence of '-' (left-justify) and '0' (pad with '0')
 *   width   decimal minimum field width
 *   .limit  maximum field length; it truncates every conversion, numbers
 *           included ("%.3d" of 32767 -> "327").  '.' without digits
 *           sets no limit
 *   l       LONG argument (repeatable); otherwise d/u/x/c take a WORD
 *   conv    d D (signed), u U (unsigned; D and U group the digits as the
 *           default locale says, probe exec/rdflocale), x (upper-case hex!), X (lower-
 *           case hex!), c (character, may be NUL), s (C string, NULL ->
 *           ""), b (BSTR); any other character is printed by itself,
 *           without the '%' and without padding; NUL ends the format
 *   n$      positional argument (n >= 1).  A conversion without n$
 *           takes the current argument number and advances it; n$ sets
 *           it.  Argument n lives at the sum of the sizes of arguments
 *           1..n-1 (the size an argument was last given in the format;
 *           unused numbers occupy nothing).  "%$" and "%0$" print the '%'
 *           literally.
 *
 *   Zero padding a negative d/D conversion prints '-', the zeros, and
 *   then the (limited) field length starting after the sign, i.e. one
 *   character more: the terminating NUL of the number, or the next digit
 *   when the limit cut it ("%05ld" of -12 -> "-0012\0").
 *
 * The putChProc callback is called for each character with:
 *   D0 = character
 *   A3 = putChData
 *
 * Returns pointer to end of dataStream (past the last argument); dataStream + 2
 * when digits were grouped, as FormatString() of locale.library does.
 */

#define RDF_MAXARGS 64

/* locale.library, which stays in memory once it was loaded at the start */
static struct Library *g_locale_base;

/* the LVO: the caller's D2-D7 go on the stack, D1 points to them (the
 * registers the PutChProc sees) */
extern void _exec_RawDoFmt_Regs(void);
asm(".text\n\t.even\n"
    "__exec_RawDoFmt_Regs:\n\t"
    "movem.l d2-d7,-(sp)\n\t"
    "move.l sp,d1\n\t"
    "jsr __exec_RawDoFmt\n\t"
    "lea 24(sp),sp\n\t"
    "rts\n");

struct rdf_spec
{
    const UBYTE *next;      /* format position after the conversion   */
    UWORD        argnum;    /* 1-based argument number (0: none)       */
    UBYTE        conv;      /* conversion character (0: end of format) */
    UBYTE        isLong;
    UBYTE        leftAlign;
    UBYTE        zeroPad;
    UBYTE        literal;   /* "%$", "%0$": print '%' and resume after it */
    WORD         width;
    WORD         limit;     /* -1: none */
};

/* parse one conversion; fmt points behind the '%' */
static void rdf_parse(const UBYTE *fmt, UWORD *cur, struct rdf_spec *sp)
{
    const UBYTE *p = fmt;
    ULONG n = 0;
    BOOL digits = FALSE;

    sp->literal = 0;
    sp->argnum = 0;

    while (*p >= '0' && *p <= '9')
    {
        n = n * 10 + (*p++ - '0');
        digits = TRUE;
    }
    if (*p == '$')
    {
        if (!digits || n == 0)
        {
            sp->literal = 1;
            sp->next = fmt;
            sp->conv = '%';
            return;
        }
        *cur = (UWORD)(n > RDF_MAXARGS ? RDF_MAXARGS : n);
        sp->argnum = *cur;
        fmt = p + 1;
    }
    else
    {
        sp->argnum = (*cur)++;
        if (*cur > RDF_MAXARGS)
            *cur = RDF_MAXARGS;
    }

    p = fmt;
    sp->leftAlign = 0;
    sp->zeroPad = 0;
    while (*p == '-' || *p == '0')
    {
        if (*p == '-')
            sp->leftAlign = 1;
        else
            sp->zeroPad = 1;
        p++;
    }

    sp->width = 0;
    while (*p >= '0' && *p <= '9')
        sp->width = sp->width * 10 + (*p++ - '0');

    sp->limit = -1;
    if (*p == '.')
    {
        p++;
        if (*p >= '0' && *p <= '9')
        {
            sp->limit = 0;
            while (*p >= '0' && *p <= '9')
                sp->limit = sp->limit * 10 + (*p++ - '0');
        }
    }

    sp->isLong = 0;
    while (*p == 'l')
    {
        sp->isLong = 1;
        p++;
    }

    sp->conv = *p;
    sp->next = *p ? p + 1 : p;
}

/* argument size of a conversion, 0 if it takes none */
static UBYTE rdf_argsize(const struct rdf_spec *sp)
{
    switch (sp->conv)
    {
        case 'd': case 'D': case 'u': case 'U': case 'x': case 'X': case 'c':
            return sp->isLong ? 4 : 2;
        case 's': case 'b':
            return 4;
    }
    return 0;
}

APTR _exec_RawDoFmt ( register struct ExecBase * SysBase __asm("a6"),
                                                        register CONST_STRPTR ___formatString  __asm("a0"),
                                                        register const APTR ___dataStream  __asm("a1"),
                                                        register VOID (*___putChProc)()  __asm("a2"),
                                                        register APTR ___putChData  __asm("a3"),
                                                        register ULONG *___regs  __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_exec: RawDoFmt called fmt='%s', dataStream=0x%08lx\n",
             ___formatString, ___dataStream);

    const UBYTE *fmt;
    UBYTE sizes[RDF_MAXARGS + 1];
    UWORD offsets[RDF_MAXARGS + 1];
    UWORD cur, i, maxarg = 0, total = 0;
    BOOL grouped = FALSE;
    struct rdf_spec sp;

    /* Helper to output a character via putChProc.  The PutChProc sees
     * D2-D7 as it left them (they start as the caller's; probe
     * exec/rdfregs: 3.1 passes D3-D5 through), and nothing it does to
     * them, A2 or A4-A6 reaches RawDoFmt's own state (Fred Fish PhxAss
     * counts in D7) */
    #define PUT_CHAR(ch) do { \
        register UBYTE __ch __asm("d0") = (ch); \
        register APTR __data __asm("a3") = ___putChData; \
        register void (*__proc)() __asm("a2") = ___putChProc; \
        __asm volatile ( \
            "move.l %3,-(sp)\n\t" \
            "movem.l d2-d7/a2/a4-a6,-(sp)\n\t" \
            "move.l 40(sp),a0\n\t" \
            "movem.l (a0),d2-d7\n\t" \
            "jsr (a2)\n\t" \
            "move.l 40(sp),a0\n\t" \
            "movem.l d2-d7,(a0)\n\t" \
            "movem.l (sp)+,d2-d7/a2/a4-a6\n\t" \
            "addq.l #4,sp" \
            : "+a"(__data) \
            : "d"(__ch), "a"(__proc), "g"(___regs) \
            : "d1", "a0", "a1", "cc", "memory" \
        ); \
        ___putChData = __data; \
    } while(0)

    /* pass 1: the size of every argument (the last use decides) */
    for (i = 0; i <= RDF_MAXARGS; i++)
        sizes[i] = 0;
    cur = 1;
    fmt = (const UBYTE *)___formatString;
    while (*fmt)
    {
        if (*fmt++ != '%')
            continue;
        rdf_parse(fmt, &cur, &sp);
        fmt = sp.next;
        if (sp.literal || !sp.conv)
            continue;
        if (rdf_argsize(&sp))
        {
            sizes[sp.argnum] = rdf_argsize(&sp);
            if (sp.argnum > maxarg)
                maxarg = sp.argnum;
        }
    }
    for (i = 1; i <= RDF_MAXARGS; i++)
    {
        offsets[i] = total;
        if (i <= maxarg)
            total += sizes[i];
    }

    /* pass 2: format */
    cur = 1;
    fmt = (const UBYTE *)___formatString;
    while (*fmt)
    {
        if (*fmt != '%')
        {
            PUT_CHAR(*fmt++);
            continue;
        }
        rdf_parse(++fmt, &cur, &sp);
        fmt = sp.next;
        if (sp.literal)
        {
            PUT_CHAR('%');
            continue;
        }
        if (!sp.conv)
            break;

        const UBYTE *arg = (const UBYTE *)___dataStream + offsets[sp.argnum];
        char buf[96];               /* ten digits, nine separators of nine characters, a sign */
        const UBYTE *field = (const UBYTE *)buf;
        LONG len = 0;
        BOOL negative = FALSE;
        ULONG value = 0;

        switch (sp.conv)
        {
            case 'd': case 'D': case 'u': case 'U': case 'x': case 'X': case 'c':
                if (sp.isLong)
                    value = *(const ULONG *)arg;
                else if (sp.conv == 'd' || sp.conv == 'D')
                    value = (ULONG)(LONG)*(const WORD *)arg;
                else
                    value = *(const UWORD *)arg;
                break;
        }

        switch (sp.conv)
        {
            case 'd': case 'D': case 'u': case 'U':
            {
                const struct LxaLocaleBase *lb = (const struct LxaLocaleBase *)g_locale_base;
                BOOL group = (sp.conv == 'D' || sp.conv == 'U') && lb && lb->magic == LXA_LOCALEBASE_MAGIC;
                char *start = buf + sizeof(buf) - 1;

                *start = 0;
                if ((sp.conv == 'd' || sp.conv == 'D') && (LONG)value < 0)
                {
                    negative = TRUE;
                    value = (ULONG)(-(LONG)value);
                }
                if (group)
                    Forbid();       /* IPrefs may put another locale in its place */
                grouped |= lxa_group_digits(group ? lb->def : NULL, value, &start);
                if (group)
                    Permit();
                if (negative)
                    *--start = '-';
                len = buf + sizeof(buf) - 1 - start;
                field = (const UBYTE *)start;
                break;
            }
            case 'x': case 'X':
            {
                const char *hex = sp.conv == 'X' ? "0123456789abcdef" : "0123456789ABCDEF";
                char tmp[8];
                int n = 0;
                do
                {
                    tmp[n++] = hex[value & 15];
                    value >>= 4;
                } while (value);
                while (n)
                    buf[len++] = tmp[--n];
                buf[len] = 0;
                break;
            }
            case 'c':
                buf[0] = (char)value;
                buf[1] = 0;
                len = 1;
                break;
            case 's':
                field = *(const UBYTE * const *)arg;
                if (!field)
                    field = (const UBYTE *)"";
                while (field[len])
                    len++;
                break;
            case 'b':
            {
                BPTR b = *(const BPTR *)arg;
                const UBYTE *bs = (const UBYTE *)BADDR(b);
                if (bs)
                {
                    len = bs[0];
                    field = bs + 1;
                }
                else
                    field = (const UBYTE *)"";
                break;
            }
            default:
                /* unknown conversion: the character itself, no padding */
                PUT_CHAR(sp.conv);
                continue;
        }

        if (sp.limit >= 0 && len > sp.limit)
            len = sp.limit;

        if (sp.width > len && !sp.leftAlign)
        {
            WORD pad = sp.width - len;
            if (sp.zeroPad && negative)
            {
                PUT_CHAR('-');
                while (pad--)
                    PUT_CHAR('0');
                field++;            /* sic: still len characters (3.1) */
            }
            else
            {
                UBYTE pc = sp.zeroPad ? '0' : ' ';
                while (pad--)
                    PUT_CHAR(pc);
            }
        }

        for (LONG k = 0; k < len; k++)
            PUT_CHAR(field[k]);

        if (sp.leftAlign)
        {
            LONG pad = sp.width - len;
            while (pad-- > 0)
                PUT_CHAR(' ');
        }
    }

    /* Output terminating NUL */
    PUT_CHAR('\0');

    #undef PUT_CHAR

    DPRINTF (LOG_DEBUG, "_exec: RawDoFmt done, data used=%ld\n", (LONG)total);
    return (APTR)((UBYTE *)___dataStream + (grouped ? 2 : total));
}

ULONG exec_GetCC ( register struct ExecBase * SysBase __asm("a6"));

/* `move.w sr,<ea>` is privileged on the 68010 and later; exec uses
 * `move.w ccr,d0` there (probe exec/getcc - Fish CanDo decks call GetCC()
 * from user mode).  Encoded by hand: the ROM is assembled for the 68000. */
asm(
"_exec_GetCC:                    \n"
"       .short      0x42c0       \n"   /* move.w ccr,d0 */
"       rts                      \n");

ULONG _exec_TypeOfMem ( register struct ExecBase * SysBase __asm("a6"),
                                                        register const APTR ___address  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: TypeOfMem called, address=0x%08lx\n", ___address);

    if (!___address)
        return 0;

    Forbid();

    ULONG result = 0;

    /* Walk through all memory headers to find which region contains this address */
    for (struct Node *node = SysBase->MemList.lh_Head; node->ln_Succ != NULL; node = node->ln_Succ)
    {
        struct MemHeader *mh = (struct MemHeader *)node;

        /* Check if address falls within this memory region */
        if (___address >= mh->mh_Lower && ___address < mh->mh_Upper)
        {
            result = mh->mh_Attributes;
            break;
        }
    }

    Permit();

    DPRINTF (LOG_DEBUG, "_exec: TypeOfMem returning 0x%08lx\n", result);
    return result;
}

ULONG _exec_Procure ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct SignalSemaphore * ___sigSem  __asm("a0"),
                                                        register struct SemaphoreMessage * ___bidMsg  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: Procure called, sigSem=0x%08lx, bidMsg=0x%08lx\n",
             (ULONG)___sigSem, (ULONG)___bidMsg);

    if (!___sigSem || !___bidMsg)
        return 0;

    /* Prepare the message */
    ___bidMsg->ssm_Message.mn_Length = sizeof(struct SemaphoreMessage);

    /* Determine if this is a shared semaphore request */
    if ((ULONG)(___bidMsg->ssm_Message.mn_Node.ln_Name) == SM_SHARED)
        ___bidMsg->ssm_Semaphore = NULL;
    else
        ___bidMsg->ssm_Semaphore = (struct SignalSemaphore *)FindTask(NULL);

    Forbid();

    ___sigSem->ss_QueueCount++;
    
    /* Check if semaphore is free */
    if (___sigSem->ss_QueueCount == 0)
    {
        /* Free - claim it */
        ___sigSem->ss_Owner = (struct Task *)___bidMsg->ssm_Semaphore;
        ___sigSem->ss_NestCount++;
        ___bidMsg->ssm_Semaphore = ___sigSem;
        ReplyMsg(&___bidMsg->ssm_Message);
    }
    /* Check if we already own it */
    else if (___sigSem->ss_Owner == (struct Task *)___bidMsg->ssm_Semaphore && !LXA_LOCK_KEPT(___sigSem))
    {
        /* We own it - increment nest count */
        ___sigSem->ss_NestCount++;
        ___bidMsg->ssm_Semaphore = ___sigSem;
        ReplyMsg(&___bidMsg->ssm_Message);
    }
    /* Owned by someone else - add to wait queue */
    else
    {
        struct SemaphoreRequest *sr = (struct SemaphoreRequest *)___bidMsg;
        if (___bidMsg->ssm_Semaphore != NULL)
            sr->sr_Waiter = NULL;
        else
            sr->sr_Waiter = (APTR)SM_SHARED;
        
        AddTail((struct List *)&___sigSem->ss_WaitQueue, (struct Node *)___bidMsg);
    }

    Permit();

    DPRINTF (LOG_DEBUG, "_exec: Procure complete\n");
    return 0;
}

void _exec_Vacate ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct SignalSemaphore * ___sigSem  __asm("a0"),
                                                        register struct SemaphoreMessage * ___bidMsg  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: Vacate called, sigSem=0x%08lx, bidMsg=0x%08lx\n",
             (ULONG)___sigSem, (ULONG)___bidMsg);

    if (!___sigSem || !___bidMsg)
        return;

    Forbid();
    ___bidMsg->ssm_Semaphore = NULL;

    /* Check if request is still in the wait queue (not yet granted) */
    for (struct MinNode *node = ___sigSem->ss_WaitQueue.mlh_Head;
         node->mln_Succ;
         node = node->mln_Succ)
    {
        if ((struct MinNode *)___bidMsg == node)
        {
            /* Found it - remove from queue */
            Remove(&___bidMsg->ssm_Message.mn_Node);
            ___sigSem->ss_QueueCount--;
            ReplyMsg(&___bidMsg->ssm_Message);
            Permit();
            DPRINTF (LOG_DEBUG, "_exec: Vacate complete (removed from queue)\n");
            return;
        }
    }

    /* Not in queue - must have been granted, so release the semaphore */
    ReleaseSemaphore(___sigSem);

    Permit();
    DPRINTF (LOG_DEBUG, "_exec: Vacate complete (released semaphore)\n");
}

/* A library or device in memory, by its name or the file part of it */
static struct Library *exec_find_loaded (struct List *list, const char *name)
{
    struct Library *lib = (struct Library *) FindName (list, (STRPTR)name);

    if (!lib)
    {
        /* a library loaded as "gadgets/colorwheel.gadget" is called
         * "colorwheel.gadget": AmigaOS 3.1 finds it again by the name's
         * file part (probes colorwheel/class, exec/devnames) */
        const char *part = exec_file_part (name);

        if (part != name && *part)
            lib = (struct Library *) FindName (list, (STRPTR)part);
    }
    return lib;
}

/* Open a library that is in memory; *found: it is there (the version may be
 * too old, or its Open vector may fail).  Called under Forbid(): lookup and
 * Open are one step, as on AmigaOS 3.1 (probe exec/liblife), nobody can
 * expunge the library in between. */
static struct Library *exec_open_loaded (struct ExecBase *SysBase, const char *name, ULONG version, BOOL *found)
{
    struct Library *lib = exec_find_loaded (&SysBase->LibList, name);

    *found = lib != NULL;
    if (lib)
    {
        /* AmigaOS 3.1 compares the versions as signed words: the high word
         * of the requested version is ignored and 0x8000.. 0xffff mean
         * "any" (tests/probes/exec/openlibver.c; Fred Fish AddPower asks
         * for version -1) */
        if ((WORD)lib->lib_Version < (WORD)version)
            lib = NULL;
        else
        {
            struct JumpVec *jv = &(((struct JumpVec *)(lib))[-1]);

            lib = (struct Library *)exec_call_vector (jv->vec, lib, version, 0, NULL);
        }
    }

    DPRINTF (LOG_DEBUG, "_exec: OpenLibrary done libName=%s, version=%ld -> lib=0x%08lx\n", name, version, lib);
    return lib;
}

static struct Resident *exec_find_romtag (BPTR segList)
{
    for (BPTR seg = segList; seg; seg = *((BPTR *)BADDR(seg)))
    {
        ULONG *hunk = BADDR(seg);
        ULONG size = hunk[-1];                          /* with its header, 8 bytes */
        UWORD *ptr = (UWORD *)(hunk + 1);
        UWORD *end = (UWORD *)((UBYTE *)ptr + size - 8);

        for (; ptr < end; ptr++)
            if (*ptr == RTC_MATCHWORD && ((struct Resident *)ptr)->rt_MatchTag == (struct Resident *)ptr)
                return (struct Resident *)ptr;
    }
    return NULL;
}

/* the length of the prefix (in lower case) if the name starts with it */
static int exec_prefix_len (const char *name, const char *prefix)
{
    int i;

    for (i = 0; prefix[i]; i++)
        if (name[i] != prefix[i] && (name[i] < 'A' || name[i] > 'Z' || name[i] + 32 != prefix[i]))
            return 0;
    return i;
}

/* LoadSeg() of the requested name with something before it */
static BPTR exec_load_file (struct LibLoad *load, const char *prefix, const char *name)
{
    strcpy (load->path, prefix);
    strcat (load->path, name);
    DPRINTF (LOG_DEBUG, "_exec: trying to load %s\n", load->path);
    return LoadSeg ((STRPTR)load->path);
}

static BPTR exec_load_library_file (struct LibLoad *load)
{
    const char *name = load->name;
    BPTR segList;
    int i;

    for (i = 0; name[i] && name[i] != ':'; i++)
        ;
    if (name[i])
    {
        LONG err;

        /* also PROGDIR:, ramlib has the opener's home directory (probes
         * exec/libtask, libcolon) */
        segList = exec_load_file (load, "", name);
        /* a volume that is not there: ask for it, unless the opener's
         * pr_WindowPtr forbids it (probe exec/libvolreq) */
        if (!segList && ((err = IoErr ()) == ERROR_DEVICE_NOT_MOUNTED || err == ERROR_NO_DISK))
        {
            BPTR lock = Lock ((STRPTR)name, SHARED_LOCK);

            if (lock)
            {
                UnLock (lock);
                segList = exec_load_file (load, "", name);
            }
        }
        return segList;
    }

    segList = exec_load_file (load, load->list == &SysBase->DeviceList ? "DEVS:" : "LIBS:", name);
    /* After LIBS: or DEVS: AmigaOS 3.1 tries the plain name, relative to the
     * opener's current directory (probe exec/libpath; Fish ParM SetMouse,
     * WhatIs For keep their library next to the program) */
    if (!segList)
        segList = exec_load_file (load, "", name);

    /* BOOPSI gadget classes ("gadgets/foo.gadget") may also be in the
     * GADGETS: assign: classes installed in Libs/gadgets and those in a
     * program's own Gadgets directory */
    i = exec_prefix_len (name, "gadgets/");
    if (!segList && i)
        segList = exec_load_file (load, "GADGETS:", name + i);
    return segList;
}

/* Load the library of a request and run its init routine, unless it came
 * into memory meanwhile: two openers share one load. */
static void exec_load_library (struct ExecBase *SysBase, struct LibLoad *load)
{
    const char *part = exec_file_part (load->name);
    struct Resident *res;
    BOOL loaded;
    BPTR segList;

    Forbid();
    loaded = FindName (load->list, (STRPTR)part) != NULL;
    Permit();
    if (loaded)
        return;

    segList = exec_load_library_file (load);
    if (!segList)
        return;

    /* AmigaOS 3.1 looks at the RomTag before it calls the init routine: a
     * library whose name is not spelled like the one asked for, or that is
     * too old, is unloaded (probes exec/disklibs, liblife).  It does not look
     * at rt_Type: a library asked for as a device goes into LibList, and the
     * opener gets nothing.  3.1 frees its code even so and crashes when it is
     * expunged; here it stays (test exec/libload). */
    res = exec_find_romtag (segList);
    if (!res)
        LPRINTF (LOG_ERROR, "_exec: no RomTag found in %s\n", load->path);
    else if (!res->rt_Name || strcmp (res->rt_Name, part) ||
             (WORD)res->rt_Version < (WORD)load->version)
        res = NULL;
    else if (load->list == &SysBase->DeviceList)
        emucall2 (EMU_CALL_DEVICE_FILE, (ULONG)load->path, segList);

    if (!res)
        UnLoadSeg (segList);
    else
    {
        SetIoErr (0);
        if (!InitResident (res, segList))
        {
            /* The library is looked up by name once its init routine has
             * run: AmigaOS 3.1 opens it even when the routine returns
             * something else than the base (probe exec/libinit; Fish
             * mmv8.library returns 1). */
            Forbid();
            loaded = FindName (load->list, (STRPTR)part) != NULL;
            Permit();
            if (!loaded)
                UnLoadSeg (segList);    /* it could not initialise */
        }
    }
}

/* The process "ramlib".  It sees the opener's directories and window, so
 * names resolve, and missing volumes are asked for, as for the opener. */
static void exec_ramlib (void)
{
    struct Process *me = (struct Process *)SysBase->ThisTask;

    Forbid();
    for (;;)
    {
        struct LibLoad *load = (struct LibLoad *)g_loads.lh_Head;

        while (load->node.ln_Succ && load->state != LOAD_QUEUED)
            load = (struct LibLoad *)load->node.ln_Succ;
        if (!load->node.ln_Succ)
        {
            Wait (SIGF_SINGLE);
            continue;
        }
        load->state = LOAD_RUNNING;
        me->pr_CurrentDir = load->currentDir;
        me->pr_HomeDir = load->homeDir;
        me->pr_WindowPtr = load->windowPtr;
        Permit();

        exec_load_library (SysBase, load);

        me->pr_CurrentDir = 0;
        me->pr_HomeDir = 0;
        me->pr_WindowPtr = NULL;
        Forbid();
        load->state = LOAD_DONE;
        if (load->opener)
            Signal (load->opener, SIGF_SINGLE);
        else
            exec_free_load (SysBase, load);
    }
}

/* Have a library or device loaded.  Called under Forbid(), which is broken
 * meanwhile; the caller then looks for it in the list. */
static void exec_load (struct ExecBase *SysBase, struct List *list, const char *name, ULONG version)
{
    struct Task *me = SysBase->ThisTask;
    struct Process *proc = me->tc_Node.ln_Type == NT_PROCESS ? (struct Process *)me : NULL;
    BOOL direct = !g_ramlib || proc == g_ramlib;
    ULONG len = strlen (name) + 1;
    ULONG size = sizeof (struct LibLoad) + LOAD_PREFIX_MAX + 2 * len;
    struct LibLoad *load;

    /* an init routine that opens its own library: it is not there yet */
    if (direct && exec_is_loading (exec_file_part (name), LOAD_RUNNING))
        return;
    load = AllocMem (size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!load)
        return;

    load->list = list;
    load->opener = me;
    load->size = size;
    load->version = version;
    load->path = load->name + len;
    strcpy (load->name, name);

    AddTail (&g_loads, &load->node);
    if (direct)
    {
        /* an init routine opens another library, or there is no ramlib yet */
        LONG ioErr = proc ? proc->pr_Result2 : 0;

        load->state = LOAD_RUNNING;
        Permit();
        exec_load_library (SysBase, load);
        if (proc)
            proc->pr_Result2 = ioErr;
        Forbid();
    }
    else
    {
        if (proc)
        {
            load->currentDir = proc->pr_CurrentDir;
            load->homeDir = proc->pr_HomeDir;
            load->windowPtr = proc->pr_WindowPtr;
        }
        Signal (&g_ramlib->pr_Task, SIGF_SINGLE);
        while (load->state != LOAD_DONE)
            Wait (SIGF_SINGLE);
        SetSignal (0, SIGF_SINGLE);
    }
    exec_free_load (SysBase, load);
}

struct Library * _exec_OpenLibrary ( register struct ExecBase *SysBase __asm("a6"),
                                                     register CONST_STRPTR     libName  __asm("a1"),
                                                     register ULONG            version  __asm("d0"))
{
    /* Validate library name - handle NULL or empty string gracefully */
    if (!libName || !*libName)
    {
        DPRINTF (LOG_DEBUG, "_exec: OpenLibrary called with NULL or empty library name - returning NULL\n");
        return NULL;
    }

    DPRINTF (LOG_DEBUG, "_exec: OpenLibrary called libName=%s, version=%ld\n", libName, version);

    BOOL found;
    struct Library *lib;

    Forbid();
    lib = exec_open_loaded (SysBase, (const char *)libName, version, &found);

    if (!found)
    {
        exec_load (SysBase, &SysBase->LibList, (const char *)libName, version);
        lib = exec_open_loaded (SysBase, (const char *)libName, version, &found);
        if (!lib)
            LPRINTF (LOG_ERROR, "_exec: OpenLibrary: *** ERROR: requested library %s was not found.\n", libName);
    }
    Permit();

    emucall2 (EMU_CALL_LIBRARY, (ULONG)libName, (ULONG)lib);
    return lib;
}

void _exec_InitSemaphore ( register struct ExecBase * SysBase __asm("a6"),
                                                         register struct SignalSemaphore * ___sigSem  __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_exec: InitSemaphore called, sigSem=0x%08lx\n", ___sigSem);

    if (!___sigSem)
        return;

    /* Clear list of wait messages */
    ___sigSem->ss_WaitQueue.mlh_Head     = (struct MinNode *)&___sigSem->ss_WaitQueue.mlh_Tail;
    ___sigSem->ss_WaitQueue.mlh_Tail     = NULL;
    ___sigSem->ss_WaitQueue.mlh_TailPred = (struct MinNode *)&___sigSem->ss_WaitQueue.mlh_Head;

    /* Set type of Semaphore */
    ___sigSem->ss_Link.ln_Type = NT_SIGNALSEM;

    /* Semaphore is currently unused */
    ___sigSem->ss_NestCount = 0;

    /* Semaphore has no owner yet */
    ___sigSem->ss_Owner = NULL;

    /* Semaphore has no queue */
    ___sigSem->ss_QueueCount = -1;
}

/* In Forbid(): counts the task, and TRUE when it has the semaphore now.  That may
 * be one that is kept (lxa_locks.c); a shared one has no owner. */
static __attribute__((noinline)) BOOL exec_semaphore_get(struct SignalSemaphore *sem, struct Task *me, ULONG shared)
{
    if (++sem->ss_QueueCount == 0)
        sem->ss_NestCount = 0;
    else if (sem->ss_Owner != me && (!shared || sem->ss_Owner || LXA_LOCK_KEPT(sem)) && !lxa_lock_passes(sem, me))
        return FALSE;
    if (sem->ss_NestCount++ == 0)
        sem->ss_Owner = shared ? NULL : me;
    return TRUE;
}

/* another task has it, or it is kept for one; in Forbid() */
static __attribute__((noinline)) void exec_semaphore_wait(struct SignalSemaphore *sem, struct Task *me, ULONG shared)
{
    struct LxaWait wait;

    wait.request.sr_Waiter = (struct Task *)((ULONG)me | shared);
    me->tc_SigRecvd &= ~SIGF_SINGLE;
    AddTail((struct List *)&sem->ss_WaitQueue, (struct Node *)&wait.request);
    lxa_lock_wait(&wait, sem);
    while (wait.request.sr_Link.mln_Succ)       /* it is on this stack */
        Wait(SIGF_SINGLE);
    lxa_lock_waited(&wait);
}

void _exec_ObtainSemaphore ( register struct ExecBase * SysBase __asm("a6"),
                                                         register struct SignalSemaphore * ___sigSem  __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_exec: ObtainSemaphore called, sigSem=0x%08lx\n", ___sigSem);

    if (!___sigSem)
        return;

    struct Task *ThisTask = SysBase->ThisTask;

    /* If there's no ThisTask, we're in single-threaded init code */
    if (!ThisTask)
        return;

    /* If task is being removed, don't wait */
    if (ThisTask->tc_State == TS_REMOVED)
        return;

    Forbid();
    if (!exec_semaphore_get(___sigSem, ThisTask, 0))
        exec_semaphore_wait(___sigSem, ThisTask, 0);
    Permit();
}

void _exec_ReleaseSemaphore ( register struct ExecBase * SysBase __asm("a6"),
                                                         register struct SignalSemaphore * ___sigSem  __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_exec: ReleaseSemaphore called, sigSem=0x%08lx\n", ___sigSem);

    if (!___sigSem)
        return;

    struct Task *ThisTask = SysBase->ThisTask;

    /* Skip if no task context */
    if (!ThisTask)
        return;

    if (ThisTask->tc_State == TS_REMOVED)
        return;

    Forbid();

    ___sigSem->ss_QueueCount--;
    if (--___sigSem->ss_NestCount == 0)
        lxa_lock_free(___sigSem);

    Permit();
}

ULONG _exec_AttemptSemaphore ( register struct ExecBase * SysBase __asm("a6"),
                                                         register struct SignalSemaphore * ___sigSem  __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_exec: AttemptSemaphore called, sigSem=0x%08lx\n", ___sigSem);

    if (!___sigSem)
        return FALSE;

    struct Task *ThisTask = SysBase->ThisTask;
    ULONG retval;

    /* If no task context, succeed */
    if (!ThisTask)
        return TRUE;

    Forbid();
    retval = exec_semaphore_get(___sigSem, ThisTask, 0);
    if (!retval)
        ___sigSem->ss_QueueCount--;
    Permit();

    return retval;
}

void _exec_ObtainSemaphoreList ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct List * ___sigSem  __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_exec: ObtainSemaphoreList called, list=0x%08lx\n", (ULONG)___sigSem);

    if (!___sigSem)
        return;

    struct SignalSemaphore *ss;
    struct Task *ThisTask = FindTask(NULL);
    WORD failedObtain = 0;

    Forbid();

    /* First pass - try to obtain all semaphores */
    for (struct Node *node = ___sigSem->lh_Head; node->ln_Succ; node = node->ln_Succ)
    {
        ss = (struct SignalSemaphore *)node;
        
        ss->ss_QueueCount++;
        if (ss->ss_QueueCount != 0)
        {
            /* Check if already owned by this task */
            if (ss->ss_Owner != ThisTask)
            {
                /* Locked by someone else - post a wait request */
                ss->ss_MultipleLink.sr_Waiter = ThisTask;
                AddTail((struct List *)&ss->ss_WaitQueue, (struct Node *)&ss->ss_MultipleLink);
                failedObtain++;
            }
            else
            {
                /* Already owned by us - increment nest count */
                ss->ss_NestCount++;
            }
        }
        else
        {
            /* Free - claim it */
            ss->ss_NestCount++;
            ss->ss_Owner = ThisTask;
        }
    }

    /* Second pass - wait for any semaphores we didn't get */
    if (failedObtain > 0)
        for (struct Node *node = ___sigSem->lh_Head; node->ln_Succ; node = node->ln_Succ)
        {
            struct LxaWait wait;

            ss = (struct SignalSemaphore *)node;
            if (ss->ss_Owner == ThisTask)
                continue;
            lxa_lock_wait(&wait, ss);
            while (ss->ss_Owner != ThisTask)
                Wait(SIGF_SINGLE);
            lxa_lock_waited(&wait);
        }

    Permit();
    DPRINTF (LOG_DEBUG, "_exec: ObtainSemaphoreList complete\n");
}

void _exec_ReleaseSemaphoreList ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct List * ___sigSem  __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_exec: ReleaseSemaphoreList called, list=0x%08lx\n", (ULONG)___sigSem);

    if (!___sigSem)
        return;

    /* Release all semaphores in the list */
    for (struct Node *node = ___sigSem->lh_Head; node->ln_Succ; node = node->ln_Succ)
    {
        struct SignalSemaphore *ss = (struct SignalSemaphore *)node;
        ReleaseSemaphore(ss);
    }

    DPRINTF (LOG_DEBUG, "_exec: ReleaseSemaphoreList complete\n");
}

/*
 * FindSemaphore - Find a named semaphore in the system list
 *
 * Returns the semaphore if found, NULL otherwise.
 */
struct SignalSemaphore * _exec_FindSemaphore ( register struct ExecBase * SysBase __asm("a6"),
                                                        register STRPTR ___name  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: FindSemaphore called, name=%s\n", ___name ? (char *)___name : "NULL");

    if (!___name)
        return NULL;

    Forbid();

    struct SignalSemaphore *sem = (struct SignalSemaphore *)FindName(&SysBase->SemaphoreList, (CONST_STRPTR)___name);

    Permit();

    DPRINTF (LOG_DEBUG, "_exec: FindSemaphore returning 0x%08lx\n", sem);
    return sem;
}

/*
 * AddSemaphore - Add a semaphore to the system's public semaphore list
 *
 * The semaphore must have been initialized with InitSemaphore() and
 * must have ss_Link.ln_Name set to the semaphore's name.
 */
void _exec_AddSemaphore ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct SignalSemaphore * ___sigSem  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: AddSemaphore called, sigSem=0x%08lx, name=%s\n",
             ___sigSem, ___sigSem && ___sigSem->ss_Link.ln_Name ? ___sigSem->ss_Link.ln_Name : "NULL");

    if (!___sigSem)
        return;

    InitSemaphore(___sigSem);

    Forbid();

    /* Add to the system semaphore list (sorted by priority via Enqueue) */
    Enqueue(&SysBase->SemaphoreList, &___sigSem->ss_Link);

    Permit();
}

/*
 * RemSemaphore - Remove a semaphore from the system's public semaphore list
 *
 * The semaphore should not be in use when removed.
 */
void _exec_RemSemaphore ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct SignalSemaphore * ___sigSem  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: RemSemaphore called, sigSem=0x%08lx\n", ___sigSem);

    if (!___sigSem)
        return;

    Forbid();

    /* Remove from the system semaphore list */
    Remove(&___sigSem->ss_Link);

    Permit();
}

ULONG _exec_SumKickData ( register struct ExecBase * SysBase __asm("a6"))
{
    ULONG checksum = 0;

    DPRINTF (LOG_DEBUG, "_exec: SumKickData called, KickTagPtr=0x%08lx KickMemPtr=0x%08lx\n",
             (ULONG)SysBase->KickTagPtr, (ULONG)SysBase->KickMemPtr);

#ifndef RESLIST_NEXT
#define RESLIST_NEXT 0x80000000UL
#endif

    if (SysBase->KickTagPtr)
    {
        ULONG *list = (ULONG *)SysBase->KickTagPtr;

        while (*list)
        {
            checksum += (ULONG)*list;

            if (*list & RESLIST_NEXT)
            {
                list = (ULONG *)((ULONG)*list & ~RESLIST_NEXT);
                continue;
            }

            list++;
        }
    }

    if (SysBase->KickMemPtr)
    {
        struct MemList *mem_list = (struct MemList *)SysBase->KickMemPtr;

        while (mem_list)
        {
            /* the 16-byte header (node + ml_NumEntries) and every MemEntry */
            ULONG n = 4 + 2 * (ULONG)mem_list->ml_NumEntries;
            ULONG *p = (ULONG *)mem_list;
            ULONG i;

            for (i = 0; i < n; i++)
                checksum += p[i];

            mem_list = (struct MemList *)mem_list->ml_Node.ln_Succ;
        }
    }

    /* AmigaOS 3.1 starts the sum at -1: an empty KickTag/KickMem state
     * yields 0xFFFFFFFF (reference-verified, Phase 220) */
    checksum--;

    DPRINTF (LOG_DEBUG, "_exec: SumKickData returning 0x%08lx\n", checksum);
    return checksum;
}

/* a region of memory from mh to end: its MemHeader, then whole blocks of 8 bytes */
static void exec_add_region (struct MemHeader *mh, ULONG end, BYTE pri,
                             const char *name, UWORD attrs)
{
    struct MemChunk *mc = (struct MemChunk *) ALIGN ((ULONG) (mh + 1), 8);

    end &= ~7;
    mc->mc_Next  = NULL;
    mc->mc_Bytes = end - (ULONG) mc;

    mh->mh_Node.ln_Type = NT_MEMORY;
    mh->mh_Node.ln_Pri  = pri;
    mh->mh_Node.ln_Name = (char *) name;
    mh->mh_Attributes   = attrs;
    mh->mh_First        = mc;
    mh->mh_Lower        = (APTR) mc;
    mh->mh_Upper        = (APTR) end;
    mh->mh_Free         = mc->mc_Bytes;
    Enqueue (&SysBase->MemList, &mh->mh_Node);
}

void _exec_AddMemList ( register struct ExecBase * SysBase __asm("a6"),
                                                        register ULONG ___size  __asm("d0"),
                                                        register ULONG ___attributes  __asm("d1"),
                                                        register LONG ___pri  __asm("d2"),
                                                        register APTR ___base  __asm("a0"),
                                                        register CONST_STRPTR ___name  __asm("a1"))
{
    ___pri = (LONG)(WORD)___pri; /* sign-extend: GCC m68k move.w workaround */

    DPRINTF (LOG_DEBUG, "_exec: AddMemList called, size=%ld, attributes=0x%08lx, pri=%ld, base=0x%08lx, name='%s'\n",
             ___size, ___attributes, ___pri, (ULONG)___base, STRORNULL(___name));

    /* the MemHeader is at the base, wherever that is (probe exec/memblocks) */
    struct MemHeader *mh = (struct MemHeader *)___base;
    ULONG end = (ULONG)___base + ___size;

    if (!mh || (end & ~7) <= ALIGN ((ULONG)(mh + 1), 8))
    {
        LPRINTF (LOG_ERROR, "_exec: AddMemList - invalid parameters\n");
        return;
    }

    Forbid();
    exec_add_region (mh, end, ___pri, (const char *)___name, ___attributes);
    Permit();
}

__attribute__((optimize("no-tree-loop-distribute-patterns")))
void _exec_CopyMem ( register struct ExecBase *SysBase __asm("a6"),
                                     register const APTR       source  __asm("a0"),
                                     register APTR             dest    __asm("a1"),
                                     register ULONG            size    __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_exec: CopyMem called source=0x%08lx, dest=0x%08lx, size=%d\n", source, dest, size);

    if (!size)
        return;

    if ((ULONG)dest < (ULONG)source || (ULONG)dest >= (ULONG)source + size)
    {
        const UBYTE *src = (const UBYTE *)source;
        UBYTE *dst = (UBYTE *)dest;

        /* Same word alignment: copy long words (4 bytes per move) */
        if (size >= 16 && !(((ULONG)src ^ (ULONG)dst) & 1))
        {
            const ULONG *ls;
            ULONG *ld;
            ULONG blocks;

            if ((ULONG)src & 1)
            {
                *dst++ = *src++;
                size--;
            }
            ls = (const ULONG *)src;
            ld = (ULONG *)dst;
            blocks = size >> 4;
            size &= 15;
            while (blocks--)
            {
                *ld++ = *ls++;
                *ld++ = *ls++;
                *ld++ = *ls++;
                *ld++ = *ls++;
            }
            src = (const UBYTE *)ls;
            dst = (UBYTE *)ld;
        }

        while (size--)
            *dst++ = *src++;
    }
    else
    {
        const UBYTE *src = (const UBYTE *)source + size;
        UBYTE *dst = (UBYTE *)dest + size;

        while (size--)
            *--dst = *--src;
    }
}

void _exec_CopyMemQuick ( register struct ExecBase * SysBase __asm("a6"),
                                                        register const APTR ___source  __asm("a0"),
                                                        register APTR ___dest  __asm("a1"),
                                                        register ULONG ___size  __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_exec: CopyMemQuick called source=0x%08lx, dest=0x%08lx, size=%ld\n",
             ___source, ___dest, ___size);

    if (!___size)
        return;

    /* CopyMemQuick requires longword-aligned addresses and size */
    /* Copy in longwords for speed */
    ULONG *src = (ULONG *)___source;
    ULONG *dst = (ULONG *)___dest;
    ULONG count = ___size >> 2;  /* Divide by 4 to get longword count */

    while (count--)
        *dst++ = *src++;
}

void _exec_CacheClearU ( register struct ExecBase * SysBase __asm("a6"))
{
    /*
     * CacheClearU() clears all CPU caches (user-callable version).
     * On lxa, there's no hardware cache to clear, so this is a no-op.
     */
    DPRINTF (LOG_DEBUG, "_exec: CacheClearU() (no-op)\n");
}

void _exec_CacheClearE ( register struct ExecBase * SysBase __asm("a6"),
                                                        register APTR ___address  __asm("a0"),
                                                        register ULONG ___length  __asm("d0"),
                                                        register ULONG ___caches  __asm("d1"))
{
    /*
     * CacheClearE() clears a specific memory range from caches.
     * On lxa, there's no hardware cache to clear, so this is a no-op.
     */
    DPRINTF (LOG_DEBUG, "_exec: CacheClearE() addr=0x%08lx len=%ld caches=0x%08lx (no-op)\n",
             (ULONG)___address, ___length, ___caches);
}

extern ULONG _exec_get_cacr (void);
extern void _exec_set_cacr (ULONG cacr);

ULONG _exec_CacheControl ( register struct ExecBase * SysBase __asm("a6"),
                                                        register ULONG ___cacheBits  __asm("d0"),
                                                        register ULONG ___cacheMask  __asm("d1"))
{
    /*
     * CacheControl(bits, mask): the bits selected by 'mask' are set to
     * 'bits', the previous state is returned.  The emulated CPU has no
     * caches to flush, so only the reported state is kept, per CPU model
     * (AttnFlags):
     *  - 68040 (AmigaOS 3.1 on the A4000/040 reference, Tests/Probes/exec/
     *    cache): only EnableI and EnableD can be changed; the state reads
     *    back EnableI|IBE and EnableD|DBE|CopyBack (the burst and copyback
     *    bits follow the cache enables); every other bit, including
     *    ClearI/ClearD (actions) and CopyBack itself, is ignored;
     *  - 68030: EnableI, FreezeI, IBE, EnableD, FreezeD, DBE and
     *    WriteAllocate are the CACR bits that stay set;
     *  - 68020: EnableI and FreezeI;
     *  - 68000/68010: no caches, always 0.
     */
    /* kept inverted against the boot state: ROM .bss starts out zero */
    static ULONG cache_flipped;
    const ULONG boot_state = CACRF_EnableI | CACRF_IBE | CACRF_EnableD | CACRF_DBE;
    ULONG cache_state;
    UWORD attn = SysBase->AttnFlags;
    ULONG stored, old, now;

    if (attn & AFF_68040)
        stored = CACRF_EnableI | CACRF_EnableD;
    else if (attn & AFF_68030)
        stored = CACRF_EnableI | CACRF_FreezeI | CACRF_IBE | CACRF_EnableD |
                 CACRF_FreezeD | CACRF_DBE | CACRF_WriteAllocate;
    else if (attn & AFF_68020)
        stored = CACRF_EnableI | CACRF_FreezeI;
    else
        stored = 0;

    Disable();
    if (attn & AFF_68040)
    {
        /* the 68040 keeps the two enables in its CACR (DE bit 31, IE bit 15) */
        ULONG cacr = _exec_get_cacr ();
        cache_state = ((cacr & 0x8000) ? CACRF_EnableI : 0) | ((cacr & 0x80000000) ? CACRF_EnableD : 0);
    }
    else
        cache_state = boot_state ^ cache_flipped;
    old = cache_state & stored;
    now = (old & ~___cacheMask) | (___cacheBits & ___cacheMask & stored);
    cache_state = (cache_state & ~stored) | now;
    if (attn & AFF_68040)
    {
        ULONG cacr = ((cache_state & CACRF_EnableI) ? 0x8000 : 0) | ((cache_state & CACRF_EnableD) ? 0x80000000 : 0);
        _exec_set_cacr (cacr);
    }
    else
        cache_flipped = cache_state ^ boot_state;
    Enable();

    if (attn & AFF_68040)
    {
        ULONG r = 0;
        if (old & CACRF_EnableI)
            r |= CACRF_EnableI | CACRF_IBE;
        if (old & CACRF_EnableD)
            r |= CACRF_EnableD | CACRF_DBE | CACRF_CopyBack;
        old = r;
    }

    DPRINTF (LOG_DEBUG, "_exec: CacheControl() bits=0x%08lx mask=0x%08lx -> old 0x%08lx\n",
             ___cacheBits, ___cacheMask, old);
    return old;
}

APTR _exec_CreateIORequest ( register struct ExecBase * SysBase __asm("a6"),
                                                        register const struct MsgPort * ___port  __asm("a0"),
                                                        register ULONG ___size  __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_exec: CreateIORequest() called, port=0x%08lx, size=%ld\n", ___port, ___size);

    struct IORequest *ret = NULL;

    /* A NULL ioReplyPort is legal but has no effect */
    if (___port == NULL)
        return NULL;

    /* Allocate the memory */
    ret = (struct IORequest *)AllocMem(___size, MEMF_PUBLIC|MEMF_CLEAR);

    if (ret != NULL)
    {
        /* Initialize it. */
        ret->io_Message.mn_ReplyPort = (struct MsgPort *)___port;
        /* AmigaOS 3.1 marks a fresh request as replied, so CheckIO()
         * and WaitIO() on a never-sent request return at once
         * (reference-verified, Tests/Probes/exec/libraries) */
        ret->io_Message.mn_Node.ln_Type = NT_REPLYMSG;

        /* This size is needed to free the memory at DeleteIORequest() time. */
        ret->io_Message.mn_Length = ___size;
    }

    DPRINTF (LOG_DEBUG, "_exec: CreateIORequest() returning 0x%08lx\n", ret);

    /* All done. */
    return ret;
}

void _exec_DeleteIORequest ( register struct ExecBase * SysBase __asm("a6"),
                                                        register APTR ___iorequest  __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_exec: DeleteIORequest() called, iorequest=0x%08lx\n", ___iorequest);

    if (___iorequest != NULL)
    {
        /* Just free the memory */
        FreeMem(___iorequest, ((struct Message *)___iorequest)->mn_Length);
    }
}

struct MsgPort * _exec_CreateMsgPort ( register struct ExecBase * SysBase __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_exec: CreateMsgPort() called\n");

    struct MsgPort *ret;

    /* Allocate memory for struct MsgPort */
    ret = (struct MsgPort *)AllocMem(sizeof(struct MsgPort), MEMF_PUBLIC|MEMF_CLEAR);
    if (ret != NULL)
    {
        BYTE sb;

        /* Allocate a signal bit */
        sb = AllocSignal(-1);
        if (sb != -1)
        {
            /* Initialize messageport structure */
            ret->mp_Node.ln_Type = NT_MSGPORT;
            ret->mp_Flags        = PA_SIGNAL;
            NEWLIST(&ret->mp_MsgList);

            /* Set signal bit. */
            ret->mp_SigBit = sb;

            /* Set task to send the signal to. */
            ret->mp_SigTask = SysBase->ThisTask;

            DPRINTF (LOG_DEBUG, "_exec: CreateMsgPort() returning 0x%08lx, sigbit=%d\n", ret, sb);

            /* Now the port is ready for use. */
            return ret;
        }

        /* Couldn't get the signal bit. Free the memory. */
        FreeMem(ret, sizeof(struct MsgPort));
    }

    DPRINTF (LOG_DEBUG, "_exec: CreateMsgPort() failed\n");

    /* function failed */
    return NULL;
}

void _exec_DeleteMsgPort ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct MsgPort * ___port  __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_exec: DeleteMsgPort() called, port=0x%08lx\n", ___port);

    /* Only if there is something to free */
    if (___port != NULL)
    {
        /* Free signal bit */
        FreeSignal(___port->mp_SigBit);

        /* And memory */
        FreeMem(___port, sizeof(struct MsgPort));
    }
}

/*
 * ObtainSemaphoreShared - Obtain a semaphore for shared (read) access
 *
 * Multiple tasks can hold a semaphore in shared mode simultaneously,
 * but shared mode is mutually exclusive with exclusive mode.
 *
 * Our simplified implementation: since we don't have multi-reader
 * tracking, we treat shared access as exclusive access.
 * This is correct (never allows data races) but less concurrent.
 */
void _exec_ObtainSemaphoreShared ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct SignalSemaphore * ___sigSem  __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_exec: ObtainSemaphoreShared called, sigSem=0x%08lx\n", ___sigSem);

    if (!___sigSem)
        return;

    struct Task *ThisTask = SysBase->ThisTask;

    if (!ThisTask)
        return;

    if (ThisTask->tc_State == TS_REMOVED)
        return;

    Forbid();
    if (!exec_semaphore_get(___sigSem, ThisTask, SM_SHARED))
        exec_semaphore_wait(___sigSem, ThisTask, SM_SHARED);
    Permit();
}

APTR _exec_AllocVec ( register struct ExecBase * SysBase        __asm("a6"),
                                      register ULONG             ___byteSize      __asm("d0"),
                                      register ULONG             ___requirements  __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_exec: AllocVec() called ___byteSize=%ld, ___requirements=0x%08lx\n", ___byteSize, ___requirements);

    if (!___byteSize)
        return NULL;

    ULONG *m = (ULONG*) AllocMem (___byteSize+4, ___requirements);
    if (!m)
        return NULL;

    *m++ = ___byteSize + 4;

    return m;
}

void _exec_FreeVec ( register struct ExecBase *SysBase     __asm("a6"),
                              register APTR             memoryBlock __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: FreeVec called, memoryBlock=0x%08lx\n", memoryBlock);

    if (!memoryBlock)
        return;

    memoryBlock -= 4;
    FreeMem (memoryBlock, *((ULONG *) memoryBlock));
}

/*
 * Memory pools (RKRM Exec "Memory Pools"): allocations up to the threshold
 * come from puddles - private MemHeaders managed with Allocate() and
 * Deallocate() - larger ones get a block of their own.  FreePooled()
 * returns memory to its puddle; a puddle that becomes completely free goes
 * back to the system, as does every large block.  (AmiBlitz3 allocates and
 * frees >100000 pooled blocks at startup.)
 */
struct PoolHeader
{
    struct MinList  ph_PuddleList;    /* puddles: struct PoolPuddle */
    struct MinList  ph_LargeList;     /* blocks above the threshold */
    ULONG           ph_Requirements;  /* MEMF_ flags of the pool */
    ULONG           ph_PuddleSize;    /* allocatable bytes of a puddle */
    ULONG           ph_ThreshSize;    /* larger requests get their own block */
};

struct PoolPuddle
{
    struct MemHeader pp_Header;       /* mh_Node links the puddle */
    ULONG            pp_AllocSize;    /* bytes allocated with AllocMem() */
    ULONG            pp_Pad;
};

struct PoolLarge
{
    struct MinNode  pl_Node;
    ULONG           pl_AllocSize;     /* bytes allocated with AllocMem() */
    ULONG           pl_Pad;
};

static void pool_newlist(struct MinList *l)
{
    l->mlh_Head     = (struct MinNode *)&l->mlh_Tail;
    l->mlh_Tail     = NULL;
    l->mlh_TailPred = (struct MinNode *)&l->mlh_Head;
}

APTR _exec_CreatePool ( register struct ExecBase * SysBase __asm("a6"),
                                                        register ULONG ___requirements  __asm("d0"),
                                                        register ULONG ___puddleSize  __asm("d1"),
                                                        register ULONG ___threshSize  __asm("d2"))
{
    DPRINTF (LOG_DEBUG, "_exec: CreatePool called requirements=0x%08lx, puddleSize=%ld, threshSize=%ld\n",
             ___requirements, ___puddleSize, ___threshSize);

    /* the threshold must not exceed the puddle size (autodoc) */
    if (___threshSize > ___puddleSize)
        return NULL;

    struct PoolHeader *pool = (struct PoolHeader *)AllocMem(sizeof(struct PoolHeader), MEMF_PUBLIC | MEMF_CLEAR);

    if (pool)
    {
        pool_newlist(&pool->ph_PuddleList);
        pool_newlist(&pool->ph_LargeList);
        pool->ph_Requirements = ___requirements;
        pool->ph_PuddleSize   = ALIGN(___puddleSize, MEM_BLOCKSIZE);
        pool->ph_ThreshSize   = ___threshSize;
    }

    return pool;
}

void _exec_DeletePool ( register struct ExecBase * SysBase __asm("a6"),
                                                        register APTR ___poolHeader  __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_exec: DeletePool called, poolHeader=0x%08lx\n", ___poolHeader);

    if (!___poolHeader)
        return;

    struct PoolHeader *pool = (struct PoolHeader *)___poolHeader;
    struct MinNode *n;

    while ((n = (struct MinNode *)RemHead((struct List *)&pool->ph_PuddleList)) != NULL)
        FreeMem(n, ((struct PoolPuddle *)n)->pp_AllocSize);
    while ((n = (struct MinNode *)RemHead((struct List *)&pool->ph_LargeList)) != NULL)
        FreeMem(n, ((struct PoolLarge *)n)->pl_AllocSize);

    FreeMem(pool, sizeof(struct PoolHeader));
}

APTR _exec_AllocPooled ( register struct ExecBase * SysBase __asm("a6"),
                                                        register APTR ___poolHeader  __asm("a0"),
                                                        register ULONG ___memSize  __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_exec: AllocPooled called, poolHeader=0x%08lx, memSize=%ld\n",
             ___poolHeader, ___memSize);

    if (!___poolHeader || !___memSize)
        return NULL;

    struct PoolHeader *pool = (struct PoolHeader *)___poolHeader;
    ULONG req = pool->ph_Requirements & ~MEMF_CLEAR;
    APTR mem = NULL;

    if (___memSize > pool->ph_ThreshSize)
    {
        ULONG total = sizeof(struct PoolLarge) + ___memSize;
        struct PoolLarge *large = (struct PoolLarge *)AllocMem(total, req);

        if (!large)
            return NULL;
        large->pl_AllocSize = total;
        AddHead((struct List *)&pool->ph_LargeList, (struct Node *)large);
        mem = (APTR)(large + 1);
    }
    else
    {
        ULONG size = ALIGN(___memSize, MEM_BLOCKSIZE);
        struct MinNode *node;

        for (node = pool->ph_PuddleList.mlh_Head; node->mln_Succ; node = node->mln_Succ)
        {
            struct MemHeader *mh = &((struct PoolPuddle *)node)->pp_Header;
            if (mh->mh_Free >= size && (mem = Allocate(mh, size)))
                break;
        }

        if (!mem)
        {
            ULONG psize = pool->ph_PuddleSize > size ? pool->ph_PuddleSize : size;
            ULONG total = sizeof(struct PoolPuddle) + psize;
            struct PoolPuddle *pp = (struct PoolPuddle *)AllocMem(total, req);
            struct MemHeader *mh;
            struct MemChunk *mc;

            if (!pp)
                return NULL;
            pp->pp_AllocSize = total;
            mh = &pp->pp_Header;
            mc = (struct MemChunk *)(pp + 1);
            mc->mc_Next  = NULL;
            mc->mc_Bytes = psize;
            mh->mh_Node.ln_Type = NT_MEMORY;
            mh->mh_Node.ln_Pri  = 0;
            mh->mh_Node.ln_Name = NULL;
            mh->mh_Attributes   = req;
            mh->mh_First        = mc;
            mh->mh_Lower        = (APTR)mc;
            mh->mh_Upper        = (APTR)((UBYTE *)mc + psize);
            mh->mh_Free         = psize;
            AddHead((struct List *)&pool->ph_PuddleList, (struct Node *)pp);
            mem = Allocate(mh, size);
        }
    }

    if (mem && (pool->ph_Requirements & MEMF_CLEAR))
        memset(mem, 0, ___memSize);

    DPRINTF (LOG_DEBUG, "_exec: AllocPooled returning 0x%08lx\n", mem);
    return mem;
}

void _exec_FreePooled ( register struct ExecBase * SysBase __asm("a6"),
                                                        register APTR ___poolHeader  __asm("a0"),
                                                        register APTR ___memory  __asm("a1"),
                                                        register ULONG ___memSize  __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_exec: FreePooled called, poolHeader=0x%08lx, memory=0x%08lx, memSize=%ld\n",
             ___poolHeader, ___memory, ___memSize);

    if (!___poolHeader || !___memory || !___memSize)
        return;

    struct PoolHeader *pool = (struct PoolHeader *)___poolHeader;
    struct MinNode *node;

    if (___memSize > pool->ph_ThreshSize)
    {
        struct PoolLarge *large = ((struct PoolLarge *)___memory) - 1;
        for (node = pool->ph_LargeList.mlh_Head; node->mln_Succ; node = node->mln_Succ)
        {
            if (node == &large->pl_Node)
            {
                Remove((struct Node *)node);
                FreeMem(large, large->pl_AllocSize);
                return;
            }
        }
        return;
    }

    for (node = pool->ph_PuddleList.mlh_Head; node->mln_Succ; node = node->mln_Succ)
    {
        struct PoolPuddle *pp = (struct PoolPuddle *)node;
        struct MemHeader *mh = &pp->pp_Header;

        if ((UBYTE *)___memory >= (UBYTE *)mh->mh_Lower && (UBYTE *)___memory < (UBYTE *)mh->mh_Upper)
        {
            Deallocate(mh, ___memory, ALIGN(___memSize, MEM_BLOCKSIZE));
            if (mh->mh_Free == (ULONG)((UBYTE *)mh->mh_Upper - (UBYTE *)mh->mh_Lower))
            {
                Remove((struct Node *)node);
                FreeMem(pp, pp->pp_AllocSize);
            }
            return;
        }
    }
}

/*
 * NewMinList - Initialize a MinList (Exec V45+)
 *
 * LVO: -828
 *
 * This is a simple function that was added in Exec V45 to initialize
 * a MinList. It's equivalent to using the NEWLIST macro.
 */
void _exec_NewMinList ( register struct ExecBase * SysBase __asm("a6"),
                        register struct MinList * ___list __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_exec: NewMinList called, list=0x%08lx\n", ___list);

    if (!___list)
        return;

    ___list->mlh_Head     = (struct MinNode *)&___list->mlh_Tail;
    ___list->mlh_Tail     = NULL;
    ___list->mlh_TailPred = (struct MinNode *)&___list->mlh_Head;
}

/*
 * AllocVecPooled - Allocate memory from a pool with size tracking
 *
 * LVO: -1014
 *
 * Like AllocVec, but allocates from a memory pool instead of the system.
 * The size is stored before the returned pointer so FreeVecPooled can free it.
 */
APTR _exec_AllocVecPooled ( register struct ExecBase * SysBase __asm("a6"),
                            register APTR ___poolHeader __asm("a0"),
                            register ULONG ___memSize __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_exec: AllocVecPooled called, poolHeader=0x%08lx, memSize=%ld\n",
             ___poolHeader, ___memSize);

    /* 0-sized allocation returns NULL (API guarantee) */
    if (!___memSize)
        return NULL;

    if (!___poolHeader)
        return NULL;

    /* Allocate extra space for the size header (sizeof(IPTR) = 4 bytes on m68k) */
    ULONG totalSize = ___memSize + sizeof(ULONG);

    ULONG *mem = (ULONG *)AllocPooled(___poolHeader, totalSize);

    if (mem)
    {
        /* Store the total size (including header) at the start */
        *mem++ = totalSize;
        DPRINTF (LOG_DEBUG, "_exec: AllocVecPooled returning 0x%08lx\n", mem);
    }

    return (APTR)mem;
}

/*
 * FreeVecPooled - Free memory allocated with AllocVecPooled
 *
 * LVO: -1020
 *
 * Frees memory previously allocated with AllocVecPooled.
 * The size is retrieved from the hidden header.
 */
void _exec_FreeVecPooled ( register struct ExecBase * SysBase __asm("a6"),
                           register APTR ___poolHeader __asm("a0"),
                           register APTR ___memory __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: FreeVecPooled called, poolHeader=0x%08lx, memory=0x%08lx\n",
             ___poolHeader, ___memory);

    if (!___memory)
        return;

    if (!___poolHeader)
        return;

    /* Retrieve the size from the header before the returned pointer */
    ULONG *real = (ULONG *)___memory;
    ULONG size = *--real;

    DPRINTF (LOG_DEBUG, "_exec: FreeVecPooled freeing %ld bytes at 0x%08lx\n", size, real);

    FreePooled(___poolHeader, real, size);
}

/*
 * AttemptSemaphoreShared - Try to obtain a semaphore for shared access without blocking
 *
 * Returns TRUE if the semaphore was obtained, FALSE otherwise.
 * Like ObtainSemaphoreShared, we implement this as exclusive access.
 */
ULONG _exec_AttemptSemaphoreShared ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct SignalSemaphore * ___sigSem  __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_exec: AttemptSemaphoreShared called, sigSem=0x%08lx\n", ___sigSem);

    if (!___sigSem)
        return FALSE;

    struct Task *ThisTask = SysBase->ThisTask;
    ULONG retval;

    if (!ThisTask)
        return TRUE;

    Forbid();
    retval = exec_semaphore_get(___sigSem, ThisTask, SM_SHARED);
    if (!retval)
        ___sigSem->ss_QueueCount--;
    Permit();

    return retval;
}

void _exec_ColdReboot ( register struct ExecBase * SysBase __asm("a6"))
{
    DPRINTF (LOG_WARNING, "_exec: ColdReboot() requested, stopping emulator for hosted reboot\n");
    emu_stop(0);
    while (1)
    {
    }
}

void exec_StackSwap ( register struct ExecBase        *SysBase   __asm("a6"),
                               register struct StackSwapStruct *newStack  __asm("a0"));

asm(
".set INTENA, 0xdff09a                                                                      \n"
"_exec_StackSwap:                                                                           \n"
"        move.l     276(a6), a1                     | ThisTask -> a1                        \n"
"        move.w     #0x04000, INTENA                | disable interrupts                    \n"
"        addq.b     #1, 294(A6)                     | IDNestCnt++                           \n"
"        /* swap stk_Upper */                                                               \n"
"        move.l     62(a1), d0                      | tc_SPUpper -> d0                      \n"
"        move.l     4(a0), 62(a1)                   | newStack->stk_Upper -> tc_SPUpper     \n"
"        move.l     d0, 4(a0)                       | d0 -> newStack->stk_Upper             \n"
"        /* swap stk_Lower */                                                               \n"
"        move.l     58(a1), d0                      | tc_SPLower -> d0                      \n"
"        move.l     0(a0), 58(a1)                   | newStack->stk_SPLower -> tc_SPLower   \n"
"        move.l     d0, 0(a0)                       | d0 -> newStack->stk_Lower             \n"
"                                                                                           \n"
"        move.l     8(a0), 54(a1)                   | newStack->stk_Pointer -> tc_SPReg     \n"
"                                                                                           \n"
"        /* actual stack swap */                                                            \n"
"        move.l     8(a0), a1                       | newStack->stk_Pointer -> a1           \n"
"        move.l     (sp)+, d0                       | old stack's return address -> d0      \n"
"        move.l     sp, 8(a0)                       | old stack -> newStack->stk_Pointer    \n"
"        move.l     d0, -(a1)                       | push return address onto new stack    \n"
"        move.l     a1, sp                          | and switch to it                      \n"
"        subq.b     #1, 294(A6)                     | IDNestCnt--                           \n"
"        bge.s      1f                              | >=0 ?                                 \n"
"        move.w     #0x0c000, INTENA                | enable                                \n"
"1:      rts                                        | done                                  \n"
);


APTR _exec_CachePreDMA ( register struct ExecBase * SysBase __asm("a6"),
                                                        register const APTR ___address  __asm("a0"),
                                                        register ULONG * ___length  __asm("a1"),
                                                        register ULONG ___flags  __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_exec: CachePreDMA() addr=0x%08lx len=0x%08lx flags=0x%08lx\n",
             (ULONG)___address, (ULONG)___length, ___flags);
    return (APTR)___address;
}

void _exec_CachePostDMA ( register struct ExecBase * SysBase __asm("a6"),
                                                        register const APTR ___address  __asm("a0"),
                                                        register ULONG * ___length  __asm("a1"),
                                                        register ULONG ___flags  __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_exec: CachePostDMA() addr=0x%08lx len=0x%08lx flags=0x%08lx\n",
             (ULONG)___address, (ULONG)___length, ___flags);
}

void _exec_AddMemHandler ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct Interrupt * ___memhand  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: AddMemHandler called, memhand=0x%08lx\n", (ULONG)___memhand);

    if (!___memhand)
        return;

    /* Memory handlers are Interrupt structures that get called when memory is low */
    /* Add to the MemHandlers list sorted by priority */
    Forbid();
    Enqueue((struct List *)&SysBase->ex_MemHandlers, (struct Node *)___memhand);
    Permit();

    DPRINTF (LOG_DEBUG, "_exec: AddMemHandler complete\n");
}

void _exec_RemMemHandler ( register struct ExecBase * SysBase __asm("a6"),
                                                        register struct Interrupt * ___memhand  __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_exec: RemMemHandler called, memhand=0x%08lx\n", (ULONG)___memhand);

    if (!___memhand)
        return;

    /* Remove from the MemHandlers list */
    Forbid();
    Remove((struct Node *)___memhand);
    Permit();

    DPRINTF (LOG_DEBUG, "_exec: RemMemHandler complete\n");
}

struct Library *registerBuiltInLib (ULONG dSize, struct Resident *romTAG)
{
    struct InitTable *initTab = romTAG->rt_Init;

    DPRINTF (LOG_DEBUG, "_exec: registerBuiltInLib dSize=%ld (unused), LibBaseSize=%ld, romTAG rt_Name=%s rt_IdString=%s\n",
             dSize, initTab->LibBaseSize, romTAG->rt_Name, romTAG->rt_IdString);

    /* Use LibBaseSize from the InitTable for the actual library base size.
     * The dSize parameter passed by the caller is often incorrect (e.g., sizeof(*LibBase) 
     * where LibBase is declared as struct Library* instead of the actual library type).
     * The 5th parameter (segList) is 0 for ROM-based libraries.
     */
    /* Phase 235: with LXA_OVERRIDE the library stays private to lxa's ROM
     * (the ROM keeps using it) and OpenLibrary() loads the user's binary */
    if (emucall1(EMU_CALL_LIB_OVERRIDDEN, (ULONG)romTAG->rt_Name))
    {
        LPRINTF (LOG_WARNING, "_exec: LXA_OVERRIDE: %s comes from LIBS: (diagnostic mode)\n", romTAG->rt_Name);
        return exec_register_resident_node(SysBase, NULL, romTAG, 0);
    }
    return exec_register_resident_node(SysBase, &SysBase->LibList, romTAG, 0);
}

struct Library *registerBuiltInDev (ULONG dSize, struct Resident *romTAG)
{
    struct InitTable *initTab = romTAG->rt_Init;

    DPRINTF (LOG_DEBUG, "_exec: registerBuiltInDev dSize=%ld (unused), LibBaseSize=%ld, romTAG rt_Name=%s rt_IdString=%s\n",
             dSize, initTab->LibBaseSize, romTAG->rt_Name, romTAG->rt_IdString);

    /* Use LibBaseSize from the InitTable for the actual device base size.
     * The 5th parameter (segList) is 0 for ROM-based devices.
     */
    return exec_register_resident_node(SysBase, &SysBase->DeviceList, romTAG, 0);
}

#if 0
static void _myTestTask(void)
{
    for (int i = 0; i<10000; i++)
    {
        DPRINTF (LOG_INFO, "_exec: test task iter SysBase->Elapsed=%d, SysBase->Quantum=%d\n", SysBase->Elapsed, SysBase->Quantum);
    }
    DPUTS (LOG_INFO, "_exec: test task done\n");
}
#endif

/*
 * Phase 238: the reference's Workbench screen carries LoadWB's backdrop
 * window (untitled, borderless, simple refresh, below the screen bar, the
 * active window at boot) - Fish ISAM uses GetScreenData()->FirstWindow as
 * its own window.  With LXA_WB_WINDOW=1 the harness opens the same window
 * from a "Workbench" process.  It is registered with the host, which keeps
 * it out of tree dumps and window counts (lxaprobe likewise ignores windows
 * that existed before RUN).
 */
static struct Task *wb_window_parent;

/*
 * The system tasks programs find by name (probe exec/systasks: AmigaOS 3.1
 * has an "input.device" task at priority 20 and a "ramlib" process at 0,
 * both waiting).  SnoopDos looks both up before it builds its window.  The
 * input.device task runs the input handler chain (lxa_dev_input.c), ramlib
 * loads the disk libraries (exec_ramlib()), the others only wait.
 */
extern void _input_device_task(void);

static void sys_wait_task(void)
{
    for (;;)
        Wait(SIGBREAKF_CTRL_C);
}

static void create_system_tasks(void)
{
    struct Task *t;

    /* input.device runs the input handler chain, Intuition's input
     * processing included (Phase 251): a large stack for rendering */
    if (!FindTask((STRPTR)"input.device") &&
        (t = U_createTask((STRPTR)"input.device", 20, (APTR)_input_device_task, 32768)))
        emucall1(EMU_CALL_SYSTEM_TASK, (ULONG)t);
    /* one trackdisk.device task per floppy drive, priority 5 (probe
     * exec/tdunits: two drives; Fred Fish NoClick2 looks for them) */
    if (!FindTask((STRPTR)"trackdisk.device"))
    {
        int i;
        for (i = 0; i < 2; i++)
            if ((t = U_createTask((STRPTR)"trackdisk.device", 5, (APTR)sys_wait_task, 4096)))
                emucall1(EMU_CALL_SYSTEM_TASK, (ULONG)t);
    }
}

/* AmigaOS 3.1's has 2048 bytes of stack; lxa's ROM functions need more */
#define RAMLIB_STACK 16384

static void create_ramlib(void)
{
    g_ramlib = CreateNewProcTags(NP_Entry, (ULONG)exec_ramlib, NP_Name, (ULONG)"ramlib",
                                 NP_Priority, 0, NP_StackSize, RAMLIB_STACK, NP_Input, 0,
                                 NP_Output, 0, NP_CloseInput, FALSE,
                                 NP_CloseOutput, FALSE, NP_CurrentDir, 0, NP_CopyVars, FALSE, TAG_DONE);
    if (g_ramlib)
        emucall1(EMU_CALL_SYSTEM_TASK, (ULONG)g_ramlib);
}

static void wb_window_task(void)
{
    struct Screen *scr = LockPubScreen((CONST_STRPTR)"Workbench");
    struct Window *w = NULL;

    if (scr)
    {
        WORD top = scr->BarHeight + 1;
        struct TagItem tags[] = {
            { WA_PubScreen,     (ULONG)scr },
            { WA_Left,          0 },
            { WA_Top,           top },
            { WA_Width,         scr->Width },
            { WA_Height,        scr->Height - top },
            { WA_Backdrop,      TRUE },
            { WA_Borderless,    TRUE },
            { WA_SimpleRefresh, TRUE },
            { WA_NoCareRefresh, TRUE },
            { WA_Activate,      TRUE },
            { WA_ReportMouse,   TRUE },
            { TAG_DONE,         0 }
        };
        w = OpenWindowTagList(NULL, tags);
        UnlockPubScreen(NULL, scr);
    }
    if (w)
        emucall1(EMU_CALL_WB_WINDOW, (ULONG)w);
    Signal(wb_window_parent, SIGBREAKF_CTRL_F);    /* window is open */
    Wait(SIGBREAKF_CTRL_C);
    if (w)
        CloseWindow(w);
}

typedef ULONG (*cliChildFn_t) ( register ULONG  arglen __asm("d0"),
                                register STRPTR args   __asm("a0"));
void _bootstrap(void)
{
    DPRINTF (LOG_INFO, "_exec: _bootstrap() called\n");

    // just for testing purposes add another task
    // FIXME: remove _createTask ("exec test task", 0, _myTestTask, 8192);

    // load our program

    char binfn[1024];
    emucall1 (EMU_CALL_LOADFILE, (ULONG) &binfn);
    DPRINTF (LOG_INFO, "_exec: _bootstrap(): loadfile: %s\n", binfn);

    OpenLibrary ((STRPTR)"dos.library", 0);
    OpenLibrary ((STRPTR)"utility.library", 0);
    create_ramlib ();

    /* the CPU support library stays open, as SetPatch leaves it on the
     * A4000/040 reference (probe exec/machine: 68040.library in LibList) */
    if (SysBase->AttnFlags & AFF_68040)
        OpenLibrary ((STRPTR)"68040.library", 0);

    /* locale.library is in memory once the AmigaOS 3.1 Startup-Sequence has
     * run (probe exec/bootlibs) and never leaves it */
    CloseLibrary (g_locale_base = OpenLibrary ((STRPTR)"locale.library", 0));

    /* Phase 236: install the preferences in ENV:Sys before the program
     * starts, as the AmigaOS Startup-Sequence does with C:IPrefs (without
     * ENV:Sys there is nothing to install) */
    {
        BPTR envsys = Lock ((STRPTR)"ENV:Sys", SHARED_LOCK);

        if (envsys)
        {
            BPTR iprefs;

            UnLock (envsys);
            iprefs = LoadSeg ((STRPTR)"C:IPrefs");
            if (iprefs)
            {
                RunCommand (iprefs, 16384, (STRPTR)"\n", 1);
                UnLoadSeg (iprefs);
            }
        }
    }

    /* the DosList (devices, volumes, assigns) for programs that walk
     * di_DevInfo without LockDosList() (Phase 237c: Fish ANIMBuild) */
    {
        struct DosLibrary *DOSBase = (struct DosLibrary *) OpenLibrary ((STRPTR)"dos.library", 0);
        if (DOSBase)
        {
            /* this process is CLI 1, and dos.library was there before it */
            struct RootNode *root = DOSBase->dl_Root;
            struct Process *me = U_getCurrentProcess();

            ((ULONG *)BADDR(root->rn_TaskArray))[me->pr_TaskNum] = (ULONG)&me->pr_MsgPort;
            LockDosList (LDF_READ | LDF_ALL);
            UnLockDosList (LDF_READ | LDF_ALL);
            CloseLibrary ((struct Library *)DOSBase);
        }
    }

    create_system_tasks ();

    if (emucall1 (EMU_CALL_WB_WINDOW, 0))
    {
        wb_window_parent = FindTask (NULL);
        SetSignal (0, SIGBREAKF_CTRL_F);
        /* the window is open before the program looks for it */
        if (CreateNewProcTags (NP_Entry, (ULONG)wb_window_task, NP_Name, (ULONG)"Workbench",
                               NP_StackSize, 8192, NP_Input, 0, NP_Output, 0, NP_CloseInput, FALSE,
                               NP_CloseOutput, FALSE, NP_CopyVars, FALSE, TAG_DONE))
            Wait (SIGBREAKF_CTRL_F);
    }

    BPTR segs = LoadSeg ((STRPTR)binfn);

    DPRINTF (LOG_INFO, "_exec: _bootstrap(): segs=0x%08lx\n", segs);

    if (!segs)
    {
        LPRINTF (LOG_ERROR, "_exec: _bootstrap(): failed to load %s\n", binfn);
        emu_stop(1);
    }

    /* PROGDIR: is the directory of the program.  Its current directory is
     * the one lxa was started in (Phase 276); in liblxa it is the program's
     * directory too, where many programs look for their files.
     */
    {
        char dirbuf[1024];
        int i, last_slash = -1, colon_pos = -1;
        BPTR homeLock = 0, startLock = 0;
        
        /* Copy path and find last slash and the volume's colon */
        for (i = 0; binfn[i] && i < 1023; i++) {
            dirbuf[i] = binfn[i];
            if (binfn[i] == '/') last_slash = i;
            if (binfn[i] == ':' && colon_pos < 0) colon_pos = i;
        }
        dirbuf[i] = '\0';
        
        /* For paths like SYS:subdir/program, last_slash gives us the dir.
         * For paths like SYS:program, colon_pos gives us the volume root.
         * For paths like /home/.../dir/program, last_slash gives us the dir.
         */
        int dir_end = last_slash;
        if (dir_end < 0 && colon_pos >= 0) {
            /* No slash found, but colon found: use volume root (e.g., "SYS:") */
            dir_end = colon_pos;  /* Include the colon */
        }
        
        if (dir_end >= 0) {
            /* Truncate at the split point to get directory.
             * For "SYS:Editor" with colon_pos=3, we want "SYS:"
             * For "SYS:dir/prog" with last_slash=7, we want "SYS:dir"
             * For "/home/path/prog" with last_slash=10, we want "/home/path"
             */
            if (dir_end == colon_pos) {
                dirbuf[dir_end + 1] = '\0';  /* Include the colon for volume root */
            } else {
                dirbuf[dir_end] = '\0';  /* Truncate at last slash */
            }
            DPRINTF (LOG_INFO, "_exec: _bootstrap(): setting current dir to: %s\n", dirbuf);
            
            homeLock = Lock((STRPTR)dirbuf, ACCESS_READ);
            if (homeLock) {
                U_getCurrentProcess()->pr_HomeDir = homeLock;
                DPRINTF (LOG_INFO, "_exec: _bootstrap(): home dir lock=0x%08lx\n", homeLock);
            } else {
                DPRINTF (LOG_WARNING, "_exec: _bootstrap(): failed to lock dir: %s\n", dirbuf);
            }
        }
        if (emucall1 (EMU_CALL_START_DIR, 0)) {
            startLock = Lock((STRPTR)"CWD:", ACCESS_READ);
            /* never another directory instead: that would be SYS: */
            if (!startLock)
                emucall1 (EMU_CALL_START_DIR, 1);
        } else if (homeLock)
            startLock = DupLock(homeLock);
        /* CurrentDir() also records the name in cli_SetName */
        if (startLock)
            CurrentDir(startLock);
    }

    /* the shell's local variables, as for a command run from a 3.1 CLI
     * (probe dos/procvar; Fred Fish ShellTimer reads "process") */
    {
        struct Process *me = U_getCurrentProcess();
        char num[12];
        int k = sizeof(num) - 1;
        ULONG n = me->pr_TaskNum;

        num[k] = 0;
        do {
            num[--k] = '0' + n % 10;
            n /= 10;
        } while (n && k > 0);
        SetVar((STRPTR)"process", (STRPTR)(num + k), -1, LV_VAR | GVF_LOCAL_ONLY);
        SetVar((STRPTR)"RC", (STRPTR)"0", -1, LV_VAR | GVF_LOCAL_ONLY);
        SetVar((STRPTR)"Result2", (STRPTR)"0", -1, LV_VAR | GVF_LOCAL_ONLY);
    }

    emucall0 (EMU_CALL_LOADED);

    /* The program's seglist goes into pr_SegList[3] (and cli_Module), as for
     * a command started by the 3.1 shell (tests/probes/dos/seglist.c).
     */
    {
        struct Process *me = U_getCurrentProcess();
        ((BPTR *)BADDR(me->pr_SegList))[3] = segs;

        /* Also set cli_Module if we have a CLI structure */
        if (me->pr_CLI) {
            struct CommandLineInterface *cli = (struct CommandLineInterface *)BADDR(me->pr_CLI);
            cli->cli_Module = segs;
            DPRINTF (LOG_DEBUG, "_exec: _bootstrap(): set cli_Module=0x%08lx on CLI 0x%08lx\n", segs, cli);
        }
    }

    // inject initPC pointing to our loaded code into our task's stack

    APTR initPC = BADDR(segs+1);
    DPRINTF (LOG_INFO, "_exec: _bootstrap(): initPC is 0x%08lx\n", initPC);
    U_hexdump (LOG_DEBUG, initPC, 32);

    /* Get command line arguments */
    char args_buf[4096];
    emucall1 (EMU_CALL_GETARGS, (ULONG) args_buf);
    int args_len = strlen(args_buf);
    /* the shell ends every argument line with '\n' */
    if (args_len == 0 || (args_buf[args_len - 1] != '\n' && args_len < (int)sizeof(args_buf) - 1)) {
        args_buf[args_len++] = '\n';
        args_buf[args_len] = '\0';
    }
    DPRINTF (LOG_INFO, "_exec: _bootstrap(): args='%s' len=%d\n", args_buf, args_len);

    /* Run the program as the 3.1 shell runs a command: RunCommand() gives
     * it a stack of its own with tc_SPLower/tc_SPUpper describing exactly
     * that stack and SP at its top (stack size at 4(sp) and in d2,
     * arguments in a0/d0 and d3/d4: tests/probes/dos/entryregs.c).
     * Programs paint or check their stack from tc_SPUpper downwards
     * (ADPro fills tc_SPLower .. tc_SPUpper-1024 with $ff at startup),
     * so the bootstrap's own locals must not sit on it. */
    ULONG rv;
    {
        struct Task *me = SysBase->ThisTask;
        /* the program runs on lxa's large bootstrap stack but is told the
         * CLI's default stack (cli_DefaultStack: 32768 bytes, what the
         * reference runner gives the programs it starts) */
        ULONG stacksize = (ULONG)me->tc_SPUpper - (ULONG)me->tc_SPLower;
        ULONG requested = emucall0(EMU_CALL_GETSTACK);    /* scenario `stack:` */
        extern void lxa_dos_set_next_command_stack(ULONG bytes);

        if (requested > stacksize)
            stacksize = requested;
        /* the program gets lxa's large stack but is told the 3.1 shell
         * default (cli_DefaultStack), as a command of a 3.1 shell would be */
        lxa_dos_set_next_command_stack(stacksize);
        if (((struct Process *)me)->pr_CLI) {
            struct CommandLineInterface *mycli = (struct CommandLineInterface *)BADDR(((struct Process *)me)->pr_CLI);
            /* a requested stack (scenario `stack:`) is what the STACK
             * command would have set: the CLI's default stack too */
            if (requested)
                mycli->cli_DefaultStack = (requested + 3) / 4;
            else if (mycli->cli_DefaultStack && mycli->cli_DefaultStack * 4 < stacksize)
                stacksize = mycli->cli_DefaultStack * 4;
        }
        /* RunCommand() also puts the arguments into Input()'s buffer and
         * sets pr_ReturnAddr */
        SetTaskPri(me, (LONG)emucall0(EMU_CALL_GETPRI));
        rv = RunCommand(segs, stacksize, (STRPTR)args_buf, args_len);
    }

    DPRINTF (LOG_DEBUG, "_exec: _bootstrap(): childfn() returned, rv=%ld\n", rv);
#if 0
    /* Dead code: alternate bootstrap approach using CreateNewProc (kept for reference) */
    //*((APTR*) SysBase->ThisTask->tc_SPReg) = initPC;

    DPRINTF (LOG_INFO, "_exec: about to launch a new process for %s ...\n", binfn);

    struct Process *child = CreateNewProcTags(NP_Seglist     , (ULONG) segs,
                                              NP_FreeSeglist , FALSE,
                                              NP_Input       , Input(),
                                              NP_Output      , Output(),
                                              NP_CloseInput  , FALSE,
                                              NP_CloseOutput , FALSE,
                                              NP_StackSize   , DEFAULT_STACKSIZE,
                                              NP_Name        , (ULONG) binfn,
                                              NP_CopyVars    , FALSE,
                                              NP_Cli         , TRUE,
                                              NP_Arguments   , (ULONG) "\n",
                                              TAG_DONE);

    DPRINTF (LOG_INFO, "_exec: new process for %s created: 0x%08lx\n", binfn, child);

    DPUTS (LOG_INFO, "_exec: _bootstrap() DONE -> endless loop\n");

    while (TRUE);
    //    DPRINTF (LOG_INFO, "bootstrap() loop, SysBase->TDNestCnt=%d\n", SysBase->TDNestCnt);
#endif

    /* like the shell after a command: buffered output is written */
    lxa_dos_flush_pending(DOSBase, ((struct Process *)SysBase->ThisTask)->pr_COS);

    DPRINTF (LOG_DEBUG, "_exec: _bootstrap(): calling emu_stop(%ld)...\n", rv);
    
    /*
     * CRITICAL: We cannot use emu_stop(rv) here because GCC may have cached 
     * the function pointer in the GOT (Global Offset Table) which could have 
     * been corrupted by the external program (e.g., BeckerText II).
     * 
     * The A5-relative access `movea.l (-$1404,A5), A0` loads a corrupted NULL
     * pointer if the external program wrote to that memory area.
     * 
     * Instead, we use direct inline assembly to emit the EMU_CALL_STOP
     * instruction sequence, bypassing the GOT entirely.
     */
    __asm__ __volatile__ (
        "move.l    %0, %%d0\n\t"   /* EMU_CALL_STOP = 2 */
        "move.l    %1, %%d1\n\t"   /* return value */
        EMU_CALL_INSTR
        : /* no outputs */
        : "i" (2), "r" (rv)        /* EMU_CALL_STOP = 2 */
        : "d0", "d1", "cc"
    );
    
    DPRINTF (LOG_INFO, "_exec: _bootstrap(): emu_stop... done.\n");
}

/* A task that raised a CPU exception continues here (exec's default trap
 * handler, exceptions.s): it is held - it never runs again, like the task
 * behind AmigaOS' "Software Failure" requester - while the system goes on. */
void _exec_TaskHeld(void)
{
    struct Task *me = SysBase->ThisTask;
    LPRINTF (LOG_ERROR, "_exec: Software Failure - task '%s' held\n",
             me && me->tc_Node.ln_Name ? me->tc_Node.ln_Name : "?");
    for (;;)
        Wait(0);
}

void lxa_dos_fh_set_port(struct FileHandle *fh);

/*
 * AmigaOS 3.1 leaves a1 = the IORequest after these calls, and d1 = 0
 * after OpenDevice()/CloseDevice() (tests/probes/exec/scratchregs.c).
 * 1.x programs rely on it (Fred Fish settime: CloseDevice(a1) right after
 * DoIO(a1)) - the C implementations clobber both.
 * After OpenDevice() a0 is what the device's Open left there, with
 * console.device its window: GFA-BASIC goes on with it (probe exec/opendevregs).
 */
extern void _exec_OpenDevice_regs(void);
extern void _exec_CloseDevice_regs(void);
extern void _exec_DoIO_regs(void);
extern void _exec_SendIO_regs(void);
extern void _exec_WaitIO_regs(void);
asm(
"        .text                                       \n"
"        .even                                       \n"
"__exec_OpenDevice_regs:                             \n"
"        movem.l a1-a2,-(sp)                         \n"
"        clr.l   -(sp)                               \n"
"        move.l  sp,a2                               \n"
"        jsr     __exec_OpenDevice                   \n"
"        movem.l (sp)+,a0-a2                         \n"
"        moveq   #0,d1                               \n"
"        rts                                         \n"
"__exec_CloseDevice_regs:                            \n"
"        move.l  a1,-(sp)                            \n"
"        jsr     __exec_CloseDevice                  \n"
"        move.l  (sp)+,a1                            \n"
"        moveq   #0,d1                               \n"
"        rts                                         \n"
"__exec_DoIO_regs:                                   \n"
"        move.l  a1,-(sp)                            \n"
"        jsr     __exec_DoIO                         \n"
"        move.l  (sp)+,a1                            \n"
"        rts                                         \n"
"__exec_SendIO_regs:                                 \n"
"        move.l  a1,-(sp)                            \n"
"        jsr     __exec_SendIO                       \n"
"        move.l  (sp)+,a1                            \n"
"        move.l  20(a1),d1                           | io_Device, not the request \n"
"        rts                                         \n"
"__exec_WaitIO_regs:                                 \n"
"        move.l  a1,-(sp)                            \n"
"        jsr     __exec_WaitIO                       \n"
"        move.l  (sp)+,a1                            \n"
"        rts                                         \n"
);

/* The first instructions: the stack goes where it stays, so that nothing is ever
 * written to one in memory that is free later. */
void coldstart (void);

asm(
"        .globl  _coldstart                          \n"
"_coldstart:                                         \n"
"        movea.l #" XSTR(SYSSTK_UPPER) ",sp          \n"
"        jmp     _exec_coldstart                     \n"
);

void exec_coldstart (void)
{
    // setup exceptions, traps, interrupts
    uint32_t *p;

    p = (uint32_t*) 0x00000008; *p = (uint32_t) handleVec02; // bus error
    p = (uint32_t*) 0x0000000c; *p = (uint32_t) entryVec03;  // address error
    p = (uint32_t*) 0x00000010; *p = (uint32_t) handleVec04; // illegal instruction
    p = (uint32_t*) 0x00000014; *p = (uint32_t) handleVec05; // divide by 0
    p = (uint32_t*) 0x00000018; *p = (uint32_t) handleVec06; // chk
    p = (uint32_t*) 0x0000001c; *p = (uint32_t) handleVec07; // trap v
    p = (uint32_t*) 0x00000020; *p = (uint32_t) handleVec08; // privilege violation
    p = (uint32_t*) 0x00000024; *p = (uint32_t) handleVec09; // trace
    p = (uint32_t*) 0x00000028; *p = (uint32_t) handleVec10; // line 1010
    p = (uint32_t*) 0x0000002c; *p = (uint32_t) handleVec11; // line 1111

    p = (uint32_t*) 0x0000006c; *p = (uint32_t) handleIRQ3;
    p = (uint32_t*) 0x00000068; *p = (uint32_t) handleIRQ2; // CIA-A
    p = (uint32_t*) 0x00000070; *p = (uint32_t) handleIRQ4; // audio channels
    p = (uint32_t*) 0x00000078; *p = (uint32_t) handleIRQ6; // CIA-B

    /* Setup trap vectors (trap #0 - trap #14)
     * Trap vectors are at 0x80-0xBC (vectors 32-47)
     * Note: trap #15 (vector 47, address 0xBC) is reserved for EMU_CALL
     * Per RKRM, trap #2 is commonly used for stack overflow checking (Oberon uses this)
     */
    p = (uint32_t*) 0x00000080; *p = (uint32_t) handleTrap0;   // trap #0
    p = (uint32_t*) 0x00000084; *p = (uint32_t) handleTrap1;   // trap #1
    p = (uint32_t*) 0x00000088; *p = (uint32_t) handleTrap2;   // trap #2 - stack overflow
    p = (uint32_t*) 0x0000008c; *p = (uint32_t) handleTrap3;   // trap #3
    p = (uint32_t*) 0x00000090; *p = (uint32_t) handleTrap4;   // trap #4
    p = (uint32_t*) 0x00000094; *p = (uint32_t) handleTrap5;   // trap #5
    p = (uint32_t*) 0x00000098; *p = (uint32_t) handleTrap6;   // trap #6
    p = (uint32_t*) 0x0000009c; *p = (uint32_t) handleTrap7;   // trap #7
    p = (uint32_t*) 0x000000a0; *p = (uint32_t) handleTrap8;   // trap #8
    p = (uint32_t*) 0x000000a4; *p = (uint32_t) handleTrap9;   // trap #9
    p = (uint32_t*) 0x000000a8; *p = (uint32_t) handleTrap10;  // trap #10
    p = (uint32_t*) 0x000000ac; *p = (uint32_t) handleTrap11;  // trap #11
    p = (uint32_t*) 0x000000b0; *p = (uint32_t) handleTrap12;  // trap #12
    p = (uint32_t*) 0x000000b4; *p = (uint32_t) handleTrap13;  // trap #13
    p = (uint32_t*) 0x000000b8; *p = (uint32_t) handleTrap14;  // trap #14
    /* trap #15 (0xBC) is reserved for EMU_CALL - don't set it here */

    /* the rest of the table (vectors 12..63 and the user vectors
     * 66..255; 64 and 65 stay 0): AmigaOS fills all of it (Phase 237/237b,
     * probe exec/vectors) */
    for (p = (uint32_t *) 0x00000030; p < (uint32_t *) 0x00000400; p++)
    {
        if (p == (uint32_t *) 0x000000bc || *p ||
            p == (uint32_t *) 0x00000100 || p == (uint32_t *) 0x00000104)
            continue;
        if (p >= (uint32_t *) 0x00000060 && p < (uint32_t *) 0x00000080)
            *p = (uint32_t) handleIntIgnore;    /* spurious, autovectors 1-7 */
        else
            *p = (uint32_t) handleVecGeneric;
    }

    //__asm("    ori.w  #0x0700, sr;\n");   // disable interrupts
    //__asm("andi.w  #0xdfff, sr\n");   // disable supervisor bit
    //__asm("andi.w  #0xdfff, sr\n");   // disable supervisor bit

    DPRINTF (LOG_INFO, "coldstart: g_ExecJumpTable    = 0x%08lx\n", g_ExecJumpTable   );
    DPRINTF (LOG_INFO, "           LXA_CHIP_END       = 0x%08lx\n", LXA_CHIP_END      );

    // coldstart is at 0x00f801be, &SysBase at 0x00f80c90, SysBase at 0x0009eed0, f1 at 0x00f80028
    DPRINTF (LOG_DEBUG, "coldstart: locations in RAM: coldstart is at 0x%08x, &SysBase at 0x%08x, SysBase at 0x%08x\n",
             coldstart, &SysBase, SysBase);
    // g_ExecJumpTable at 0x00001800, &g_ExecJumpTable[0].vec at 0x00001802
    DPRINTF (LOG_DEBUG, "coldstart: g_ExecJumpTable at 0x%08x, &g_ExecJumpTable[0].vec at 0x%08x\n", g_ExecJumpTable, &g_ExecJumpTable[0].vec);

    /* set up execbase */

    SysBase = (struct ExecBase *) EXECBASE;
    *(APTR *)4L = SysBase;

    DPRINTF (LOG_INFO, "          &SysBase            = 0x%08lx\n", &SysBase          );
    DPRINTF (LOG_INFO, "           SysBase            = 0x%08lx\n", SysBase           );

    for (int i = 0; i<NUM_EXEC_FUNCS; i++)
    {
        g_ExecJumpTable[i].vec = _exec_unimplemented_call;
        g_ExecJumpTable[i].jmp = JMPINSTR;
    }

    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(  -6)].vec = _exec_LibOpen;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY( -12)].vec = _exec_LibClose;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY( -18)].vec = _exec_LibExpunge;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY( -24)].vec = _exec_LibNull;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY( -30)].vec = exec_Supervisor;
    //g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-36)].vec = _exec_ExitIntr;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY( -42)].vec = exec_Schedule;
    //g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-48)].vec = _exec_Reschedule;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY( -54)].vec = exec_Switch;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY( -60)].vec = exec_Dispatch;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY( -66)].vec = _exec_Exception;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY( -72)].vec = _exec_InitCode;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY( -78)].vec = _exec_InitStruct;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY( -84)].vec = _exec_MakeLibrary;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY( -90)].vec = _exec_MakeFunctions;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY( -96)].vec = _exec_FindResident;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-102)].vec = _exec_InitResident;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-108)].vec = _exec_Alert;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-114)].vec = _exec_Debug;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-120)].vec = _exec_Disable_PreserveAll;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-126)].vec = _exec_Enable_PreserveAll;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-132)].vec = _exec_Forbid_PreserveAll;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-138)].vec = _exec_Permit_PreserveAll;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-144)].vec =  exec_SetSR;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-150)].vec = _exec_SuperState;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-156)].vec = _exec_UserState;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-162)].vec = _exec_SetIntVector;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-168)].vec = _exec_AddIntServer;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-174)].vec = _exec_RemIntServer;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-180)].vec = _exec_Cause;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-186)].vec = _exec_Allocate;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-192)].vec = _exec_Deallocate;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-198)].vec = _exec_AllocMem_Regs;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-204)].vec = _exec_AllocAbs;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-210)].vec = _exec_FreeMem;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-216)].vec = _exec_AvailMem;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-222)].vec = _exec_AllocEntry;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-228)].vec = _exec_FreeEntry;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-234)].vec = _exec_Insert;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-240)].vec = _exec_AddHead;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-246)].vec = _exec_AddTail;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-252)].vec = _exec_Remove;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-258)].vec = _exec_RemHead;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-264)].vec = _exec_RemTail;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-270)].vec = _exec_Enqueue;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-276)].vec = _exec_FindName;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-282)].vec = _exec_AddTask;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-288)].vec = _exec_RemTask;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-294)].vec = _exec_FindTask;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-300)].vec = _exec_SetTaskPri;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-306)].vec = _exec_SetSignal;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-312)].vec = _exec_SetExcept;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-318)].vec = _exec_Wait;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-324)].vec = _exec_Signal;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-330)].vec = _exec_AllocSignal;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-336)].vec = _exec_FreeSignal;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-342)].vec = _exec_AllocTrap;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-348)].vec = _exec_FreeTrap;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-354)].vec = _exec_AddPort;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-360)].vec = _exec_RemPort;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-366)].vec = _exec_PutMsg;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-372)].vec = _exec_GetMsg;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-378)].vec = _exec_ReplyMsg;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-384)].vec = _exec_WaitPort;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-390)].vec = _exec_FindPort;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-396)].vec = _exec_AddLibrary;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-402)].vec = _exec_RemLibrary;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-408)].vec = _exec_OldOpenLibrary;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-414)].vec = _exec_CloseLibrary;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-420)].vec = _exec_SetFunction;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-426)].vec = _exec_SumLibrary;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-432)].vec = _exec_AddDevice;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-438)].vec = _exec_RemDevice;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-444)].vec = _exec_OpenDevice_regs;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-450)].vec = _exec_CloseDevice_regs;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-456)].vec = _exec_DoIO_regs;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-462)].vec = _exec_SendIO_regs;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-468)].vec = _exec_CheckIO;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-474)].vec = _exec_WaitIO_regs;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-480)].vec = _exec_AbortIO;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-486)].vec = _exec_AddResource;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-492)].vec = _exec_RemResource;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-498)].vec = _exec_OpenResource;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-522)].vec = _exec_RawDoFmt_Regs;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-528)].vec = exec_GetCC;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-534)].vec = _exec_TypeOfMem;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-540)].vec = _exec_Procure;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-546)].vec = _exec_Vacate;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-552)].vec = _exec_OpenLibrary;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-558)].vec = _exec_InitSemaphore_PreserveAll;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-564)].vec = _exec_ObtainSemaphore_PreserveAll;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-570)].vec = _exec_ReleaseSemaphore_PreserveAll;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-576)].vec = _exec_AttemptSemaphore;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-582)].vec = _exec_ObtainSemaphoreList;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-588)].vec = _exec_ReleaseSemaphoreList;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-594)].vec = _exec_FindSemaphore;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-600)].vec = _exec_AddSemaphore;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-606)].vec = _exec_RemSemaphore;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-612)].vec = _exec_SumKickData;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-618)].vec = _exec_AddMemList;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-624)].vec = _exec_CopyMem;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-630)].vec = _exec_CopyMemQuick;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-636)].vec = _exec_CacheClearU;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-642)].vec = _exec_CacheClearE;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-648)].vec = _exec_CacheControl;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-654)].vec = _exec_CreateIORequest;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-660)].vec = _exec_DeleteIORequest;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-666)].vec = _exec_CreateMsgPort;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-672)].vec = _exec_DeleteMsgPort;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-678)].vec = _exec_ObtainSemaphoreShared_PreserveAll;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-684)].vec = _exec_AllocVec;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-690)].vec = _exec_FreeVec;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-696)].vec = _exec_CreatePool;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-702)].vec = _exec_DeletePool;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-708)].vec = _exec_AllocPooled;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-714)].vec = _exec_FreePooled;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-720)].vec = _exec_AttemptSemaphoreShared;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-726)].vec = _exec_ColdReboot;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-732)].vec =  exec_StackSwap;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-762)].vec = _exec_CachePreDMA;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-768)].vec = _exec_CachePostDMA;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-774)].vec = _exec_AddMemHandler;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-780)].vec = _exec_RemMemHandler;
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-828)].vec = _exec_NewMinList;        /* V45+ */
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-1014)].vec = _exec_AllocVecPooled;   /* V39+ */
    g_ExecJumpTable[EXEC_FUNCTABLE_ENTRY(-1020)].vec = _exec_FreeVecPooled;    /* V39+ */

    g_ResidentModules[0] = (struct Resident *)&g_exec_romtag;
    g_ResidentModules[1] = __lxa_dos_ROMTag;
    g_ResidentModules[2] = __lxa_utility_ROMTag;
    g_ResidentModules[3] = __lxa_mathffp_ROMTag;
    g_ResidentModules[4] = __lxa_mathtrans_ROMTag;
    g_ResidentModules[5] = __lxa_mathieeedoubbas_ROMTag;
    g_ResidentModules[6] = __lxa_mathieeedoubtrans_ROMTag;
    g_ResidentModules[7] = __lxa_mathieeesingbas_ROMTag;
    g_ResidentModules[8] = __lxa_graphics_ROMTag;
    g_ResidentModules[9] = __lxa_intuition_ROMTag;
    g_ResidentModules[10] = __lxa_layers_ROMTag;
    g_ResidentModules[11] = __lxa_expansion_ROMTag;
    g_ResidentModules[12] = __lxa_icon_ROMTag;
    g_ResidentModules[13] = __lxa_keymap_ROMTag;
    g_ResidentModules[14] = __lxa_translator_ROMTag;
    g_ResidentModules[15] = __lxa_gadtools_ROMTag;
    g_ResidentModules[16] = __lxa_workbench_ROMTag;
    g_ResidentModules[17] = __lxa_input_ROMTag;
    g_ResidentModules[18] = __lxa_console_ROMTag;
    g_ResidentModules[19] = __lxa_timer_ROMTag;
    g_ResidentModules[20] = __lxa_audio_ROMTag;
    g_ResidentModules[21] = __lxa_gameport_ROMTag;
    g_ResidentModules[22] = __lxa_keyboard_ROMTag;
    g_ResidentModules[23] = __lxa_ramdrive_ROMTag;
    g_ResidentModules[24] = __lxa_scsi_ROMTag;
    g_ResidentModules[25] = __lxa_trackdisk_ROMTag;
    g_ResidentModules[26] = NULL;

    SysBase->ResModules = g_ResidentModules;
    NEWLIST (&g_loads);
    /* Kickstart 3.1 is 40.70: exec 40 with SoftVer 70 (C:Version shows
     * "Kickstart 40.70", reference-verified, Phase 221) */
    SysBase->SoftVer = 70;
    /* NDK execbase.h: ChkBase holds the complement of SysBase; debuggers,
     * reset-proof code and validity checks rely on it */
    SysBase->ChkBase = ~(ULONG)SysBase;
    /* default trap handler: a faulting task is held (exceptions.s) */
    SysBase->TaskTrapCode = (APTR)_exec_DefaultTrapCode;

    // Initialize SysBase LibNode (exec.library version info)
    SysBase->LibNode.lib_Node.ln_Type = NT_LIBRARY;
    SysBase->LibNode.lib_Node.ln_Name = "exec.library";
    SysBase->LibNode.lib_Version  = VERSION;
    SysBase->LibNode.lib_Revision = REVISION;
    SysBase->LibNode.lib_IdString = (char *)g_exec_idstring;
    /* AmigaOS 3.1 exec: 137 public vectors (lib_NegSize 822, reference-
     * verified); lxa's extra private vectors below -822 stay callable */
    SysBase->LibNode.lib_NegSize  = 822;
    SysBase->LibNode.lib_PosSize  = sizeof(struct ExecBase);

    // set up memory management

    NEWLIST (&SysBase->MemList);
    SysBase->MemList.lh_Type = NT_MEMORY;

    /* Memory layout as on the reference A4000 (probe exec/memlist, SysInfo
     * MEMORY): 8 MB 32-bit motherboard fast RAM ending at $08000000, where
     * MEMF_ANY allocations come from, 16 MB Zorro III RAM at $40000000, and 2 MB
     * chip RAM from $1000 (rom.ld).  Each region carries its MemHeader at its
     * start, as AddMemList() lays them out. */
    exec_add_region ((struct MemHeader *) LXA_FASTRAM_START, LXA_FASTRAM_START + LXA_FASTRAM_SIZE,
                     30, "expansion memory", MEMF_FAST | MEMF_PUBLIC | MEMF_LOCAL | MEMF_KICK);
    exec_add_region ((struct MemHeader *) LXA_Z3RAM_START, LXA_Z3RAM_START + LXA_Z3RAM_SIZE,
                     20, "expansion memory", MEMF_FAST | MEMF_PUBLIC | MEMF_KICK);
    exec_add_region (&lxa_chip_memory, LXA_CHIP_END,
                     -10, "chip memory", MEMF_CHIP | MEMF_PUBLIC | MEMF_LOCAL | MEMF_24BITDMA | MEMF_KICK);

    AllocAbs (SYSSTK_UPPER - EXEC_VECTORS, (APTR) EXEC_VECTORS);
    /* 3.1's system has the chip memory up to $14d48 in use, lxa needs less: this
     * much free is what programs show there, and writes through a NULL pointer
     * hit nothing that matters */
    AllocAbs (LXA_CHIP_RESERVED - (ULONG) (&lxa_chip_memory + 1), &lxa_chip_memory + 1);
    SysBase->SysStkLower = (APTR) SYSSTK_LOWER;
    SysBase->SysStkUpper = (APTR) SYSSTK_UPPER;

    /* The exception vectors live in fast RAM, as on the 68040 reference
     * (probe exec/superstate: VBR in fast RAM); the table at address 0
     * stays filled for programs that read it.  Programs that write through
     * a NULL pointer into low memory (Fish 60or80 sets a window title at
     * NULL+32, the privilege violation vector) no longer break exec. */
    {
        uint32_t *vbr = (uint32_t *) AllocMem (256 * 4, MEMF_FAST | MEMF_PUBLIC);
        uint32_t * volatile low = (uint32_t *) 0;   /* GCC traps a visible NULL */

        if (vbr)
        {
            for (int i = 0; i < 256; i++)
                vbr[i] = low[i];
            vbr[0] = 0;
            vbr[1] = 0;
            __asm volatile ("move.l %0,a0\n\t"
                            ".short 0x4e7b,0x8801"      /* movec a0,vbr */
                            : : "d" (vbr) : "a0");
        }
    }

    /* Both 68040 caches are on after boot: CACR = DE|IE (probe exec/machine
     * on the reference).  lxa emulates no caches; the register is what
     * programs read (SysInfo) and CacheControl() changes. */
    __asm volatile ("move.l #0x80008000,d0\n\t"
                    ".short 0x4e7b,0x0002"              /* movec d0,cacr */
                    : : : "d0");

    // init and register built-in libraries

    DPRINTF (LOG_DEBUG, "coldstart: registering built-in libraries\n");

    NEWLIST (&SysBase->LibList);
    SysBase->LibList.lh_Type = NT_LIBRARY;
    /* exec.library is a member of its own library list */
    AddTail (&SysBase->LibList, &SysBase->LibNode.lib_Node);

    DOSBase       = (struct DosLibrary    *) registerBuiltInLib (sizeof(*DOSBase)       , __lxa_dos_ROMTag       );
    UtilityBase   = (struct UtilityBase   *) registerBuiltInLib (sizeof(*UtilityBase)   , __lxa_utility_ROMTag   );
    MathBase      = (struct Library       *) registerBuiltInLib (sizeof(*MathBase)      , __lxa_mathffp_ROMTag   );
    MathTransBase = (struct Library       *) registerBuiltInLib (sizeof(*MathTransBase) , __lxa_mathtrans_ROMTag );
    MathIeeeDoubBasBase   = (struct Library *) registerBuiltInLib (sizeof(*MathIeeeDoubBasBase), __lxa_mathieeedoubbas_ROMTag);
    MathIeeeDoubTransBase = (struct Library *) registerBuiltInLib (sizeof(*MathIeeeDoubTransBase), __lxa_mathieeedoubtrans_ROMTag);
    MathIeeeSingBasBase   = (struct Library *) registerBuiltInLib (sizeof(*MathIeeeSingBasBase), __lxa_mathieeesingbas_ROMTag);
    GfxBase       = (struct GfxBase       *) registerBuiltInLib (sizeof(*GfxBase)       , __lxa_graphics_ROMTag  );
    
    /* Initialize GfxBase display dimensions - default to PAL resolution */
    GfxBase->NormalDisplayRows = 256;
    GfxBase->NormalDisplayColumns = 640;
    GfxBase->MaxDisplayRow = 311;     /* PAL: 312 lines (AmigaOS 3.1 reference) */
    GfxBase->MaxDisplayColumn = 455;  /* AmigaOS 3.1 reference value */
    GfxBase->DisplayFlags = PAL | REALLY_PAL;  /* PAL crystal (matches VBlankFrequency=50) */
    GfxBase->SpriteReserved = 0x01;          /* sprite 0 is the Intuition pointer (as on AmigaOS 3.1) */

    /* The A4000 of the reference: AGA chips (Alice, Lisa, MLisa), and the
     * rest of the fields programs read directly, each as AmigaOS 3.1 has it
     * there after boot (probe exec/machine, Phase 240).  GfxBase->VBlank is
     * 0 on the reference; the frame rate is ExecBase->VBlankFrequency. */
    GfxBase->ChipRevBits0 = GFXF_HR_AGNUS | GFXF_HR_DENISE | GFXF_AA_ALICE | GFXF_AA_LISA | GFXF_AA_MLISA;
    GfxBase->VBlank = 0;
    GfxBase->system_bplcon0 = 0x0200;          /* COLOR_ON */
    GfxBase->NormalDPMX = 1226;                /* dots per metre (PAL) */
    GfxBase->NormalDPMY = 1299;
    GfxBase->MicrosPerLine = 16285;            /* 1/256 us per raster line */
    GfxBase->MinDisplayColumn = 93;
    GfxBase->MemType = 0x03;
    GfxBase->BoardMemType = 0x03;
    GfxBase->monitor_id = PAL_MONITOR_ID >> 16; /* PAL monitor: 2 */
    GfxBase->current_tot_rows = 312;
    GfxBase->current_tot_cclks = 226;
    GfxBase->TopLine = 3072;
    GfxBase->SpriteWidth = 1;
    GfxBase->DefaultSpriteWidth = 1;
    GfxBase->WantChips = 0xff;
    GfxBase->Bugs = 0x25;
    GfxBase->ColorMask = 0xff000000;
    GfxBase->MonitorFlags = 0x0002;
    GfxBase->ExtSprites = 0x01;
    /* The system's initial copper list, laid out as on AmigaOS 3.1 (probe
     * graphics/copinit): programs walk it for the sprite pointer moves
     * (Fish KCommodity blanks the mouse pointer there).  Sprite 0 points
     * to its own chip data, sprites 1-7 to the empty sprstop.
     * ActiView stays NULL until LoadView(), and SimpleSprites until
     * Intuition puts its pointer there (_pointer_init()).
     *
     * Programs written for the pre-V39 layout (sprstrtup at byte 20) scan
     * from there in steps of 8 bytes for a SPR0PTH/SPR0PTL pair and find
     * none in 3.1's copinit: on the reference KCommodity's scan runs on
     * into Kickstart ROM and stops there, by chance, on matching code
     * bytes.  lxa's ROM copy of the table is placed at 8n+4 so that its
     * own pair lies on that scan's grid (copinit from AllocMem() is
     * 8-aligned): such a scan always ends in read-only ROM. */
    {
        static const struct { UWORD pad[2]; UWORD w[88]; } copinit31_rom __attribute__((aligned(8))) =
        { { 0, 0 }, {
            0x00e0, 0x0000, 0x0100, 0x8201, 0x0106, 0x0c40, 0x0180, 0x0aaa,
            0x0106, 0x0e40, 0x0180, 0x0aaa, 0x0106, 0x0c40, 0x01fc, 0x0000,
            0x008e, 0x0181, 0x0090, 0x0281, 0x01e4, 0x0000, 0x0092, 0x0018,
            0x0094, 0x0020, 0x0104, 0x0024, 0x0140, 0x0000, 0x0148, 0x0000,
            0x0150, 0x0000, 0x0158, 0x0000, 0x0160, 0x0000, 0x0168, 0x0000,
            0x0170, 0x0000, 0x0178, 0x0000, 0x0120, 0x0000, 0x0122, 0x0000,
            0x0124, 0x0000, 0x0126, 0x0000, 0x0128, 0x0000, 0x012a, 0x0000,
            0x012c, 0x0000, 0x012e, 0x0000, 0x0130, 0x0000, 0x0132, 0x0000,
            0x0134, 0x0000, 0x0136, 0x0000, 0x0138, 0x0000, 0x013a, 0x0000,
            0x013c, 0x0000, 0x013e, 0x0000, 0x0c01, 0xfffe, 0x0c01, 0xfffe,
            0x008a, 0x0000, 0x0106, 0x0c00, 0xffff, 0xfffe, 0x0000, 0x0000
            /* sprstop[8]: zero (AllocMem MEMF_CLEAR) */
        } };
        const UWORD *copinit31 = copinit31_rom.w;
        struct copinit *ci = (struct copinit *) AllocMem(sizeof(struct copinit), MEMF_CHIP | MEMF_PUBLIC | MEMF_CLEAR);
        UWORD *spr0 = (UWORD *) AllocMem(4 * sizeof(UWORD), MEMF_CHIP | MEMF_PUBLIC | MEMF_CLEAR);

        if (ci && spr0)
        {
            ULONG p;
            int i;

            CopyMem((APTR) copinit31, ci, sizeof(copinit31_rom.w));
            for (i = 0; i < 8; i++)
            {
                p = i ? (ULONG) ci->sprstop : (ULONG) spr0;
                ci->sprstrtup[i * 4 + 1] = (UWORD) (p >> 16);
                ci->sprstrtup[i * 4 + 3] = (UWORD) p;
            }
            GfxBase->copinit = ci;
        }
    }

    /* Phase 151/220: populate GfxBase->MonitorList with the native
     * pal.monitor (as AmigaOS 3.1 does on a PAL machine without
     * DEVS:Monitors) so apps that enumerate the list (DPaint Screen Format
     * dialog, etc.) see the system monitor instead of an empty list. */
    {
        extern void graphics_init_monitor_list(struct GfxBase *gfxBase);
        graphics_init_monitor_list(GfxBase);
    }
    GfxBase->current_monitor = GfxBase->natural_monitor;   /* the display in use: pal.monitor */
    
    IntuitionBase = (struct IntuitionBase *) registerBuiltInLib (sizeof(*IntuitionBase) , __lxa_intuition_ROMTag );

    /* dos.library keeps utility and intuition open in DosLibrary, as on
     * AmigaOS 3.1 (probe dos/dlbases): SAS/C 6 startup code takes its
     * UtilityBase from dl_UtilityBase (Fish MeMeter) */
    DOSBase->dl_UtilityBase = (struct Library *) UtilityBase;
    ((struct Library *) UtilityBase)->lib_OpenCnt++;
    DOSBase->dl_IntuitionBase = (struct Library *) IntuitionBase;
    ((struct Library *) IntuitionBase)->lib_OpenCnt++;
    DPRINTF(LOG_DEBUG, "[exec] IntuitionBase=0x%08lx\n", (ULONG)IntuitionBase);
    LayersBase    = (struct Library       *) registerBuiltInLib (sizeof(*LayersBase)    , __lxa_layers_ROMTag    );
    ExpansionBase = (struct ExpansionBase *) registerBuiltInLib (sizeof(*ExpansionBase) , __lxa_expansion_ROMTag );
    IconBase      = (struct Library       *) registerBuiltInLib (sizeof(*IconBase)      , __lxa_icon_ROMTag      );
    KeymapBase    = (struct Library       *) registerBuiltInLib (sizeof(*KeymapBase)    , __lxa_keymap_ROMTag    );
    TranslatorBase= (struct Library       *) registerBuiltInLib (sizeof(*TranslatorBase), __lxa_translator_ROMTag);
    GadToolsBase  = (struct Library       *) registerBuiltInLib (sizeof(*GadToolsBase)  , __lxa_gadtools_ROMTag  );
    WorkbenchBase = (struct Library       *) registerBuiltInLib (sizeof(*WorkbenchBase) , __lxa_workbench_ROMTag );

    DPRINTF (LOG_DEBUG, "coldstart: done registering built-in libraries\n");

    // init and register built-in devices

    DPRINTF (LOG_DEBUG, "coldstart: registering built-in devices\n");

    NEWLIST (&SysBase->DeviceList);
    SysBase->DeviceList.lh_Type = NT_DEVICE;

    DeviceInputBase     = (struct Library *) registerBuiltInDev (sizeof (*DeviceInputBase)    , __lxa_input_ROMTag    );
    DeviceConsoleBase   = (struct Library *) registerBuiltInDev (sizeof (*DeviceConsoleBase)  , __lxa_console_ROMTag  );
    DeviceTimerBase     = (struct Library *) registerBuiltInDev (sizeof (*DeviceTimerBase)    , __lxa_timer_ROMTag    );
    DeviceAudioBase     = (struct Library *) registerBuiltInDev (sizeof (*DeviceAudioBase)    , __lxa_audio_ROMTag    );
    DeviceGameportBase  = (struct Library *) registerBuiltInDev (sizeof (*DeviceGameportBase) , __lxa_gameport_ROMTag );
    DeviceKeyboardBase  = (struct Library *) registerBuiltInDev (sizeof (*DeviceKeyboardBase) , __lxa_keyboard_ROMTag );
    DeviceRamdriveBase  = (struct Library *) registerBuiltInDev (sizeof (*DeviceRamdriveBase) , __lxa_ramdrive_ROMTag );
    DeviceScsiBase      = (struct Library *) registerBuiltInDev (sizeof (*DeviceScsiBase)     , __lxa_scsi_ROMTag     );
    DeviceTrackdiskBase = (struct Library *) registerBuiltInDev (sizeof (*DeviceTrackdiskBase), __lxa_trackdisk_ROMTag);

    DPRINTF (LOG_DEBUG, "coldstart: done registering built-in devices\n");

    /* dos.library keeps a timer.device request in dl_TimeReq, as on
     * AmigaOS 3.1: libnix's clock()/time() startup reads
     * dl_TimeReq->io_Device and calls GetSysTime() through it (Phase 250,
     * Regina).  No reply port: dos.library never sends it. */
    {
        struct IORequest *treq = (struct IORequest *) AllocMem (sizeof (struct timerequest), MEMF_PUBLIC | MEMF_CLEAR);
        if (treq)
        {
            treq->io_Message.mn_Node.ln_Type = NT_REPLYMSG;
            treq->io_Message.mn_Length = sizeof (struct timerequest);
            treq->io_Device = (struct Device *) DeviceTimerBase;
            DeviceTimerBase->lib_OpenCnt++;
            DOSBase->dl_TimeReq = (struct timerequest *) treq;
        }
    }

    /* Phase 31: Initialize ResourceList and add CIA resources */
    DPRINTF (LOG_DEBUG, "coldstart: registering built-in resources\n");
    
    NEWLIST (&SysBase->ResourceList);
    SysBase->ResourceList.lh_Type = NT_RESOURCE;
    
    /* in the order of 3.1 (probe exec/resourcelist) */
    exec_create_potgo_resource (SysBase);
    exec_create_cia_resource (SysBase, (CONST_STRPTR)"ciaa.resource", 0);
    exec_create_cia_resource (SysBase, (CONST_STRPTR)"ciab.resource", 1);
    {
        extern void lxa_dos_init_lock_tables(void);
        lxa_dos_init_lock_tables();
    }
    exec_create_misc_resource (SysBase);
    exec_create_disk_resource (SysBase);
    exec_create_battclock_resource (SysBase);
    AddTail (&SysBase->ResourceList, lxa_keymap_resource (KeymapBase));

    DPRINTF (LOG_DEBUG, "coldstart: done registering built-in resources\n");

    // init multitasking
    NEWLIST (&SysBase->TaskReady);
    SysBase->TaskReady.lh_Type = NT_TASK;
    NEWLIST (&SysBase->TaskWait);
    SysBase->TaskWait.lh_Type = NT_TASK;

    // init port list for AddPort/RemPort/FindPort
    NEWLIST (&SysBase->PortList);
    SysBase->PortList.lh_Type = NT_MSGPORT;

    // init interrupt server lists and vectors
    NEWLIST (&SysBase->IntrList);
    SysBase->IntrList.lh_Type = NT_INTERRUPT;
    for (int i = 0; i < 16; i++)
    {
        exec_init_int_vector_state(SysBase, i);
    }
    g_quantum_server.is_Node.ln_Type = NT_INTERRUPT;
    g_quantum_server.is_Node.ln_Pri  = 0;
    g_quantum_server.is_Node.ln_Name = (char *)"exec.library";
    g_quantum_server.is_Code         = exec_quantum_server;
    exec_add_interrupt_server(SysBase, INTB_VERTB, &g_quantum_server);

    // init semaphore list for AddSemaphore/RemSemaphore/FindSemaphore
    NEWLIST (&SysBase->SemaphoreList);
    SysBase->SemaphoreList.lh_Type = NT_SIGNALSEM;

    /* low-memory handlers (AddMemHandler/RemMemHandler, called by AllocMem) */
    SysBase->ex_MemHandlers.mlh_Head     = (struct MinNode *)&SysBase->ex_MemHandlers.mlh_Tail;
    SysBase->ex_MemHandlers.mlh_Tail     = NULL;
    SysBase->ex_MemHandlers.mlh_TailPred = (struct MinNode *)&SysBase->ex_MemHandlers.mlh_Head;
    SysBase->ex_MemHandler = NULL;

    SysBase->TaskExitCode = _defaultTaskExit;
    SysBase->TaskSigAlloc = 0xFFFF;
    SysBase->TaskTrapAlloc = 0x8000;
    SysBase->Quantum      = DEFAULT_SCHED_QUANTUM;
    SysBase->Elapsed      = DEFAULT_SCHED_QUANTUM;
    SysBase->SysFlags     = 0;
    SysBase->IDNestCnt    = -1;
    SysBase->TDNestCnt    = -1;

    /* Phase 108c: Populate ExecBase hardware description fields.
     *
     * AttnFlags: the emulator runs a 68040 with its FPU (lxa.c / lxa_api.c:
     * m68k_set_cpu_type(M68K_CPU_TYPE_68040)), the CPU of the A4000/040
     * reference.  AmigaOS 3.1 there reports 0x807f (probe exec/machine):
     * every lower CPU bit, AFF_68881|AFF_68882 and AFF_FPU40 (set by
     * 68040.library once the FPU emulation for the missing instructions is
     * in place) and AFF_PRIVATE.
     *
     * VBlankFrequency / PowerSupplyFrequency: PAL = 50 Hz.
     *
     * MaxLocMem: Top of chip memory (the MemHeader upper bound).
     *
     * ex_EClockFrequency: PAL E-clock = 709379 Hz (per NDK).
     */
    SysBase->AttnFlags           = AFF_68010 | AFF_68020 | AFF_68030 | AFF_68040 |
                                   AFF_68881 | AFF_68882 | AFF_FPU40 | AFF_PRIVATE;
    SysBase->VBlankFrequency     = 50;
    SysBase->PowerSupplyFrequency = 50;
    SysBase->MaxLocMem           = (ULONG)LXA_CHIP_END;
    SysBase->ex_EClockFrequency  = 709379;  /* PAL */

    /* a gap that differs from one lxa to the next: see lxa_cli.h */
    {
        ULONG gap = emucall0 (EMU_CALL_ADDRESS_OFFSET);

        if (gap)
            AllocMem (gap, MEMF_PUBLIC);
    }

    // create a bootstrap process
    struct Process *rootProc = (struct Process *) U_allocTask ((STRPTR)"exec bootstrap", 0, DEFAULT_STACKSIZE, /*isProcess=*/ TRUE);
    U_prepareProcess (rootProc, _bootstrap, 0, DEFAULT_STACKSIZE, /*args=*/NULL);

    // stdin/stdout
    struct FileHandle *fh = (struct FileHandle *) AllocDosObject (DOS_FILEHANDLE, NULL);
    emucall1 (EMU_CALL_DOS_INPUT, (ULONG) fh);
    if (fh->fh_Func3 == 23 && !fh->fh_Type)
        fh->fh_Type = lxa_dos_host_console_port();
    lxa_dos_fh_set_port(fh);
    rootProc->pr_CIS = MKBADDR (fh);
    rootProc->pr_ConsoleTask = fh->fh_Type;

    fh = (struct FileHandle *) AllocDosObject (DOS_FILEHANDLE, NULL);
    emucall1 (EMU_CALL_DOS_OUTPUT, (ULONG) fh);
    if (fh->fh_Func3 == 23 && !fh->fh_Type)
        fh->fh_Type = lxa_dos_host_console_port();
    lxa_dos_fh_set_port(fh);
    rootProc->pr_COS = MKBADDR (fh);

    // cli
    rootProc->pr_TaskNum = 1; /* Bootstrap is always CLI #1 */

    //BPTR oldpath = 0;

    /* cli_CommandDir is left at 0 (NULL) - command path is managed by the shell
     * via the Path command and DOS path list. The initial bootstrap process
     * doesn't need a pre-populated command directory path. */
    char *binfn = AllocVec (1024, MEMF_CLEAR);
    emucall1 (EMU_CALL_LOADFILE, (ULONG) binfn);
    LONG binlen = strlen(binfn);
    if (binlen > 255)
        binlen = 255;

    /* Buffer sizes of a CLI started by the AmigaOS 3.1 shell (verified on
     * the reference: SetCurrentDirName/SetProgramName/SetPrompt keep at
     * most 78/102/58 characters).  A longer host program path is kept.
     * (Allocated here: utility.library tags are not available this early.) */
    struct CommandLineInterface *cli = (struct CommandLineInterface *) AllocDosObject (DOS_CLI, (struct TagItem *)NULL);
    cli->cli_DefaultStack = 32768 / 4;  /* what the reference runner (lxaprobe RUN) gives programs */
    /* the CLI's standard handles are the process's (probe dos/fhport;
     * Fred Fish SiliCon sends packets to cli_StandardOutput's handler) */
    cli->cli_StandardInput = cli->cli_CurrentInput = rootProc->pr_CIS;
    cli->cli_StandardOutput = cli->cli_CurrentOutput = rootProc->pr_COS;

    {
        LONG name_cap = binlen > 102 ? binlen : 102;
        UBYTE *namebstr = AllocVec(name_cap + 2, MEMF_PUBLIC | MEMF_CLEAR);
        UBYTE *promptbstr = AllocVec(58 + 2, MEMF_PUBLIC | MEMF_CLEAR);
        UBYTE *setnamebstr = AllocVec(78 + 2, MEMF_PUBLIC | MEMF_CLEAR);

        if (namebstr)
        {
            FreeVec(BADDR(cli->cli_CommandName));
            cli->cli_CommandName = MKBADDR(namebstr);
        }
        else
        {
            namebstr = (UBYTE *)BADDR(cli->cli_CommandName);
        }
        if (promptbstr)
        {
            FreeVec(BADDR(cli->cli_Prompt));
            cli->cli_Prompt = MKBADDR(promptbstr);
        }
        else
        {
            promptbstr = (UBYTE *)BADDR(cli->cli_Prompt);
        }
        if (setnamebstr)
        {
            FreeVec(BADDR(cli->cli_SetName));
            cli->cli_SetName = MKBADDR(setnamebstr);
        }

        namebstr[0] = (UBYTE)binlen;
        CopyMem(binfn, namebstr + 1, (ULONG)binlen);
        namebstr[binlen + 1] = '\0';
        FreeVec(binfn);

        /* the default shell prompt */
        promptbstr[0] = 4;
        CopyMem((APTR)"%N> ", promptbstr + 1, 4);
        promptbstr[5] = '\0';
    }

    // Get command line arguments
    char *args = AllocVec (4096, MEMF_CLEAR);
    emucall1 (EMU_CALL_GETARGS, (ULONG) args);
    {
        LONG argslen = strlen(args);
        UBYTE *argsbstr = AllocVec((ULONG)argslen + 2, MEMF_PUBLIC | MEMF_CLEAR);
        if (argsbstr)
        {
            argsbstr[0] = (UBYTE)argslen;
            CopyMem(args, argsbstr + 1, (ULONG)argslen);
            FreeVec(args);
            cli->cli_CommandFile = MKBADDR(argsbstr);
        }
        else
        {
            cli->cli_CommandFile = MKBADDR(args);
        }
    }
    
    /* Set pr_Arguments so ReadArgs() can find the command line */
    rootProc->pr_Arguments = (STRPTR) args;

    rootProc->pr_CLI = MKBADDR(cli);
    rootProc->pr_Flags |= PRF_FREECLI;

    // launch it

    DPRINTF (LOG_INFO, "coldstart: about to launch _bootstrap process, pc=0x%08lx\n",
             *((ULONG *)rootProc->pr_Task.tc_SPReg));

    SysBase->ThisTask = &rootProc->pr_Task;
    SysBase->ThisTask->tc_State = TS_RUN;

    asm( "    move.l    %0, a5            \n"

         // restore usp
         "    lea.l     2+16*4(a5),a2     \n"
         "    move.l    a2, usp           \n"

         // prepare stack for for rte
         "    move.l    (a5)+, -(a7)      \n" // pc
         "    move.w    (a5)+, -(a7)      \n" // sr

         // restore registers
         "    movem.l   (a5), d0-d7/a0-a6 \n"

         // return from supervisor mode, jump into our task
         "    rte                         \n"
        : /* no outputs */
        : "r" (SysBase->ThisTask->tc_SPReg)
        : "cc", "a2"                      // doesn't really matter since will never exit from these instructions anyway (a5 is technically missing from this list)
        );

    LPRINTF (LOG_ERROR, "coldstart: this shouldn't happen\n");
    emu_stop(255);
}
