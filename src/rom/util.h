#ifndef HAVE_UTIL_H
#define HAVE_UTIL_H

#include "emucalls.h"

#include <exec/types.h>
#include <devices/inputevent.h>
#include <devices/timer.h>

#include "dos/dos.h"
#include "dos/dosextens.h"

ULONG emucall0 (ULONG func);
ULONG emucall1 (ULONG func, ULONG param1);
ULONG emucall2 (ULONG func, ULONG param1, ULONG param2);
ULONG emucall3 (ULONG func, ULONG param1, ULONG param2, ULONG param3);
ULONG emucall4 (ULONG func, ULONG param1, ULONG param2, ULONG param3, ULONG param4);
ULONG emucall5 (ULONG func, ULONG param1, ULONG param2, ULONG param3, ULONG param4, ULONG param5);

/*
 * debugging / logging
 */

#define LOG_DEBUG   0
#define LOG_INFO    1
#define LOG_WARNING 2
#define LOG_ERROR   3

#define LOG_LEVEL LOG_INFO
//#define LOG_LEVEL LOG_DEBUG

int   isdigit  (int c);
void  lputc    (int level, char c);
void  lputs    (int level, const char *s);
void  lprintf  (int level, const char *format, ...);

#define LPRINTF(lvl, ...) do { if (lvl >= LOG_LEVEL) lprintf(lvl, __VA_ARGS__); } while (0)
#define LPUTS(lvl, s) do { if (lvl >= LOG_LEVEL) lputs(lvl, s); } while (0)

/*
 * Helper macro for safe string printing in debug statements.
 * Handles NULL pointers and CONST_STRPTR (UBYTE*) vs char* type mismatches.
 */
#define STRORNULL(s) ((s) ? (const char*)(s) : "(null)")

/*
 * Phase 203: stub telemetry.  EVERY stub, partial implementation and
 * unfilled LVO slot in a system library must report through this macro,
 * so the host can count hits, fail runs in --strict-unimplemented mode and
 * tools/stub_inventory.py can list all sites.  `detail` starts with
 * "stub:" (does nothing useful) or "partial:" (works, but incompletely).
 * lib/fn/detail are C strings (normally literals).
 */
#define LXA_UNIMPLEMENTED(lib, fn, detail) \
    emucall3(EMU_CALL_UNIMPLEMENTED, (ULONG)(lib), (ULONG)(fn), (ULONG)(detail))

/*
 * Registers and flags that old programs look at after a call.
 *
 * RESULT_IN_FLAGS(fn): fn##_CC, for the function table, calls fn and sets the
 * flags from D0, for programs that branch without a test of their own.
 *
 * OPEN_LEAVES_UNIT(open), OPEN_LEAVES_DEVICE(open): open##Vec, for a device's
 * table, calls its Open and leaves in A0 the unit, or the device when it was not
 * opened or always (exec.c; probe exec/opendevregs).
 *
 * CLEARS_D1(fn): fn##_D1, for the function table, calls fn and leaves 0 in D1, for
 * programs that load only half of it for the next call (probe graphics/rgb4regs).
 *
 * The functions need __attribute__((used)).
 */
#define CLEARS_D1(fn) \
    extern void fn##_D1 (void); \
    asm (".text\n\t.even\n_" #fn "_D1:\n\tjsr _" #fn "\n\tmoveq #0,d1\n\trts\n")
#define RESULT_IN_FLAGS(fn) \
    extern void fn##_CC (void); \
    asm (".text\n\t.even\n_" #fn "_CC:\n\tjsr _" #fn "\n\ttst.l d0\n\trts\n")
#define OPEN_LEAVES(open, what) \
    extern void open##Vec (void); \
    asm (".text\n\t.even\n_" #open "Vec:\n\tmove.l a1,-(sp)\n\tjsr _" #open "\n\tmove.l (sp)+,a1\n\tjmp " what "\n")
#define OPEN_LEAVES_UNIT(open)   OPEN_LEAVES (open, "_exec_open_unit_a0")
#define OPEN_LEAVES_DEVICE(open) OPEN_LEAVES (open, "_exec_open_device_a0")

/* (one function: the texts of all the slots took 2.5 KB of the ROM) */
void lxa_private_function (const char *lib, const char *func);
#define PRIVATE_FUNCTION_ERROR(lib, func) lxa_private_function(lib, func)

#define ENABLE_DEBUG

#ifdef ENABLE_DEBUG
#define DPRINTF(lvl, ...) LPRINTF (lvl, __VA_ARGS__)
#define DPUTS(lvl, s) LPUTS (lvl, s)
#else
#define DPRINTF(lvl, ...)
#define DPUTS(lvl, s)
#endif

void  emu_stop (ULONG rv);
void  emu_trace (BOOL enable);
void  emu_monitor (void);

#undef assert

__stdargs void __assert_func (const char *file_name, int line_number, const char *e);

#ifdef NDEBUG
# define assert(__e) ((void)0)
#else
/* LXA_SOURCE: the file's path from the top of the sources (CMakeLists.txt).  With __FILE__ the
 * ROM, its layout and its timing depend on the directory that lxa is built in. */
# define assert(__e) ((__e) ? (void)0 : __assert_func (LXA_SOURCE, __LINE__, #__e))
#endif

struct InitTable
{
    ULONG  LibBaseSize;
    APTR  *FunctionTable;
    APTR  *DataTable;
    APTR   InitLibFn;
};

void *memset(void *dst, int c, ULONG n);
int strcmp(const char* s1, const char* s2);
int strlen(const char *s);
char *strcpy(char *dest, const char *src);
char *strcat(char *dest, const char *src);

#define ALIGN(x,a)              __ALIGN_MASK(x,(typeof(x))(a)-1)
#define __ALIGN_MASK(x,mask)    (((x)+(mask))&~(mask))

#define NEWLIST(l) ((l)->lh_Head = (struct Node *)&(l)->lh_Tail, \
                    (l)->lh_Tail = NULL, \
                    (l)->lh_TailPred = (struct Node *)&(l)->lh_Head)

/*
 * List accessor macros (lxa's own helpers, not part of the NDK)
 *
 * These return the first/last/next/previous node in a list, or NULL
 * if the list is empty or the node is at the head/tail sentinel
 * (RKRM "Exec: Lists": a node is real when its ln_Succ, or for the
 * backward direction its ln_Pred, is non-NULL).
 */
#define GETHEAD(l)  (((struct List *)(l))->lh_Head->ln_Succ \
                     ? ((struct List *)(l))->lh_Head : (struct Node *)0)

#define GETTAIL(l)  (((struct List *)(l))->lh_TailPred->ln_Pred \
                     ? ((struct List *)(l))->lh_TailPred : (struct Node *)0)

#define GETSUCC(n)  (((n) && ((struct Node *)(n))->ln_Succ && \
                      ((struct Node *)(n))->ln_Succ->ln_Succ) \
                     ? ((struct Node *)(n))->ln_Succ : (struct Node *)0)

#define GETPRED(n)  (((n) && ((struct Node *)(n))->ln_Pred && \
                      ((struct Node *)(n))->ln_Pred->ln_Pred) \
                     ? ((struct Node *)(n))->ln_Pred : (struct Node *)0)

/* disk libraries only: sys/Libs/disklib_support.c */
void            disklib_free_base    (struct Library *lib);
BOOL            disklib_begin_expunge(struct Library *lib);
BOOL            disklib_in_lxa(void);

void            U_hexdump        (int lvl, void *mem, unsigned int len);
void            U_getSysTime     (struct timeval *tv);
void            U_normalizeTimeval(struct timeval *tv);

struct Task    *U_getCurrentTask (void);
struct Process *U_getCurrentProcess(void);

struct Task    *U_allocTask      (STRPTR name, LONG pri, ULONG stacksize, BOOL isProcess);
/* a process allocation carries its pr_SegList array (5 BPTRs) behind the Process */
#define PROCESS_SEGARRAY_OFFSET ((sizeof(struct Process) + 3) & ~3)
#define PROCESS_ALLOC_SIZE      (PROCESS_SEGARRAY_OFFSET + 5 * sizeof(BPTR))
#define U_processSegArray(p)    ((BPTR *)((UBYTE *)(p) + PROCESS_SEGARRAY_OFFSET))
void            U_prepareTask    (struct Task *task, APTR initPC, APTR finalPC, char *args);
void            U_freeTask       (struct Task *task);
struct Task    *U_createTask     (STRPTR name, LONG pri, APTR initpc, ULONG stacksize);

BOOL            U_isSystemSegment(BPTR seg);
void            _defaultProcessExit (void);    /* exec.c: where a process's code returns to */
void            U_prepareProcess (struct Process *process, APTR initPC, APTR finalPC, ULONG stacksize, char *args);

/* io_Offset of a CMD_READ that dos.library sends for a CON: window (console.device
 * ignores the field in other reads) */
#define LXA_CON_HANDLER_READ 0x434f4e3aUL

#endif
