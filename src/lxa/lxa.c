#include "lxa_internal.h"
#include "lxa_cli.h"
#include "lxa_hostpath.h"
#include "lxa_memory.h"
#include "lxa_api.h"
#include "lxa_vclock.h"
#include "lxa_coverage.h"
#include "lxa_relay.h"
#include "lxa_override.h"
#include "lxa_unimpl.h"
#include "lxa_rtg_host.h"
#include "pointer.h"
#include "look.h"
#include "workbench_mode.h"
#include "lxa_version.h"
#include <signal.h>
#include <sys/select.h>
#include <unistd.h>


#define DEFAULT_ROM_PATH "../rom/lxa.rom"

#define CUSTOM_START 0xdff000
#define CUSTOM_END   0xdfffff

/* Extended ROM area (A3000/A4000 extended Kickstart) - return 0 for reads */
#define EXTROM_START 0xf00000
#define EXTROM_END   0xf7ffff

/* Zorro-II expansion bus area - return 0 for reads */
#define ZORRO2_START 0x200000
#define ZORRO2_END   0x9fffff
#define ZORRO2_AUTOCONFIG_START 0xe80000
#define ZORRO2_AUTOCONFIG_END   0xefffff

/* CIA memory ranges
 * CIA-A at 0xBFE001 (active on odd addresses): keyboard, mouse buttons, disk, parallel data
 * CIA-B at 0xBFD000 (active on even addresses): serial, disk motor control
 */
#define CIA_START 0xbfd000
#define CIA_END   0xbfffff

/* Slow RAM / Ranger RAM area (A500 trapdoor, A2000 expansion)
 * 0x00C00000-0x00D7FFFF: Main Slow RAM area (1.5MB)
 * 0x00E00000-0x00E7FFFF: Additional Ranger/expansion RAM (512KB)
 * Some applications (like GFA Basic) probe or use these memory areas.
 * We treat them as non-existent (read returns 0, writes are ignored).
 */
#define SLOWRAM_START    0xc00000
#define SLOWRAM_END      0xd7ffff
#define RANGER_START     0xe00000
#define RANGER_END       0xe7ffff

/* Phase 31: Extended custom chip register definitions */
#define CUSTOM_REG_INTENA   0x09a
#define CUSTOM_REG_INTREQ   0x09c
#define CUSTOM_REG_DMACON   0x096
#define CUSTOM_REG_DMACONR  0x002
#define CUSTOM_REG_VPOSR    0x004  /* Read vertical position (Agnus) */
#define CUSTOM_REG_VHPOSR   0x006  /* Read vert/horiz position */

/* Blitter register offsets (from custom chip base) */
#define CUSTOM_REG_BLTCON0  0x040
#define CUSTOM_REG_BLTCON1  0x042
#define CUSTOM_REG_BLTAFWM  0x044
#define CUSTOM_REG_BLTALWM  0x046
#define CUSTOM_REG_BLTCPTH  0x048
#define CUSTOM_REG_BLTCPTL  0x04a
#define CUSTOM_REG_BLTBPTH  0x04c
#define CUSTOM_REG_BLTBPTL  0x04e
#define CUSTOM_REG_BLTAPTH  0x050
#define CUSTOM_REG_BLTAPTL  0x052
#define CUSTOM_REG_BLTDPTH  0x054
#define CUSTOM_REG_BLTDPTL  0x056
#define CUSTOM_REG_BLTSIZE  0x058
#define CUSTOM_REG_BLTCON0L 0x05b  /* ECS: low byte of BLTCON0 */
#define CUSTOM_REG_BLTSIZV  0x05c  /* ECS: vertical size */
#define CUSTOM_REG_BLTSIZH  0x05e  /* ECS: horizontal size (triggers blit) */
#define CUSTOM_REG_BLTCMOD  0x060
#define CUSTOM_REG_BLTBMOD  0x062
#define CUSTOM_REG_BLTAMOD  0x064
#define CUSTOM_REG_BLTDMOD  0x066
#define CUSTOM_REG_BLTCDAT  0x070
#define CUSTOM_REG_BLTBDAT  0x072
#define CUSTOM_REG_BLTADAT  0x074
#define CUSTOM_REG_DENISEID 0x07c  /* Denise ID register */
#define CUSTOM_REG_ADKCON   0x09e  /* Audio/disk control */
#define CUSTOM_REG_ADKCONR  0x010  /* Audio/disk control read */
#define CUSTOM_REG_POTGO    0x034  /* Pot port control */
#define CUSTOM_REG_POTINP   0x016  /* Pot port read */
#define CUSTOM_REG_JOY0DAT  0x00a  /* Joystick 0 data */
#define CUSTOM_REG_JOY1DAT  0x00c  /* Joystick 1 data */
#define CUSTOM_REG_SERDATR  0x018  /* Serial port data and status read */
#define CUSTOM_REG_INTENAR  0x01c  /* Interrupt enable bits read */
#define CUSTOM_REG_INTREQR  0x01e  /* Interrupt request bits read */
#define CUSTOM_REG_COLOR00  0x180  /* Start of color registers */
#define CUSTOM_REG_COP1LC   0x080  /* Copper 1 location */
#define CUSTOM_REG_COP2LC   0x084  /* Copper 2 location */
#define CUSTOM_REG_COPJMP1  0x088  /* Copper jump 1 */
#define CUSTOM_REG_COPJMP2  0x08a  /* Copper jump 2 */
#define CUSTOM_REG_COPCON   0x02e  /* Copper control (CDANG bit) */

/* Default SYS: drive - use sys/ subdirectory if present, otherwise current directory */
#define DEFAULT_AMIGA_SYSROOT "sys"

#define MODE_OLDFILE        1005
#define MODE_NEWFILE        1006
#define MODE_READWRITE      1004

#define SHARED_LOCK         -2
#define EXCLUSIVE_LOCK      -1

#define CHANGE_LOCK         0
#define CHANGE_FH           1

#define OFFSET_BEGINNING    -1
#define OFFSET_CURRENT       0
#define OFFSET_END           1

#define LINK_HARD            0
#define LINK_SOFT            1

#define FILE_KIND_REGULAR    42
#define FILE_KIND_CONSOLE    23

#define TD_SECTOR_HOST             512
#define TDERR_NOTSPECIFIED_HOST    20
#define TDERR_BADSECPREAMBLE_HOST  22
#define TDERR_TOOFEWSECS_HOST      26
#define TDERR_WRITEPROT_HOST       28
#define TDERR_DISKCHANGED_HOST     29
#define TDERR_SEEKERROR_HOST       30
#define TDERR_NOMEM_HOST           31
#define FILE_KIND_CON        99   /* CON:/RAW: window (m68k-side handling) */
#define FILE_KIND_DISCARD  100   /* PRT:, PAR:, SER: as Open() of the host returns them */

#define TRACE_BUF_ENTRIES 1000000
#define MAX_BREAKPOINTS       16

/* Core emulator state - exported for lxa_api.c */
uint8_t  g_ram[RAM_SIZE];
uint8_t  g_fastram[FASTRAM_SIZE];
uint8_t  g_z3ram[Z3RAM_SIZE];
uint8_t  g_rom[ROM_SIZE];
bool     g_trace                         = FALSE;
static bool     g_stepping                      = FALSE;
static uint32_t g_next_pc                       = 0;
static int      g_trace_buf[TRACE_BUF_ENTRIES];
static int      g_trace_buf_idx                 = 0;

/*
 * g_debug_active: fast-path gate for cpu_instr_callback().
 * When FALSE, the callback only checks for PC=0 (safety net).
 * When TRUE, full debugging (trace buffer, breakpoints, tracing, stepping).
 */

static bool     g_debug_active                  = FALSE;
bool     g_running                       = TRUE;
char    *g_loadfile                      = NULL;
uint32_t g_wb_window                     = 0;   /* Phase 238: harness Workbench backdrop */

/* Output capture callback for test drivers */
void (*g_console_output_hook)(const char *data, int len) = NULL;

/* Text() interception hook for test drivers (Phase 130) */
void (*g_text_hook)(const char *str, int len, int x, int y, void *userdata) = NULL;
void *g_text_hook_userdata = NULL;

#define MAX_ARGS_LEN 4096
char     g_args[MAX_ARGS_LEN]            = {0};
int      g_args_len                      = 0;
uint32_t g_program_stack                 = 0;   /* lxa_set_program_stack() */
int      g_program_priority              = 0;   /* lxa_set_program_priority() */

static uint32_t g_breakpoints[MAX_BREAKPOINTS];
static int      g_num_breakpoints               = 0;
int      g_rv                            = 0;

/*
 * Hardware blitter emulation state.
 * Shadows the Amiga custom chip blitter registers.
 * Writing to BLTSIZE (or BLTSIZH for ECS) triggers the blit.
 */

/*
 * Custom-chip color register shadow (COLOR00..COLOR31).
 * Updated by direct CPU writes to 0xDFF180..0xDFF1BE *and* by the
 * copper interpreter (Phase 114). Apps and tests can observe the
 * current palette via lxa_get_color() / EMU_CALL_GFX_GET_COLOR.
 */
uint16_t g_color_regs[32] = {0};

typedef struct map_sym_s map_sym_t;

struct map_sym_s
{
    map_sym_t *next;
    uint32_t   offset;
    char      *name;
    bool       owns_name;
};

static map_sym_t *_g_map      = NULL;

/* pending_bp_t is declared in lxa_internal.h */

pending_bp_t *_g_pending_bps = NULL;

// interrupts

uint16_t g_intena  = INTENA_MASTER | INTENA_VBLANK;
uint16_t g_intreq  = 0;

/* DMA control shadow register.
 * Start with all common DMA channels enabled + master bit:
 *   DMAF_SETCLR (0x8000) is not stored — it's the set/clear direction flag.
 *   DMAF_MASTER  = 0x0200  (DMA master enable)
 *   DMAF_RASTER  = 0x0100  (bitplane DMA)
 *   DMAF_BLITTER = 0x0040  (blitter DMA)
 *   DMAF_SPRITE  = 0x0020  (sprite DMA)
 *   DMAF_DISK    = 0x0010  (disk DMA)
 *   DMAF_COPPER  = 0x0080  (copper DMA)
 * Programs read DMACONR to check whether DMA channels are available.
 * Bit 14 (BLTBUSY) is 0 = blitter is idle (our blitter executes synchronously).
 */
uint16_t g_dmacon = 0x03F0;  /* MASTER|RASTER|COPPER|BLITTER|SPRITE|DISK + audio */

/* ADKCON: only the audio attach bits do anything */
uint16_t g_adkcon = 0;

/*
 * Phase 6.5: Timer-driven preemptive multitasking
 *
 * We use a host-side timer (setitimer) to generate periodic interrupts
 * at ~50Hz (PAL VBlank rate). The SIGALRM handler sets a pending interrupt
 * flag which is checked in the main emulation loop.
 *
 * This allows tasks to be preempted even when they don't explicitly call
 * Wait() or other blocking functions.
 */

/* Pending interrupt flags (one bit per level 1-7) - exported for lxa_api.c */
volatile sig_atomic_t g_pending_irq = 0;

/* A frame has begun and the main loop has not done the host's part of it yet
 * (events, picture, timers).  The interrupt itself may be delivered elsewhere:
 * EMU_CALL_WAIT, a write to INTENA. */
volatile sig_atomic_t g_host_frame_due = 0;

/* Last input event for IDCMP handling (Phase 14) */
display_event_t g_last_event = {0};

/* Timer frequency in microseconds (50Hz = 20000us = 20ms) */
#define TIMER_INTERVAL_US 20000

/* SIGALRM handler - sets Level 3 interrupt pending - exported for lxa_api.c */
void sigalrm_handler(int sig)
{
    (void)sig;
    g_pending_irq |= (1 << 3);  /* Level 3 = VBlank */
    g_host_frame_due = 1;
    vclock_host_frame();
}

/*
 * Phase 3: Lock management
 * 
 * We maintain a table of open directory handles (DIR*) on the host side.
 * Each lock has:
 *   - A unique lock_id (used as BPTR on Amiga side)
 *   - The resolved Linux path
 *   - A DIR* handle for directory iteration (for ExNext)
 *   - Reference count for DupLock
 */
static char g_console_input_queue[1024];
static int g_console_input_head = 0;
static int g_console_input_tail = 0;

bool lxa_host_console_input_empty(void)
{
    return g_console_input_head == g_console_input_tail;
}

static bool lxa_host_console_input_full(void)
{
    return ((g_console_input_head + 1) % (int)sizeof(g_console_input_queue)) == g_console_input_tail;
}

static bool lxa_host_console_input_push(char ch)
{
    if (lxa_host_console_input_full())
        return false;

    g_console_input_queue[g_console_input_head] = ch;
    g_console_input_head = (g_console_input_head + 1) % (int)sizeof(g_console_input_queue);
    return true;
}

int lxa_host_console_input_pop(void)
{
    int ch;

    if (lxa_host_console_input_empty())
        return -1;

    ch = (unsigned char)g_console_input_queue[g_console_input_tail];
    g_console_input_tail = (g_console_input_tail + 1) % (int)sizeof(g_console_input_queue);
    return ch;
}

static int lxa_host_console_rawkey_to_char(int rawkey, int qualifier)
{
    const bool shift = (qualifier & 0x0003) != 0;

    switch (rawkey & 0x7f)
    {
        case 0x00: return shift ? '~' : '`';
        case 0x01: return shift ? '!' : '1';
        case 0x02: return shift ? '@' : '2';
        case 0x03: return shift ? '#' : '3';
        case 0x04: return shift ? '$' : '4';
        case 0x05: return shift ? '%' : '5';
        case 0x06: return shift ? '^' : '6';
        case 0x07: return shift ? '&' : '7';
        case 0x08: return shift ? '*' : '8';
        case 0x09: return shift ? '(' : '9';
        case 0x0a: return shift ? ')' : '0';
        case 0x0b: return shift ? '_' : '-';
        case 0x0c: return shift ? '+' : '=';
        case 0x0d: return shift ? '|' : '\\';
        case 0x10: return shift ? 'Q' : 'q';
        case 0x11: return shift ? 'W' : 'w';
        case 0x12: return shift ? 'E' : 'e';
        case 0x13: return shift ? 'R' : 'r';
        case 0x14: return shift ? 'T' : 't';
        case 0x15: return shift ? 'Y' : 'y';
        case 0x16: return shift ? 'U' : 'u';
        case 0x17: return shift ? 'I' : 'i';
        case 0x18: return shift ? 'O' : 'o';
        case 0x19: return shift ? 'P' : 'p';
        case 0x1a: return shift ? '{' : '[';
        case 0x1b: return shift ? '}' : ']';
        case 0x20: return shift ? 'A' : 'a';
        case 0x21: return shift ? 'S' : 's';
        case 0x22: return shift ? 'D' : 'd';
        case 0x23: return shift ? 'F' : 'f';
        case 0x24: return shift ? 'G' : 'g';
        case 0x25: return shift ? 'H' : 'h';
        case 0x26: return shift ? 'J' : 'j';
        case 0x27: return shift ? 'K' : 'k';
        case 0x28: return shift ? 'L' : 'l';
        case 0x29: return shift ? ':' : ';';
        case 0x2a: return shift ? '"' : '\'';
        case 0x31: return shift ? 'Z' : 'z';
        case 0x32: return shift ? 'X' : 'x';
        case 0x33: return shift ? 'C' : 'c';
        case 0x34: return shift ? 'V' : 'v';
        case 0x35: return shift ? 'B' : 'b';
        case 0x36: return shift ? 'N' : 'n';
        case 0x37: return shift ? 'M' : 'm';
        case 0x38: return shift ? '<' : ',';
        case 0x39: return shift ? '>' : '.';
        case 0x3a: return shift ? '?' : '/';
        case 0x40: return ' ';
        case 0x41: return '\b';
        case 0x42: return '\t';
        case 0x44: return '\r';
        case 0x45: return 0x1b;
        case 0x46: return 0x7f;
    }

    return -1;
}

bool lxa_host_console_enqueue_char(char ch)
{
    return lxa_host_console_input_push(ch);
}

bool lxa_host_console_enqueue_rawkey(int rawkey, int qualifier, bool down)
{
    int ch;

    if (!down)
        return true;

    ch = lxa_host_console_rawkey_to_char(rawkey, qualifier);
    if (ch < 0)
        return false;

    return lxa_host_console_input_push((char)ch);
}

void lxa_reset_host_state(void)
{
    _g_map = NULL;
    _g_pending_bps = NULL;

    g_trace = FALSE;
    g_stepping = FALSE;
    g_next_pc = 0;
    memset(g_trace_buf, 0, sizeof(g_trace_buf));
    g_trace_buf_idx = 0;
    g_debug_active = FALSE;
    g_running = TRUE;
    g_loadfile = NULL;
    g_console_output_hook = NULL;
    g_text_hook           = NULL;
    g_text_hook_userdata  = NULL;
    memset(g_args, 0, sizeof(g_args));
    g_args_len = 0;
    g_program_stack = 0;
    g_program_priority = 0;
    memset(g_breakpoints, 0, sizeof(g_breakpoints));
    g_num_breakpoints = 0;
    g_rv = 0;
    g_last_event = (display_event_t){0};
    lxa_exscan_reset();
    lxa_fd_reset();
    memset(g_locks, 0, sizeof(lock_entry_t) * MAX_LOCKS);
    memset(g_record_locks, 0, sizeof(record_lock_entry_t) * MAX_RECORD_LOCKS);
    memset(g_timer_queue, 0, sizeof(timer_request_t) * MAX_TIMER_REQUESTS);
    lxa_dos_io_reset();
    memset(g_notify_requests, 0, sizeof(notify_entry_t) * MAX_NOTIFY_REQUESTS);
    memset(g_console_input_queue, 0, sizeof(g_console_input_queue));
    g_console_input_head = 0;
    g_console_input_tail = 0;
    g_pending_irq = 0;
    g_host_frame_due = 0;

    /* Reset chipset shadow state so a previous in-process run does not
     * leak custom-register values (DMACON, COP1LC, palette) into the
     * next coldstart. Without this, the next test would inherit a
     * stale copper pointer into freed chip RAM and crash on the next
     * VBlank. */
    g_dmacon = 0x03F0;
    memset(g_color_regs, 0, sizeof(g_color_regs));
    copper_reset();

    g_adkcon = 0;
    sound_shutdown();
}

/* Get current time in microseconds since epoch */
void _debug(uint32_t pc);

#define HEXDUMP_COLS 16

static bool isprintable (char c)
{
    return (c>=32) & (c<127);
}

void hexdump (int lvl, uint32_t offset, uint32_t len)
{
    uint32_t i, j;

    for (i = 0; i < len + ((len % HEXDUMP_COLS) ? (HEXDUMP_COLS - len % HEXDUMP_COLS) : 0); i++)
    {
        /* print offset */
        if (i % HEXDUMP_COLS == 0)
        {
            LPRINTF(lvl, "0x%06x: ", offset+i);
        }

        /* print hex data */
        if (i < len)
        {
            char c = m68k_read_memory_8 (offset + i);
            LPRINTF(lvl, "%02x ", 0xFF & c);
        }
        else /* end of block, just aligning for ASCII dump */
        {
            LPRINTF(lvl, "   ");
        }

        /* print ASCII dump */
        if (i % HEXDUMP_COLS == (HEXDUMP_COLS - 1))
        {
            for (j = i - (HEXDUMP_COLS - 1); j <= i; j++)
            {
                char c = m68k_read_memory_8 (offset + j);

                if (j >= len) /* end of block, not really printing */
                {
                    LPRINTF(lvl, " ");
                }
                else if (isprintable(c)) /* printable char */
                {
                    LPRINTF(lvl, "%c", c);
                }
                else /* other char */
                {
                    LPRINTF(lvl, ".");
                }
            }
            LPRINTF(lvl, "\n");
        }
    }
}

static bool _symtab_add_owned (char *name, uint32_t offset, bool owns_name)
{
    map_sym_t *m = malloc (sizeof (*m));
    if (!m)
    {
        fprintf (stderr, "OOM\n");
        return false;
    }
    m->next   = NULL;
    m->offset = offset;
    m->name   = name;
    m->owns_name = owns_name;

    // add to sorted map list

    map_sym_t *prev = _g_map;

    while (prev && prev->next && prev->next->offset < offset)
        prev = prev->next;

    if (!prev || prev->offset > offset)
    {
        m->next = _g_map;
        _g_map = m;
    }
    else
    {
        m->next = prev->next;
        prev->next = m;
    }
    return true;
}

/* `name` lies in emulated memory that the caller frees: keep a copy */
bool _symtab_add (char *name, uint32_t offset)
{
    char *copy = strdup(name);

    return copy && _symtab_add_owned(copy, offset, true);
}

static uint32_t _find_symbol (const char *name)
{
    for (map_sym_t *sym = _g_map; sym; sym=sym->next)
    {
        if (!(strcmp(sym->name, name)))
            return sym->offset;
    }

    return 0;
}


void make_hex(char* buff, unsigned int pc, unsigned int length)
{
    char* ptr = buff;

    for(;length>0;length -= 2)
    {
        sprintf(ptr, "%04x", m68k_read_disassembler_16(pc));
        pc += 2;
        ptr += 4;
        if(length > 2)
            *ptr++ = ' ';
    }
}

static void print68kstate(int lvl)
{
    uint32_t pc, sr, d0,d1,d2,d3,d4,d5,d6,d7;

    pc = m68k_get_reg (NULL, M68K_REG_PC);
    sr = m68k_get_reg (NULL, M68K_REG_SR);
    d0 = m68k_get_reg (NULL, M68K_REG_D0);
    d1 = m68k_get_reg (NULL, M68K_REG_D1);
    d2 = m68k_get_reg (NULL, M68K_REG_D2);
    d3 = m68k_get_reg (NULL, M68K_REG_D3);
    d4 = m68k_get_reg (NULL, M68K_REG_D4);
    d5 = m68k_get_reg (NULL, M68K_REG_D5);
    d6 = m68k_get_reg (NULL, M68K_REG_D6);
    d7 = m68k_get_reg (NULL, M68K_REG_D7);

    LPRINTF (lvl, "     pc=0x%08x sr=0x%04x\n     d0=0x%08x d1=0x%08x d2=0x%08x d3=0x%08x d4=0x%08x d5=0x%08x d6=0x%08x d7=0x%08x\n",
                  pc, sr, d0, d1, d2, d3, d4, d5, d6, d7);
    uint32_t a0,a1,a2,a3,a4,a5,a6,a7,usp,isp,msp;
    a0 = m68k_get_reg (NULL, M68K_REG_A0);
    a1 = m68k_get_reg (NULL, M68K_REG_A1);
    a2 = m68k_get_reg (NULL, M68K_REG_A2);
    a3 = m68k_get_reg (NULL, M68K_REG_A3);
    a4 = m68k_get_reg (NULL, M68K_REG_A4);
    a5 = m68k_get_reg (NULL, M68K_REG_A5);
    a6 = m68k_get_reg (NULL, M68K_REG_A6);
    a7 = m68k_get_reg (NULL, M68K_REG_A7);
    usp = m68k_get_reg (NULL, M68K_REG_USP);
    isp = m68k_get_reg (NULL, M68K_REG_ISP);
    msp = m68k_get_reg (NULL, M68K_REG_MSP);
    LPRINTF (lvl, "     a0=0x%08x a1=0x%08x a2=0x%08x a3=0x%08x a4=0x%08x a5=0x%08x a6=0x%08x a7=0x%08x\n     usp=0x%08x isp=0x%08x msp=0x%08x\n",
                  a0, a1, a2, a3, a4, a5, a6, a7, usp, isp, msp);
}

/*
 * _update_debug_active() - recalculate the g_debug_active fast-path flag.
 * Must be called whenever g_trace, g_stepping, g_next_pc, or
 * g_num_breakpoints changes.
 */
void _update_debug_active(void)
{
    g_debug_active = g_trace || g_stepping || g_next_pc || g_num_breakpoints > 0;
}

/*
 * cpu_instr_callback() - called by Musashi before every M68K instruction.
 *
 * Performance-critical: when no debugging is active (g_debug_active==FALSE),
 * this reduces to a single branch + PC safety check.  The trace buffer,
 * breakpoint scanning, and full tracing are only performed when debugging
 * is explicitly enabled.
 */
void cpu_instr_callback(int pc)
{
    /* Phase 202: ROM coverage (no-op unless LXA_ROM_COVERAGE is set) */
    lxa_coverage_mark((uint32_t)pc);
    /* Phase 233: relay trace (no-op unless LXA_TRACE / lxa_trace_start) */
    lxa_relay_check((uint32_t)pc);

    /* Always record PC in trace buffer for post-mortem debugging */
    g_trace_buf[g_trace_buf_idx] = pc;
    g_trace_buf_idx = (g_trace_buf_idx+1) % TRACE_BUF_ENTRIES;

    /* Fast path: no debugging active — just check for PC=0 crash */
    if (__builtin_expect(!g_debug_active, 1))
    {
        uint32_t upc = (uint32_t)pc;
        if (__builtin_expect(upc < 0x100 || (upc > RAM_END && (upc < ROM_START || upc > ROM_END) && !lxa_ram_ptr(upc, 2)), 0))
        {
            /* executing from nowhere: the instruction fetch fails with a bus
             * error, which exec's trap handling turns into a held task
             * (Phase 232: Fish programs jumping to 0xf88xxxxx flooded the log
             * with one warning per instruction) */
            static uint32_t last_bad_pc = 0xffffffff;
            static int s_bad_pc_logged;
            if (upc != last_bad_pc + 4 && upc != last_bad_pc + 2 && s_bad_pc_logged++ < 50)
                CPRINTF("*** WARNING: PC=0x%08x - invalid address, bus error\n", upc);
            last_bad_pc = upc;
            if (g_debug)
                _debug(pc);      /* interactive debugger only with -d */
            m68k_raise_exception_at_boundary(2);
        }
        return;
    }

    /* Slow path: full debugging active */

    g_trace_buf[g_trace_buf_idx] = pc;
    g_trace_buf_idx = (g_trace_buf_idx+1) % TRACE_BUF_ENTRIES;

    /* Catch PC=0 bug */
    if (pc < 0x100) {
        CPRINTF("*** WARNING: PC=0x%08x - invalid address!\n", pc);
        _debug(pc);
    }

    if (g_trace)
    {
        static char buff[100];
        static char buff2[100];
        static unsigned int instr_size;
        print68kstate(LOG_DEBUG);
        instr_size = m68k_disassemble(buff, pc, M68K_CPU_TYPE_68040);
        make_hex(buff2, pc, instr_size);
        DPRINTF(LOG_DEBUG, "E %08x: %-20s: %s\n", pc, buff2, buff);
    }

    if (g_stepping)
    {
        _debug(pc);
    }
    else
    {
        if (g_next_pc == pc)
        {
            g_next_pc = 0;
            _update_debug_active();
            _debug(pc);
        }
        else
        {
            for (int i = 0; i<g_num_breakpoints; i++)
            {
                if (g_breakpoints[i] == pc)
                    _debug(pc);
            }
        }
    }
}

/* Functions used only by main() - excluded from library build */
#ifndef LXA_LIBRARY_BUILD
/* Get the directory containing the running binary */
static bool get_binary_dir(char *buf, size_t buf_size)
{
    if (lxa_exe_path(buf, buf_size) < 0)
        return false;
    
    /* Remove the binary name to get the directory */
    char *last_slash = strrchr(buf, '/');
    if (last_slash)
        *last_slash = '\0';
    
    return true;
}

/* Auto-detect ROM path - tries multiple locations like Wine does */
static const char *auto_detect_rom_path(void)
{
    static char path[PATH_MAX];
    static char binary_dir[PATH_MAX];
    struct stat st;
    const char *home = getenv("HOME");
    const char *lxa_prefix = getenv("LXA_PREFIX");
    bool have_binary_dir = get_binary_dir(binary_dir, sizeof(binary_dir));
    
    /* Try paths relative to the binary directory first */
    if (have_binary_dir)
    {
        static char resolved_path[PATH_MAX];
        const char *rel_to_binary[] = {
            "../share/lxa/lxa.rom",              /* FHS style: bin/lxa -> ../share/lxa/lxa.rom */
            "../rom/lxa.rom",                    /* Legacy: bin/lxa -> ../rom/lxa.rom */
            "../../target/rom/lxa.rom",          /* CMake build: host/bin/lxa -> ../../target/rom/lxa.rom */
        };
        
        for (size_t i = 0; i < sizeof(rel_to_binary)/sizeof(rel_to_binary[0]); i++) {
            snprintf(path, sizeof(path), "%s/%s", binary_dir, rel_to_binary[i]);
            if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
                realpath(path, resolved_path);
                return resolved_path;
            }
        }
    }
    
    /* Try locations relative to current working directory */
    const char *try_paths[] = {
        "lxa.rom",                           /* Current directory */
        "src/rom/lxa.rom",                   /* Project root (dev mode) */
    };
    
    for (size_t i = 0; i < sizeof(try_paths)/sizeof(try_paths[0]); i++) {
        if (stat(try_paths[i], &st) == 0 && S_ISREG(st.st_mode)) {
            realpath(try_paths[i], path);
            return path;
        }
    }
    
    /* Try LXA_PREFIX/lxa.rom (if LXA_PREFIX is set) */
    if (lxa_prefix) {
        snprintf(path, sizeof(path), "%s/lxa.rom", lxa_prefix);
        if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
            return path;
        }
    }
    
    /* Try ~/.lxa/lxa.rom */
    if (home) {
        snprintf(path, sizeof(path), "%s/.lxa/lxa.rom", home);
        if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
            return path;
        }
    }
    
    /* Try system-wide locations */
    const char *system_paths[] = {
        "/usr/local/share/lxa/lxa.rom",
        "/usr/share/lxa/lxa.rom",
    };
    
    for (size_t i = 0; i < sizeof(system_paths)/sizeof(system_paths[0]); i++) {
        if (stat(system_paths[i], &st) == 0 && S_ISREG(st.st_mode)) {
            return system_paths[i];
        }
    }
    
    return NULL;
}
#endif /* !LXA_LIBRARY_BUILD (get_binary_dir, auto_detect_rom_path) */

void _debug_add_bp (uint32_t addr)
{
    if (g_num_breakpoints < MAX_BREAKPOINTS)
    {
        g_breakpoints[g_num_breakpoints++] = addr;
        _update_debug_active();
    }
}

static bool _debug_toggle_bp (uint32_t addr)
{
    for (int i=0; i<g_num_breakpoints; i++)
    {
        if (addr==g_breakpoints[i])
        {
            for (int j=i; j<g_num_breakpoints-1; j++)
                g_breakpoints[j] = g_breakpoints[j+1];
            g_num_breakpoints--;
            _update_debug_active();

            return false;
        }
    }

    _debug_add_bp (addr);
    return true;
}

static char *_m68k_regnames[NUM_M68K_REGS] = {
    "d0",
    "d1",
    "d2",
    "d3",
    "d4",
    "d5",
    "d6",
    "d7",
    "a0",
    "a1",
    "a2",
    "a3",
    "a4",
    "a5",
    "a6",
    "a7",
    "pc",
    "sr",
    "sp",
    "usp",
    "isp",
    "msp",
    "sfc",
    "dfc",
    "vbr",
    "cacr",
    "caar"
};

uint32_t _debug_parse_addr(const char *buf)
{
    uint32_t addr = _find_symbol (buf);
    if (addr)
        return addr;
    int n = sscanf (buf, "%x", &addr);
    if (n==1)
    {
        return addr;
    }
    else
    {
        for (int i=0; i<NUM_M68K_REGS; i++)
        {
            if (!strcmp(buf, _m68k_regnames[i]))
                return m68k_get_reg (NULL, i);
        }
    }
    return 0;
}

/* stolen from newlib */

static uint32_t _debug_print_diss (uint32_t pc, uint32_t curPC)
{
    static char buff[100];
    static char buff2[100];
    char *prefix="";

    if (pc==curPC)
    {
        prefix = "--->";
    }
    else
    {
        for (int i=0; i<g_num_breakpoints; i++)
        {
            if (pc==g_breakpoints[i])
                prefix = "[BP]";
        }
    }

    char *name="";
    for (map_sym_t *m=_g_map; m; m=m->next)
    {
        int32_t diff = pc-m->offset;
        if ( (diff>=0) && (diff<MAX_JITTER) )
            name = m->name;
    }

    uint32_t instr_size = m68k_disassemble(buff, pc, M68K_CPU_TYPE_68040);
    make_hex(buff2, pc, instr_size);
    CPRINTF("%-5s0x%08x  %-20s: %-40s (%s)\n", prefix, pc, buff2, buff, name);
    return instr_size;
}

static void _debug_traceback (int n, uint32_t pcFinal)
{
    // dump last n instructions from trace buf:
    uint32_t pc;

    CPRINTF ("Traceback:\n\n");

    n--;

    if (n>TRACE_BUF_ENTRIES)
        n = TRACE_BUF_ENTRIES;

    int idx = g_trace_buf_idx - n ;
    if (idx<0) idx += TRACE_BUF_ENTRIES;
    for (int i = 0; i<n; i++)
    {
        pc = g_trace_buf[idx];
        _debug_print_diss(pc, pcFinal);
        idx = (idx+1) % TRACE_BUF_ENTRIES;
    }

    //pc = pcFinal;
    //_debug_print_diss(pc, "---> ");
    CPRINTF("\n");
}

static void _debug_machine_state (void)
{
    DPRINTF (LOG_INFO, "Machine state:\n\n");
    print68kstate(LOG_INFO);
    DPRINTF (LOG_INFO, "\n");
}

static uint32_t _debug_memdump (uint32_t addr)
{
    CPRINTF ("Memory dump:\n\n");

    hexdump (LOG_INFO, addr, 256);

    CPRINTF ("\n");

    return addr+256;
}

static uint32_t _debug_disassemble (int n, uint32_t pcCur)
{
    unsigned int instr_size;
    uint32_t pc = pcCur;

    for (int i = 0; i<n; i++)
    {
        instr_size = _debug_print_diss(pc, pcCur);
        pc += instr_size;
    }

    CPRINTF("\n");

    return pc;
}

static void _debug_help (void)
{
    CPRINTF ("Available commands:\n\n");
    CPRINTF ("h            - this help screen\n");
    CPRINTF ("c            - continue\n");
    CPRINTF ("r            - registers\n");
    CPRINTF ("s            - step\n");
    CPRINTF ("n            - next\n");
    CPRINTF ("b <addr/reg> - toggle breakpoint\n");
    CPRINTF ("t <num>      - traceback\n");
    CPRINTF ("m <addr/reg> - memory dump\n");
    CPRINTF ("d <addr/reg> - disassemble\n");
    CPRINTF ("S            - symboltable\n");
    CPRINTF ("\n");
}

static void _debug_print_symtab (void)
{
    for (map_sym_t *sym = _g_map; sym; sym=sym->next)
        CPRINTF ("0x%08x %s\n", sym->offset, sym->name);
    CPRINTF ("\n");
}

/* A line from the terminal without its end, NULL at the end of the input (Ctrl-D)
 * and when lxa is to end.  Ctrl-C takes back what has been typed; on_signal()
 * notes it for the program.  Signals are let in only while this waits: one that
 * came just before a read() would be seen after the next line.  For the same
 * reason read() must not wait: with Ctrl-C the terminal forgets what was typed,
 * and while it does so pselect() may see a line that is not there.  The terminal
 * is opened once more for that, since O_NONBLOCK on standard input would be
 * there for the shell, too. */
static char *_debug_read_line(void)
{
    static char line[4097];     /* a terminal hands over 4096 characters at most */
    sigset_t during, before;
    size_t size = 0;
    ssize_t n = 1;
    const char *name = ttyname(STDIN_FILENO);
    int own = name ? open(name, O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC) : -1;
    int terminal = own >= 0 ? own : STDIN_FILENO;

    sigemptyset(&during);
    sigaddset(&during, SIGINT);
    sigaddset(&during, SIGTERM);
    sigaddset(&during, SIGHUP);
    sigprocmask(SIG_BLOCK, &during, &before);
    display_lend_pointer();
    lxa_cli_at_prompt(true);
    fputs(">> ", stderr);
    while (n > 0 && !(size && line[size - 1] == '\n') && !lxa_cli_signaled())
    {
        fd_set in;

        FD_ZERO(&in);
        FD_SET(terminal, &in);
        if (pselect(terminal + 1, &in, NULL, NULL, NULL, &before) >= 0)
        {
            char more[4096];

            n = read(terminal, more, sizeof(more));
            for (ssize_t i = 0; i < n; i++)
            {
                if (more[i] == '\n' && size == sizeof(line) - 1)
                    size--;
                if (size < sizeof(line) - 1)
                    line[size++] = more[i];
            }
            if (n < 0 && errno == EAGAIN)
                n = 1;
        }
        else if (errno != EINTR)
            n = -1;
        else if (lxa_cli_prompt_again())    /* not for the timer's signal */
        {
            size = 0;
            fputs("\n>> ", stderr);
        }
    }
    /* a Ctrl-D behind some text only ends that */
    bool got = size && !lxa_cli_signaled();

    lxa_cli_at_prompt(false);
    sigprocmask(SIG_SETMASK, &before, NULL);
    if (own >= 0)
        close(own);
    if (lxa_cli_break_waits())
    {
        /* the program gets it from the vertical blank: at once, since it may be
         * over before the next frame */
        g_pending_irq |= 1 << 3;
        vclock_end_timeslice();
    }
    if (!got)
    {
        fputs("\n", stderr);
        return NULL;
    }
    line[size] = 0;
    line[strcspn(line, "\n")] = 0;
    return line;
}

void _debug(uint32_t pcFinal)
{
    static bool in_debug = FALSE;

    if (in_debug)
        return;
    in_debug = TRUE;
    g_verbose = true;       /* it was asked for: -d, -b */

    CPRINTF("\n     *** LXA DEBUGGER ***\n\n");

    _debug_traceback (5, pcFinal);

    _debug_disassemble (5, pcFinal);

    _debug_machine_state ();

    /* interactive only on a terminal: otherwise (tests, pylxa) a debugger
     * prompt would read whatever the shared stdin holds, or wait for it */
    if (g_library_mode || !isatty(STDIN_FILENO))
    {
        in_debug = FALSE;
        return;
    }

    // interactive debugger loop

    char* buf;
    uint32_t caddr = pcFinal;
    fputs(CSI "?25h", stderr);  // cursor visible
    while ((buf = _debug_read_line()))
    {
        int l = strlen(buf);
        //CPRINTF ("buf l=%d (%s)\n", l, buf);
        if (!l)
            continue;

        CPRINTF ("\n");

        switch (buf[0])
        {
            case 'h':
            case '?':
                _debug_help();
                break;
            case 'c':
                in_debug = FALSE;
                g_stepping = FALSE;
                _update_debug_active();
                return;
            case 's':
                in_debug = FALSE;
                g_stepping = TRUE;
                _update_debug_active();
                return;
            case 'n':
            {
                static char buff[100];
                in_debug   = FALSE;
                g_stepping = FALSE;
                uint32_t instr_size = m68k_disassemble(buff, pcFinal, M68K_CPU_TYPE_68040);
                g_next_pc = pcFinal+instr_size;
                _update_debug_active();
                return;
            }
            case 'b':
            {
                uint32_t addr = 0;
                if (strlen(buf)>2)
                    addr = _debug_parse_addr (&buf[2]);
                if (addr)
                {
                    if (_debug_toggle_bp (addr))
                        CPRINTF ("   added breakpoint at 0x%08x\n", addr);
                    else
                        CPRINTF ("   removed breakpoint at 0x%08x\n", addr);
                }
                else
                {
                    CPRINTF ("   *** error: failed to parse/resolve breakpoint address\n");
                }
                break;
            }
            case 'r':
                _debug_machine_state ();
                break;
            case 't':
            {
                int num;
                int n = sscanf (buf, "t %d", &num);
                if (n==1)
                    _debug_traceback (num, pcFinal);
                else
                    CPRINTF ("???\n");
                break;
            }
            case 'm':
            {
                uint32_t addr = caddr;
                if (strlen(buf)>2)
                    addr = _debug_parse_addr(&buf[2]);
                if (addr)
                {
                    caddr = _debug_memdump (addr);
                }
                else
                {
                    CPRINTF ("???\n");
                }
                break;
            }
            case 'd':
            {
                uint32_t addr = caddr;
                if (strlen(buf)>2)
                    addr = _debug_parse_addr(&buf[2]);
                if (addr)
                    caddr = _debug_disassemble (10, addr);
                else
                    CPRINTF ("???\n");
                break;
            }
            case 'S':
                _debug_print_symtab ();
                break;
            default:
                CPRINTF("*** unknown command error *** (%s)\n", buf);
        }
    }
    /* the end of the input: the program goes on, and in_debug stays set, so that
     * the debugger does not ask again */
}

#define MAX_LINE_LEN 1024

/* lxa_get_look() */
static char g_look_file[PATH_MAX] = "own";
static char g_look_problem[256];

const char *lxa_get_look(const char **problem)
{
    if (problem)
        *problem = g_look_problem;
    return g_look_file;
}

void lxa_forget_look(void)
{
    strcpy(g_look_file, "own");
    g_look_problem[0] = 0;
}

/* Puts the user's look file into the ROM that was just loaded.  Whatever is wrong
 * with it, the ROM keeps lxa's own look, and the program runs (also for lxa_api.c). */
void lxa_put_look(void)
{
    const char *look = config_get_look();
    char path[PATH_MAX];

    if (!look || !strcmp(look, "own"))
        return;
    if (look_install(g_rom, ROM_SIZE, vfs_expand_home(look, path, sizeof(path)) ? path : look, g_look_problem, sizeof(g_look_problem)))
    {
        strcpy(g_look_file, path);
        return;
    }
    for (char *c = path; *c; c++)
        if ((unsigned char)*c < ' ' || *c == 0x7f)
            *c = '?';
    lxa_error("the look %s cannot be used, lxa's own is: %s", path, g_look_problem);
}

/* Load ROM symbol map - exported for lxa_api.c */
bool _load_rom_map (const char *rom_path)
{
    char map_path[PATH_MAX];
    char line_buf[MAX_LINE_LEN];

    snprintf (map_path, PATH_MAX, "%s.map", rom_path);

    FILE *mapf = fopen (map_path, "r");
    if (!mapf)
    {
        lxa_error ("cannot open %s", map_path);
        return false;
    }

    regex_t reegex;
    int value = regcomp (&reegex, "^[ ]*0x([0-9a-f]+)[ ]*([_a-zA-Z]+)", REG_EXTENDED);
    if (value)
    {
        fprintf (stderr, "*** internal error: regcomp failed\n");
        return false;
    }

    while (fgets (line_buf, MAX_LINE_LEN, mapf))
    {
        //printf("%s\n", line_buf);

        regmatch_t matches[5];

        value = regexec( &reegex, line_buf, 5, matches, 0);
        if (!value)
        {
            //printf ("   *** MATCH *** %d-%d %d-%d %d-%d %d-%d\n",
            //        (int)matches[0].rm_so, (int)matches[0].rm_eo,
            //        (int)matches[1].rm_so, (int)matches[1].rm_eo,
            //        (int)matches[2].rm_so, (int)matches[2].rm_eo,
            //        (int)matches[3].rm_so, (int)matches[3].rm_eo);


            uint32_t offset = 0;
            sscanf(&line_buf[matches[1].rm_so], "%x", &offset);
            int l = matches[2].rm_eo-matches[2].rm_so;
            char *name = malloc(l+1);
            if (!name)
            {
                fprintf (stderr, "OOM\n");
                return false;
            }
            name = strncpy (name, &line_buf[matches[2].rm_so], l);
            name[l]=0;
            //printf ("%-20s at 0x%x\n", name, offset);

            if (!_symtab_add_owned (name, offset, true))
                return false;

        }
    }

    fclose (mapf);

    return true;
}

/*
 * Set console output capture hook for test drivers.
 * When set, all console output will be passed to this callback.
 */
void lxa_set_console_output_hook(void (*hook)(const char *data, int len))
{
    g_console_output_hook = hook;
}

/*
 * Set text interception hook for test drivers (Phase 130).
 * The hook is called from _graphics_Text() before each string is rendered,
 * with the raw string bytes, character count, and screen position.
 */
void lxa_set_text_hook(void (*hook)(const char *str, int len, int x, int y, void *userdata),
                       void *userdata)
{
    g_text_hook          = hook;
    g_text_hook_userdata = userdata;
}

void lxa_clear_text_hook(void)
{
    g_text_hook          = NULL;
    g_text_hook_userdata = NULL;
}

/* When building liblxa as a library, we don't include main() or print_usage() */
#ifndef LXA_LIBRARY_BUILD
/* A wrong value is the default one, not the next setting's, as for the look. */
static void choose_pointer(void)
{
    const char *pointer = config_get_pointer();

    display_set_amiga_pointer(!pointer || strcmp(pointer, "host"));
    if (pointer && strcmp(pointer, "host") && strcmp(pointer, "amiga"))
        lxa_error("the pointer is amiga or host, not %.40s; the Amiga's is shown", pointer);
}

static void print_usage(char *argv[])
{
    printf("lxa - Linux Amiga Emulation Layer\n");
    printf("usage: %s [ options ] [ program [ args... ] ]\n", argv[0]);
    printf("\n");
    printf("Options:\n");
    printf("    -a <name=path>          replace assign (legacy alias for --assign)\n");
    printf("    --assign <name=path>    replace assign target (e.g., Cluster=/path/to/Cluster)\n");
    printf("    --assign-add <name=path> append path to multi-assign search list\n");
    printf("    -b <addr|sym>  add breakpoint, examples: -b _start\n");
    printf("    -c <config>    use config file (default: ~/.lxa/config.ini)\n");
    printf("    -d             show all messages, and the debugger when a program crashes\n");
    printf("    --strict-unimplemented  stop (exit 125) when a stub or unimplemented\n");
    printf("                      system-library function is called\n");
    printf("    --audio, --no-audio  play / mute host sound output (default: on;\n");
    printf("                      also LXA_AUDIO=0/1 or config.ini [audio] enabled)\n");
    printf("    --audio-file <path>  write the sound to a WAV file instead of playing it\n");
    printf("                      (also LXA_AUDIO_FILE=<path>)\n");
    printf("    --clipboard, --no-clipboard  share the host's clipboard or not (default:\n");
    printf("                      on; also LXA_CLIPBOARD=0/1 or config.ini [clipboard] enabled)\n");
    printf("    --deterministic   run on the virtual clock (time derived from emulated\n");
    printf("                      cycles, idle time skipped; reproducible runs)\n");
    printf("    -h, --help     display this help and exit\n");
    printf("    --version      print the version number and exit\n");
    printf("    --rtg          RTG graphics board: Picasso96 modes and chunky screens\n");
    printf("                      (also LXA_RTG=1)\n");
    printf("    --screen       show the whole Amiga screen in one host window: the default; for one\n");
    printf("                      run it overrides rootless_mode = true in config.ini\n");
    printf("    --rootless     a host window of its own for each window on the Workbench\n");
    printf("                      (also config.ini [display] rootless_mode = true)\n");
    printf("    --workbench <size>  Workbench screen: 640x256, 640x512 (default), with --rtg also\n");
    printf("                      800x600 and the like; x4, x8 or x16 behind it: number of\n");
    printf("                      colors (also config.ini [display] workbench)\n");
    printf("    --look <file>  fonts and gadget images of a look file, or own: lxa's own\n");
    printf("                      (also LXA_LOOK=<file> or config.ini [display] look; doc/look.md)\n");
    printf("    --pointer <which>  the mouse pointer on the Amiga screen: amiga (default) or host\n");
    printf("                      (also LXA_POINTER=<which> or config.ini [display] pointer)\n");
    printf("    --stack <bytes>  stack of the program, as the STACK command of a shell sets\n");
    printf("                      it (default: 32768)\n");
    printf("    --profile <path>  write profiling JSON to path on exit\n");
    printf("    -r <rom>       use kickstart ROM (auto-detected if not specified)\n");
    printf("    -v             show lxa's messages on stderr (they are in ~/.lxa/lxa.log)\n");
    printf("    -t             trace mode\n");
    printf("\n");
    printf("If no program is specified, the interactive Amiga shell is launched.\n");
    printf("\n");
    printf("The program is a Linux path, a file in the current directory, a command in C:\n");
    printf("or an Amiga name (SYS:C/Type).  It starts in the current Linux directory, the\n");
    printf("volume CWD:, and gets the arguments as they are, joined by spaces.\n");
    printf("\n");
    printf("Exit code: the program's; 125 lxa cannot start or output is lost,\n");
    printf("126 not an Amiga program, 127 program not found, 139 crash, 130 Ctrl-C twice,\n");
    printf("143 SIGTERM.\n");
    printf("\n");
    printf("Drives:\n");
    printf("    SYS:   System drive (configured via config.ini)\n");
    printf("    HOME:  User's home directory (automatic)\n");
    printf("    CWD:   Current working directory (automatic)\n");
    printf("\n");
    printf("Examples:\n");
    printf("    %s                          # Launch interactive shell\n", argv[0]);
    printf("    %s hello.world              # Run a program\n", argv[0]);
    printf("    %s Type README              # Run a command of C:\n", argv[0]);
    printf("    %s -r /path/to/lxa.rom prog # Specify ROM location\n", argv[0]);
    printf("\n");
    printf("Configuration: ~/.lxa/config.ini (created on first run)\n");
}

#define MAX_PENDING_ASSIGNS 32

typedef enum pending_assign_mode_e {
    PENDING_ASSIGN_REPLACE,
    PENDING_ASSIGN_APPEND
} pending_assign_mode_t;

typedef struct pending_assign_s {
    char name[256];
    char path[PATH_MAX];
    pending_assign_mode_t mode;
} pending_assign_t;

static char *next_argument(int argc, char **argv, int *optind)
{
    const char *option = argv[*optind];

    if (++*optind >= argc) {
        lxa_error("%s needs an argument", option);
        exit(LXA_EXIT_FAILED);
    }
    return argv[*optind];
}

static void unknown_option(const char *option)
{
    lxa_error("unknown option %s (lxa --help lists them)", option);
    exit(LXA_EXIT_FAILED);
}

/* the smallest a 3.1 program can expect, and what fits into the machine for sure */
#define STACK_MIN 4096
#define STACK_MAX (4 * 1024 * 1024)

static uint32_t stack_size(const char *text)
{
    char *end;
    unsigned long bytes = strtoul(text, &end, 10);

    if (*text < '0' || *text > '9' || *end || bytes < STACK_MIN || bytes > STACK_MAX) {
        lxa_error("--stack: %s is not a number of bytes from %d to %d", text, STACK_MIN, STACK_MAX);
        exit(LXA_EXIT_FAILED);
    }
    return bytes;
}

static const char *get_option_value(int argc, char **argv, int *optind,
                                    const char *current_arg, const char *option_name)
{
    size_t option_len = strlen(option_name);

    if (strncmp(current_arg, option_name, option_len) != 0) {
        return NULL;
    }

    if (current_arg[option_len] == '=') {
        return current_arg + option_len + 1;
    }

    if (current_arg[option_len] != '\0') {
        return NULL;
    }

    return next_argument(argc, argv, optind);
}

static void queue_pending_assign(pending_assign_t *pending_assigns, int *num_pending_assigns,
                                 const char *spec, pending_assign_mode_t mode,
                                 const char *option_name)
{
    const char *eq = strchr(spec, '=');
    size_t name_len;

    if (!eq || eq == spec || eq[1] == '\0') {
        lxa_error("%s: %s is not name=path", option_name, spec);
        exit(LXA_EXIT_FAILED);
    }

    if (*num_pending_assigns >= MAX_PENDING_ASSIGNS) {
        lxa_error("too many assign options (at most %d)", MAX_PENDING_ASSIGNS);
        exit(LXA_EXIT_FAILED);
    }

    name_len = (size_t)(eq - spec);
    if (name_len >= sizeof(pending_assigns[*num_pending_assigns].name)) {
        name_len = sizeof(pending_assigns[*num_pending_assigns].name) - 1;
    }

    strncpy(pending_assigns[*num_pending_assigns].name, spec, name_len);
    pending_assigns[*num_pending_assigns].name[name_len] = '\0';
    strncpy(pending_assigns[*num_pending_assigns].path, eq + 1,
            sizeof(pending_assigns[*num_pending_assigns].path) - 1);
    pending_assigns[*num_pending_assigns].path[sizeof(pending_assigns[*num_pending_assigns].path) - 1] = '\0';
    pending_assigns[*num_pending_assigns].mode = mode;
    (*num_pending_assigns)++;
}

int main(int argc, char **argv, char **envp)
{
    char *rom_path = NULL;
    char *config_path = NULL;
    char *profile_path = NULL;
    bool deterministic = false;
    int optind=0;

    /* Pending assigns from command line flags (applied after config is loaded) */
    pending_assign_t pending_assigns[MAX_PENDING_ASSIGNS];
    int num_pending_assigns = 0;

    lxa_cli_catch_signals();
    vfs_init();

    // argument parsing
    for (optind = 1; optind < argc && argv[optind][0] == '-'; optind++)
    {
        /* Handle --help first */
        if (strcmp(argv[optind], "--help") == 0)
        {
            print_usage(argv);
            exit(EXIT_SUCCESS);
        }
        if (strcmp(argv[optind], "--version") == 0)
        {
            printf("lxa %s\n", LXA_VERSION_STRING);
            exit(EXIT_SUCCESS);
        }

        if (strncmp(argv[optind], "--assign-add", strlen("--assign-add")) == 0)
        {
            const char *spec = get_option_value(argc, argv, &optind, argv[optind], "--assign-add");
            if (!spec)
                unknown_option(argv[optind]);

            queue_pending_assign(pending_assigns, &num_pending_assigns, spec,
                                 PENDING_ASSIGN_APPEND, "--assign-add");
            continue;
        }

        if (strncmp(argv[optind], "--assign", strlen("--assign")) == 0)
        {
            const char *spec = get_option_value(argc, argv, &optind, argv[optind], "--assign");
            if (!spec)
                unknown_option(argv[optind]);

            queue_pending_assign(pending_assigns, &num_pending_assigns, spec,
                                 PENDING_ASSIGN_REPLACE, "--assign");
            continue;
        }

        if (strcmp(argv[optind], "--deterministic") == 0)
        {
            deterministic = true;
            continue;
        }

        if (strcmp(argv[optind], "--rtg") == 0)
        {
            rtg_set_enabled(true);
            continue;
        }

        if (strcmp(argv[optind], "--screen") == 0 || strcmp(argv[optind], "--rootless") == 0)
        {
            config_set_rootless_option(argv[optind][2] == 'r');
            continue;
        }

        if (strncmp(argv[optind], "--workbench", strlen("--workbench")) == 0)
        {
            const char *val = get_option_value(argc, argv, &optind, argv[optind], "--workbench");
            if (!val)
                unknown_option(argv[optind]);
            config_set_workbench_option(val);
            continue;
        }

        if (strncmp(argv[optind], "--look", strlen("--look")) == 0)
        {
            const char *val = get_option_value(argc, argv, &optind, argv[optind], "--look");
            if (!val)
                unknown_option(argv[optind]);
            config_set_look_option(val);
            continue;
        }

        if (strncmp(argv[optind], "--pointer", strlen("--pointer")) == 0)
        {
            const char *val = get_option_value(argc, argv, &optind, argv[optind], "--pointer");
            if (!val)
                unknown_option(argv[optind]);
            config_set_pointer_option(val);
            continue;
        }

        if (strcmp(argv[optind], "--audio") == 0 || strcmp(argv[optind], "--no-audio") == 0)
        {
            config_set_audio(argv[optind][2] == 'a');
            continue;
        }

        if (strcmp(argv[optind], "--clipboard") == 0 || strcmp(argv[optind], "--no-clipboard") == 0)
        {
            config_set_clipboard(argv[optind][2] == 'c');
            continue;
        }

        if (strcmp(argv[optind], "--audio-file") == 0)
        {
            const char *val = get_option_value(argc, argv, &optind, argv[optind], "--audio-file");
            if (!val)
                unknown_option(argv[optind]);
            config_set_audio_file(val);
            continue;
        }

        if (strncmp(argv[optind], "--stack", strlen("--stack")) == 0)
        {
            const char *val = get_option_value(argc, argv, &optind, argv[optind], "--stack");
            if (!val)
                unknown_option(argv[optind]);
            g_program_stack = stack_size(val);
            continue;
        }

        if (strcmp(argv[optind], "--strict-unimplemented") == 0)
        {
            lxa_unimpl_set_strict(true);
            continue;
        }

        if (strcmp(argv[optind], "--profile") == 0)
        {
            const char *val = get_option_value(argc, argv, &optind, argv[optind], "--profile");
            if (!val)
                unknown_option(argv[optind]);
            profile_path = (char *)val;
            continue;
        }

        switch (argv[optind][1])
        {
            case 'a':
            {
                queue_pending_assign(pending_assigns, &num_pending_assigns,
                                     next_argument(argc, argv, &optind), PENDING_ASSIGN_REPLACE, "-a");
                break;
            }
            case 'b':
            {
                pending_bp_t *pbp = malloc (sizeof (*pbp));
                strncpy (pbp->name, next_argument(argc, argv, &optind), 256);
                pbp->next = _g_pending_bps;
                _g_pending_bps = pbp;
                break;
            }
            case 'c':
            {
                config_path = next_argument(argc, argv, &optind);
                break;
            }
            case 'd':
                g_debug = true;
                break;
            case 'h':
                print_usage(argv);
                exit(EXIT_SUCCESS);
            case 'r':
            {
                rom_path = next_argument(argc, argv, &optind);
                break;
            }
            case 'v':
                g_verbose = true;
                break;
            case 't':
                g_trace = true;
                _update_debug_active();
                break;
            default:
                unknown_option(argv[optind]);
        }
    }

    {
        char cwd[PATH_MAX];

        if (!getcwd(cwd, sizeof(cwd)))
        {
            lxa_cli_no_directory(strerror(errno));
            exit(LXA_EXIT_FAILED);
        }
    }

    /*
     * Phase 3: Automatic Environment Setup
     * 
     * Check if ~/.lxa exists. If not, create it with the default structure.
     */
    if (!config_path && !vfs_setup_environment() && vfs_get_home_dir())
        exit(LXA_EXIT_FAILED);

    if (config_path) {
        if (!config_load(config_path)) {
            lxa_error("cannot read the configuration %s: %s", config_path, strerror(errno));
            exit(LXA_EXIT_FAILED);
        }
    } else {
        const char *lxa_home = vfs_get_home_dir();
        if (lxa_home) {
            char default_cfg[PATH_MAX];
            snprintf(default_cfg, PATH_MAX, "%s/config.ini", lxa_home);
            config_load(default_cfg);
        }
    }

    workbench_mode_setup();

    if (!vfs_has_sys_drive()) {
        /* No SYS: drive configured - try sys/ subdirectory first, then current directory */
        struct stat st;
        if (stat(DEFAULT_AMIGA_SYSROOT, &st) == 0 && S_ISDIR(st.st_mode)) {
            vfs_add_drive("SYS", DEFAULT_AMIGA_SYSROOT);
        } else {
            vfs_add_drive("SYS", ".");
        }
    }

    {
        char sys[PATH_MAX];
        struct stat st;

        if (!vfs_resolve_path("SYS:", sys, sizeof(sys)) || stat(sys, &st) != 0 || !S_ISDIR(st.st_mode)) {
            lxa_error("SYS: is not there: %s (see the configuration)", sys);
            exit(LXA_EXIT_FAILED);
        }
    }

    /* Set up automatic HOME: and CWD: drives */
    vfs_setup_dynamic_drives();
    vfs_setup_ram_drive();
    
    /* Set up default assigns (C:, S:, LIBS:, etc.) pointing to SYS: subdirectories */
    vfs_setup_default_assigns();

    /* Apply pending assigns from command line flags */
    for (int i = 0; i < num_pending_assigns; i++)
    {
        bool ok;

        if (pending_assigns[i].mode == PENDING_ASSIGN_APPEND)
        {
            ok = vfs_assign_add_path(pending_assigns[i].name, pending_assigns[i].path);
        }
        else
        {
            ok = vfs_assign_add(pending_assigns[i].name, pending_assigns[i].path, ASSIGN_LOCK);
        }

        if (!ok)
        {
            lxa_error("cannot %s assign %s: -> %s",
                      pending_assigns[i].mode == PENDING_ASSIGN_APPEND ? "append to" : "set",
                      pending_assigns[i].name, pending_assigns[i].path);
        }
        else
        {
            DPRINTF(LOG_DEBUG, "lxa: %s assign from command line: %s: -> %s\n",
                    pending_assigns[i].mode == PENDING_ASSIGN_APPEND ? "Appended to" : "Set",
                    pending_assigns[i].name, pending_assigns[i].path);
        }
    }

    if (!rom_path) {
        rom_path = (char *)config_get_rom_path();
        if (!rom_path) {
            rom_path = (char *)auto_detect_rom_path();
            if (!rom_path) {
                lxa_error("lxa.rom not found: install lxa, or name the file with -r");
                exit(LXA_EXIT_FAILED);
            }
        }
    }

    /* Default to interactive shell if no program specified */
    if (argc <= optind)
    {
        g_loadfile = "SYS:System/Shell";
        g_args[0] = '\0';
        g_args_len = 0;
    }
    else
    {
        static char program[PATH_MAX];
        int code = lxa_cli_find_program(argv[optind], program, sizeof(program));

        if (code)
            exit(code);
        g_loadfile = program;

        /* Store remaining arguments for the program */
        g_args_len = 0;
        for (int i = optind + 1; i < argc; i++) {
            int n = snprintf(g_args + g_args_len, MAX_ARGS_LEN - g_args_len, "%s%s",
                             i > optind + 1 ? " " : "", argv[i]);
            /* the ROM adds a newline */
            if (n >= MAX_ARGS_LEN - 1 - g_args_len) {
                lxa_error("the arguments are too long (at most %d characters)", MAX_ARGS_LEN - 2);
                exit(LXA_EXIT_FAILED);
            }
            g_args_len += n;
        }
    }

    {
        const char *log = getenv("LXA_LOG");
        char path[PATH_MAX];

        /* without a file there is no log; that is no reason to stop */
        if (log && *log) {
            if (!util_log_to(log))
                lxa_error("cannot write the log %s: %s", log, strerror(errno));
        } else if (vfs_get_home_dir()) {
            snprintf(path, sizeof(path), "%s/lxa.log", vfs_get_home_dir());
            util_log_to(path);
        }
    }

    DPRINTF (g_verbose ? LOG_INFO : LOG_DEBUG, "lxa:       ROM_START          = 0x%08x\n", ROM_START         );
    DPRINTF (g_verbose ? LOG_INFO : LOG_DEBUG, "lxa:       ROM_END            = 0x%08x\n", ROM_END           );
    DPRINTF (g_verbose ? LOG_INFO : LOG_DEBUG, "lxa:       RAM_START          = 0x%08x\n", RAM_START         );
    DPRINTF (g_verbose ? LOG_INFO : LOG_DEBUG, "lxa:       RAM_END            = 0x%08x\n", RAM_END           );

    // load rom code
    FILE *romf = fopen (rom_path, "r");
    if (!romf)
    {
        lxa_error ("cannot open the ROM %s: %s", rom_path, strerror(errno));
        exit(LXA_EXIT_FAILED);
    }
    if (fread (g_rom, ROM_SIZE, 1, romf) != 1)
    {
        lxa_error ("%s is not an lxa ROM", rom_path);
        exit(LXA_EXIT_FAILED);
    }
    fclose(romf);
    lxa_put_look();
    choose_pointer();

    if (!_load_rom_map(rom_path))
        exit(LXA_EXIT_FAILED);


    // setup memory image

    /* not used: coldstart sets the supervisor stack first (exec.c) */
    uint32_t initial_sp   = FASTRAM_END + 1;
    uint32_t reset_vector = ROM_START+2;

    m68k_write_memory_32 (0, initial_sp);   // m68k initial SP
    m68k_write_memory_32 (4, reset_vector); // m68k reset vector

    uint32_t p = m68k_read_memory_32(ROM_START+4);

    LPRINTF (g_verbose ? LOG_INFO : LOG_DEBUG, "lxa: initial_sp=0x%08x, reset_vector=0x%08x jumps to 0x%08x\n",
             initial_sp, reset_vector, p);

    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68040);  /* the A4000/040 of the reference (Phase 240) */
    m68k_pulse_reset();
    /* the reset vector is consumed: address 0 holds 0 after boot, as on
     * AmigaOS 3.1 (tests/probes/exec/lowmem) */
    m68k_write_memory_32(0, 0);

    /*
     * Initialise the display subsystem (SDL2) before the SIGALRM timer is
     * armed.  SDL_Init() performs X11/Wayland connection setup which involves
     * blocking system calls (connect, poll).  If SIGALRM fires during those
     * calls, SA_RESTART *should* be sufficient, but in practice some display
     * server round-trips fail or hang under repeated signal delivery.
     * Calling display_init() here — before any signals are armed — avoids
     * the race entirely and ensures SDL2 is ready by the time the first
     * EMU_CALL_INT_OPEN_SCREEN arrives.
     */
    display_init();

    /* Phase 201: time model */
    vclock_config_t vcfg = { .deterministic = deterministic };
    vclock_init(&vcfg);
    cia_reset();
    lxa_coverage_init();
    lxa_relay_init_from_env();
    lxa_override_init();

    /*
     * Phase 6.5: Set up timer-driven preemptive multitasking
     *
     * We use setitimer() to generate SIGALRM at ~50Hz (PAL VBlank rate).
     * The signal handler sets g_pending_irq which is checked each iteration.
     * On the deterministic clock VBlank is derived from emulated cycles instead.
     */
    struct itimerval timer;
    if (!deterministic)
    {
        struct sigaction sa;
        sa.sa_handler = sigalrm_handler;
        sa.sa_flags = SA_RESTART;  /* Restart interrupted syscalls */
        sigemptyset(&sa.sa_mask);
        if (sigaction(SIGALRM, &sa, NULL) < 0)
        {
            perror("sigaction");
            exit(LXA_EXIT_FAILED);
        }

        timer.it_value.tv_sec = 0;
        timer.it_value.tv_usec = TIMER_INTERVAL_US;
        timer.it_interval.tv_sec = 0;
        timer.it_interval.tv_usec = TIMER_INTERVAL_US;
        if (setitimer(ITIMER_REAL, &timer, NULL) < 0)
        {
            perror("setitimer");
            exit(LXA_EXIT_FAILED);
        }
    }

    DPRINTF(LOG_DEBUG, "lxa: Timer-driven scheduler enabled at %d Hz\n", 1000000 / TIMER_INTERVAL_US);

    while (g_running && !lxa_cli_must_end())
    {
        if (g_host_frame_due)
        {
            g_host_frame_due = 0;
            lxa_cli_frame();

            /*
             * VBlank time - refresh all displays and poll SDL events.
             * This happens at 50Hz regardless of whether the Amiga has
             * interrupts enabled, ensuring the display stays updated.
             */
            if (display_poll_events())
            {
                g_running = false;  /* Quit requested */
                break;
            }

            (void)_dos_notify_poll();

            /*
             * Run one pass of the copper list (Phase 114).
             * Done per VBlank, before the planar→chunky conversion, so
             * any palette changes the copper performs take effect in
             * the frame currently being presented.
             */
            copper_run_frame();
            pointer_frame();

            /*
             * Update display from Amiga's planar bitmap if configured.
             * This converts the planar data in emulated RAM to chunky pixels
             * so that display_refresh_all() can present them via SDL.
             */
            display_sync_from_amiga(display_get_active());

            display_refresh_all();

            /*
             * Phase 45: Check for expired timer requests.
             * This processes the host-side timer queue and signals completion
             * for any requests whose wake time has passed.
             */
            _timer_check_expired();
        }

        if ((g_pending_irq & (1 << 3)) && (g_intena & INTENA_MASTER) && (g_intena & INTENA_VBLANK))
        {
            g_pending_irq &= ~(1 << 3);
            irq_vblank(true);
        }

        sound_poll();
        cia_poll();

        /*
         * Execute a batch of instructions. The batch size is chosen to be
         * small enough that we check for interrupts frequently (~1000 cycles
         * gives reasonable responsiveness while keeping overhead low).
         * On the deterministic clock, run up to the next frame boundary.
         */
        if (deterministic)
        {
            vclock_execute(cia_limit_slice((int)vclock_cycles_to_next_frame()));
            if (vclock_frame_due())
            {
                g_pending_irq |= (1 << 3);
                g_host_frame_due = 1;
            }
        }
        else
        {
            vclock_execute(1000);
        }
    }

    /* Stop the timer */
    if (!deterministic)
    {
        timer.it_value.tv_sec = 0;
        timer.it_value.tv_usec = 0;
        timer.it_interval.tv_sec = 0;
        timer.it_interval.tv_usec = 0;
        setitimer(ITIMER_REAL, &timer, NULL);
    }

    sound_shutdown();
    lxa_coverage_flush();
    lxa_relay_stop();
    lxa_unimpl_summary();

    if (profile_path)
        lxa_profile_write_json(profile_path);

    return lxa_cli_exit_code(g_rv);
}
#endif /* !LXA_LIBRARY_BUILD */
