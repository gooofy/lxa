#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <exec/initializers.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <exec/errors.h>
#include <exec/lists.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>

#include <devices/console.h>
#include <devices/conunit.h>

#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <clib/intuition_protos.h>
#include <inline/intuition.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <clib/graphics_protos.h>
#include <inline/graphics.h>
#include <clib/keymap_protos.h>
#include <inline/keymap.h>

#include "util.h"

/* strlen is declared in util.h */

/* Forward declaration of console unit structure */
struct LxaConUnit;

/*
 * Console Device Base structure
 * Extended from Library to hold device-specific state for async I/O (Phase 45)
 */
#define MAX_CONSOLE_UNITS 32 /* Maximum number of console units we can track */

struct ConsoleDevBase {
    struct Library   cdb_Library;           /* Standard library structure */
    struct LxaConUnit *cdb_Units[MAX_CONSOLE_UNITS];  /* Active console units */
    UWORD            cdb_NumUnits;          /* Number of active units */
};

/* Console device commands (from devices/console.h) */
#ifndef CD_ASKKEYMAP
#define CD_ASKKEYMAP        (CMD_NONSTD + 0)
#define CD_SETKEYMAP        (CMD_NONSTD + 1)
#define CD_ASKDEFAULTKEYMAP (CMD_NONSTD + 2)
#define CD_SETDEFAULTKEYMAP (CMD_NONSTD + 3)
#endif

#ifndef CMD_CLEAR
#define CMD_CLEAR           CMD_RESET   /* Clear console (same as CMD_RESET for console.device) */
#endif

#define VERSION    40
#define REVISION   4
#define EXDEVNAME  "console"
#define EXDEVVER   " 40.4 (2025/01/17)"

char __aligned _g_console_ExDevName [] = EXDEVNAME ".device";
char __aligned _g_console_ExDevID   [] = EXDEVNAME EXDEVVER;
char __aligned _g_console_Copyright [] = "(C)opyright 2022-2025 by G. Bartsch. Licensed under the MIT License.";

char __aligned _g_console_VERSTRING [] = "\0$VER: " EXDEVNAME EXDEVVER;

extern struct ExecBase      *SysBase;
extern struct GfxBase       *GfxBase;

/* CSI parsing state */
#define CSI_MAX_PARAMS 24   /* further ones are ignored (probe console/params) */

/* Input buffer size, and how much of it is used: a CON: window keeps 511
 * characters (AmigaOS 3.1, probe dos/conrepeat), a program's own unit 252
 * (probe console/keyrepeat) */
#define INPUT_BUF_LEN 512
#define INPUT_KEPT_CON 511
#define INPUT_KEPT_UNIT 252

/* Required console IDCMP flags */

/* Our extended ConUnit with additional state */
struct LxaConUnit {
    struct ConUnit cu;           /* Standard ConUnit at the beginning */
    /* CSI parsing state */
    BOOL   csi_active;
    BOOL   esc_active;
    char   csi_first;            /* first byte after CSI: '?' and '>' are prefixes */
    BOOL   csi_space;            /* a space came: CSI ... SP p/q */
    WORD   csi_params[CSI_MAX_PARAMS];
    UWORD  csi_nparams;          /* parameters complete so far */
    WORD   csi_value;            /* the one being read ... */
    BOOL   csi_have_value;       /* ... and whether it has a digit */
    /* Input buffer */
    char   input_buf[INPUT_BUF_LEN];
    UWORD  input_head;           /* Write position */
    UWORD  input_tail;           /* Read position */
    UWORD  input_released;       /* up to here the CON: handler gives it out: in cooked
                                  * mode the line being edited is not (probe dos/conrepeat) */
    BOOL   input_ended;          /* close gadget or Ctrl-\ in cooked mode: one read of the CON:
                                  * handler gets 0 bytes after all that was typed (probe dos/conend) */
    BOOL   input_had_end;        /* ... has happened in this window (WAIT, probe dos/conwait) */
    BOOL   handler;              /* a CON: window: 3.1's handler always has a read waiting */
    BOOL   raw_from_start;       /* opened in raw mode: its close gadget says nothing, whatever
                                  * the mode is later (probe dos/conauto) */
    struct Task *watcher;        /* gets SIGBREAKF_CTRL_F at the end of the input, see _console_Watch() */
    UWORD  own_first;            /* so many reads of programs come before that one */
    UBYTE  mapped[255];          /* what the keymap gives for a key: a string's length is a byte
                                  * (probe intuition/keystrings) */
    BOOL   line_mode;            /* cooked: echo and line editing for the CON: handler,
                                  * _console_SetMode(); a program's own unit has neither
                                  * (probe console/rawread) */
    /* Cursor state */
    BOOL   cursor_visible;       /* Whether cursor should be displayed */
    BOOL   cursor_drawn;         /* Whether cursor is currently rendered */
    BOOL   cursor_late;          /* it is to change, but the layer was not free */
    BOOL   cursor_ghosted;       /* drawn as in an inactive window */
    WORD   cursor_x, cursor_y;   /* pixel position it was drawn at */
    BOOL   window_closed;        /* the program closed the window before the unit */
    UBYTE  erase_pen;            /* default background (CSI >nm): cleared areas */
    BOOL   wrap_pending;         /* the last automatic wrap has not been left yet: */
    WORD   wrap_x, wrap_y;       /* ... the cursor position it led to */
    /*
     * Held by a command, or by the service in input.device's task.
     * Lock order: LayerInfo, layer, unit->lock.  A program may write to its
     * console while it holds locks of layers.library (BeginRefresh() of any
     * window locks its layers), so nobody waits for LayerInfo or a layer while
     * holding this one.  A write takes the layer first, as on 3.1, where it
     * waits for it too.  Everybody else gets by without: a read is served
     * whoever holds the layer (3.1), and the service must not wait for a
     * program at all.  They only attempt it (probe console/locks).  Nothing
     * that handles input events may be called with the unit locked either:
     * that moves and sizes windows.
     */
    struct SignalSemaphore lock;
    struct Layer *layer;         /* the window's layer while the holder of `lock' has it too */
    BOOL   damaged;              /* the window waits for its repair by the service */
    BOOL   stale;                /* ... all of it: the text changed, the raster did not */
    UWORD sizing;                /* the window is being sized, see _console_WindowSizing() */
    volatile UWORD busy;         /* commands in progress: the VBlank hook keeps off */
    /* Line editing state */
    UWORD  line_start_x;         /* X position where current input line started */
    UWORD  line_start_y;         /* Y position where current input line started */
    /* Mode flags (LNM, ASM, AWM) */
    BOOL   lf_mode;              /* LF mode: TRUE = LF acts as CR+LF */
    BOOL   autowrap_mode;        /* Auto-wrap mode: TRUE = wrap at right edge */
    BOOL   autoscroll_mode;      /* Auto-scroll mode: TRUE = scroll when at bottom */
    BOOL   shift_out;            /* SHIFT OUT active: set MSB on output characters */
    /* SGR (text attributes) state */
    BOOL   sgr_bold;             /* Bold/bright text */
    BOOL   sgr_faint;            /* Faint/dim text */
    BOOL   sgr_italic;           /* Italic text (usually shown as inverse on Amiga) */
    BOOL   sgr_underline;        /* Underline text */
    BOOL   sgr_inverse;          /* Inverse video */
    BOOL   sgr_concealed;        /* Concealed/hidden text */
    /* Saved colors for inverse mode toggle */
    BYTE   saved_fg;             /* Original foreground pen */
    BYTE   saved_bg;             /* Original background pen */
    /* Tab stops - 80 maximum (RKRM standard) */
    UWORD  tab_stops[80];
    /* Scrolling region (for DECSTBM and Amiga '{' sequence) */
    WORD   scroll_top;           /* Top line of scrolling region (0-based) */
    WORD   scroll_bottom;        /* Bottom line of scrolling region (0-based) */
    /* Unit mode */
    UWORD  unit_mode;            /* CONU_STANDARD, CONU_CHARMAP, or CONU_SNIPMAP */
    BOOL   use_keymap;           /* TRUE if using custom keymap (CONU_CHARMAP/SNIPMAP) */
    UWORD  raw_prev1;            /* Previous raw key (upper=code, lower=qualifier) */
    UWORD  raw_prev2;            /* Raw key before raw_prev1 */
    APTR   scrollback_gadget;    /* Optional scrollback gadget */
    ULONG  scrollback_max_lines; /* Maximum retained scrollback lines */
    ULONG  scrollback_line_count;/* Current retained scrollback lines */
    ULONG  scrollback_position;  /* Top visible line from scrollback start */
    UWORD  text_cols;            /* Visible text columns */
    UWORD  text_rows;            /* Visible text rows */
    char   *visible_text;        /* Visible text cell buffer */
    UWORD  *visible_attr;        /* per cell: fg pen | bg pen << 8 | style << 12 (repaint) */
    char   *scrollback_text;     /* Scrollback text cell buffer */
    struct MsgPort *input_port;  /* input events Intuition passes on (not the window's IDCMP) */
    WORD   known_width;          /* window size the console geometry was computed for */
    WORD   known_height;
    BOOL   auto_page_length;     /* Use geometry-derived page length */
    BOOL   auto_line_length;     /* Use geometry-derived line length */
    BOOL   auto_left_offset;     /* Use geometry-derived left offset */
    BOOL   auto_top_offset;      /* Use geometry-derived top offset */
    UWORD  page_length;          /* Explicit page length in character rows */
    UWORD  line_length;          /* Explicit line length in character columns */
    WORD   left_offset;          /* Explicit left offset in pixels */
    WORD   top_offset;           /* Explicit top offset in pixels */
    struct List reads;           /* CMD_READs that wait, served in order (probe console/tworeads) */
};

/* lxa_graphics.c: non-blocking display refresh (also safe in interrupts) */
extern VOID _graphics_RefreshAllScreens(void);
extern VOID _input_device_ConsoleSignal(void);   /* lxa_dev_input.c */

/* CONU_LIBRARY requests carry io_Unit == -1: no console unit */
#define CONSOLE_UNIT(io) ((((struct IORequest *)(io))->io_Unit == (struct Unit *)-1) ? NULL : \
                          (struct LxaConUnit *)((struct IORequest *)(io))->io_Unit)

static void console_copy_keymap(struct KeyMap *dest, const struct KeyMap *src)
{
    if (!dest || !src) {
        return;
    }

    dest->km_LoKeyMapTypes = src->km_LoKeyMapTypes;
    dest->km_LoKeyMap = src->km_LoKeyMap;
    dest->km_LoCapsable = src->km_LoCapsable;
    dest->km_LoRepeatable = src->km_LoRepeatable;
    dest->km_HiKeyMapTypes = src->km_HiKeyMapTypes;
    dest->km_HiKeyMap = src->km_HiKeyMap;
    dest->km_HiCapsable = src->km_HiCapsable;
    dest->km_HiRepeatable = src->km_HiRepeatable;
}

/* keymap.library calls through the proper inline stubs: the former
 * hand-made a6 calls corrupted the frame pointer (Phase 222f / 220) */
static struct KeyMap *console_ask_keymap_default(struct Library *KeymapBase)
{
    return AskKeyMapDefault();
}

static void console_set_keymap_default(struct Library *KeymapBase, struct KeyMap *map)
{
    SetKeyMapDefault(map);
}

static BOOL console_load_default_keymap(struct KeyMap *dest)
{
    struct Library *KeymapBase;
    struct KeyMap *default_keymap;

    if (!dest) {
        return FALSE;
    }

    KeymapBase = OpenLibrary((STRPTR)"keymap.library", 0);
    if (KeymapBase) {
        default_keymap = console_ask_keymap_default(KeymapBase);

        if (default_keymap) {
            console_copy_keymap(dest, default_keymap);
            CloseLibrary(KeymapBase);
            return TRUE;
        }

        CloseLibrary(KeymapBase);
    }

    return FALSE;
}

/* prev: the keys pressed before (ie_Prev1DownCode ...), for dead keys; 0: none.
 * What the keymap gives nothing for is nothing: repeats of keys that do not
 * repeat, keys without a character (AmigaOS 3.1, probe console/keyrepeat) */
static WORD console_map_rawkey(struct LxaConUnit *unit, UWORD rawkey, UWORD qualifier, ULONG prev,
                               STRPTR buffer, LONG length)
{
    struct Library *KeymapBase;
    struct InputEvent event = {0};
    struct KeyMap *map = NULL;

    if (!buffer || length <= 0) {
        return 0;
    }

    KeymapBase = OpenLibrary((STRPTR)"keymap.library", 0);
    if (KeymapBase) {
        WORD result;

        if (unit && unit->use_keymap) {
            map = &unit->cu.cu_KeyMapStruct;
        }

        event.ie_Class = IECLASS_RAWKEY;
        event.ie_Code = rawkey;
        event.ie_Qualifier = qualifier;
        event.ie_EventAddress = (APTR)prev;

        result = MapRawKey(&event, buffer, length, map);
        CloseLibrary(KeymapBase);
        return result > 0 ? result : 0;
    }
    return 0;
}

/*
 * Forward declarations
 */
static void console_process_csi(struct LxaConUnit *unit, char final);
static void console_scroll_up(struct LxaConUnit *unit, LONG n);
static void console_scroll_down(struct LxaConUnit *unit, LONG n);
static void console_newline(struct LxaConUnit *unit);
static void console_carriage_return(struct LxaConUnit *unit);
static void console_process_char(struct LxaConUnit *unit, char c);
static void console_draw_cursor(struct LxaConUnit *unit);
static BOOL console_may_draw(struct LxaConUnit *unit);
static void console_clear_text_area(struct LxaConUnit *unit);
static void console_cursor_moved(struct LxaConUnit *unit);
static BOOL console_take_wrap(struct LxaConUnit *unit);
static void console_cursor_forward(struct LxaConUnit *unit, LONG n);
static void console_hide_cursor(struct LxaConUnit *unit);
static void console_clear_to_bol(struct LxaConUnit *unit);
static void console_clear_line(struct LxaConUnit *unit);
static void console_clear_to_bos(struct LxaConUnit *unit);
static void console_insert_char(struct LxaConUnit *unit, int n);
static void console_delete_char(struct LxaConUnit *unit, int n);
static void console_cursor_up(struct LxaConUnit *unit, LONG n);
static void console_cursor_down(struct LxaConUnit *unit, LONG n);
static void console_init_tab_stops(struct LxaConUnit *unit);
static void console_complete_reads(struct LxaConUnit *unit);
static void console_update_window_geometry(struct LxaConUnit *unit);
static void console_sync_text_geometry(struct LxaConUnit *unit);
static void console_refresh_scrollback_view(struct LxaConUnit *unit);
extern VOID _intuition_set_console_port(struct Window *window, struct MsgPort *port, BOOL attach);
extern BOOL _intuition_has_console_port(struct Window *window, struct MsgPort *port);
extern BOOL _intuition_menus_shown(const struct Screen *screen);
static BOOL console_raw_event_enabled(struct LxaConUnit *unit, UBYTE event_class);
static void console_emit_raw_event_report(struct LxaConUnit *unit,
                                          UBYTE event_class,
                                          UBYTE event_subclass,
                                          UWORD code,
                                          UWORD qualifier,
                                          UWORD x,
                                          UWORD y,
                                          ULONG seconds,
                                          ULONG micros);

/*
 * Initialize a ConUnit for a window
 */
static struct LxaConUnit *console_create_unit(struct Window *window)
{
    struct LxaConUnit *unit;
    
    if (!window) {
        LPRINTF(LOG_ERROR, "_console: console_create_unit() window is NULL\n");
        return NULL;
    }
    
    unit = (struct LxaConUnit *)AllocMem(sizeof(struct LxaConUnit), MEMF_PUBLIC | MEMF_CLEAR);
    if (!unit) {
        LPRINTF(LOG_ERROR, "_console: console_create_unit() failed to allocate memory\n");
        return NULL;
    }
    
    InitSemaphore(&unit->lock);

    /* Initialize the message port */
    unit->cu.cu_MP.mp_Flags = PA_SIGNAL;
    unit->cu.cu_MP.mp_SigBit = SIGB_SINGLE;
    unit->cu.cu_MP.mp_SigTask = FindTask(NULL);
    /* Initialize the message list (NewList inline) */
    unit->cu.cu_MP.mp_MsgList.lh_Head = (struct Node *)&unit->cu.cu_MP.mp_MsgList.lh_Tail;
    unit->cu.cu_MP.mp_MsgList.lh_Tail = NULL;
    unit->cu.cu_MP.mp_MsgList.lh_TailPred = (struct Node *)&unit->cu.cu_MP.mp_MsgList.lh_Head;
    
    /* Store the window pointer */
    unit->cu.cu_Window = window;
    /* the window's font and its cell (AmigaOS 3.1, probe console/conunit;
     * Fish MicroEmacs sizes its terminal from cu_Font) */
    if (window->RPort && window->RPort->Font)
    {
        struct TextFont *tf = window->RPort->Font;
        unit->cu.cu_Font = tf;
        unit->cu.cu_TxHeight = tf->tf_YSize;
        unit->cu.cu_TxWidth = tf->tf_XSize;
        unit->cu.cu_TxBaseline = tf->tf_Baseline;
        unit->cu.cu_TxSpacing = window->RPort->TxSpacing;
    }
    unit->auto_page_length = TRUE;
    unit->auto_line_length = TRUE;
    unit->auto_left_offset = TRUE;
    unit->auto_top_offset = TRUE;
    console_update_window_geometry(unit);
    
    /* Initialize cursor position to top-left */
    unit->cu.cu_XCP = 0;
    unit->cu.cu_YCP = 0;
    unit->cu.cu_XCCP = 0;
    unit->cu.cu_YCCP = 0;
    
    /* Initialize colors */
    unit->cu.cu_FgPen = 1;  /* Default foreground (usually white/black) */
    unit->cu.cu_BgPen = 0;  /* Default background */
    unit->erase_pen = 0;
    unit->cu.cu_Mask = 1;         /* see console_pens_changed() */
    unit->cu.cu_DrawMode = JAM2;  /* Draw both foreground and background */
    
    /* Initialize CSI parsing state */
    unit->csi_active = FALSE;
    unit->esc_active = FALSE;
    
    /* Initialize input buffer */
    unit->input_head = 0;
    unit->input_tail = 0;
    unit->line_mode = FALSE;
    
    /* Initialize cursor state */
    unit->cursor_visible = TRUE;  /* Cursor visible by default */
    unit->cursor_drawn = FALSE;
    
    /* Initialize line editing state */
    unit->line_start_x = 0;
    unit->line_start_y = 0;
    
    /* Initialize mode flags */
    unit->lf_mode = TRUE;         /* LF is a newline by default (probe console/linefeed) */
    unit->autowrap_mode = TRUE;   /* Auto-wrap on by default */
    unit->autoscroll_mode = TRUE; /* Auto-scroll on by default */
    unit->shift_out = FALSE;      /* SHIFT OUT off by default */
    
    /* Initialize SGR state */
    unit->sgr_bold = FALSE;
    unit->sgr_faint = FALSE;
    unit->sgr_italic = FALSE;
    unit->sgr_underline = FALSE;
    unit->sgr_inverse = FALSE;
    unit->sgr_concealed = FALSE;
    unit->saved_fg = 1;
    unit->saved_bg = 0;
    
    /* Initialize tab stops (every 8 columns) */
    console_init_tab_stops(unit);
    
    /* Initialize scrolling region (full screen by default) */
    unit->scroll_top = 0;
    unit->scroll_bottom = unit->cu.cu_YMax;
    
    /* Initialize unit mode (will be set in OpenDevice) */
    unit->unit_mode = CONU_STANDARD;
    unit->use_keymap = FALSE;

    /* Initialize pending read (Phase 45: async I/O) */
    NEWLIST(&unit->reads);
    unit->raw_prev1 = 0;
    unit->raw_prev2 = 0;
    unit->scrollback_gadget = NULL;
    unit->scrollback_max_lines = 0;
    unit->scrollback_line_count = 0;
    unit->scrollback_position = 0;
    /* The console reads the window's input from its own port: Intuition
     * delivers there what the window's IDCMP does not take.  It never
     * touches the window's IDCMP (AmigaOS 3.1, tests/console/idcmp_console). */
    unit->input_port = (struct MsgPort *)AllocMem(sizeof(struct MsgPort), MEMF_PUBLIC | MEMF_CLEAR);
    if (unit->input_port) {
        unit->input_port->mp_Node.ln_Type = NT_MSGPORT;
        unit->input_port->mp_Flags = PA_IGNORE;
        NEWLIST(&unit->input_port->mp_MsgList);
        _intuition_set_console_port(window, unit->input_port, TRUE);
    }
    unit->known_width = window->Width;
    unit->known_height = window->Height;

    LPRINTF(LOG_INFO, "_console: Created ConUnit for window 0x%08lx: XMax=%d YMax=%d XRSize=%d YRSize=%d\n",
            (ULONG)window, unit->cu.cu_XMax, unit->cu.cu_YMax, unit->cu.cu_XRSize, unit->cu.cu_YRSize);
    LPRINTF(LOG_INFO, "_console:   Raster area: origin=(%d,%d) extant=(%d,%d)\n",
            unit->cu.cu_XROrigin, unit->cu.cu_YROrigin, unit->cu.cu_XRExtant, unit->cu.cu_YRExtant);
    
    return unit;
}

/*
 * Destroy a ConUnit
 */
/*
 * A program may close the window before the unit (AmigaOS 3.1 hangs then):
 * from there on the unit has no window, what is written goes nowhere and reads
 * wait until they are aborted.  To be called before cu_Window is used.
 */
static void console_check_window(struct LxaConUnit *unit)
{
    if (unit->cu.cu_Window && unit->input_port &&
        !_intuition_has_console_port(unit->cu.cu_Window, unit->input_port)) {
        unit->cu.cu_Window = NULL;
        unit->cursor_drawn = FALSE;
        unit->damaged = FALSE;
        unit->stale = FALSE;
        unit->window_closed = TRUE;
        if (unit->watcher)          /* no input comes any more: see _console_InputEnded() */
            Signal(unit->watcher, SIGBREAKF_CTRL_F);
    }
}

static void console_destroy_unit(struct LxaConUnit *unit)
{
    if (unit) {
        if (unit->input_port) {
            struct Message *msg;
            if (unit->cu.cu_Window)
                _intuition_set_console_port(unit->cu.cu_Window, unit->input_port, FALSE);
            while ((msg = GetMsg(unit->input_port)) != NULL)
                ReplyMsg(msg);
            FreeMem(unit->input_port, sizeof(struct MsgPort));
        }
        if (unit->visible_text) {
            FreeMem(unit->visible_text, unit->text_cols * unit->text_rows);
        }
        if (unit->visible_attr) {
            FreeMem(unit->visible_attr, unit->text_cols * unit->text_rows * sizeof(UWORD));
        }
        if (unit->scrollback_text) {
            FreeMem(unit->scrollback_text, unit->text_cols * unit->scrollback_max_lines);
        }
        FreeMem(unit, sizeof(struct LxaConUnit));
    }
}

/*
 * The window's interior in the coordinates of window->RPort, which the unit
 * draws through.  In a GIMMEZEROZERO window that RastPort belongs to the inner
 * layer, whose origin is already inside the borders (probe console/gzzunit).
 */
static void console_interior(const struct Window *window, struct Rectangle *r)
{
    if (window->Flags & WFLG_GIMMEZEROZERO) {
        r->MinX = 0;
        r->MinY = 0;
        r->MaxX = window->GZZWidth - 1;
        r->MaxY = window->GZZHeight - 1;
    } else {
        r->MinX = window->BorderLeft;
        r->MinY = window->BorderTop;
        r->MaxX = window->Width - window->BorderRight - 1;
        r->MaxY = window->Height - window->BorderBottom - 1;
    }
}

/*
 * The unit draws through the window's RastPort, but what the program set there
 * (write mask, outline pen, area pattern, spacing, ...) has no influence on it, and the
 * program finds everything as it left it (probe console/rpattrs).
 */
static void console_begin_draw(struct RastPort *rp, struct RastPort *save, UBYTE mask)
{
    *save = *rp;
    rp->Mask = mask;
    rp->Flags &= ~AREAOUTLINE;
    rp->AreaPtrn = NULL;
    rp->AreaPtSz = 0;
    rp->TxSpacing = 0;
}

static void console_end_draw(struct RastPort *rp, const struct RastPort *save)
{
    *rp = *save;
}

/*
 * AmigaOS 3.1 scrolls and draws in the first bitplane only (cu_Mask 1) until a
 * pen above 1 is selected, then in all of them.  What the program drew in the
 * other planes stays where it is (KickPascal's status line).  The unit goes
 * back to one plane when the display is cleared from its first cell on, or
 * reset, while no such pen is selected (probe console/scrollplanes).
 */
static void console_pens_changed(struct LxaConUnit *unit, BOOL cleared)
{
    if (((UBYTE)unit->cu.cu_FgPen | (UBYTE)unit->cu.cu_BgPen | unit->erase_pen) > 1)
        unit->cu.cu_Mask = (BYTE)0xFF;
    else if (cleared)
        unit->cu.cu_Mask = 1;
    else
        return;
    unit->cu.cu_Window->RPort->Mask = (UBYTE)unit->cu.cu_Mask;
}

/* Erasing works on all planes. */
static void console_erase_rect(struct LxaConUnit *unit, struct RastPort *rp,
                               WORD x1, WORD y1, WORD x2, WORD y2)
{
    UBYTE mask = rp->Mask;

    if (!console_may_draw(unit))
        return;
    rp->Mask = 0xFF;
    SetAPen(rp, unit->erase_pen);
    SetDrMd(rp, JAM2);
    RectFill(rp, x1, y1, x2, y2);
    rp->Mask = mask;
}

static void console_update_window_geometry(struct LxaConUnit *unit)
{
    struct Rectangle interior;
    struct Window *window;
    struct RastPort *rp;
    struct TextFont *font;
    struct BitMap *bm;
    WORD width;
    WORD height;
    WORD old_ymax;
    BOOL full_scroll_region;
    WORD origin_x;
    WORD origin_y;
    WORD raster_width;
    WORD raster_height;
    UWORD cols;
    UWORD rows;

    if (!unit || !unit->cu.cu_Window) {
        return;
    }

    window = unit->cu.cu_Window;
    unit->known_width = window->Width;
    unit->known_height = window->Height;
    rp = window->RPort;
    bm = rp ? rp->BitMap : NULL;

    old_ymax = unit->cu.cu_YMax;
    full_scroll_region = (unit->scroll_top == 0 && unit->scroll_bottom == old_ymax);

    if (rp) {
        font = rp->Font;
        if (font) {
            unit->cu.cu_XRSize = font->tf_XSize;
            unit->cu.cu_YRSize = font->tf_YSize;
        } else {
            unit->cu.cu_XRSize = 8;
            unit->cu.cu_YRSize = 8;
        }
    } else {
        unit->cu.cu_XRSize = 8;
        unit->cu.cu_YRSize = 8;
    }

    console_interior(window, &interior);

    raster_width = bm ? (WORD)GetBitMapAttr(bm, BMA_WIDTH) : window->Width;
    raster_height = bm ? (WORD)bm->Rows : window->Height;

    origin_x = unit->auto_left_offset ? interior.MinX : unit->left_offset;
    origin_y = unit->auto_top_offset ? interior.MinY : unit->top_offset;

    if (origin_x < 0)
        origin_x = 0;
    if (origin_y < 0)
        origin_y = 0;
    if (origin_x >= raster_width)
        origin_x = raster_width > 0 ? raster_width - 1 : 0;
    if (origin_y >= raster_height)
        origin_y = raster_height > 0 ? raster_height - 1 : 0;

    unit->cu.cu_XROrigin = origin_x;
    unit->cu.cu_YROrigin = origin_y;

    if (unit->auto_line_length)
    {
        width = interior.MaxX - origin_x + 1;
    }
    else
    {
        LONG explicit_extant = (LONG)origin_x + ((LONG)unit->line_length * unit->cu.cu_XRSize) - 1;
        if (explicit_extant >= raster_width)
            explicit_extant = raster_width - 1;
        width = (WORD)explicit_extant - origin_x + 1;
    }

    if (unit->auto_page_length)
    {
        height = interior.MaxY - origin_y + 1;
    }
    else
    {
        LONG explicit_extant = (LONG)origin_y + ((LONG)unit->page_length * unit->cu.cu_YRSize) - 1;
        if (explicit_extant >= raster_height)
            explicit_extant = raster_height - 1;
        height = (WORD)explicit_extant - origin_y + 1;
    }

    if (width < unit->cu.cu_XRSize) {
        width = unit->cu.cu_XRSize;
    }
    if (height < unit->cu.cu_YRSize) {
        height = unit->cu.cu_YRSize;
    }

    cols = unit->auto_line_length ? (UWORD)(width / unit->cu.cu_XRSize) : unit->line_length;
    rows = unit->auto_page_length ? (UWORD)(height / unit->cu.cu_YRSize) : unit->page_length;

    if (cols == 0)
        cols = 1;
    if (rows == 0)
        rows = 1;

    unit->cu.cu_XMax = cols - 1;
    unit->cu.cu_YMax = rows - 1;

    /* The raster ends with the last whole cell: partial cells at the right and
     * bottom edges are never scrolled or erased (probe console/partcell). */
    unit->cu.cu_XRExtant = origin_x + (unit->auto_line_length ? cols * unit->cu.cu_XRSize : width) - 1;
    unit->cu.cu_YRExtant = origin_y + (unit->auto_page_length ? rows * unit->cu.cu_YRSize : height) - 1;

    if (unit->cu.cu_XCP > unit->cu.cu_XMax) {
        unit->cu.cu_XCP = unit->cu.cu_XMax;
    }
    if (unit->cu.cu_YCP > unit->cu.cu_YMax) {
        unit->cu.cu_YCP = unit->cu.cu_YMax;
    }
    if (unit->cu.cu_XCCP > unit->cu.cu_XMax) {
        unit->cu.cu_XCCP = unit->cu.cu_XMax;
    }
    if (unit->cu.cu_YCCP > unit->cu.cu_YMax) {
        unit->cu.cu_YCCP = unit->cu.cu_YMax;
    }

    if (full_scroll_region) {
        unit->scroll_top = 0;
        unit->scroll_bottom = unit->cu.cu_YMax;
    } else {
        if (unit->scroll_top > unit->cu.cu_YMax) {
            unit->scroll_top = unit->cu.cu_YMax;
        }
        if (unit->scroll_bottom > unit->cu.cu_YMax) {
            unit->scroll_bottom = unit->cu.cu_YMax;
        }
        if (unit->scroll_top >= unit->scroll_bottom) {
            unit->scroll_top = 0;
            unit->scroll_bottom = unit->cu.cu_YMax;
        }
    }

    console_sync_text_geometry(unit);

    if (unit->scrollback_position != unit->scrollback_line_count) {
        console_refresh_scrollback_view(unit);
    }
}

/*
 * Input buffer management
 */
static BOOL input_buf_empty(struct LxaConUnit *unit)
{
    return unit->input_head == unit->input_tail;
}

static UWORD input_buf_count(struct LxaConUnit *unit)
{
    return (unit->input_head + INPUT_BUF_LEN - unit->input_tail) % INPUT_BUF_LEN;
}

static void input_buf_put(struct LxaConUnit *unit, char c)
{
    BOOL ends = c == '\r' || c == '\n';
    UWORD kept = unit->handler ? INPUT_KEPT_CON : INPUT_KEPT_UNIT;

    /* room for the Return that ends a line */
    if (input_buf_count(unit) >= (unit->line_mode && !ends ? kept - 1 : kept))
        return;
    unit->input_buf[unit->input_head] = c;
    unit->input_head = (unit->input_head + 1) % INPUT_BUF_LEN;
    if (!unit->line_mode || ends)
        unit->input_released = unit->input_head;
}

static char input_buf_get(struct LxaConUnit *unit)
{
    char c;
    if (input_buf_empty(unit)) return 0;
    if (unit->input_released == unit->input_tail)   /* taken from the line being edited */
        unit->input_released = (unit->input_tail + 1) % INPUT_BUF_LEN;
    c = unit->input_buf[unit->input_tail];
    unit->input_tail = (unit->input_tail + 1) % INPUT_BUF_LEN;
    return c;
}

/* the end of the input: the line being edited goes out, then nothing, once */
static void input_buf_end(struct LxaConUnit *unit)
{
    unit->input_released = unit->input_head;
    unit->input_ended = unit->input_had_end = TRUE;
    /* told once for each end, not as long as nobody has read it: the watcher
     * comes through here itself, and would never sleep (probe dos/conagain) */
    if (unit->watcher)
        Signal(unit->watcher, SIGBREAKF_CTRL_F);
}

static void input_buf_clear(struct LxaConUnit *unit)
{
    if (!unit) {
        return;
    }

    unit->input_head = 0;
    unit->input_tail = 0;
    unit->input_released = 0;
    unit->input_ended = FALSE;
}

BOOL _console_InputWaiting(struct IOStdReq *iostd);

LONG _console_SetMode(struct IOStdReq *iostd, LONG mode)
{
    struct LxaConUnit *unit;

    if (!iostd) {
        return FALSE;
    }

    unit = CONSOLE_UNIT(iostd);
    if (!unit) {
        return FALSE;
    }

    /* what came so far is the old mode's: 3.1's handler took it at once
     * (probe dos/conend) */
    if (unit->handler)
        _console_InputWaiting(iostd);
    else
        unit->raw_from_start = mode != 0 && mode != 2;
    unit->handler = TRUE;       /* only the CON: handler sets a mode */
    switch (mode) {             /* what was typed stays (probe dos/conrepeat) */
        case 0:
        case 2:
            unit->line_mode = TRUE;
            break;

        case 1:
        default:
            /* AmigaOS 3.1 accepts any other mode as well (reference: SetMode
             * with 99 succeeds) - like RAW, as for 1 */
            unit->line_mode = FALSE;
            break;
    }

    return TRUE;
}

/* The CON: handler's reads get what is released.  A program's own read on the
 * unit of a CON: window gets nothing of that, see console_own_reads(). */
static BOOL console_input_there(struct LxaConUnit *unit, struct IOStdReq *iostd)
{
    if (iostd->io_Offset == LXA_CON_HANDLER_READ)
        return unit->input_released != unit->input_tail;
    return !unit->handler && !input_buf_empty(unit);
}

/* is there an answer for this read?  The end of the input is one, too */
static BOOL console_input_ready(struct LxaConUnit *unit, struct IOStdReq *iostd)
{
    return console_input_there(unit, iostd) ||
           (unit->input_ended && iostd->io_Offset == LXA_CON_HANDLER_READ);
}

static LONG console_consume_input(struct LxaConUnit *unit, struct IOStdReq *iostd)
{
    char *data = (char *)iostd->io_Data;
    LONG len = iostd->io_Length;
    LONG count = 0;

    if (!data)
        return 0;
    if (!console_input_there(unit, iostd)) {
        unit->input_ended = FALSE;
        return 0;
    }
    while (count < len && console_input_there(unit, iostd)) {
        char c = input_buf_get(unit);
        data[count++] = c;

        if (unit->line_mode && (c == '\r' || c == '\n')) {
            break;
        }
    }

    return count;
}

/* the read of a program that waits at the unit of a CON: window; n: that many
 * come before it */
static struct IOStdReq *console_own_read(struct LxaConUnit *unit, UWORD n)
{
    struct Node *node;

    for (node = unit->reads.lh_Head; node->ln_Succ; node = node->ln_Succ)
        if (((struct IOStdReq *)node)->io_Offset != LXA_CON_HANDLER_READ && n-- == 0)
            return (struct IOStdReq *)node;
    return NULL;
}

/*
 * 3.1's CON: handler has a read for one byte at its unit all the time, and sends
 * the next one as soon as it has an answer.  So a program that reads the same
 * unit takes turns with it, and gets what the keymap says, neither edited nor
 * echoed: 0x0d for Return (probe dos/conowncr).  Gives the programs what is
 * theirs of a key or a report; what is the handler's stays in `data', and the
 * result says how much that is.
 */
static WORD console_own_reads(struct LxaConUnit *unit, UBYTE *data, WORD len)
{
    struct IOStdReq *iostd;
    WORD used = 0, kept = 0;
    ULONG n;

    if (!unit->handler)
        return len;
    while (used < len) {
        Forbid();                   /* AbortIO() may want it too */
        iostd = unit->own_first ? console_own_read(unit, 0) : NULL;
        if (!iostd) {
            for (unit->own_first = 0; console_own_read(unit, unit->own_first); unit->own_first++)
                ;
            Permit();
            data[kept++] = data[used++];
            continue;
        }
        unit->own_first--;
        Remove(&iostd->io_Message.mn_Node);
        Permit();
        n = len - used;
        if (n > iostd->io_Length)
            n = iostd->io_Length;
        CopyMem(data + used, iostd->io_Data, n);
        used += n;
        iostd->io_Actual = n;
        iostd->io_Error = 0;
        ReplyMsg(&iostd->io_Message);
    }
    return kept;
}

/* a report, for the reads or into the input buffer; `text' does not survive it */
static void console_report(struct LxaConUnit *unit, char *text, WORD len)
{
    WORD i;

    len = console_own_reads(unit, (UBYTE *)text, len);
    for (i = 0; i < len; i++)
        input_buf_put(unit, text[i]);
}

static ULONG console_line_width(const struct LxaConUnit *unit)
{
    if (!unit || unit->text_cols == 0) {
        return 0;
    }

    return unit->text_cols;
}

/* text is drawn on the font's baseline, the top of a cell row is the
 * top of the glyphs (AmigaOS 3.1, conbuf golden: topaz 8 text starts in
 * the first row below the window's top border) */
static WORD console_baseline(struct LxaConUnit *unit)
{
    struct RastPort *rp = unit->cu.cu_Window ? unit->cu.cu_Window->RPort : NULL;

    if (rp && rp->Font)
        return rp->Font->tf_Baseline;
    return unit->cu.cu_YRSize - 2;
}

static char *console_visible_line_ptr(struct LxaConUnit *unit, ULONG row)
{
    ULONG width = console_line_width(unit);

    if (!unit || !unit->visible_text || width == 0 || row >= unit->text_rows) {
        return NULL;
    }

    return unit->visible_text + (row * width);
}

static char *console_scrollback_line_ptr(struct LxaConUnit *unit, ULONG row)
{
    ULONG width = console_line_width(unit);

    if (!unit || !unit->scrollback_text || width == 0 || row >= unit->scrollback_max_lines) {
        return NULL;
    }

    return unit->scrollback_text + (row * width);
}

static void console_fill_chars(char *dst, ULONG count, char value)
{
    ULONG i;

    if (!dst) {
        return;
    }

    for (i = 0; i < count; i++) {
        dst[i] = value;
    }
}

/* a long word at a time, wherever they lie (68020); dst may overlap src from below */
static void console_copy(void *dst, const void *src, ULONG bytes)
{
    const ULONG *ls = src;
    ULONG *ld = dst;
    const char *s;
    char *d;
    ULONG n;

    if (!dst || !src) {
        return;
    }

    for (n = bytes >> 4; n > 0; n--) {
        *ld++ = *ls++;
        *ld++ = *ls++;
        *ld++ = *ls++;
        *ld++ = *ls++;
    }
    for (s = (const char *)ls, d = (char *)ld, n = bytes & 15; n > 0; n--) {
        *d++ = *s++;
    }
}

static UWORD *console_attr_line_ptr(struct LxaConUnit *unit, ULONG row)
{
    ULONG width = console_line_width(unit);

    if (!unit || !unit->visible_attr || width == 0 || row >= unit->text_rows) {
        return NULL;
    }

    return unit->visible_attr + (row * width);
}

/* the attribute of a cleared cell: the pen of CSI >nm, not the one text is
 * written with (probe console/edges) */
static UWORD console_blank_attr(struct LxaConUnit *unit)
{
    return (UWORD)((unit->cu.cu_FgPen & 0xff) | ((unit->erase_pen & 0x0f) << 8));
}

/* the attribute of a cell written now */
static UWORD console_current_attr(struct LxaConUnit *unit)
{
    return (UWORD)((unit->cu.cu_FgPen & 0xff) | ((unit->cu.cu_BgPen & 0x0f) << 8) |
                   ((unit->cu.cu_AlgoStyle & 0x07) << 12));
}

static void console_fill_attrs(UWORD *dst, ULONG count, UWORD value)
{
    ULONG i;

    if (!dst) {
        return;
    }
    for (i = 0; i < count; i++) {
        dst[i] = value;
    }
}

static void console_clear_visible_line(struct LxaConUnit *unit, ULONG row)
{
    char *line = console_visible_line_ptr(unit, row);
    ULONG width = console_line_width(unit);

    if (!line || width == 0) {
        return;
    }

    console_fill_chars(line, width, ' ');
    console_fill_attrs(console_attr_line_ptr(unit, row), width, console_blank_attr(unit));
}

static void console_set_cells(struct LxaConUnit *unit, ULONG row, ULONG col, const char *text, ULONG count)
{
    char *line = console_visible_line_ptr(unit, row);
    UWORD *attr = console_attr_line_ptr(unit, row);

    if (!line || col >= unit->text_cols) {
        return;
    }
    if (count > unit->text_cols - col) {
        count = unit->text_cols - col;
    }

    console_copy(line + col, text, count);
    if (attr) {
        console_fill_attrs(attr + col, count, console_current_attr(unit));
    }
}

static void console_blank_cell(struct LxaConUnit *unit, ULONG row, ULONG col)
{
    UWORD *attr = console_attr_line_ptr(unit, row);

    console_set_cells(unit, row, col, " ", 1);
    if (attr && col < console_line_width(unit))
        attr[col] = console_blank_attr(unit);
}

/* the text copy follows a scroll by n rows (n < 0: down) */
static void console_shift_visible_region(struct LxaConUnit *unit, LONG top, LONG bottom, LONG n)
{
    ULONG width = console_line_width(unit);
    LONG row, kept = bottom - top + 1 - (n > 0 ? n : -n);

    if (width == 0 || top < 0 || top > bottom || bottom >= unit->text_rows) {
        return;
    }

    if (kept < 0)
        kept = 0;
    if (n > 0) {
        if (kept > 0) {
            console_copy(console_visible_line_ptr(unit, top), console_visible_line_ptr(unit, top + n), kept * width);
            console_copy(console_attr_line_ptr(unit, top), console_attr_line_ptr(unit, top + n),
                         kept * width * sizeof(UWORD));
        }
        top += kept;
    } else {
        for (row = bottom; row > bottom - kept; row--) {
            console_copy(console_visible_line_ptr(unit, row), console_visible_line_ptr(unit, row + n), width);
            console_copy(console_attr_line_ptr(unit, row), console_attr_line_ptr(unit, row + n), width * sizeof(UWORD));
        }
        bottom -= kept;
    }
    for (row = top; row <= bottom; row++)
        console_clear_visible_line(unit, row);
}

/* move the text from the cursor to the end of its line right by n cells
 * (n < 0: left), as insert and delete character do */
static void console_shift_line(struct LxaConUnit *unit, LONG n)
{
    LONG first = unit->cu.cu_XCP;
    LONG last = unit->cu.cu_XMax;
    LONG row = unit->cu.cu_YCP;
    char *line = console_visible_line_ptr(unit, row);
    UWORD *attr = console_attr_line_ptr(unit, row);
    LONG i, col, from;

    if (last >= unit->text_cols)
        last = unit->text_cols - 1;
    if (!line || row < 0 || row >= unit->text_rows)
        return;
    for (i = first; i <= last; i++) {
        /* from the side the text moves to */
        col = n > 0 ? last - (i - first) : i;
        from = col - n;
        if (from < first || from > last) {
            console_blank_cell(unit, row, col);
        } else {
            line[col] = line[from];
            if (attr)
                attr[col] = attr[from];
        }
    }
}

static ULONG console_max_scrollback_position(struct LxaConUnit *unit)
{
    if (!unit) {
        return 0;
    }

    return unit->scrollback_line_count;
}

static void console_clamp_scrollback_position(struct LxaConUnit *unit)
{
    ULONG max_position;

    if (!unit) {
        return;
    }

    max_position = console_max_scrollback_position(unit);
    if (unit->scrollback_position > max_position) {
        unit->scrollback_position = max_position;
    }
}

static void console_reset_scrollback_storage(struct LxaConUnit *unit)
{
    ULONG width;

    if (!unit) {
        return;
    }

    width = console_line_width(unit);

    unit->scrollback_line_count = 0;
    unit->scrollback_position = 0;

    if (unit->scrollback_text && width != 0 && unit->scrollback_max_lines != 0) {
        console_fill_chars(unit->scrollback_text, width * unit->scrollback_max_lines, ' ');
    }
}

static void console_sync_text_geometry(struct LxaConUnit *unit)
{
    ULONG visible_size;
    ULONG history_size;
    ULONG row, col;
    char *old_text;
    UWORD *old_attr;
    UWORD old_cols, old_rows;
    UWORD cols;
    UWORD rows;

    if (!unit) {
        return;
    }

    cols = unit->cu.cu_XMax + 1;
    rows = unit->cu.cu_YMax + 1;

    if (cols == 0 || rows == 0) {
        return;
    }

    if (unit->visible_text && unit->text_cols == cols && unit->text_rows == rows) {
        return;
    }

    old_text = unit->visible_text;
    old_attr = unit->visible_attr;
    old_cols = unit->text_cols;
    old_rows = unit->text_rows;

    if (unit->scrollback_text) {
        FreeMem(unit->scrollback_text, unit->text_cols * unit->scrollback_max_lines);
        unit->scrollback_text = NULL;
    }

    unit->text_cols = cols;
    unit->text_rows = rows;

    visible_size = (ULONG)cols * (ULONG)rows;
    unit->visible_text = AllocMem(visible_size, MEMF_PUBLIC | MEMF_CLEAR);
    if (unit->visible_text) {
        console_fill_chars(unit->visible_text, visible_size, ' ');
    }
    unit->visible_attr = AllocMem(visible_size * sizeof(UWORD), MEMF_PUBLIC | MEMF_CLEAR);
    if (unit->visible_attr) {
        console_fill_attrs(unit->visible_attr, visible_size, console_blank_attr(unit));
    }

    /* the text that is still visible, for the repair of simple refresh windows */
    for (row = 0; row < rows && row < old_rows; row++) {
        for (col = 0; col < cols && col < old_cols; col++) {
            if (old_text && unit->visible_text)
                unit->visible_text[row * cols + col] = old_text[row * old_cols + col];
            if (old_attr && unit->visible_attr)
                unit->visible_attr[row * cols + col] = old_attr[row * old_cols + col];
        }
    }
    if (old_text)
        FreeMem(old_text, (ULONG)old_cols * old_rows);
    if (old_attr)
        FreeMem(old_attr, (ULONG)old_cols * old_rows * sizeof(UWORD));

    if (unit->scrollback_max_lines != 0) {
        history_size = (ULONG)cols * unit->scrollback_max_lines;
        unit->scrollback_text = AllocMem(history_size, MEMF_PUBLIC | MEMF_CLEAR);
        if (unit->scrollback_text) {
            console_fill_chars(unit->scrollback_text, history_size, ' ');
        }
    }

    console_reset_scrollback_storage(unit);
}

static void console_store_scrollback_line(struct LxaConUnit *unit, ULONG row)
{
    char *src;
    char *dst;
    ULONG line;
    ULONG width;
    BOOL keep_view;

    if (!unit || unit->scrollback_max_lines == 0 || !unit->scrollback_text) {
        return;
    }

    src = console_visible_line_ptr(unit, row);
    width = console_line_width(unit);
    if (!src || width == 0) {
        return;
    }

    keep_view = unit->scrollback_position < unit->scrollback_line_count;

    if (unit->scrollback_line_count < unit->scrollback_max_lines) {
        dst = console_scrollback_line_ptr(unit, unit->scrollback_line_count);
        unit->scrollback_line_count++;
    } else {
        for (line = 1; line < unit->scrollback_max_lines; line++) {
            console_copy(console_scrollback_line_ptr(unit, line - 1),
                         console_scrollback_line_ptr(unit, line),
                         width);
        }
        dst = console_scrollback_line_ptr(unit, unit->scrollback_max_lines - 1);
    }

    if (dst) {
        console_copy(dst, src, width);
    }

    if (keep_view) {
        unit->scrollback_position++;
    }

    console_clamp_scrollback_position(unit);
}

/* the layer the unit draws in; NULL when the program has closed the window */
static struct Layer *console_window_layer(struct LxaConUnit *unit)
{
    struct Window *window = unit->cu.cu_Window;

    if (!window || !unit->input_port || !_intuition_has_console_port(window, unit->input_port) ||
        !window->RPort)
        return NULL;
    return window->RPort->Layer;
}

/* with unit->lock: the layer if it is free, see there */
static void console_attempt_layer(struct LxaConUnit *unit)
{
    struct Layer *layer = console_window_layer(unit);

    /* input.device's task would get it also while it shows menus there */
    if (!unit->layer && layer && !_intuition_menus_shown(unit->cu.cu_Window->WScreen) &&
        AttemptSemaphore(&layer->Lock))
        unit->layer = layer;
}

/*
 * Drawing waits for whoever holds the layer, and whoever has unit->lock must
 * not wait.  Without the layer nothing is drawn; the text is kept, and the
 * service draws all of the window as soon as it gets the layer.
 */
static BOOL console_has_layer(struct LxaConUnit *unit)
{
    struct Layer *layer = unit->cu.cu_Window->RPort->Layer;

    /* unit->layer may be another task's: _console_WindowSizing() */
    return !layer || (unit->layer == layer && layer->Lock.ss_Owner == FindTask(NULL));
}

/* A CONU_STANDARD unit has no copy of its text on AmigaOS 3.1: what was covered
 * is the program's to draw, and the damage stays for it.  Only when the size
 * changes the unit ends the damage, without drawing (probe console/stdrepair). */
static BOOL console_keeps_text(struct LxaConUnit *unit)
{
    return unit->unit_mode != CONU_STANDARD;
}

static BOOL console_may_draw(struct LxaConUnit *unit)
{
    if (console_has_layer(unit))
        return TRUE;
    unit->damaged = unit->stale = TRUE;
    return FALSE;
}

static void console_release_layer(struct LxaConUnit *unit)
{
    if (unit->layer)
        ReleaseSemaphore(&unit->layer->Lock);
    unit->layer = NULL;
}

/*
 * Bring the unit in line with the window's current size.  Where the cursor
 * goes when its cell was cut off is 3.1's (probe console/resizecut): from a
 * column that is gone it is shown in the new last column, but the next
 * character goes one row further down; from (or into) a row that is gone the
 * text scrolls up once and the cursor starts the last row.
 */
static void console_follow_window_size(struct LxaConUnit *unit)
{
    struct Window *window = unit->cu.cu_Window;
    struct RastPort save;
    WORD x, y;

    if (!window->RPort ||
        (window->Width == unit->known_width && window->Height == unit->known_height))
        return;

    /* a command and the task that sizes the window may both get here */
    Forbid();
    if (window->Width == unit->known_width && window->Height == unit->known_height) {
        Permit();
        return;
    }
    x = unit->cu.cu_XCP;
    y = unit->cu.cu_YCP;

    console_hide_cursor(unit);
    console_update_window_geometry(unit);
    unit->damaged = TRUE;

    if (x > unit->cu.cu_XMax)
        y++;
    if (y > unit->cu.cu_YMax) {
        console_begin_draw(window->RPort, &save, (UBYTE)unit->cu.cu_Mask);
        console_scroll_up(unit, 1);
        console_end_draw(window->RPort, &save);
        unit->cu.cu_XCP = unit->cu.cu_XCCP = 0;
        unit->cu.cu_YCP = unit->cu.cu_YCCP = unit->cu.cu_YMax;
    } else {
        unit->cu.cu_YCP = y;    /* cu_YCCP: where it is shown */
    }
    Permit();
}

/*
 * The end of every command, and of the service: what happened to the window's
 * size meanwhile is caught up with, and the cursor is shown.
 */
static void console_end_command(struct LxaConUnit *unit)
{
    Forbid();
    if (unit->cu.cu_Window)
        console_follow_window_size(unit);
    console_draw_cursor(unit);
    console_release_layer(unit);
    unit->busy--;
    Permit();
    ReleaseSemaphore(&unit->lock);
}

static char console_get_display_char(struct LxaConUnit *unit, ULONG line, ULONG col)
{
    char *src;

    if (!unit || col >= unit->text_cols) {
        return ' ';
    }

    if (line < unit->scrollback_line_count) {
        src = console_scrollback_line_ptr(unit, line);
    } else {
        src = console_visible_line_ptr(unit, line - unit->scrollback_line_count);
    }

    if (!src) {
        return ' ';
    }

    return src[col];
}

static void console_clear_text_area(struct LxaConUnit *unit)
{
    struct Rectangle area;
    struct Window *window;
    struct RastPort *rp;

    if (!unit || !unit->cu.cu_Window) {
        return;
    }

    window = unit->cu.cu_Window;
    rp = window->RPort;
    if (!rp) {
        return;
    }

    /* unlike the erase sequences this includes the partial cells at the edges
     * (probe console/partcell), unless the program set the raster's size */
    console_interior(window, &area);
    if (!unit->auto_line_length)
        area.MaxX = unit->cu.cu_XRExtant;
    if (!unit->auto_page_length)
        area.MaxY = unit->cu.cu_YRExtant;

    console_erase_rect(unit, rp, unit->cu.cu_XROrigin, unit->cu.cu_YROrigin, area.MaxX, area.MaxY);
}

static void console_refresh_scrollback_view(struct LxaConUnit *unit)
{
    struct Window *window;
    struct RastPort *rp;
    ULONG row;
    ULONG col;
    ULONG line;
    WORD x;
    WORD y;
    char ch[2];

    if (!unit || !unit->cu.cu_Window || !unit->visible_text) {
        return;
    }

    console_clamp_scrollback_position(unit);

    window = unit->cu.cu_Window;
    rp = window->RPort;
    if (!rp) {
        return;
    }

    console_hide_cursor(unit);
    console_clear_text_area(unit);

    SetAPen(rp, unit->cu.cu_FgPen);
    SetBPen(rp, unit->cu.cu_BgPen);
    SetDrMd(rp, unit->cu.cu_DrawMode);

    ch[1] = '\0';

    for (row = 0; row < unit->text_rows; row++) {
        line = unit->scrollback_position + row;
        for (col = 0; col < unit->text_cols; col++) {
            ch[0] = console_get_display_char(unit, line, col);
            if (ch[0] == '\0' || ch[0] == ' ') {
                continue;
            }

            x = unit->cu.cu_XROrigin + (col * unit->cu.cu_XRSize);
            y = unit->cu.cu_YROrigin + (row * unit->cu.cu_YRSize) + console_baseline(unit);
            Move(rp, x, y);
            Text(rp, (CONST_STRPTR)ch, 1);
        }
    }

    console_draw_cursor(unit);

    _graphics_RefreshAllScreens();
}


static BOOL console_raw_event_enabled(struct LxaConUnit *unit, UBYTE event_class)
{
    if (!unit || event_class > IECLASS_MAX) {
        return FALSE;
    }

    return (unit->cu.cu_RawEvents[event_class / 8] & (1U << (event_class & 7))) != 0;
}

static void console_set_raw_event(struct LxaConUnit *unit, UBYTE event_class, BOOL enabled)
{
    if (!unit || event_class > IECLASS_MAX) {
        return;
    }

    if (enabled) {
        unit->cu.cu_RawEvents[event_class / 8] |= (1U << (event_class & 7));
    } else {
        unit->cu.cu_RawEvents[event_class / 8] &= ~(1U << (event_class & 7));
    }

}

static char *console_append_ulong(char *dst, char *end, ULONG value)
{
    char digits[16];
    int pos = 0;

    if (dst >= end) {
        return dst;
    }

    if (value == 0) {
        *dst++ = '0';
        return dst;
    }

    while (value > 0 && pos < (int)sizeof(digits)) {
        digits[pos++] = '0' + (value % 10);
        value /= 10;
    }

    while (pos > 0 && dst < end) {
        *dst++ = digits[--pos];
    }

    return dst;
}

static void console_emit_raw_event_report(struct LxaConUnit *unit,
                                          UBYTE event_class,
                                          UBYTE event_subclass,
                                          UWORD code,
                                          UWORD qualifier,
                                          UWORD x,
                                          UWORD y,
                                          ULONG seconds,
                                          ULONG micros)
{
    char report[96];
    char *p = report;
    char *end = report + sizeof(report) - 1;

    if (!unit) {
        return;
    }

    *p++ = (char)0x9B;
    p = console_append_ulong(p, end, event_class);
    if (p < end) {
        *p++ = ';';
    }
    p = console_append_ulong(p, end, event_subclass);
    if (p < end) {
        *p++ = ';';
    }
    p = console_append_ulong(p, end, code);
    if (p < end) {
        *p++ = ';';
    }
    p = console_append_ulong(p, end, qualifier);
    if (p < end) {
        *p++ = ';';
    }
    p = console_append_ulong(p, end, x);
    if (p < end) {
        *p++ = ';';
    }
    p = console_append_ulong(p, end, y);
    if (p < end) {
        *p++ = ';';
    }
    p = console_append_ulong(p, end, seconds);
    if (p < end) {
        *p++ = ';';
    }
    p = console_append_ulong(p, end, micros);
    if (p < end) {
        *p++ = '|';
    }
    *p = '\0';

    console_report(unit, report, p - report);
}

/* Amiga rawkey codes for special keys */
#define RAWKEY_UP       0x4C
#define RAWKEY_DOWN     0x4D
#define RAWKEY_RIGHT    0x4E
#define RAWKEY_LEFT     0x4F
#define RAWKEY_F1       0x50
#define RAWKEY_F2       0x51
#define RAWKEY_F3       0x52
#define RAWKEY_F4       0x53
#define RAWKEY_F5       0x54
#define RAWKEY_F6       0x55
#define RAWKEY_F7       0x56
#define RAWKEY_F8       0x57
#define RAWKEY_F9       0x58
#define RAWKEY_F10      0x59
#define RAWKEY_HELP     0x5F
#define RAWKEY_DEL      0x46

/* 101-key keyboard extended keys - use NDK definitions if available */
#ifndef RAWKEY_F11
#define RAWKEY_F11      0x4B  /* Not on classic keyboards */
#endif
#ifndef RAWKEY_F12
#define RAWKEY_F12      0x6F  /* Not on classic keyboards */
#endif
#ifndef RAWKEY_INSERT
#define RAWKEY_INSERT   0x47  /* Insert key */
#endif
#ifndef RAWKEY_PAGEUP
#define RAWKEY_PAGEUP   0x48  /* Page Up */
#endif
#ifndef RAWKEY_PAGEDOWN
#define RAWKEY_PAGEDOWN 0x49  /* Page Down */
#endif
#ifndef RAWKEY_HOME
#define RAWKEY_HOME     0x70  /* Home key */
#endif
#ifndef RAWKEY_END
#define RAWKEY_END      0x71  /* End key */
#endif

/* Qualifier masks */
#define IEQUALIFIER_LSHIFT  0x0001
#define IEQUALIFIER_RSHIFT  0x0002
#define IEQUALIFIER_SHIFT   (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)

static BOOL console_handle_raw_event_message(struct LxaConUnit *unit,
                                             struct IntuiMessage *imsg)
{
    UBYTE event_class;
    UBYTE event_subclass = 0;
    UWORD code = 0;
    UWORD qualifier = 0;
    UWORD x = 0;
    UWORD y = 0;
    ULONG seconds = 0;
    ULONG micros = 0;

    if (!unit || !imsg) {
        return FALSE;
    }

    switch (imsg->Class) {
        case IDCMP_RAWKEY:
            if (!console_raw_event_enabled(unit, IECLASS_RAWKEY)) {
                return FALSE;
            }
            event_class = IECLASS_RAWKEY;
            code = imsg->Code;
            qualifier = imsg->Qualifier;
            seconds = imsg->Seconds;
            micros = imsg->Micros;
            x = unit->raw_prev1;
            y = unit->raw_prev2;
            console_emit_raw_event_report(unit, event_class, event_subclass,
                                          code, qualifier, x, y,
                                          seconds, micros);
            unit->raw_prev2 = unit->raw_prev1;
            unit->raw_prev1 = ((code & 0x00FF) << 8) | (qualifier & 0x00FF);
            return TRUE;

        case IDCMP_MOUSEBUTTONS:
        case IDCMP_MOUSEMOVE:       /* this class, too (AmigaOS 3.1, probe console/pointer) */
            if (!console_raw_event_enabled(unit, IECLASS_RAWMOUSE)) {
                return FALSE;
            }
            event_class = IECLASS_RAWMOUSE;
            code = imsg->Class == IDCMP_MOUSEMOVE ? IECODE_NOBUTTON : imsg->Code;
            qualifier = imsg->Qualifier;
            /* a move says where the pointer is; a button only by how much the
             * mouse moved in the same event, which is nothing */
            if (imsg->Class == IDCMP_MOUSEMOVE) {
                x = (UWORD)imsg->MouseX;
                y = (UWORD)imsg->MouseY;
            }
            seconds = imsg->Seconds;
            micros = imsg->Micros;
            console_emit_raw_event_report(unit, event_class, event_subclass,
                                          code, qualifier, x, y,
                                          seconds, micros);
            return TRUE;

        case IDCMP_GADGETDOWN:
            if (!console_raw_event_enabled(unit, IECLASS_GADGETDOWN)) {
                return FALSE;
            }
            event_class = IECLASS_GADGETDOWN;
            code = imsg->Code;
            qualifier = imsg->Qualifier;
            x = (UWORD)imsg->MouseX;
            y = (UWORD)imsg->MouseY;
            seconds = imsg->Seconds;
            micros = imsg->Micros;
            console_emit_raw_event_report(unit, event_class, event_subclass,
                                          code, qualifier, x, y,
                                          seconds, micros);
            return TRUE;

        case IDCMP_GADGETUP:
            if (!console_raw_event_enabled(unit, IECLASS_GADGETUP)) {
                return FALSE;
            }
            event_class = IECLASS_GADGETUP;
            code = imsg->Code;
            qualifier = imsg->Qualifier;
            x = (UWORD)imsg->MouseX;
            y = (UWORD)imsg->MouseY;
            seconds = imsg->Seconds;
            micros = imsg->Micros;
            console_emit_raw_event_report(unit, event_class, event_subclass,
                                          code, qualifier, x, y,
                                          seconds, micros);
            return TRUE;

        case IDCMP_MENUPICK:
            if (!console_raw_event_enabled(unit, IECLASS_MENULIST)) {
                return FALSE;
            }
            /* no place (AmigaOS 3.1, probe console/rawmenu) */
            console_emit_raw_event_report(unit, IECLASS_MENULIST, 0,
                                          imsg->Code, imsg->Qualifier, 0, 0,
                                          imsg->Seconds, imsg->Micros);
            return TRUE;

        case IDCMP_CLOSEWINDOW:
            if (unit->raw_from_start && !console_raw_event_enabled(unit, IECLASS_CLOSEWINDOW))
                return FALSE;
            if (unit->handler && !unit->raw_from_start && unit->line_mode) {
                input_buf_end(unit);
                return TRUE;
            }
            /* a CON: or RAW: window in raw mode has asked for it */
            if (!unit->handler && !console_raw_event_enabled(unit, IECLASS_CLOSEWINDOW)) {
                return FALSE;
            }
            event_class = IECLASS_CLOSEWINDOW;
            seconds = imsg->Seconds;
            micros = imsg->Micros;
            console_emit_raw_event_report(unit, event_class, event_subclass,
                                          0, imsg->Qualifier, 0, 0, seconds, micros);
            return TRUE;

        case IDCMP_NEWSIZE:
            if (!console_raw_event_enabled(unit, IECLASS_SIZEWINDOW)) {
                return FALSE;
            }
            event_class = IECLASS_SIZEWINDOW;
            seconds = imsg->Seconds;
            micros = imsg->Micros;
            /* x;y carry the two words of the window address (ie_EventAddress),
             * as on AmigaOS 3.1 (tests/console/raw_events_unit) */
            x = (UWORD)((ULONG)imsg->IDCMPWindow >> 16);
            y = (UWORD)((ULONG)imsg->IDCMPWindow & 0xFFFF);
            console_emit_raw_event_report(unit, event_class, event_subclass,
                                          0, 0, x, y, seconds, micros);
            return TRUE;

        case IDCMP_REFRESHWINDOW:
            if (!console_raw_event_enabled(unit, IECLASS_REFRESHWINDOW)) {
                return FALSE;
            }
            event_class = IECLASS_REFRESHWINDOW;
            seconds = imsg->Seconds;
            micros = imsg->Micros;
            console_emit_raw_event_report(unit, event_class, event_subclass,
                                          0, 0, 0, 0, seconds, micros);
            return TRUE;

        case IDCMP_ACTIVEWINDOW:
            if (!console_raw_event_enabled(unit, IECLASS_ACTIVEWINDOW)) {
                return FALSE;
            }
            event_class = IECLASS_ACTIVEWINDOW;
            seconds = imsg->Seconds;
            micros = imsg->Micros;
            console_emit_raw_event_report(unit, event_class, event_subclass,
                                          0, 0, 0, 0, seconds, micros);
            return TRUE;

        case IDCMP_INACTIVEWINDOW:
            if (!console_raw_event_enabled(unit, IECLASS_INACTIVEWINDOW)) {
                return FALSE;
            }
            event_class = IECLASS_INACTIVEWINDOW;
            seconds = imsg->Seconds;
            micros = imsg->Micros;
            console_emit_raw_event_report(unit, event_class, event_subclass,
                                          0, 0, 0, 0, seconds, micros);
            return TRUE;

        case IDCMP_CHANGEWINDOW:
            if (!console_raw_event_enabled(unit, IECLASS_CHANGEWINDOW)) {
                return FALSE;
            }
            event_class = IECLASS_CHANGEWINDOW;
            code = imsg->Code;
            qualifier = imsg->Qualifier;
            seconds = imsg->Seconds;
            micros = imsg->Micros;
            console_emit_raw_event_report(unit, event_class, event_subclass,
                                          code, qualifier, 0, 0, seconds, micros);
            return TRUE;

        default:
            return FALSE;
    }

    return FALSE;
}

/* does Text() put characters that follow each other into the cells? */
static BOOL console_font_fits(struct LxaConUnit *unit)
{
    const struct TextFont *font = unit->cu.cu_Window->RPort->Font;

    return font && !(font->tf_Flags & FPF_PROPORTIONAL) && !font->tf_CharKern && !font->tf_CharSpace &&
           font->tf_XSize == unit->cu.cu_XRSize;
}

/* draw all of the text from the text copy; cells keep their pens and soft style */
static void console_draw_text(struct LxaConUnit *unit)
{
    struct Window *window = unit->cu.cu_Window;
    struct RastPort *rp = window->RPort;
    struct Rectangle interior;
    ULONG row, col, end;
    UBYTE fg, bg, st;
    BOOL runs = console_font_fits(unit);

    if (unit->scrollback_position != unit->scrollback_line_count || !unit->visible_attr) {
        console_refresh_scrollback_view(unit);
        return;
    }

    console_hide_cursor(unit);
    console_interior(window, &interior);
    console_erase_rect(unit, rp, interior.MinX, interior.MinY, interior.MaxX, interior.MaxY);
    for (row = 0; row < unit->text_rows; row++) {
        char *line = console_visible_line_ptr(unit, row);
        UWORD *attr = console_attr_line_ptr(unit, row);
        if (!line || !attr) {
            continue;
        }
        for (col = 0; col < unit->text_cols; col = end) {
            end = col + 1;
            fg = attr[col] & 0xff;
            bg = (attr[col] >> 8) & 0x0f;
            st = (attr[col] >> 12) & 0x07;
            if (line[col] == ' ' && bg == unit->erase_pen && !(st & FSF_UNDERLINED)) {
                continue;       /* already the background */
            }
            SetAPen(rp, fg);
            SetBPen(rp, bg);
            SetDrMd(rp, JAM2);
            SetSoftStyle(rp, st, FSF_BOLD | FSF_ITALIC | FSF_UNDERLINED);
            while (runs && end < unit->text_cols && attr[end] == attr[col])
                end++;
            Move(rp, unit->cu.cu_XROrigin + col * unit->cu.cu_XRSize,
                 unit->cu.cu_YROrigin + row * unit->cu.cu_YRSize + console_baseline(unit));
            Text(rp, (CONST_STRPTR)line + col, end - col);
        }
    }
    SetSoftStyle(rp, unit->cu.cu_AlgoStyle, FSF_BOLD | FSF_ITALIC | FSF_UNDERLINED);
    SetAPen(rp, unit->cu.cu_FgPen);
    SetBPen(rp, unit->cu.cu_BgPen);
    SetDrMd(rp, unit->cu.cu_DrawMode);
}

/*
 * Repair a damaged window: the CON: handler opens simple-refresh windows
 * (AmigaOS 3.1), so uncovered parts must be redrawn from the text copy.  A
 * stale window of either kind is drawn as a whole.
 * The caller has locked LayerInfo and the layers: BeginRefresh() does not wait.
 */
static void console_repair_damage(struct LxaConUnit *unit)
{
    struct Window *window = unit->cu.cu_Window;
    struct Library *IntuitionBase;
    BOOL all = unit->stale;

    Forbid();
    IntuitionBase = (struct Library *)FindName(&SysBase->LibList, (STRPTR)"intuition.library");
    Permit();
    if (!IntuitionBase) {
        return;
    }

    unit->damaged = unit->stale = FALSE;
    if (all)
        console_draw_text(unit);
    BeginRefresh(window);
    if (!all && (window->Flags & WFLG_SIMPLE_REFRESH) && console_keeps_text(unit))
        console_draw_text(unit);
    EndRefresh(window, TRUE);
}

/*
 * Process keyboard input from IDCMP
 * Called when reading from console to check for new input
 */
static void console_process_input(struct LxaConUnit *unit)
{
    struct MsgPort *port;
    struct IntuiMessage *imsg;
    struct RastPort save;
    BOOL redraw_cursor = FALSE;
    
    if (!unit || !unit->cu.cu_Window) {
        return;
    }
    
    port = unit->input_port;
    
    if (!port) {
        return;
    }
    
    if (!unit->cu.cu_Window->RPort) {
        return;
    }
    console_begin_draw(unit->cu.cu_Window->RPort, &save, (UBYTE)unit->cu.cu_Mask);

    /* Process all pending IDCMP messages */
    port->mp_Node.ln_Pri = 0;
    while ((imsg = (struct IntuiMessage *)GetMsg(port)) != NULL) {
        console_hide_cursor(unit);
        if (imsg->Class == IDCMP_REFRESHWINDOW) {
            unit->damaged |= console_keeps_text(unit);
            console_handle_raw_event_message(unit, imsg);
            redraw_cursor = TRUE;
            ReplyMsg((struct Message *)imsg);
            continue;
        }
        if (imsg->Class == IDCMP_NEWSIZE) {
            console_follow_window_size(unit);
            console_handle_raw_event_message(unit, imsg);
            redraw_cursor = TRUE;
            DPRINTF(LOG_DEBUG, "_console: IDCMP_NEWSIZE -> XMax=%d YMax=%d\n",
                    unit->cu.cu_XMax, unit->cu.cu_YMax);
        } else if (imsg->Class == IDCMP_RAWKEY) {
            UWORD rawkey = imsg->Code;
            UWORD qualifier = imsg->Qualifier;

            if (console_raw_event_enabled(unit, IECLASS_RAWKEY)) {
                console_handle_raw_event_message(unit, imsg);
                redraw_cursor = TRUE;
                ReplyMsg((struct Message *)imsg);
                continue;
            }
            
            /* Only process key-down events */
            if (!(rawkey & 0x80)) {
                DPRINTF(LOG_DEBUG, "_console: RAWKEY 0x%02x qual=0x%04x\n",
                        rawkey, qualifier);
                
                /* held: only for a read that is waiting (AmigaOS 3.1, probe
                 * console/keyrepeat); here keys are taken when a read starts.
                 * The CON: handler's read always waits (probe dos/conrepeat) */
                if (!(qualifier & IEQUALIFIER_REPEAT) || unit->handler || !IsListEmpty(&unit->reads)) {
                    UBYTE *mapped = unit->mapped;
                    WORD mapped_len = console_map_rawkey(unit, rawkey, qualifier,
                                                         imsg->IAddress ? *(ULONG *)imsg->IAddress : 0,
                                                         mapped, sizeof(unit->mapped));

                    DPRINTF(LOG_DEBUG, "_console: key conversion -> len=%d first=0x%02x\n",
                            mapped_len,
                            mapped_len > 0 ? (unsigned char)mapped[0] : 0);
                    mapped_len = console_own_reads(unit, mapped, mapped_len);
                    if (mapped_len > 0) {
                        redraw_cursor = TRUE;

                        for (WORD mi = 0; mi < mapped_len; mi++) {
                            char c = mapped[mi];

                            /* Handle special characters */
                            if (c == '\b' && unit->line_mode) {
                                /* Backspace - remove last character from buffer if possible */
                                BOOL can_backspace = FALSE;

                                /* Only allow backspace if we have characters in our input buffer
                                 * that are part of the current line (not past a newline) */
                                if (unit->input_head != unit->input_released) {
                                    UWORD prev = (unit->input_head + INPUT_BUF_LEN - 1) % INPUT_BUF_LEN;
                                    if (unit->input_buf[prev] != '\r' &&
                                        unit->input_buf[prev] != '\n') {
                                        unit->input_head = prev;
                                        can_backspace = TRUE;
                                    }
                                }

                                if (can_backspace) {
                                    /* Echo backspace: move cursor back, space, move back again */
                                    console_process_char(unit, '\b');
                                    console_process_char(unit, ' ');
                                    console_process_char(unit, '\b');
                                }
                            } else if (c == 0x1c && unit->line_mode) {
                                input_buf_end(unit);        /* Ctrl-\ */
                            } else {
                                /* Add character to buffer; the Return that ends a
                                 * line stays a newline in raw mode (probe dos/conend) */
                                input_buf_put(unit, c == '\r' && unit->line_mode ? '\n' : c);

                                /* Echo (cooked mode only) */
                                if (unit->line_mode) {
                                    if (c == '\r') {
                                        console_process_char(unit, '\r');
                                        console_process_char(unit, '\n');
                                    } else if (c >= 32 || c == '\t') {
                                        console_process_char(unit, c);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        } else if (console_handle_raw_event_message(unit, imsg)) {
            redraw_cursor = TRUE;
            ReplyMsg((struct Message *)imsg);
            continue;
        }
        
        /* Reply to the message (free it) */
        ReplyMsg((struct Message *)imsg);
    }
    console_end_draw(unit->cu.cu_Window->RPort, &save);
    
    /* Try to complete any pending async read now that we have new input */
    console_complete_reads(unit);

    /* Redraw cursor and refresh display */
    if (redraw_cursor || (unit->cursor_visible && !unit->cursor_drawn)) {
        console_draw_cursor(unit);
        _graphics_RefreshAllScreens();
    }
}

/*
 * Gives new input to the reads that wait, the oldest first.
 */
static void console_complete_reads(struct LxaConUnit *unit)
{
    struct IOStdReq *iostd;

    for (;;) {
        Forbid();                   /* AbortIO() may want it too */
        iostd = (struct IOStdReq *)unit->reads.lh_Head;
        while (iostd->io_Message.mn_Node.ln_Succ && !console_input_ready(unit, iostd))
            iostd = (struct IOStdReq *)iostd->io_Message.mn_Node.ln_Succ;
        if (!iostd->io_Message.mn_Node.ln_Succ) {
            Permit();
            return;
        }
        Remove(&iostd->io_Message.mn_Node);
        Permit();
        iostd->io_Actual = console_consume_input(unit, iostd);
        iostd->io_Error = 0;
        ReplyMsg(&iostd->io_Message);
    }
}

static BOOL console_read_waits(struct LxaConUnit *unit, struct IOStdReq *iostd)
{
    struct Node *node;

    for (node = unit->reads.lh_Head; node->ln_Succ; node = node->ln_Succ)
        if (node == &iostd->io_Message.mn_Node)
            return TRUE;
    return FALSE;
}

/* a read that waits; see BeginIO() for one that is sent again */
static void console_queue_read(struct LxaConUnit *unit, struct IOStdReq *iostd)
{
    iostd->io_Flags &= ~IOF_QUICK;
    Forbid();
    AddTail(&unit->reads, &iostd->io_Message.mn_Node);
    Permit();
}

/* the device base, looked up: ROM code has no static variable for it */
static struct ConsoleDevBase *console_base(void)
{
    struct ExecBase *SysBase = *(struct ExecBase **)4;
    struct ConsoleDevBase *cdb = NULL;
    struct Node *node;

    Forbid();
    for (node = SysBase->DeviceList.lh_Head; node->ln_Succ; node = node->ln_Succ) {
        if (node->ln_Name && strcmp(node->ln_Name, "console.device") == 0) {
            cdb = (struct ConsoleDevBase *)node;
            break;
        }
    }
    Permit();
    return cdb;
}

/*
 * Intuition is about to size (begin) or has sized a window that may have console
 * units: the cursor leaves its cell while that is still inside the window, and
 * is shown again at once, without waiting for a command (probe console/resize).
 */
VOID _console_WindowSizing(struct Window *window, BOOL begin)
{
    struct ConsoleDevBase *cdb = console_base();
    int i;

    /* no unit->lock here: the caller may hold any lock */
    Forbid();
    for (i = 0; cdb && i < MAX_CONSOLE_UNITS; i++) {
        struct LxaConUnit *unit = cdb->cdb_Units[i];

        if (!unit || unit->cu.cu_Window != window || !_intuition_has_console_port(window, unit->input_port))
            continue;
        if (begin) {
            unit->busy++;           /* keeps the service off meanwhile */
            unit->sizing++;
            if (unit->busy == 1) {
                console_attempt_layer(unit);
                console_hide_cursor(unit);
                console_release_layer(unit);
            } else {
                console_hide_cursor(unit);
            }
        } else if (unit->sizing) {  /* not if it was opened in between */
            if (unit->busy == 1) {  /* else the interrupted command does it */
                console_attempt_layer(unit);
                console_follow_window_size(unit);
                console_draw_cursor(unit);
                console_release_layer(unit);
            }
            unit->sizing--;
            unit->busy--;
        }
    }
    Permit();
}

/*
 * What the units have to do between two commands: read input for a pending
 * CMD_READ (echo included), repair damage, show whether the window is active.
 * All of it draws, which may allocate memory and wait for semaphores, so none
 * of it is done in the VBlank interrupt: that looks whether there is work and
 * wakes input.device's task.
 */
static BOOL console_needs_service(struct LxaConUnit *unit)
{
    struct Window *window = unit->cu.cu_Window;

    if (!window || !unit->input_port ||
        !_intuition_has_console_port(window, unit->input_port))
        return FALSE;
    /* without a read keys stay where they are, any number of them: not to be
     * walked through in every interrupt.  ln_Pri: a refresh message is there
     * (_post_idcmp_message()) */
    if (IsListEmpty(&unit->reads) && !unit->watcher ? unit->input_port->mp_Node.ln_Pri != 0
                                  : !IsListEmpty(&unit->input_port->mp_MsgList))
        return TRUE;
    if (unit->damaged || window->Width != unit->known_width || window->Height != unit->known_height)
        return TRUE;
    return unit->cursor_late ||
           (unit->cursor_drawn && unit->cursor_ghosted != !(window->Flags & WFLG_WINDOWACTIVE));
}

/* VBlank interrupt: only looks, never draws, allocates or waits */
VOID _console_VBlankHook(void)
{
    struct ConsoleDevBase *cdb = console_base();
    int i;

    if (!cdb || cdb->cdb_NumUnits == 0)
        return;

    for (i = 0; i < MAX_CONSOLE_UNITS; i++) {
        struct LxaConUnit *unit = cdb->cdb_Units[i];

        if (unit && !unit->busy && console_needs_service(unit)) {
            _input_device_ConsoleSignal();
            return;
        }
    }
}

/*
 * Repair the window if nobody holds the locks that takes; otherwise it stays
 * marked and the next VBlank wakes the service again.  To wait here would stop
 * all input, for good if the program waits for the unit at the same time.
 */
static void console_attempt_repair(struct LxaConUnit *unit)
{
    struct Window *window = unit->cu.cu_Window;
    struct Layer *layer = window->WLayer;
    struct Layer *border = window->BorderRPort ? window->BorderRPort->Layer : NULL;
    struct Layer_Info *li = &window->WScreen->LayerInfo;
    struct RastPort save;

    if (!layer) {
        unit->damaged = unit->stale = FALSE;
        return;
    }
    if (_intuition_menus_shown(window->WScreen) || !AttemptSemaphore(&li->Lock))
        return;
    if (AttemptSemaphore(&layer->Lock)) {
        /* BeginRefresh() of a GIMMEZEROZERO window locks this one too */
        if (!border || AttemptSemaphore(&border->Lock)) {
            struct Layer *had = unit->layer;

            unit->layer = window->RPort->Layer;
            console_hide_cursor(unit);
            console_begin_draw(window->RPort, &save, 0xFF);
            console_repair_damage(unit);
            console_end_draw(window->RPort, &save);
            unit->layer = had;
            if (border)
                ReleaseSemaphore(&border->Lock);
        }
        ReleaseSemaphore(&layer->Lock);
    }
    ReleaseSemaphore(&li->Lock);
}

static void console_service_unit(struct LxaConUnit *unit)
{
    struct IntuiMessage *imsg;
    struct Node *n;

    console_check_window(unit);
    if (!unit->cu.cu_Window || !unit->cu.cu_Window->RPort)
        return;
    console_attempt_layer(unit);

    if (!IsListEmpty(&unit->reads) || unit->watcher) {
        console_process_input(unit);
    } else {
        /* no read pending: only damage is of interest, other input waits for
         * the next read */
        for (;;) {
            Disable();
            imsg = NULL;
            for (n = unit->input_port->mp_MsgList.lh_Head; n->ln_Succ; n = n->ln_Succ) {
                if (((struct IntuiMessage *)n)->Class == IDCMP_REFRESHWINDOW) {
                    imsg = (struct IntuiMessage *)n;
                    Remove(n);
                    break;
                }
            }
            if (!imsg)
                unit->input_port->mp_Node.ln_Pri = 0;   /* none is left: see console_unit_needs_service() */
            Enable();
            if (!imsg)
                break;
            unit->damaged |= console_keeps_text(unit);
            console_handle_raw_event_message(unit, imsg);
            ReplyMsg((struct Message *)imsg);
        }
    }
    if (unit->damaged)
        console_attempt_repair(unit);

    /* the cursor shows whether the window is active */
    if (unit->cursor_late || (unit->cursor_drawn &&
        unit->cursor_ghosted != !(unit->cu.cu_Window->Flags & WFLG_WINDOWACTIVE))) {
        console_hide_cursor(unit);
        console_draw_cursor(unit);
        _graphics_RefreshAllScreens();
    }
}

/* input.device's task, after _input_device_ConsoleSignal() */
VOID _console_Service(void)
{
    struct ConsoleDevBase *cdb = console_base();
    int i;

    for (i = 0; cdb && i < MAX_CONSOLE_UNITS; i++) {
        struct LxaConUnit *unit;

        Forbid();
        unit = cdb->cdb_Units[i];
        /* a command is running: the next VBlank asks again */
        if (unit && (unit->busy || !AttemptSemaphore(&unit->lock)))
            unit = NULL;
        if (unit)
            unit->busy++;
        Permit();
        if (!unit)
            continue;
        console_service_unit(unit);
        console_end_command(unit);
    }
}

/*
 * Write characters into the cells from the cursor on; they fit into its line.
 */
static void console_write_text(struct LxaConUnit *unit, const char *text, LONG count)
{
    struct RastPort *rp = unit->cu.cu_Window ? unit->cu.cu_Window->RPort : NULL;

    if (!rp) {
        return;
    }

    /* Hide cursor before modifying the display */
    console_hide_cursor(unit);

    /* Set up rastport for drawing */
    SetAPen(rp, unit->cu.cu_FgPen);
    SetBPen(rp, unit->cu.cu_BgPen);
    SetDrMd(rp, unit->cu.cu_DrawMode);
    SetSoftStyle(rp, unit->cu.cu_AlgoStyle, FSF_BOLD | FSF_ITALIC | FSF_UNDERLINED);

    Move(rp, unit->cu.cu_XROrigin + unit->cu.cu_XCP * unit->cu.cu_XRSize,
         unit->cu.cu_YROrigin + unit->cu.cu_YCP * unit->cu.cu_YRSize + console_baseline(unit));
    if (console_may_draw(unit))
        Text(rp, (CONST_STRPTR)text, count);

    console_set_cells(unit, unit->cu.cu_YCP, unit->cu.cu_XCP, text, count);

    /* Advance cursor; without auto-wrap it stays in the last column */
    console_cursor_forward(unit, count);
}

/*
 * As on AmigaOS 3.1 the characters that follow each other in a line are drawn by
 * one Text() (probe console/runs).  A run does not begin with a character of 128 or
 * more: `inside' tells that there is one before `text', which has filled its line.
 * Returns how many there are from `text' on, 0: the next one is console_process_char()'s.
 */
static LONG console_write_run(struct LxaConUnit *unit, const char *text, LONG len, BOOL inside)
{
    LONG room = unit->cu.cu_XMax - unit->cu.cu_XCP + 1;
    LONG n;

    if (unit->csi_active || unit->esc_active || unit->shift_out || !unit->cu.cu_Window || !unit->cu.cu_Window->RPort ||
        (!inside && (UBYTE)text[0] >= 128) || !console_font_fits(unit))
        return 0;

    if (len > room)
        len = room;
    for (n = 0; n < len && ((UBYTE)text[n] & 0x7f) >= 32 && text[n] != 127; n++)
        ;
    if (n > 0) {
        console_write_text(unit, text, n);
        console_cursor_moved(unit);
    }
    return n;
}

/*
 * Handle newline - move cursor down, scroll if needed
 */
static void console_newline(struct LxaConUnit *unit)
{
    unit->cu.cu_XCP = 0;
    console_cursor_down(unit, 1);
}

/*
 * Automatic wrap after the last column: the cursor moves (and the display
 * scrolls) at once.  As long as it stays there, the next line feed, index,
 * next line or CSI E/F does nothing but take back the wrap, so that a full
 * line followed by LF takes one line (probe console/lastcol).
 */
static void console_wrap(struct LxaConUnit *unit)
{
    console_newline(unit);
    unit->wrap_pending = TRUE;
    unit->wrap_x = unit->cu.cu_XCP;
    unit->wrap_y = unit->cu.cu_YCP;
}

static BOOL console_take_wrap(struct LxaConUnit *unit)
{
    BOOL pending = unit->wrap_pending;

    unit->wrap_pending = FALSE;
    return pending;
}

/* The cursor was moved: it leaves the cell of the last automatic wrap. */
static void console_cursor_moved(struct LxaConUnit *unit)
{
    if (unit->cu.cu_XCP != unit->wrap_x || unit->cu.cu_YCP != unit->wrap_y)
        unit->wrap_pending = FALSE;
    unit->cu.cu_XCCP = unit->cu.cu_XCP;
    unit->cu.cu_YCCP = unit->cu.cu_YCP;
}

/* n columns forward or back; with auto-wrap on past the line's ends too */
static void console_cursor_forward(struct LxaConUnit *unit, LONG n)
{
    LONG cols = unit->cu.cu_XMax + 1;
    LONG x = unit->cu.cu_XCP + n;

    if (x < cols) {
        unit->cu.cu_XCP = x;
    } else if (!unit->autowrap_mode) {
        unit->cu.cu_XCP = unit->cu.cu_XMax;
    } else {
        unit->cu.cu_XCP = x % cols;
        console_cursor_down(unit, x / cols);
        /* the last step was the wrap itself */
        unit->wrap_pending = unit->cu.cu_XCP == 0;
        unit->wrap_x = unit->cu.cu_XCP;
        unit->wrap_y = unit->cu.cu_YCP;
    }
}

static void console_cursor_backward(struct LxaConUnit *unit, LONG n)
{
    LONG cols = unit->cu.cu_XMax + 1;
    LONG x = unit->cu.cu_XCP - n;

    if (x >= 0) {
        unit->cu.cu_XCP = x;
    } else if (!unit->autowrap_mode) {
        unit->cu.cu_XCP = 0;
    } else {
        LONG lines = (cols - 1 - x) / cols;

        unit->cu.cu_XCP = x + lines * cols;
        console_cursor_up(unit, lines);
        unit->wrap_pending = FALSE;
    }
}

/*
 * Handle carriage return - move cursor to start of line
 */
static void console_carriage_return(struct LxaConUnit *unit)
{
    unit->cu.cu_XCP = 0;
}

/*
 * Scroll a part of the raster; what becomes free gets the default background.
 * ScrollRaster() would report a line of an area that is not larger than the
 * distance as damaged: such an area is only filled (the last row, the last
 * column).
 *
 * In a simple refresh window ScrollRaster() moves the damage along and damages
 * what comes out from under another window; the service repairs that if the unit
 * keeps its text.  It waits for the layer.
 */
static void console_scroll_raster(struct LxaConUnit *unit, struct RastPort *rp,
                                  WORD dx, WORD dy, WORD x1, WORD y1, WORD x2, WORD y2)
{
    WORD width = x2 - x1 + 1;
    WORD height = y2 - y1 + 1;
    struct Layer *layer = rp->Layer;

    if (unit->stale || !console_may_draw(unit)) {
        unit->damaged = unit->stale = TRUE;
        return;
    }

    SetBPen(rp, unit->erase_pen);
    if (dx >= width || dx <= -width || dy >= height || dy <= -height) {
        SetAPen(rp, unit->erase_pen);
        SetDrMd(rp, JAM2);
        RectFill(rp, x1, y1, x2, y2);
    } else {
        ScrollRaster(rp, dx, dy, x1, y1, x2, y2);
        if (layer && (layer->Flags & LAYERREFRESH) && !(layer->Flags & (LAYERSMART | LAYERSUPER)) &&
            console_keeps_text(unit))
            unit->damaged = TRUE;
    }
}

/*
 * Scroll the rows top to bottom up by n rows (n < 0: down) in one step.  A
 * distance of the whole region empties it, a larger one does no more than that
 * (probe console/bigcount).
 */
static void console_scroll_region(struct LxaConUnit *unit, WORD top, WORD bottom, LONG n)
{
    LONG height = (LONG)bottom - top + 1;
    struct Window *window = unit->cu.cu_Window;
    struct RastPort *rp = window ? window->RPort : NULL;

    if (!rp || !rp->BitMap || height <= 0 || n == 0) return;

    if (n > height)
        n = height;
    if (n < -height)
        n = -height;

    console_scroll_raster(unit, rp, 0, (WORD)(n * unit->cu.cu_YRSize),
                          unit->cu.cu_XROrigin,
                          unit->cu.cu_YROrigin + top * unit->cu.cu_YRSize,
                          unit->cu.cu_XRExtant,
                          unit->cu.cu_YROrigin + (bottom + 1) * unit->cu.cu_YRSize - 1);
    console_shift_visible_region(unit, top, bottom, n);
}

/*
 * Scroll the console up by n lines, within the scrolling region
 */
static void console_scroll_up(struct LxaConUnit *unit, LONG n)
{
    LONG row;

    if (unit->scrollback_max_lines != 0) {
        for (row = unit->scroll_top; row <= unit->scroll_bottom && row < unit->scroll_top + n; row++)
            console_store_scrollback_line(unit, row);
    }
    console_scroll_region(unit, unit->scroll_top, unit->scroll_bottom, n);
}

/*
 * Scroll the console down by n lines, within the scrolling region
 */
static void console_scroll_down(struct LxaConUnit *unit, LONG n)
{
    console_scroll_region(unit, unit->scroll_top, unit->scroll_bottom, -n);
}

/*
 * Move cursor up n lines (reverse index): from the top of the scrolling region
 * on the text moves down instead, if auto-scroll is enabled
 */
static void console_cursor_up(struct LxaConUnit *unit, LONG n)
{
    BOOL above = unit->cu.cu_YCP < unit->scroll_top;
    LONG room = unit->cu.cu_YCP - (above ? 0 : unit->scroll_top);
    LONG step = n < room ? n : room;

    unit->cu.cu_YCP -= step;
    n -= step;
    if (n > 0 && !above && unit->autoscroll_mode)
        console_scroll_down(unit, n);
}

/*
 * Move cursor down n lines (index): from the bottom of the scrolling region, or
 * of the screen, on the text moves up instead, if auto-scroll is enabled
 */
static void console_cursor_down(struct LxaConUnit *unit, LONG n)
{
    LONG last = unit->cu.cu_YCP <= unit->scroll_bottom ? unit->scroll_bottom : unit->cu.cu_YMax;
    LONG room = last - unit->cu.cu_YCP;
    LONG step = n < room ? n : room;

    unit->cu.cu_YCP += step;
    n -= step;
    if (n > 0 && unit->autoscroll_mode)
        console_scroll_up(unit, n);
}

/*
 * Initialize tab stops (every 8 columns)
 */
static void console_init_tab_stops(struct LxaConUnit *unit)
{
    int i;
    for (i = 0; i < 80 && (i * 8) <= unit->cu.cu_XMax; i++) {
        unit->cu.cu_TabStops[i] = i * 8;
    }
    /* Mark end of tab stops */
    if (i < 80) {
        unit->cu.cu_TabStops[i] = (UWORD)-1;
    }
}

/*
 * Clear from cursor to end of line
 */
static void console_clear_to_eol(struct LxaConUnit *unit)
{
    struct Window *window;
    struct RastPort *rp;
    WORD x1, y1, x2, y2;
    
    if (!unit || !unit->cu.cu_Window) return;
    
    window = unit->cu.cu_Window;
    rp = window->RPort;
    if (!rp) return;
    
    x1 = unit->cu.cu_XROrigin + (unit->cu.cu_XCP * unit->cu.cu_XRSize);
    y1 = unit->cu.cu_YROrigin + (unit->cu.cu_YCP * unit->cu.cu_YRSize);
    x2 = unit->cu.cu_XRExtant;
    y2 = y1 + unit->cu.cu_YRSize - 1;
    
    console_erase_rect(unit, rp, x1, y1, x2, y2);

    if (unit->visible_text && unit->cu.cu_YCP >= 0 && unit->cu.cu_YCP < unit->text_rows) {
        ULONG col;
        for (col = unit->cu.cu_XCP; col < unit->text_cols; col++) {
            console_blank_cell(unit, unit->cu.cu_YCP, col);
        }
    }
}

/*
 * Clear from start of line to cursor
 */
static void console_clear_to_bol(struct LxaConUnit *unit)
{
    struct Window *window;
    struct RastPort *rp;
    WORD x1, y1, x2, y2;
    
    if (!unit || !unit->cu.cu_Window) return;
    
    window = unit->cu.cu_Window;
    rp = window->RPort;
    if (!rp) return;
    
    x1 = unit->cu.cu_XROrigin;
    y1 = unit->cu.cu_YROrigin + (unit->cu.cu_YCP * unit->cu.cu_YRSize);
    x2 = unit->cu.cu_XROrigin + ((unit->cu.cu_XCP + 1) * unit->cu.cu_XRSize) - 1;
    y2 = y1 + unit->cu.cu_YRSize - 1;
    
    console_erase_rect(unit, rp, x1, y1, x2, y2);

    if (unit->visible_text && unit->cu.cu_YCP >= 0 && unit->cu.cu_YCP < unit->text_rows) {
        ULONG col;
        ULONG limit = unit->cu.cu_XCP < unit->text_cols ? unit->cu.cu_XCP : unit->text_cols - 1;
        for (col = 0; col <= limit; col++) {
            console_blank_cell(unit, unit->cu.cu_YCP, col);
        }
    }
}

/*
 * Clear entire line
 */
static void console_clear_line(struct LxaConUnit *unit)
{
    struct Window *window;
    struct RastPort *rp;
    WORD x1, y1, x2, y2;
    
    if (!unit || !unit->cu.cu_Window) return;
    
    window = unit->cu.cu_Window;
    rp = window->RPort;
    if (!rp) return;
    
    x1 = unit->cu.cu_XROrigin;
    y1 = unit->cu.cu_YROrigin + (unit->cu.cu_YCP * unit->cu.cu_YRSize);
    x2 = unit->cu.cu_XRExtant;
    y2 = y1 + unit->cu.cu_YRSize - 1;
    
    console_erase_rect(unit, rp, x1, y1, x2, y2);

    if (unit->visible_text && unit->cu.cu_YCP >= 0 && unit->cu.cu_YCP < unit->text_rows) {
        console_clear_visible_line(unit, unit->cu.cu_YCP);
    }
}

/*
 * Clear from cursor to end of screen (mode 0)
 */
static void console_clear_to_eos(struct LxaConUnit *unit)
{
    struct Window *window;
    struct RastPort *rp;
    
    if (!unit || !unit->cu.cu_Window) return;
    
    window = unit->cu.cu_Window;
    rp = window->RPort;
    if (!rp) return;
    
    /* First clear from cursor to end of line */
    console_clear_to_eol(unit);
    
    /* Then clear rest of display */
    if (unit->cu.cu_YCP < unit->cu.cu_YMax) {
        WORD x1 = unit->cu.cu_XROrigin;
        WORD y1 = unit->cu.cu_YROrigin + ((unit->cu.cu_YCP + 1) * unit->cu.cu_YRSize);
        WORD x2 = unit->cu.cu_XRExtant;
        WORD y2 = unit->cu.cu_YRExtant;
        
        console_erase_rect(unit, rp, x1, y1, x2, y2);
    }

    if (unit->visible_text) {
        ULONG row;
        ULONG col;

        if (unit->cu.cu_YCP >= 0 && unit->cu.cu_YCP < unit->text_rows) {
            for (col = unit->cu.cu_XCP; col < unit->text_cols; col++) {
                console_blank_cell(unit, unit->cu.cu_YCP, col);
            }
        }

        for (row = unit->cu.cu_YCP + 1; row < unit->text_rows; row++) {
            console_clear_visible_line(unit, row);
        }
    }
}

/*
 * Clear from start of screen to cursor (mode 1)
 */
static void console_clear_to_bos(struct LxaConUnit *unit)
{
    struct Window *window;
    struct RastPort *rp;
    
    if (!unit || !unit->cu.cu_Window) return;
    
    window = unit->cu.cu_Window;
    rp = window->RPort;
    if (!rp) return;
    
    /* First clear lines above cursor */
    if (unit->cu.cu_YCP > 0) {
        WORD x1 = unit->cu.cu_XROrigin;
        WORD y1 = unit->cu.cu_YROrigin;
        WORD x2 = unit->cu.cu_XRExtant;
        WORD y2 = unit->cu.cu_YROrigin + (unit->cu.cu_YCP * unit->cu.cu_YRSize) - 1;
        
        console_erase_rect(unit, rp, x1, y1, x2, y2);
    }
    
    /* Then clear from start of line to cursor */
    console_clear_to_bol(unit);

    if (unit->visible_text) {
        ULONG row;

        for (row = 0; row < unit->cu.cu_YCP && row < unit->text_rows; row++) {
            console_clear_visible_line(unit, row);
        }
    }
}

/*
 * Insert characters - insert n blank spaces at cursor, shift rest of line right
 */
static void console_insert_char(struct LxaConUnit *unit, int n)
{
    struct Window *window;
    struct RastPort *rp;
    WORD x1, y1, x2, y2;
    
    if (!unit || !unit->cu.cu_Window || n <= 0) return;
    
    window = unit->cu.cu_Window;
    rp = window->RPort;
    if (!rp || !rp->BitMap) return;
    
    x1 = unit->cu.cu_XROrigin + (unit->cu.cu_XCP * unit->cu.cu_XRSize);
    y1 = unit->cu.cu_YROrigin + (unit->cu.cu_YCP * unit->cu.cu_YRSize);
    x2 = unit->cu.cu_XRExtant;
    y2 = y1 + unit->cu.cu_YRSize - 1;
    
    /* Scroll right by n characters */
    SetAPen(rp, unit->erase_pen);
    SetDrMd(rp, JAM2);
    console_scroll_raster(unit, rp, -(n * unit->cu.cu_XRSize), 0, x1, y1, x2, y2);
    console_shift_line(unit, (WORD)(n * unit->cu.cu_XRSize) / unit->cu.cu_XRSize);
}

/*
 * Delete characters - delete n characters at cursor, shift rest of line left
 */
static void console_delete_char(struct LxaConUnit *unit, int n)
{
    struct Window *window;
    struct RastPort *rp;
    WORD x1, y1, x2, y2;
    
    if (!unit || !unit->cu.cu_Window || n <= 0) return;
    
    window = unit->cu.cu_Window;
    rp = window->RPort;
    if (!rp || !rp->BitMap) return;
    
    x1 = unit->cu.cu_XROrigin + (unit->cu.cu_XCP * unit->cu.cu_XRSize);
    y1 = unit->cu.cu_YROrigin + (unit->cu.cu_YCP * unit->cu.cu_YRSize);
    x2 = unit->cu.cu_XRExtant;
    y2 = y1 + unit->cu.cu_YRSize - 1;
    
    /* Scroll left by n characters */
    SetAPen(rp, unit->erase_pen);
    SetDrMd(rp, JAM2);
    console_scroll_raster(unit, rp, n * unit->cu.cu_XRSize, 0, x1, y1, x2, y2);
    console_shift_line(unit, -((WORD)(n * unit->cu.cu_XRSize) / unit->cu.cu_XRSize));
}

/*
 * Clear entire display
 */
static void console_clear_display(struct LxaConUnit *unit)
{
    if (!unit || !unit->cu.cu_Window || !unit->cu.cu_Window->RPort) return;

    console_clear_text_area(unit);
    console_pens_changed(unit, TRUE);

    if (unit->visible_text) {
        console_fill_chars(unit->visible_text,
                           (ULONG)unit->text_cols * unit->text_rows,
                           ' ');
        console_fill_attrs(unit->visible_attr, (ULONG)unit->text_cols * unit->text_rows,
                           console_blank_attr(unit));
    }
     
    /* Reset cursor to home */
    unit->cu.cu_XCP = 0;
    unit->cu.cu_YCP = 0;
}

/*
 * Invert the cursor's cell where it was (or is about to be) drawn: a solid
 * block in the active window, a checkerboard in an inactive one.
 */
static void console_invert_cursor(struct LxaConUnit *unit)
{
    static const UWORD ghost[2] = { 0x5555, 0xAAAA };
    struct RastPort *rp = unit->cu.cu_Window->RPort;
    WORD x2 = unit->cursor_x + unit->cu.cu_XRSize - 1;
    WORD y2 = unit->cursor_y + unit->cu.cu_YRSize - 1;
    struct Rectangle interior;
    struct RastPort save;

    /* the cell of a window that has become smaller belongs to the border now */
    console_interior(unit->cu.cu_Window, &interior);
    if (unit->cursor_x < interior.MinX || unit->cursor_y < interior.MinY ||
        x2 > interior.MaxX || y2 > interior.MaxY)
        return;

    console_begin_draw(rp, &save, 0xFF);
    SetDrMd(rp, COMPLEMENT);
    SetAPen(rp, 1);
    if (unit->cursor_ghosted) {
        rp->AreaPtrn = (UWORD *)ghost;
        rp->AreaPtSz = 1;
    }
    RectFill(rp, unit->cursor_x, unit->cursor_y, x2, y2);
    console_end_draw(rp, &save);
}

/* Without the layer the cursor stays as it is, and the service corrects it.
 * That is no reason to draw all of the text again: the program may have drawn
 * over it (probe console/owndraw). */
static BOOL console_cursor_may_change(struct LxaConUnit *unit)
{
    unit->cursor_late = !console_has_layer(unit);
    return !unit->cursor_late;
}

/*
 * Show the cursor at its position (cu_XCCP, cu_YCCP).  As on AmigaOS 3.1 it is visible
 * whenever the unit is idle, whether or not a read is pending (probe
 * console/cursor); commands hide it while they change the display.
 */
static void console_draw_cursor(struct LxaConUnit *unit)
{
    if (!unit || !unit->cu.cu_Window || !unit->cu.cu_Window->RPort) return;
    if (!console_cursor_may_change(unit)) return;
    if (!unit->cursor_visible) return;
    if (unit->cursor_drawn) return;  /* Already drawn */
    if (unit->scrollback_position != unit->scrollback_line_count) return;  /* the history is shown */

    unit->cursor_x = unit->cu.cu_XROrigin + (unit->cu.cu_XCCP * unit->cu.cu_XRSize);
    unit->cursor_y = unit->cu.cu_YROrigin + (unit->cu.cu_YCCP * unit->cu.cu_YRSize);
    unit->cursor_ghosted = !(unit->cu.cu_Window->Flags & WFLG_WINDOWACTIVE);
    console_invert_cursor(unit);
    unit->cursor_drawn = TRUE;
}

/*
 * Hide cursor (erase it from screen)
 */
static void console_hide_cursor(struct LxaConUnit *unit)
{
    if (!unit || !unit->cu.cu_Window || !unit->cu.cu_Window->RPort) return;
    if (!unit->cursor_drawn) return;  /* Not drawn */
    if (!console_cursor_may_change(unit)) return;

    console_invert_cursor(unit);
    unit->cursor_drawn = FALSE;
}

/* the default pens, draw mode and style */
static void console_reset_rendition(struct LxaConUnit *unit)
{
    unit->cu.cu_FgPen = 1;
    unit->cu.cu_BgPen = 0;
    unit->cu.cu_DrawMode = JAM2;
    unit->cu.cu_AlgoStyle = 0;
    unit->sgr_bold = FALSE;
    unit->sgr_faint = FALSE;
    unit->sgr_italic = FALSE;
    unit->sgr_underline = FALSE;
    unit->sgr_inverse = FALSE;
    unit->sgr_concealed = FALSE;
    unit->saved_fg = 1;
    unit->saved_bg = 0;
}

/*
 * A control sequence is taken apart as it arrives: like on 3.1 it may have any
 * number of bytes.  Values are 16 bit wide, surplus parameters are dropped.
 */
static void console_csi_begin(struct LxaConUnit *unit)
{
    unit->csi_active = TRUE;
    unit->csi_first = 0;
    unit->csi_space = FALSE;
    unit->csi_nparams = 0;
    unit->csi_value = 0;
    unit->csi_have_value = FALSE;
}

static void console_csi_end_param(struct LxaConUnit *unit)
{
    if (unit->csi_nparams < CSI_MAX_PARAMS)
        unit->csi_params[unit->csi_nparams++] = unit->csi_value;
    unit->csi_value = 0;
    unit->csi_have_value = FALSE;
}

/* a parameter or intermediate byte (0x20-0x3F) */
static void console_csi_byte(struct LxaConUnit *unit, char c)
{
    if (!unit->csi_first)
        unit->csi_first = c;

    if (c >= '0' && c <= '9') {
        unit->csi_value = (WORD)((UWORD)unit->csi_value * 10 + (c - '0'));
        unit->csi_have_value = TRUE;
    } else if (c == ';') {
        console_csi_end_param(unit);
    } else if (c == ' ') {
        unit->csi_space = TRUE;
    }
}

/*
 * Process a complete CSI sequence
 */
static void console_process_csi(struct LxaConUnit *unit, char final)
{
    const WORD *params = unit->csi_params;
    int nparams;

    /* the last parameter has no ';' behind it */
    if (unit->csi_have_value || unit->csi_nparams > 0)
        console_csi_end_param(unit);
    nparams = unit->csi_nparams;
    
    DPRINTF(LOG_DEBUG, "_console: CSI first='%c' final='%c' nparams=%d\n",
            unit->csi_first ? unit->csi_first : ' ', final, nparams);
    
    switch (final) {
        case 'H':  /* Cursor Position (CUP) - CSI row;col H */
        case 'f':  /* Horizontal and Vertical Position (HVP) - same as CUP */
        {
            int row = (nparams >= 1 && params[0] > 0) ? params[0] - 1 : 0;
            int col = (nparams >= 2 && params[1] > 0) ? params[1] - 1 : 0;
            
            /* Clamp to valid range */
            if (row > unit->cu.cu_YMax) row = unit->cu.cu_YMax;
            if (col > unit->cu.cu_XMax) col = unit->cu.cu_XMax;
            if (row < 0) row = 0;
            if (col < 0) col = 0;
            
            unit->cu.cu_YCP = row;
            unit->cu.cu_XCP = col;
            DPRINTF(LOG_DEBUG, "_console: CUP -> cursor at (%d, %d)\n", unit->cu.cu_XCP, unit->cu.cu_YCP);
            break;
        }
        
        /* Movement past an edge scrolls or wraps (probe console/edges) */
        case 'A':  /* Cursor Up (CUU) */
            console_cursor_up(unit, (nparams >= 1 && params[0] > 0) ? params[0] : 1);
            break;

        case 'B':  /* Cursor Down (CUD) */
            console_cursor_down(unit, (nparams >= 1 && params[0] > 0) ? params[0] : 1);
            break;

        case 'C':  /* Cursor Forward (CUF) */
            console_cursor_forward(unit, (nparams >= 1 && params[0] > 0) ? params[0] : 1);
            break;

        case 'D':  /* Cursor Backward (CUB) */
            console_cursor_backward(unit, (nparams >= 1 && params[0] > 0) ? params[0] : 1);
            break;

        case 'E':  /* Cursor Next Line (CNL) - move cursor to beginning of line n lines down */
        case 'F':  /* Cursor Previous Line (CPL) - move cursor to beginning of line n lines up */
            unit->cu.cu_XCP = 0;
            if (!console_take_wrap(unit)) {
                int n = (nparams >= 1 && params[0] > 0) ? params[0] : 1;
                if (final == 'E')
                    console_cursor_down(unit, n);
                else
                    console_cursor_up(unit, n);
            }
            break;

        /* CSI n G (CHA) is not an AmigaOS 3.1 console sequence: ignored */

        case 'I':  /* Cursor Horizontal Tab (CHT) - move cursor to next tab stop n times */
        {
            int n = (nparams >= 1 && params[0] > 0) ? params[0] : 1;
            for (int i = 0; i < n; i++) {
                unit->cu.cu_XCP = ((unit->cu.cu_XCP / 8) + 1) * 8;
                if (unit->cu.cu_XCP > unit->cu.cu_XMax) {
                    unit->cu.cu_XCP = unit->cu.cu_XMax;
                    break;
                }
            }
            break;
        }
        
        case 'J':  /* Erase in Display (ED) */
        {
            int mode = (nparams >= 1) ? params[0] : 0;
            switch (mode) {
                case 0:  /* Clear from cursor to end of screen */
                    console_clear_to_eos(unit);
                    if (unit->cu.cu_XCP == 0 && unit->cu.cu_YCP == 0)
                        console_pens_changed(unit, TRUE);
                    break;
                case 1:  /* Clear from start of screen to cursor */
                    console_clear_to_bos(unit);
                    break;
                case 2:  /* Clear entire display */
                    console_clear_display(unit);
                    break;
            }
            break;
        }
        
        case 'K':  /* Erase in Line (EL) */
        {
            int mode = (nparams >= 1) ? params[0] : 0;
            switch (mode) {
                case 0:  /* Clear from cursor to end of line */
                    console_clear_to_eol(unit);
                    break;
                case 1:  /* Clear from start of line to cursor */
                    console_clear_to_bol(unit);
                    break;
                case 2:  /* Clear entire line */
                    console_clear_line(unit);
                    break;
            }
            break;
        }
        
        case 'L':  /* Insert Line (IL) - insert n blank lines at cursor */
        {
            int n = (nparams >= 1 && params[0] > 0) ? params[0] : 1;
            console_scroll_region(unit, unit->cu.cu_YCP, unit->cu.cu_YMax, -n);
            break;
        }
        
        case 'M':  /* Delete Line (DL) - delete n lines at cursor */
        {
            int n = (nparams >= 1 && params[0] > 0) ? params[0] : 1;
            console_scroll_region(unit, unit->cu.cu_YCP, unit->cu.cu_YMax, n);
            break;
        }
        
        case '@':  /* Insert Character (ICH) - insert n blank characters at cursor */
        {
            int n = (nparams >= 1 && params[0] > 0) ? params[0] : 1;
            console_insert_char(unit, n);
            break;
        }
        
        case 'P':  /* Delete Character (DCH) - delete n characters at cursor */
        {
            int n = (nparams >= 1 && params[0] > 0) ? params[0] : 1;
            console_delete_char(unit, n);
            break;
        }
        
        case 'S':  /* Scroll Up (SU) - scroll display up n lines */
        {
            int n = (nparams >= 1 && params[0] > 0) ? params[0] : 1;
            console_scroll_up(unit, n);
            break;
        }
        
        case 'T':  /* Scroll Down (SD) - scroll display down n lines */
        {
            int n = (nparams >= 1 && params[0] > 0) ? params[0] : 1;
            console_scroll_down(unit, n);
            break;
        }
        
        case 'W':  /* Cursor Tab Control (CTC) */
        {
            int mode = (nparams >= 1) ? params[0] : 0;
            switch (mode) {
                case 0:  /* Set tab stop at current column */
                    {
                        int i;
                        for (i = 0; i < 80 && unit->cu.cu_TabStops[i] != (UWORD)-1; i++) {
                            if (unit->cu.cu_TabStops[i] == unit->cu.cu_XCP) break;  /* Already set */
                            if (unit->cu.cu_TabStops[i] > unit->cu.cu_XCP) {
                                /* Insert here */
                                int j;
                                for (j = 78; j >= i; j--) {
                                    unit->cu.cu_TabStops[j + 1] = unit->cu.cu_TabStops[j];
                                }
                                unit->cu.cu_TabStops[i] = unit->cu.cu_XCP;
                                break;
                            }
                        }
                        if (i < 80 && unit->cu.cu_TabStops[i] == (UWORD)-1) {
                            unit->cu.cu_TabStops[i] = unit->cu.cu_XCP;
                            if (i + 1 < 80) unit->cu.cu_TabStops[i + 1] = (UWORD)-1;
                        }
                    }
                    break;
                case 2:  /* Clear tab stop at current column */
                    {
                        int i;
                        for (i = 0; i < 80 && unit->cu.cu_TabStops[i] != (UWORD)-1; i++) {
                            if (unit->cu.cu_TabStops[i] == unit->cu.cu_XCP) {
                                /* Remove this tab stop */
                                for (; i < 79 && unit->cu.cu_TabStops[i] != (UWORD)-1; i++) {
                                    unit->cu.cu_TabStops[i] = unit->cu.cu_TabStops[i + 1];
                                }
                                break;
                            }
                        }
                    }
                    break;
                case 5:  /* Clear all tab stops */
                    unit->cu.cu_TabStops[0] = (UWORD)-1;
                    break;
            }
            break;
        }
        
        case 'Z':  /* Cursor Backward Tab (CBT) - move cursor to previous tab stop n times */
        {
            int n = (nparams >= 1 && params[0] > 0) ? params[0] : 1;
            for (int i = 0; i < n && unit->cu.cu_XCP > 0; i++) {
                /* Move to previous tab stop (8 columns) */
                if (unit->cu.cu_XCP > 0) {
                    unit->cu.cu_XCP = ((unit->cu.cu_XCP - 1) / 8) * 8;
                }
            }
            break;
        }
        
        case 'n':  /* Device Status Report (DSR) */
        {
            int mode = (nparams >= 1) ? params[0] : 0;
            if (mode == 6) {
                /* Report cursor position - respond with CSI row;col R */
                /* Put response in input buffer */
                char response[16];
                int len = 0;
                response[len++] = 0x9B;  /* CSI */
                /* Convert row+1 to string */
                if (unit->cu.cu_YCP + 1 >= 10) {
                    response[len++] = '0' + ((unit->cu.cu_YCP + 1) / 10);
                }
                response[len++] = '0' + ((unit->cu.cu_YCP + 1) % 10);
                response[len++] = ';';
                /* Convert col+1 to string */
                if (unit->cu.cu_XCP + 1 >= 10) {
                    response[len++] = '0' + ((unit->cu.cu_XCP + 1) / 10);
                }
                response[len++] = '0' + ((unit->cu.cu_XCP + 1) % 10);
                response[len++] = 'R';
                /* Put in input buffer */
                console_report(unit, response, len);
            }
            break;
        }
        
        case 'h':  /* Set Mode (SM) */
        {
            /* Check for private mode prefix '?' */
            BOOL private_mode = (unit->csi_first == '?');
            int mode = (nparams >= 1) ? params[0] : 0;
            
            if (private_mode) {
                switch (mode) {
                    case 7:  /* Auto-wrap mode (AWM) */
                        unit->autowrap_mode = TRUE;
                        break;
                }
            } else {
                switch (mode) {
                    case 20:  /* Line Feed/New Line Mode (LNM) */
                        unit->lf_mode = TRUE;
                        break;
                }
            }
            /* ASM (Auto-scroll mode): the parameter is ">1" */
            if (mode == 1 && unit->csi_first == '>') {
                unit->autoscroll_mode = TRUE;
            }
            break;
        }
        
        case 'l':  /* Reset Mode (RM) */
        {
            /* Check for private mode prefix '?' */
            BOOL private_mode = (unit->csi_first == '?');
            int mode = (nparams >= 1) ? params[0] : 0;
            
            if (private_mode) {
                switch (mode) {
                    case 7:  /* Auto-wrap mode (AWM) */
                        unit->autowrap_mode = FALSE;
                        break;
                }
            } else {
                switch (mode) {
                    case 20:  /* Line Feed/New Line Mode (LNM) */
                        unit->lf_mode = FALSE;
                        break;
                }
            }
            /* ASM (Auto-scroll mode): the parameter is ">1" */
            if (mode == 1 && unit->csi_first == '>') {
                unit->autoscroll_mode = FALSE;
            }
            break;
        }
        
        case 'q':  /* Window Status Request: CSI 0 SP q (Amiga-specific) */
        {
            if (!unit->csi_space)
                break;
            /* Various window status queries */
            int mode = (nparams >= 1) ? params[0] : 0;
            char response[32];
            int len = 0;
            
            response[len++] = 0x9B;  /* CSI */
            
            switch (mode) {
                case 0:  /* Report window bounds in characters */
                    /* Response: CSI 1;1;rows;cols r */
                    response[len++] = '1';
                    response[len++] = ';';
                    response[len++] = '1';
                    response[len++] = ';';
                    /* rows */
                    if (unit->cu.cu_YMax + 1 >= 10) {
                        response[len++] = '0' + ((unit->cu.cu_YMax + 1) / 10);
                    }
                    response[len++] = '0' + ((unit->cu.cu_YMax + 1) % 10);
                    response[len++] = ';';
                    /* cols */
                    if (unit->cu.cu_XMax + 1 >= 10) {
                        response[len++] = '0' + ((unit->cu.cu_XMax + 1) / 10);
                    }
                    response[len++] = '0' + ((unit->cu.cu_XMax + 1) % 10);
                    response[len++] = ' ';
                    response[len++] = 'r';
                    break;
                default:
                    len = 0;  /* Unknown query, no response */
                    break;
            }
            
            /* Put in input buffer */
            console_report(unit, response, len);
            break;
        }
        
        case 't':  /* Set page length (Amiga-specific) */
        {
            if (nparams >= 1 && params[0] > 0)
            {
                unit->page_length = (UWORD)params[0];
                unit->auto_page_length = FALSE;
            }
            else
            {
                unit->auto_page_length = TRUE;
            }
            console_update_window_geometry(unit);
            break;
        }
        
        case 'u':  /* Set line length (Amiga-specific) */
        {
            if (nparams >= 1 && params[0] > 0)
            {
                unit->line_length = (UWORD)params[0];
                unit->auto_line_length = FALSE;
            }
            else
            {
                unit->auto_line_length = TRUE;
            }
            console_update_window_geometry(unit);
            break;
        }
        
        case 'x':  /* Set left offset (Amiga-specific) */
        {
            if (nparams >= 1)
            {
                unit->left_offset = (WORD)params[0];
                unit->auto_left_offset = FALSE;
            }
            else
            {
                unit->auto_left_offset = TRUE;
            }
            console_update_window_geometry(unit);
            break;
        }
        
        case 'y':  /* Set top offset (Amiga-specific) */
        {
            if (nparams >= 1)
            {
                unit->top_offset = (WORD)params[0];
                unit->auto_top_offset = FALSE;
            }
            else
            {
                unit->auto_top_offset = TRUE;
            }
            console_update_window_geometry(unit);
            break;
        }
        
        case 'm':  /* Select Graphic Rendition (SGR) */
        {
            /* CSI >nm: the background of the areas cleared from now on */
            if (unit->csi_first == '>') {
                if (nparams == 0)
                    unit->erase_pen = 0;
                else if (params[0] >= 0 && params[0] <= 7)
                    unit->erase_pen = params[0];
                console_pens_changed(unit, FALSE);
                break;
            }
            for (int i = 0; i < nparams || nparams == 0; i++) {
                int p = (nparams > 0) ? params[i] : 0;
                if (p < 0)
                    break;      /* probe console/params */
                switch (p) {
                    case 0:   /* Reset all attributes */
                        console_reset_rendition(unit);
                        break;
                    case 1:   /* Bold/bright */
                        /* AmigaOS 3.1: soft style FSF_BOLD, pens unchanged */
                        unit->sgr_bold = TRUE;
                        unit->sgr_faint = FALSE;
                        unit->cu.cu_AlgoStyle |= FSF_BOLD;
                        break;
                    case 2:   /* Faint/dim */
                        unit->sgr_faint = TRUE;
                        unit->sgr_bold = FALSE;
                        break;
                    case 3:   /* Italic (Amiga shows as inverse or different style) */
                        unit->sgr_italic = TRUE;
                        unit->cu.cu_AlgoStyle |= FSF_ITALIC;
                        break;
                    case 4:   /* Underline */
                        unit->sgr_underline = TRUE;
                        unit->cu.cu_AlgoStyle |= FSF_UNDERLINED;
                        break;
                    case 7:   /* Inverse video */
                        /* AmigaOS 3.1: INVERSVID draw mode, pens unchanged */
                        unit->sgr_inverse = TRUE;
                        unit->cu.cu_DrawMode |= INVERSVID;
                        break;
                    case 8:   /* Concealed/hidden */
                        unit->sgr_concealed = TRUE;
                        break;
                    case 22:  /* Normal colour, not bold (V36): default pen */
                        unit->sgr_bold = FALSE;
                        unit->sgr_faint = FALSE;
                        unit->cu.cu_AlgoStyle &= ~FSF_BOLD;
                        unit->cu.cu_FgPen = 1;
                        unit->saved_fg = 1;
                        break;
                    case 23:  /* Not italic */
                        unit->sgr_italic = FALSE;
                        unit->cu.cu_AlgoStyle &= ~FSF_ITALIC;
                        break;
                    case 24:  /* Not underlined */
                        unit->sgr_underline = FALSE;
                        unit->cu.cu_AlgoStyle &= ~FSF_UNDERLINED;
                        break;
                    case 27:  /* Not inverse */
                        unit->sgr_inverse = FALSE;
                        unit->cu.cu_DrawMode &= ~INVERSVID;
                        break;
                    case 28:  /* Not concealed */
                        unit->sgr_concealed = FALSE;
                        break;
                    case 30: case 31: case 32: case 33:
                    case 34: case 35: case 36: case 37:
                        /* Foreground colors 0-7 */
                        unit->cu.cu_FgPen = p - 30;
                        unit->saved_fg = unit->cu.cu_FgPen;
                        break;
                    case 39:  /* Default foreground */
                        unit->cu.cu_FgPen = 1;
                        unit->saved_fg = 1;
                        break;
                    case 40: case 41: case 42: case 43:
                    case 44: case 45: case 46: case 47:
                        /* Background colors 0-7 */
                        unit->cu.cu_BgPen = p - 40;
                        unit->saved_bg = unit->cu.cu_BgPen;
                        break;
                    case 49:  /* Default background */
                        unit->cu.cu_BgPen = 0;
                        unit->saved_bg = 0;
                        break;
                }
                if (nparams == 0) break;  /* Exit after handling reset with no params */
            }
            console_pens_changed(unit, FALSE);
            break;
        }
        
        case 'p':  /* Set cursor rendition: CSI [0] SP p (Amiga-specific) */
        {
            if (!unit->csi_space)
                break;
            /* CSI 0 SP p = hide cursor, CSI SP p = show cursor */
            int mode = (unit->csi_first >= '0' && unit->csi_first <= '9') ? params[0] : 1;
            if (mode == 0) {
                console_hide_cursor(unit);
                unit->cursor_visible = FALSE;
            } else {
                unit->cursor_visible = TRUE;
                /* Cursor will be drawn on next refresh */
            }
            DPRINTF(LOG_DEBUG, "_console: cursor visibility = %d\n", unit->cursor_visible);
            break;
        }
        
        case 'r':  /* Set Top and Bottom Margins (DECSTBM) - CSI top;bottom r */
        {
            int top = (nparams >= 1 && params[0] > 0) ? params[0] - 1 : 0;
            int bottom = (nparams >= 2 && params[1] > 0) ? params[1] - 1 : unit->cu.cu_YMax;
            
            /* Validate and clamp to screen boundaries */
            if (top < 0) top = 0;
            if (top > unit->cu.cu_YMax) top = unit->cu.cu_YMax;
            if (bottom < 0) bottom = 0;
            if (bottom > unit->cu.cu_YMax) bottom = unit->cu.cu_YMax;
            
            /* Top must be less than bottom */
            if (top >= bottom) {
                /* Invalid region, reset to full screen */
                unit->scroll_top = 0;
                unit->scroll_bottom = unit->cu.cu_YMax;
            } else {
                unit->scroll_top = top;
                unit->scroll_bottom = bottom;
            }
            
            /* Move cursor to home position (top-left of screen, not scrolling region) */
            unit->cu.cu_XCP = 0;
            unit->cu.cu_YCP = 0;
            
            DPRINTF(LOG_DEBUG, "_console: DECSTBM - set scrolling region to lines %d-%d\n", 
                    unit->scroll_top, unit->scroll_bottom);
            break;
        }
        
        case '{':  /* Set Raw Events (Amiga-specific) */
        {
            if (nparams == 0) {
                console_set_raw_event(unit, IECLASS_RAWKEY, TRUE);
            } else {
                for (int i = 0; i < nparams; i++) {
                    if (params[i] >= 0) {
                        console_set_raw_event(unit, (UBYTE)params[i], TRUE);
                    }
                }
            }

            DPRINTF(LOG_DEBUG, "_console: enabled raw event selection (%d params)\n", nparams);
            break;
        }

        case '}':  /* Reset Raw Events (Amiga-specific) */
        {
            if (nparams == 0) {
                for (int i = 0; i <= IECLASS_MAX; i++) {
                    console_set_raw_event(unit, (UBYTE)i, FALSE);
                }
            } else {
                for (int i = 0; i < nparams; i++) {
                    if (params[i] >= 0) {
                        console_set_raw_event(unit, (UBYTE)params[i], FALSE);
                    }
                }
            }

            DPRINTF(LOG_DEBUG, "_console: cleared raw event selection (%d params)\n", nparams);
            break;
        }
        
        default:
            DPRINTF(LOG_DEBUG, "_console: Unhandled CSI sequence, final '%c'\n", final);
            break;
    }
}

/*
 * Process a character for a console
 */
static void console_process_char(struct LxaConUnit *unit, char c)
{
    UBYTE uc = (UBYTE)c;
    
    if (!unit->csi_active && !unit->esc_active) {
        /* Not in escape sequence */
        if (uc == 0x9B) {
            /* Amiga CSI (single byte) */
            console_csi_begin(unit);
            return;
        } else if (uc == 0x1B) {
            /* ESC - might be start of ESC[ sequence */
            unit->esc_active = TRUE;
            return;
        }
        
        /* Regular character or control code */
        switch (uc) {
            case '\n':  /* Line Feed (0x0A) */
                if (unit->lf_mode) {
                    /* LF mode: LF acts as CR+LF */
                    console_carriage_return(unit);
                }
                if (!console_take_wrap(unit)) {
                    console_cursor_down(unit, 1);
                }
                break;
            case '\r':  /* Carriage Return (0x0D) */
                console_carriage_return(unit);
                break;
            case '\t':  /* Tab (0x09) */
                /* Move to next tab stop (every 8 characters) */
                unit->cu.cu_XCP = ((unit->cu.cu_XCP / 8) + 1) * 8;
                if (unit->cu.cu_XCP > unit->cu.cu_XMax) {
                    if (unit->autowrap_mode) {
                        console_wrap(unit);
                    } else {
                        unit->cu.cu_XCP = unit->cu.cu_XMax;
                    }
                }
                break;
            case '\b':  /* Backspace (0x08) */
                console_cursor_backward(unit, 1);
                break;
            case '\a':  /* Bell (0x07) */
                /* TODO: Could trigger a visual or audio bell */
                break;
            case 0x0B:  /* Vertical Tab (VTAB) - move cursor up one line */
                console_cursor_up(unit, 1);
                break;
            case '\f':  /* Form Feed (0x0C) - clear screen */
                console_clear_display(unit);
                break;
            case 0x0E:  /* SHIFT OUT - set MSB on output characters */
                unit->shift_out = TRUE;
                break;
            case 0x0F:  /* SHIFT IN - clear MSB setting */
                unit->shift_out = FALSE;
                break;
            case 0x84:  /* INDEX (IND) - move cursor down one line, scroll if needed */
                if (!console_take_wrap(unit)) {
                    console_cursor_down(unit, 1);
                }
                break;
            case 0x85:  /* NEXT LINE (NEL) - CR + LF */
                console_carriage_return(unit);
                if (!console_take_wrap(unit)) {
                    console_cursor_down(unit, 1);
                }
                break;
            case 0x88:  /* Horizontal Tab Set (HTS) - set tab stop at cursor position */
                {
                    int i;
                    /* Find a slot for this tab stop */
                    for (i = 0; i < 80 && unit->cu.cu_TabStops[i] != (UWORD)-1; i++) {
                        if (unit->cu.cu_TabStops[i] == unit->cu.cu_XCP) {
                            /* Already set */
                            break;
                        }
                        if (unit->cu.cu_TabStops[i] > unit->cu.cu_XCP) {
                            /* Insert here - shift rest down */
                            int j;
                            for (j = 78; j >= i; j--) {
                                unit->cu.cu_TabStops[j + 1] = unit->cu.cu_TabStops[j];
                            }
                            unit->cu.cu_TabStops[i] = unit->cu.cu_XCP;
                            break;
                        }
                    }
                    if (i < 80 && unit->cu.cu_TabStops[i] == (UWORD)-1) {
                        unit->cu.cu_TabStops[i] = unit->cu.cu_XCP;
                        if (i + 1 < 80) {
                            unit->cu.cu_TabStops[i + 1] = (UWORD)-1;
                        }
                    }
                }
                break;
            case 0x8D:  /* Reverse Index (RI) - move cursor up one line, scroll if needed */
                console_cursor_up(unit, 1);
                break;
            default:
                if (uc >= 32 && uc != 127) {
                    /* Printable character (32-126 and 128-255) */
                    char ch = c;
                    if (unit->shift_out) {
                        ch = (char)(uc | 0x80);  /* Set MSB */
                    }
                    console_write_text(unit, &ch, 1);
                }
                /* Ignore other control characters (0-31 and 127/DEL) */
                break;
        }
    } else if (unit->esc_active) {
        if (uc == '[') {
            /* ESC[ is equivalent to CSI */
            unit->esc_active = FALSE;
            console_csi_begin(unit);
        } else if (uc == 'c') {
            /* ESC c - Reset to Initial State */
            unit->esc_active = FALSE;
            console_reset_rendition(unit);
            unit->erase_pen = 0;
            unit->lf_mode = TRUE;
            console_clear_display(unit);
        } else {
            /* Unknown ESC sequence, ignore */
            unit->esc_active = FALSE;
        }
    } else if (unit->csi_active) {
        /* CSI sequence parsing */
        if (uc >= 0x40 && uc <= 0x7E) {
            /* Final byte - process the sequence */
            console_process_csi(unit, c);
            unit->csi_active = FALSE;
        } else if (uc >= 0x20 && uc <= 0x3F) {
            /* Parameter or intermediate byte */
            console_csi_byte(unit, c);
        } else {
            /* Invalid byte in CSI sequence - abort */
            unit->csi_active = FALSE;
        }
    }

    console_cursor_moved(unit);
}

static struct Library * __g_lxa_console_InitDev  ( register struct Library    *dev     __asm("d0"),
                                                          register BPTR               seglist __asm("a0"),
                                                          register struct ExecBase   *SysBase __asm("a6"))
{
    struct ConsoleDevBase *cdb = (struct ConsoleDevBase *)dev;
    int i;
    
    DPRINTF (LOG_DEBUG, "_console: InitDev() called, cdb=0x%08lx.\n", (ULONG)cdb);
    
    /* Initialize the unit tracking array (Phase 45: async I/O) */
    for (i = 0; i < MAX_CONSOLE_UNITS; i++) {
        cdb->cdb_Units[i] = NULL;
    }
    cdb->cdb_NumUnits = 0;
    
    return dev;
}

void __g_lxa_console_Open ( register struct Library   *dev   __asm("a6"),
                                            register struct IORequest *ioreq __asm("a1"),
                                            register ULONG            unitn  __asm("d0"),
                                            register ULONG            flags  __asm("d1"))
{
    struct ConsoleDevBase *cdb = (struct ConsoleDevBase *)dev;
    struct IOStdReq *iostd = (struct IOStdReq *)ioreq;
    struct Window *window = (struct Window *)iostd->io_Data;
    struct LxaConUnit *unit = NULL;
    int i;
    
    LPRINTF (LOG_INFO, "_console: Open() called, unitn=%ld, flags=0x%08lx, io_Data(Window)=0x%08lx\n", 
             unitn, flags, (ULONG)window);
    
    /* CONU_LIBRARY (-1 / 0xFFFFFFFF): Library mode only, no window/unit needed.
     * Per RKRM/NDK: "no unit, just fill in IO_DEVICE field".
     * Used by programs that only need RawKeyConvert() access. */
    if (unitn == (ULONG)-1)
    {
        LPRINTF(LOG_INFO, "_console: Opened as CONU_LIBRARY (library mode only, no unit)\n");
        ioreq->io_Error = 0;
        ioreq->io_Device = (struct Device *)dev;
        ioreq->io_Unit = (struct Unit *)-1;   /* as AmigaOS 3.1 */
        dev->lib_OpenCnt++;
        dev->lib_Flags &= ~LIBF_DELEXP;
        return;
    }
    
    /* a console unit needs a window (AmigaOS 3.1 fails the open) */
    if (window == NULL) {
        ioreq->io_Error = IOERR_OPENFAIL;
        return;
    }

    /* Create a ConUnit for this console */
    if (window != NULL) {
        unit = console_create_unit(window);
        if (!unit) {
            ioreq->io_Error = IOERR_OPENFAIL;
            return;
        }
        
        /* Set unit mode based on unitn parameter */
        switch (unitn) {
            case CONU_STANDARD:
                unit->unit_mode = CONU_STANDARD;
                unit->use_keymap = FALSE;
                LPRINTF(LOG_INFO, "_console: Opened as CONU_STANDARD (unmapped console)\n");
                break;
            case CONU_CHARMAP:
                unit->unit_mode = CONU_CHARMAP;
                unit->use_keymap = FALSE;
                LPRINTF(LOG_INFO, "_console: Opened as CONU_CHARMAP (character map console)\n");
                break;
            case CONU_SNIPMAP:
                unit->unit_mode = CONU_SNIPMAP;
                unit->use_keymap = FALSE;
                LPRINTF(LOG_INFO, "_console: Opened as CONU_SNIPMAP (snipmap console)\n");
                break;
            default:
                /* Unknown unit number, default to CONU_STANDARD */
                unit->unit_mode = CONU_STANDARD;
                unit->use_keymap = FALSE;
                LPRINTF(LOG_WARNING, "_console: Unknown unitn %ld, defaulting to CONU_STANDARD\n", unitn);
                break;
        }

        
        /* a new unit starts with an empty window (probe console/reopen) */
        if (window->RPort) {
            struct RastPort save;

            /* the unit is not known to anybody yet: this may wait */
            unit->layer = window->RPort->Layer;
            if (unit->layer)
                ObtainSemaphore(&unit->layer->Lock);
            console_begin_draw(window->RPort, &save, 0xFF);
            console_clear_text_area(unit);
            console_end_draw(window->RPort, &save);
        }
        console_draw_cursor(unit);
        console_release_layer(unit);
        _graphics_RefreshAllScreens();

        /* Register unit in tracking array for VBlank hook (Phase 45: async I/O) */
        for (i = 0; i < MAX_CONSOLE_UNITS; i++) {
            if (cdb->cdb_Units[i] == NULL) {
                cdb->cdb_Units[i] = unit;
                cdb->cdb_NumUnits++;
                DPRINTF(LOG_DEBUG, "_console: Registered unit 0x%08lx in slot %d\n", (ULONG)unit, i);
                break;
            }
        }
        if (i >= MAX_CONSOLE_UNITS) {
            LPRINTF(LOG_WARNING, "_console: No free slots for unit tracking (max %d)\n", MAX_CONSOLE_UNITS);
        }
    }
    
    /* Accept the open request */
    ioreq->io_Error = 0;
    ioreq->io_Device = (struct Device *)dev;
    ioreq->io_Unit = (struct Unit *)unit;  /* Store our ConUnit */
    
    /* Mark device as open */
    dev->lib_OpenCnt++;
    dev->lib_Flags &= ~LIBF_DELEXP;
}

/* the Open vector: with a window it is in A0 afterwards, else the device, as on
 * AmigaOS 3.1 (GFA-BASIC takes it from there; probe exec/opendevregs) */
extern void __g_lxa_console_OpenVec(void);
asm(
"        .text                                       \n"
"        .even                                       \n"
"___g_lxa_console_OpenVec:                           \n"
"        move.l  a1,-(sp)                            \n"
"        jsr     ___g_lxa_console_Open               \n"
"        move.l  (sp)+,a1                            \n"
"        move.l  a6,a0                               \n"
"        tst.b   31(a1)                              | io_Error \n"
"        bne.s   1f                                  \n"
"        moveq   #-1,d0                              \n"
"        cmp.l   24(a1),d0                           | io_Unit: CONU_LIBRARY \n"
"        beq.s   1f                                  \n"
"        move.l  40(a1),a0                           | io_Data \n"
"1:      rts                                         \n"
);

static BPTR __g_lxa_console_Close( register struct Library   *dev   __asm("a6"),
                                          register struct IORequest *ioreq __asm("a1"))
{
    struct ConsoleDevBase *cdb = (struct ConsoleDevBase *)dev;
    struct LxaConUnit *unit = CONSOLE_UNIT(ioreq);
    struct Node *node;
    int i;
    
    DPRINTF (LOG_DEBUG, "_console: Close() called, unit=0x%08lx\n", (ULONG)unit);
    
    if (unit) {
        ObtainSemaphore(&unit->lock);   /* the service has finished with it */

        /* Unregister unit from tracking array (Phase 45: async I/O) */
        for (i = 0; i < MAX_CONSOLE_UNITS; i++) {
            if (cdb->cdb_Units[i] == unit) {
                cdb->cdb_Units[i] = NULL;
                cdb->cdb_NumUnits--;
                DPRINTF(LOG_DEBUG, "_console: Unregistered unit 0x%08lx from slot %d\n", (ULONG)unit, i);
                break;
            }
        }
        
        console_check_window(unit);

        /* reads that wait stay unanswered (probe console/closeread) and may
         * be aborted later, without the unit */
        Forbid();
        while ((node = RemHead(&unit->reads)) != NULL)
            ((struct IORequest *)node)->io_Unit = (struct Unit *)-1;
        Permit();
        console_destroy_unit(unit);
    }
    
    ioreq->io_Unit = NULL;
    ioreq->io_Device = NULL;
    dev->lib_OpenCnt--;
    return 0;
}

static BPTR __g_lxa_console_Expunge ( register struct Library   *dev   __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_console: Expunge() called - not expunging ROM device\n");
    return 0;
}

/*
 * WaitForChar() on a CON:/RAW: window: is there something to read?  In cooked
 * mode the line being edited does not count (probes dos/clifrom, dos/conrepeat).
 */
BOOL _console_InputWaiting(struct IOStdReq *iostd)
{
    struct LxaConUnit *unit = CONSOLE_UNIT(iostd);
    BOOL waiting = FALSE;

    if (!unit)
        return FALSE;
    ObtainSemaphore(&unit->lock);
    unit->busy++;
    unit->layer = NULL;
    console_check_window(unit);
    console_attempt_layer(unit);
    if (unit->cu.cu_Window) {
        console_process_input(unit);
        waiting = unit->input_released != unit->input_tail || unit->input_ended;
    }
    console_end_command(unit);
    return waiting;
}

/*
 * For a CON: window that is to be closed when its input ends (AUTO, WAIT): what
 * is typed is taken at once, without a read, and `task' gets SIGBREAKF_CTRL_F
 * each time that the user ends the input, and now: he may have done so before.
 */
VOID _console_Watch(struct IOStdReq *iostd, struct Task *task)
{
    struct LxaConUnit *unit = CONSOLE_UNIT(iostd);

    ObtainSemaphore(&unit->lock);
    unit->watcher = task;
    ReleaseSemaphore(&unit->lock);
    if (task)
        Signal(task, SIGBREAKF_CTRL_F);
}

/* is the window still there?  Not if the program has closed it itself. */
BOOL _console_HasWindow(struct IOStdReq *iostd)
{
    struct LxaConUnit *unit = CONSOLE_UNIT(iostd);

    _console_InputWaiting(iostd);
    return unit->cu.cu_Window != NULL;
}

/* has the user ended the input?  ever: also when a read got that end already.
 * Without the window he cannot any more. */
BOOL _console_InputEnded(struct IOStdReq *iostd, BOOL ever)
{
    struct LxaConUnit *unit = CONSOLE_UNIT(iostd);

    if (!_console_HasWindow(iostd))
        return TRUE;
    return ever ? unit->input_had_end : unit->input_ended;
}

/* the input that nobody has read, before the unit goes */
LONG _console_TakeInput(struct IOStdReq *iostd, char *buffer, LONG size)
{
    struct LxaConUnit *unit = CONSOLE_UNIT(iostd);
    LONG n = 0;

    ObtainSemaphore(&unit->lock);
    while (n < size && unit->input_released != unit->input_tail)
        buffer[n++] = input_buf_get(unit);
    ReleaseSemaphore(&unit->lock);
    return n;
}

static BPTR __g_lxa_console_BeginIO ( register struct Library   *dev   __asm("a6"),
                                             register struct IORequest *ioreq __asm("a1"))
{
    struct IOStdReq *iostd = (struct IOStdReq *)ioreq;
    struct LxaConUnit *unit = CONSOLE_UNIT(ioreq);
    BOOL again = FALSE;
    
    DPRINTF (LOG_DEBUG, "_console: BeginIO() cmd=%d, len=%ld, data=0x%08lx, unit=0x%08lx\n", 
             ioreq->io_Command, iostd->io_Length, (ULONG)iostd->io_Data, (ULONG)unit);
    
    /* KickPascal sends its read again while it waits: it counts once (probe
     * console/tworeads).  Looked up before anything waits: the service may
     * answer it meanwhile, and then it is not ours any more. */
    if (unit && ioreq->io_Command == CMD_READ) {
        Forbid();
        again = console_read_waits(unit, iostd);
        if (again)
            ioreq->io_Flags &= ~IOF_QUICK;
        Permit();
    }
    if (!again) {
        ioreq->io_Error = 0;
        iostd->io_Actual = 0;
    }
    if (unit) {
        struct Layer *layer = NULL;

        if (ioreq->io_Command == CMD_WRITE || ioreq->io_Command == CD_SETSCROLLBACKPOSITION) {
            Forbid();
            layer = console_window_layer(unit);
            if (layer)
                ObtainSemaphore(&layer->Lock);  /* before unit->lock, see there */
            Permit();
        }
        ObtainSemaphore(&unit->lock);
        unit->busy++;
        unit->layer = layer;
        console_check_window(unit);
        console_attempt_layer(unit);
    }

    /* The console follows the window's size even when the application's
     * IDCMP takes IDCMP_NEWSIZE (AmigaOS 3.1, tests/console/csi_unit). */
    if (unit && unit->cu.cu_Window) {
        console_follow_window_size(unit);
    }

    if (again) {
        if (unit->cu.cu_Window)
            console_process_input(unit);        /* may answer it */
        console_end_command(unit);
        return 0;
    }
    
    switch (ioreq->io_Command)
    {
        case CMD_READ:
            DPRINTF (LOG_DEBUG, "_console: CMD_READ len=%ld line_mode=%d quick=%d\n", 
                     iostd->io_Length, unit ? unit->line_mode : -1,
                     (ioreq->io_Flags & IOF_QUICK) ? 1 : 0);
            
            if (unit && unit->cu.cu_Window) {
                /* Read from window's IDCMP keyboard input */
                LONG count = 0;
                BOOL data_available = FALSE;
                
                /* Record line start position for backspace limits.
                 * This is where the user's input starts - they cannot backspace
                 * past this point. This matches authentic Amiga behavior where
                 * you cannot backspace over program-output text. */
                unit->line_start_x = unit->cu.cu_XCP;
                unit->line_start_y = unit->cu.cu_YCP;
                
                /* Draw cursor to show we're ready for input */
                console_draw_cursor(unit);
                
                /* Process any pending IDCMP input first */
                console_process_input(unit);
                
                /* Check if we have enough data to satisfy the request immediately */
                data_available = console_input_ready(unit, iostd);

                if (!data_available) {
                    console_process_input(unit);
                    data_available = console_input_ready(unit, iostd);
                }
                 
            if (data_available) {
                    /* Data is available - complete immediately */
                    /* Copy available characters to buffer */
                    count = console_consume_input(unit, iostd);
                    
                    iostd->io_Actual = count;
                    ioreq->io_Error = 0;
                    DPRINTF(LOG_DEBUG, "_console: CMD_READ completed immediately, %ld bytes\n", count);
                } else {
                    /* No data available yet - queue as async request */
                    DPRINTF(LOG_DEBUG, "_console: CMD_READ queuing async read\n");
                    console_queue_read(unit, iostd);

                    /* Don't reply yet - will be completed when input arrives */
                    console_end_command(unit);
                    return 0;
                }
            } else {
                if (unit && unit->window_closed) {
                    console_queue_read(unit, iostd);    /* until AbortIO() */
                    console_end_command(unit);
                    return 0;
                }

                /* No window - fall back to host emucall */
                LONG result = emucall2(EMU_CALL_CON_READ, (ULONG)iostd->io_Data, iostd->io_Length);
                if (result >= 0)
                {
                    iostd->io_Actual = result;
                    ioreq->io_Error = 0;
                }
                else
                {
                    /* No input available yet */
                    iostd->io_Actual = 0;
                    ioreq->io_Error = 0;
                }
            }
            break;
            
        case CMD_WRITE:
            DPRINTF (LOG_DEBUG, "_console: CMD_WRITE len=%ld\n", iostd->io_Length);
            
            if (unit && unit->cu.cu_Window) {
                /* Write to the window */
                char *data = (char *)iostd->io_Data;
                LONG len = iostd->io_Length;
                
                /* Handle io_Length == -1: null-terminated string */
                if (len == -1) {
                    len = strlen(data);
                }
                
                console_hide_cursor(unit);

                struct RastPort *wrp = unit->cu.cu_Window->RPort;
                struct RastPort save;

                if (wrp)
                    console_begin_draw(wrp, &save, (UBYTE)unit->cu.cu_Mask);

                BOOL inside = FALSE;
                for (LONG i = 0, n; i < len; i += n) {
                    console_follow_window_size(unit);   /* another task may size it */
                    n = console_write_run(unit, data + i, len - i, inside);
                    inside = n > 0;
                    if (n == 0) {
                        console_process_char(unit, data[i]);
                        n = 1;
                    }
                }

                if (wrp)
                    console_end_draw(wrp, &save);

                console_draw_cursor(unit);

                /* Trigger display refresh */
                _graphics_RefreshAllScreens();
                
                iostd->io_Actual = len;
            } else {
                /* No window - just log to debug output */
                char *data = (char *)iostd->io_Data;
                LONG len = iostd->io_Length;
                
                /* Handle io_Length == -1: null-terminated string */
                if (len == -1) {
                    len = strlen(data);
                }
                
                DPRINTF(LOG_DEBUG, "_console: WRITE (no window): '");
                for (LONG i = 0; i < len && i < 256; i++) {
                    char c = data[i];
                    if (c >= 32 && c < 127) {
                        lputc(LOG_INFO, c);
                    } else if (c == '\n') {
                        lputs(LOG_INFO, "\\n");
                    } else if (c == '\r') {
                        lputs(LOG_INFO, "\\r");
                    } else {
                        DPRINTF(LOG_DEBUG, "\\x%02x", (unsigned char)c);
                    }
                }
                DPRINTF(LOG_DEBUG, "'\n");
                iostd->io_Actual = len;
            }
            break;
            
        case CMD_CLEAR:
            /* Clear the input buffer (NOT the display!).  What a CON: window
             * got is with its handler, not here (probe dos/conend). */
            DPRINTF(LOG_DEBUG, "_console: CMD_CLEAR (clearing input buffer)\n");
            if (unit && !unit->handler)
                input_buf_clear(unit);
            break;
            
        case CD_ASKKEYMAP:
        case CD_ASKDEFAULTKEYMAP:
            DPRINTF(LOG_DEBUG, "_console: CD_ASKKEYMAP/CD_ASKDEFAULTKEYMAP io_Data=0x%08lx io_Length=%ld\n",
                    (ULONG)iostd->io_Data, (LONG)iostd->io_Length);
            if (iostd->io_Data && iostd->io_Length >= (LONG)sizeof(struct KeyMap)) {
                struct KeyMap *destMap = (struct KeyMap *)iostd->io_Data;

                if (ioreq->io_Command == CD_ASKKEYMAP && unit) {
                    if (!unit->use_keymap && !console_load_default_keymap(&unit->cu.cu_KeyMapStruct)) {
                        LPRINTF(LOG_WARNING, "_console: CD_ASKKEYMAP - couldn't load default unit keymap\n");
                        ioreq->io_Error = IOERR_OPENFAIL;
                        break;
                    }

                    console_copy_keymap(destMap, &unit->cu.cu_KeyMapStruct);
                    ioreq->io_Error = 0;
                    iostd->io_Actual = sizeof(struct KeyMap);
                    DPRINTF(LOG_DEBUG, "_console: CD_ASKKEYMAP returned unit keymap\n");
                } else if (console_load_default_keymap(destMap)) {
                    ioreq->io_Error = 0;
                    iostd->io_Actual = sizeof(struct KeyMap);
                    DPRINTF(LOG_DEBUG, "_console: CD_ASKKEYMAP returned default keymap\n");
                } else {
                    LPRINTF(LOG_WARNING, "_console: CD_ASKKEYMAP - couldn't load keymap\n");
                    ioreq->io_Error = IOERR_OPENFAIL;
                }
            } else {
                DPRINTF(LOG_DEBUG, "_console: CD_ASKKEYMAP - invalid buffer\n");
                ioreq->io_Error = IOERR_BADLENGTH;
            }
            break;
            
        case CD_SETKEYMAP:
            DPRINTF(LOG_DEBUG, "_console: CD_SETKEYMAP\n");
            if (!unit) {
                ioreq->io_Error = IOERR_BADADDRESS;
            } else if (!iostd->io_Data || iostd->io_Length < (LONG)sizeof(struct KeyMap)) {
                ioreq->io_Error = IOERR_BADLENGTH;
            } else {
                console_copy_keymap(&unit->cu.cu_KeyMapStruct, (const struct KeyMap *)iostd->io_Data);
                unit->use_keymap = TRUE;
                ioreq->io_Error = 0;
                iostd->io_Actual = sizeof(struct KeyMap);
            }
            break;
            
        case CD_SETDEFAULTKEYMAP:
            DPRINTF(LOG_DEBUG, "_console: CD_SETDEFAULTKEYMAP\n");
            if (!iostd->io_Data || iostd->io_Length < (LONG)sizeof(struct KeyMap)) {
                ioreq->io_Error = IOERR_BADLENGTH;
            } else {
                struct Library *KeymapBase = OpenLibrary((STRPTR)"keymap.library", 0);
                if (KeymapBase) {
                    console_set_keymap_default(KeymapBase, (struct KeyMap *)iostd->io_Data);
                    CloseLibrary(KeymapBase);
                    ioreq->io_Error = 0;
                    iostd->io_Actual = sizeof(struct KeyMap);
                } else {
                    ioreq->io_Error = IOERR_OPENFAIL;
                }
            }
            break;

        case CD_SETUPSCROLLBACK:
            DPRINTF(LOG_DEBUG, "_console: CD_SETUPSCROLLBACK\n");
            if (!unit) {
                ioreq->io_Error = IOERR_BADADDRESS;
            } else if (!iostd->io_Data || iostd->io_Length < (LONG)sizeof(struct ConsoleScrollback)) {
                ioreq->io_Error = IOERR_BADLENGTH;
            } else {
                struct ConsoleScrollback *scrollback = (struct ConsoleScrollback *)iostd->io_Data;

                unit->scrollback_gadget = scrollback->cs_ScrollerGadget;
                unit->scrollback_max_lines = scrollback->cs_NumLines;
                console_sync_text_geometry(unit);
                ioreq->io_Error = 0;
                iostd->io_Actual = sizeof(struct ConsoleScrollback);
            }
            break;

        case CD_SETSCROLLBACKPOSITION:
            DPRINTF(LOG_DEBUG, "_console: CD_SETSCROLLBACKPOSITION offset=%lu\n", iostd->io_Offset);
            if (!unit) {
                ioreq->io_Error = IOERR_BADADDRESS;
            } else {
                unit->scrollback_position = iostd->io_Offset;
                console_clamp_scrollback_position(unit);
                console_refresh_scrollback_view(unit);
                ioreq->io_Error = 0;
                iostd->io_Actual = unit->scrollback_position;
            }
            break;

        case CMD_UPDATE:
            if (unit && unit->cu.cu_Window) {
                console_process_input(unit);
            }
            break;
             
        default:
            /* Unknown command: per the device conventions (exec/errors.h) */
            DPRINTF (LOG_DEBUG, "_console: BeginIO unknown cmd=%d\n", ioreq->io_Command);
            ioreq->io_Error = IOERR_NOCMD;
            break;
    }
    
    if (unit)
        console_end_command(unit);

    /* If quick I/O was requested and we completed, return immediately */
    if (!(ioreq->io_Flags & IOF_QUICK))
    {
        /* Need to reply to the message */
        ReplyMsg(&ioreq->io_Message);
    }
    
    return 0;
}

static ULONG __g_lxa_console_AbortIO ( register struct Library   *dev   __asm("a6"),
                                              register struct IORequest *ioreq __asm("a1"))
{
    struct IOStdReq *iostd = (struct IOStdReq *)ioreq;
    struct LxaConUnit *unit = CONSOLE_UNIT(ioreq);
    
    DPRINTF (LOG_DEBUG, "_console: AbortIO() called, ioreq=0x%08lx, unit=0x%08lx\n", (ULONG)ioreq, (ULONG)unit);
    
    /* Check if this is a pending async read we can abort */
    Forbid();
    if (unit ? console_read_waits(unit, iostd)
             : ioreq->io_Command == CMD_READ && !(ioreq->io_Flags & IOF_QUICK) &&
               ioreq->io_Message.mn_Node.ln_Type == NT_MESSAGE) {      /* its unit was closed */
        DPRINTF(LOG_DEBUG, "_console: AbortIO() aborting pending read\n");
        
        if (unit) {
            UWORD n;

            for (n = 0; n < unit->own_first; n++)
                if (console_own_read(unit, n) == iostd) {
                    unit->own_first--;
                    break;
                }
            Remove(&iostd->io_Message.mn_Node);
        }
        Permit();
        
        /* Mark as aborted */
        ioreq->io_Error = IOERR_ABORTED;
        iostd->io_Actual = 0;
        
        /* Complete the request */
        ReplyMsg(&ioreq->io_Message);
        
        return 0;  /* Success */
    }
    
    Permit();
    return IOERR_NOCMD;  /* Not a pending request we know about */
}

/*
 * CDInputHandler - console input handler for input.device
 * This function is called by input.device to process input events.
 * For now, we just pass through the events unmodified.
 */
static struct InputEvent *__g_lxa_console_CDInputHandler (
    register struct Library       *dev    __asm("a6"),
    register struct InputEvent    *events __asm("a0"),
    register struct Library       *cdihdata __asm("a1"))
{
    LXA_UNIMPLEMENTED("console", "CDInputHandler", "stub: returns events unmodified (Phase 283)");

    DPRINTF(LOG_DEBUG, "_console: CDInputHandler() called\n");
    /* For now, just pass through events unmodified */
    /* In a full implementation, this would handle console-specific input processing */
    return events;
}

/*
 * RawKeyConvert - convert raw key codes to ASCII
 * This is essentially a wrapper around keymap.library's MapRawKey()
 */
static LONG __g_lxa_console_RawKeyConvert (
    register struct Library       *dev    __asm("a6"),
    register struct InputEvent    *events __asm("a0"),
    register STRPTR               buffer  __asm("a1"),
    register LONG                 length  __asm("d1"),
    register struct KeyMap        *keyMap __asm("a2"))
{
    struct Library *KeymapBase;
    LONG result = 0;
    
    DPRINTF(LOG_DEBUG, "_console: RawKeyConvert() called, length=%ld\n", length);
    
    /* Open keymap.library */
    KeymapBase = OpenLibrary((STRPTR)"keymap.library", 0);
    if (KeymapBase) {
        register LONG _result __asm("d0");
        register struct Library *_a6 __asm("a6") = KeymapBase;
        register struct InputEvent *_a0 __asm("a0") = events;
        register STRPTR _a1 __asm("a1") = buffer;
        register LONG _d1 __asm("d1") = length;
        register struct KeyMap *_a2 __asm("a2") = keyMap;

        __asm volatile (
            "jsr %1@(-42)"
            : "=r" (_result)
            : "a" (_a6), "r" (_a0), "r" (_a1), "r" (_d1), "r" (_a2)
            : "cc", "memory"
        );

        result = _result;
        CloseLibrary(KeymapBase);
    } else {
        LPRINTF(LOG_WARNING, "_console: RawKeyConvert() - couldn't open keymap.library\n");
    }
    
    DPRINTF(LOG_DEBUG, "_console: RawKeyConvert() returning %ld\n", result);
    return result;
}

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

extern APTR              __g_lxa_console_FuncTab [];
extern struct MyDataInit __g_lxa_console_DataTab;
extern struct InitTable  __g_lxa_console_InitTab;
extern APTR              __g_lxa_console_EndResident;

static struct Resident __aligned ROMTag =
{                               //                               offset
    RTC_MATCHWORD,              // UWORD rt_MatchWord;                0
    &ROMTag,                    // struct Resident *rt_MatchTag;      2
    &__g_lxa_console_EndResident, // APTR  rt_EndSkip;                  6
    RTF_AUTOINIT,               // UBYTE rt_Flags;                    7
    VERSION,                    // UBYTE rt_Version;                  8
    NT_DEVICE,                  // UBYTE rt_Type;                     9
    0,                          // BYTE  rt_Pri;                     10
    &_g_console_ExDevName[0],     // char  *rt_Name;                   14
    &_g_console_ExDevID[0],       // char  *rt_IdString;               18
    &__g_lxa_console_InitTab      // APTR  rt_Init;                    22
};

APTR __g_lxa_console_EndResident;
struct Resident *__lxa_console_ROMTag = &ROMTag;

struct InitTable __g_lxa_console_InitTab =
{
    (ULONG)               sizeof(struct ConsoleDevBase),  // LibBaseSize (extended for Phase 45)
    (APTR              *) &__g_lxa_console_FuncTab[0],  // FunctionTable
    (APTR)                &__g_lxa_console_DataTab,     // DataTable
    (APTR)                __g_lxa_console_InitDev       // InitLibFn
};

APTR __g_lxa_console_FuncTab [] =
{
    __g_lxa_console_OpenVec,          // -6  (LVO_Open)
    __g_lxa_console_Close,            // -12 (LVO_Close)
    __g_lxa_console_Expunge,          // -18 (LVO_Expunge)
    NULL,                             // -24 (Reserved)
    __g_lxa_console_BeginIO,          // -30 (LVO_BeginIO)
    __g_lxa_console_AbortIO,          // -36 (LVO_AbortIO)
    __g_lxa_console_CDInputHandler,   // -42 (CDInputHandler, bias=42)
    __g_lxa_console_RawKeyConvert,    // -48 (RawKeyConvert, bias=42+6)
    (APTR) ((LONG)-1)
};

struct MyDataInit __g_lxa_console_DataTab =
{
    /* ln_Type      */ INITBYTE(OFFSET(Node,         ln_Type),      NT_LIBRARY),
    /* ln_Name      */ 0x80, (UBYTE) (ULONG) OFFSET(Node,    ln_Name), (ULONG) &_g_console_ExDevName[0],
    /* lib_Flags    */ INITBYTE(OFFSET(Library,      lib_Flags),    LIBF_SUMUSED|LIBF_CHANGED),
    /* lib_Version  */ INITWORD(OFFSET(Library,      lib_Version),  VERSION),
    /* lib_Revision */ INITWORD(OFFSET(Library,      lib_Revision), REVISION),
    /* lib_IdString */ 0x80, (UBYTE) (ULONG) OFFSET(Library, lib_IdString), (ULONG) &_g_console_ExDevID[0],
    (ULONG) 0
};
