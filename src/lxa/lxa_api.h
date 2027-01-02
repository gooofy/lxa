/*
 * lxa_api.h - Host-side API for lxa emulator
 *
 * This header provides a C API for controlling the lxa emulator from
 * host-side programs, primarily for automated testing.
 *
 * Example usage:
 *
 *   lxa_config_t config = {
 *       .rom_path = "path/to/lxa.rom",
 *       .sys_drive = "path/to/sys",
 *       .headless = true,
 *   };
 *   
 *   if (lxa_init(&config) != 0) return 1;
 *   
 *   lxa_load_program("MyProgram", "");
 *   
 *   // Run until window opens
 *   while (lxa_get_window_count() == 0 && lxa_is_running()) {
 *       lxa_run_cycles(10000);
 *   }
 *   
 *   // Inject mouse click
 *   lxa_inject_mouse_click(100, 50, LXA_MOUSE_LEFT);
 *   
 *   // Click close gadget
 *   lxa_click_close_gadget(0);
 *   
 *   // Run until program exits
 *   while (lxa_is_running()) {
 *       lxa_run_cycles(10000);
 *   }
 *   
 *   lxa_shutdown();
 */

#ifndef LXA_API_H
#define LXA_API_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Configuration structure for lxa initialization
 */
typedef struct lxa_config {
    const char *rom_path;       /* Path to lxa.rom file (required) */
    const char *sys_drive;      /* Path to SYS: drive (optional, defaults to ".") */
    const char *config_path;    /* Path to config.ini (optional) */
    bool headless;              /* Run without SDL display windows */
    bool rootless;              /* Track individual windows for testing (default: true) */
    bool verbose;               /* Enable verbose logging */
    /*
     * Phase 201: time model.  By default liblxa runs on a deterministic
     * virtual clock: VBlank, timer.device and DateStamp are derived only
     * from emulated cycles, so two runs of the same scenario are
     * byte-identical.  Set realtime_clock to use host wall-clock time and
     * a SIGALRM-driven VBlank instead (the interactive lxa behaviour).
     */
    bool realtime_clock;
    uint32_t cpu_hz;            /* deterministic: emulated CPU clock (0 = 25 MHz) */
    uint32_t cycles_per_frame;  /* deterministic: cycles per VBlank (0 = cpu_hz/50) */
    uint64_t epoch_secs;        /* deterministic: Unix time at boot (0 = 2024-01-01) */
    /*
     * Phase 203: stop the run (exit code LXA_EXIT_UNIMPLEMENTED = 125) the
     * first time a stub, private slot or empty vector of a system library
     * is called ("partial:" implementations are only recorded).
     */
    bool strict_unimplemented;
    /*
     * Phases 241/242: RTG - a Picasso96 board (uaegfx, as the `rtg`
     * reference profile): RTG display modes, chunky screens,
     * Picasso96API.library and cybergraphics.library.  Also LXA_RTG=1.
     */
    bool rtg;
    /*
     * The look file (look.h) with the fonts, gadget images and pointers, or
     * "own" for lxa's own.  NULL: the environment's LXA_LOOK, else lxa's own;
     * config.ini's setting does not count here.  A file that cannot be used
     * is told on stderr, and lxa's own look is there instead (lxa_get_look()).
     */
    const char *look;
} lxa_config_t;

/*
 * Initialize the lxa emulator.
 * Must be called before any other lxa_* functions.
 *
 * @param config  Configuration options
 * @return 0 on success, non-zero on failure
 */
int lxa_init(const lxa_config_t *config);

/*
 * The look that the last lxa_init() put in place: the look file, with ~ replaced,
 * or "own".  problem (may be NULL) gets a text: empty if this is what was asked
 * for; with "own", why the file asked for cannot be used; with a file, a part
 * that it leaves out (look_install() in look.h).  After an lxa_init() that failed
 * before that: "own", and an empty text.
 */
const char *lxa_get_look(const char **problem);

/*
 * Shutdown the lxa emulator.
 * Frees all resources and closes displays.
 */
/**
 * Phase 233: relay trace of library calls (JSON lines, same format as the
 * reference agent's TRACE_DUMP).  spec: "graphics.library:-60,-66;dos:*".
 */
bool lxa_trace_start(const char *spec, const char *path);
void lxa_trace_stop(void);

void lxa_shutdown(void);

/*
 * Load a program to run.
 * The program is loaded but execution doesn't start until lxa_run_cycles().
 *
 * @param program  Program path (Amiga-style path like "SYS:MyProgram")
 * @param args     Command line arguments (can be NULL or empty)
 * @return 0 on success, non-zero on failure
 */
int lxa_load_program(const char *program, const char *args);

/**
 * Stack size for the next program started by lxa_load_program(), as the
 * shell's STACK command sets it (0: lxa's default of 64 KB).  lxa never
 * gives a program less than its default.
 */
void lxa_set_program_stack(uint32_t bytes);

/**
 * Priority of the next program started by lxa_load_program().  0 as from a
 * shell, unless set: the programs of the reference machine have 5
 * (tools/rdd/pylxa.py).
 */
void lxa_set_program_priority(int priority);

/*
 * Execute a number of CPU cycles.
 * This is the main emulation driver function.
 *
 * @param cycles  Number of m68k cycles to execute
 * @return 0 if still running, non-zero if program has exited
 */
int lxa_run_cycles(int cycles);

/*
 * Run the emulation for `frames` VBlank frames of emulated time
 * (Phase 201).  In deterministic mode one frame is exactly
 * cycles_per_frame emulated cycles; idle time is skipped, so a frame in
 * which every task waits costs almost no wall time.  On the wall clock it
 * runs for `frames` fiftieths of a second.
 *
 * @return 0 if still running, non-zero if program has exited
 */
int lxa_run_frames(int frames);

/*
 * Emulated time introspection (Phase 201).
 * lxa_get_emulated_cycles(): total emulated CPU cycles since lxa_init().
 * lxa_get_frame_count():     VBlank frames elapsed (deterministic mode).
 * lxa_get_idle_cycles():     emulated cycles skipped because every task was
 *                            waiting (deterministic mode); busy = total - idle.
 * lxa_is_deterministic():    true when running on the virtual clock.
 */
uint64_t lxa_get_emulated_cycles(void);
uint64_t lxa_get_frame_count(void);
uint64_t lxa_get_idle_cycles(void);

/*
 * Current emulated time in microseconds since the Unix epoch: the virtual
 * clock in deterministic mode, host wall-clock time otherwise.  Use it for
 * test timeouts so they do not depend on host load.
 */
uint64_t lxa_get_time_us(void);

/* ========== RDD snapshot parity (Phase 212) ========== */
/*
 * The same raw artefacts the reference agent (tools/refsys/agent/lxaprobe)
 * produces on real AmigaOS; formats in doc/rdd-snapshot.md.
 *
 * lxa_dump_tree_json():         Intuition tree, schema "lxa-tree/1".
 * lxa_capture_screen_indexed(): active screen as LXASNAP1 pen indices.
 * lxa_capture_window_indexed(): screen pixels inside the n-th window of the
 *                               active screen (agent: SNAP file WINDOW n).
 * lxa_text_log_start/stop/dump: Text() calls as JSON lines {text,x,y}.
 * Return 0 / true on success.
 */
int  lxa_dump_tree_json(const char *path);
bool lxa_capture_screen_indexed(const char *path);
bool lxa_capture_window_indexed(int index, const char *path);
void lxa_text_log_start(void);
void lxa_text_log_stop(void);
int  lxa_text_log_dump(const char *path);

/* ========== Stub telemetry (Phase 203) ========== */

#define LXA_EXIT_UNIMPLEMENTED 125

typedef struct lxa_unimplemented {
    char lib[32];          /* library without ".library", e.g. "commodities" */
    char function[48];     /* function name, or "LVO -NNN" for an empty slot */
    char detail[128];      /* "stub: ..." or "partial: ..." */
    char first_task[64];   /* task that made the first call */
    int  count;            /* number of calls */
} lxa_unimplemented_t;

/*
 * Copy up to `max` records of unimplemented functions called since
 * lxa_init() (or the last clear).  Returns the number of distinct records,
 * which may exceed `max`.  `entries` may be NULL to just count.
 */
int lxa_get_unimplemented_log(lxa_unimplemented_t *entries, int max);

/* ========== CPU exception log (Phase 232) ========== */

typedef struct lxa_exception {
    int      vector;        /* 2 bus error, 3 address error, 4 illegal, 5 div0, ... 32+ trap */
    uint32_t pc;            /* faulting PC */
    char     task[64];      /* task that raised it */
    int      count;         /* repetitions of this (vector, pc) */
} lxa_exception_t;

/*
 * CPU exceptions raised by emulated tasks since lxa_init() (a crash on a
 * real Amiga: "Software Failure").  Same contract as
 * lxa_get_unimplemented_log(): returns the number of distinct records.
 */
int lxa_get_exception_log(lxa_exception_t *entries, int max);
void lxa_clear_unimplemented_log(void);

/* Current m68k program counter (diagnostics: where is a busy task spinning?) */
uint32_t lxa_get_pc(void);
bool lxa_is_deterministic(void);

/*
 * Flush the display by converting Amiga planar bitmap data to chunky pixels.
 *
 * This forces an immediate planar-to-chunky conversion so that
 * display_read_pixel() returns up-to-date values reflecting the
 * current state of the Amiga screen bitmap.
 *
 * Normally, this conversion happens at the start of each VBlank in
 * lxa_run_cycles().  After modifying the planar bitmap (e.g. via
 * RectFill/complement), call this before reading pixels to avoid
 * stale data.
 */
void lxa_flush_display(void);

/*
 * Force a full-redraw notification to all open Intuition windows.
 *
 * Sets a flag that causes the next VBlank handler to send
 * IDCMP_REFRESHWINDOW to every window that has requested it.  Useful for
 * apps that defer their initial render until the first REFRESHWINDOW event.
 *
 * The flag is consumed on the next VBlank; call lxa_run_cycles() (or a
 * RunCyclesWithVBlank variant) after this to let the redraw happen.
 */
void lxa_force_full_redraw(void);

/*
 * Check if the emulator is still running a program.
 *
 * @return true if a program is running, false if exited
 */
bool lxa_is_running(void);

/*
 * Get the exit code from the last program.
 *
 * @return Exit code (0 = success)
 */
int lxa_get_exit_code(void);

/*
 * Run the emulator until it exits or timeout.
 * This is a convenience function that calls lxa_run_cycles() in a loop.
 *
 * @param timeout_ms  Maximum time to run in milliseconds (0 = no timeout)
 * @return Program exit code, or -1 on timeout
 */
int lxa_run_until_exit(int timeout_ms);

/* ========== VFS/Drive/Assign API ========== */

/*
 * Add an AmigaDOS assign.
 * This creates a logical name that points to a directory.
 * Must be called after lxa_init() but before lxa_load_program().
 *
 * Example: lxa_add_assign("Cluster", "/path/to/cluster") allows
 * the program to access "Cluster:file" which resolves to /path/to/cluster/file
 *
 * @param name        Assign name (without colon, e.g. "Cluster")
 * @param linux_path  Host filesystem path to map
 * @return true on success
 */
bool lxa_add_assign(const char *name, const char *linux_path);

/**
 * Add a path to an existing AmigaDOS assign (multi-assign).
 * If the assign doesn't exist, it is created.
 *
 * @param name        Assign name (without colon)
 * @param linux_path  Host filesystem path to add
 * @return true on success
 */
bool lxa_add_assign_path(const char *name, const char *linux_path);

/*
 * Add an AmigaDOS drive.
 * This creates a volume that points to a directory.
 * Must be called after lxa_init() but before lxa_load_program().
 *
 * @param name        Drive name (without colon, e.g. "Work")
 * @param linux_path  Host filesystem path to map
 * @return true on success
 */
bool lxa_add_drive(const char *name, const char *linux_path);

/*
 * Remove an AmigaDOS drive, also HOME and CWD, which lxa_init() adds.
 * Must be called after lxa_init() but before lxa_load_program().
 *
 * @param name        Drive name (without colon)
 * @return true if there was such a drive
 */
bool lxa_remove_drive(const char *name);

/*
 * Name the volume in a drive.  Without a name of its own the volume is called
 * like the drive.  Paths work with either name, NameFromLock() returns the
 * volume's.  Must be called after lxa_init() but before lxa_load_program().
 *
 * @param drive       Drive name (without colon, e.g. "DH1")
 * @param volume      Volume name (without colon, e.g. "Work"), NULL: none
 * @return true on success
 */
bool lxa_set_volume_name(const char *drive, const char *volume);

/* ========== Event Injection API ========== */

/* Mouse button constants */
#define LXA_MOUSE_LEFT    0x01
#define LXA_MOUSE_RIGHT   0x02
#define LXA_MOUSE_MIDDLE  0x04

/* Event types */
#define LXA_EVENT_MOUSEMOVE   2
#define LXA_EVENT_MOUSEBUTTON 1

/*
 * Inject a mouse event.
 *
 * @param x           Screen X coordinate
 * @param y           Screen Y coordinate
 * @param buttons     Button state (LXA_MOUSE_* flags)
 * @param event_type  LXA_EVENT_MOUSEMOVE or LXA_EVENT_MOUSEBUTTON
 * @return true on success
 */
bool lxa_inject_mouse(int x, int y, int buttons, int event_type);

/*
 * Whether injected mouse events are seen in the hardware registers, too
 * ($BFE001, $DFF016, JOY0DAT), as those of a real mouse are; the default.
 */
void lxa_set_mouse_in_hardware(bool on);

/*
 * Inject a mouse click (press + release) at a position.
 * Convenience function that injects button down, runs some cycles,
 * then injects button up.
 *
 * @param x       Screen X coordinate
 * @param y       Screen Y coordinate
 * @param button  Button to click (LXA_MOUSE_LEFT, etc.)
 * @return true on success
 */
bool lxa_inject_mouse_click(int x, int y, int button);

/*
 * Inject a right mouse button click (for menu access).
 * This is a convenience wrapper for lxa_inject_mouse_click with LXA_MOUSE_RIGHT.
 *
 * @param x  Screen X coordinate
 * @param y  Screen Y coordinate
 * @return true on success
 */
bool lxa_inject_rmb_click(int x, int y);

/*
 * Inject a mouse drag operation.
 * Moves from (start_x, start_y) to (end_x, end_y) while holding button down.
 *
 * @param start_x  Starting X coordinate
 * @param start_y  Starting Y coordinate
 * @param end_x    Ending X coordinate
 * @param end_y    Ending Y coordinate
 * @param button   Button to hold (LXA_MOUSE_LEFT, etc.)
 * @param steps    Number of intermediate steps (0 = direct, higher = smoother)
 * @return true on success
 */
bool lxa_inject_drag(int start_x, int start_y, int end_x, int end_y, int button, int steps);

/*
 * Inject a keyboard event.
 *
 * @param rawkey     Amiga raw key code
 * @param qualifier  Qualifier bits (shift, ctrl, etc.)
 * @param down       true for key press, false for key release
 * @return true on success
 */
bool lxa_inject_key(int rawkey, int qualifier, bool down);

/*
 * Inject a key press and release.
 *
 * @param rawkey     Amiga raw key code
 * @param qualifier  Qualifier bits
 * @return true on success
 */
bool lxa_inject_keypress(int rawkey, int qualifier);

/*
 * Inject a string as a sequence of key events, as fast as the program takes
 * them: 4 to 20 ms a key, which nobody types.
 *
 * @param str  String to type (ASCII)
 * @return true on success
 */
bool lxa_inject_string(const char *str);

/*
 * Type a string like a fast typist: a key every 5 frames (100 ms), held for 2,
 * whatever the program does meanwhile.  The reference's agent types the same
 * (TYPE, tools/refsys/agent/lxaprobe.c).
 *
 * @param str  String to type (ASCII)
 * @return true on success
 */
bool lxa_type_string(const char *str);

/* ========== State Query API ========== */

/*
 * Get the number of open windows.
 *
 * @return Number of open Amiga windows
 */
int lxa_get_window_count(void);

/*
 * Get non-background pixel count for a rootless window.
 *
 * @param index  Window index (0-based)
 * @return Number of non-background pixels, or -1 if unavailable
 */
int lxa_get_window_content(int index);

/*
 * Window information structure
 */
typedef struct lxa_window_info {
    int x, y;             /* Window position */
    int width, height;    /* Window dimensions */
    char title[256];      /* Window title */
} lxa_window_info_t;

typedef struct lxa_gadget_info {
    int left;
    int top;
    int width;
    int height;
    uint16_t flags;
    uint16_t activation;
    uint16_t gadget_type;
    uint16_t gadget_id;
    uint32_t user_data;
} lxa_gadget_info_t;

/*
 * Get information about a window.
 *
 * @param index  Window index (0-based)
 * @param info   Output: window information
 * @return true if window exists, false otherwise
 */
bool lxa_get_window_info(int index, lxa_window_info_t *info);

/*
 * Wait until window content becomes non-empty.
 *
 * @param index       Window index (0-based)
 * @param timeout_ms  Maximum time to wait
 * @return true if content is visible, false on timeout
 */
bool lxa_wait_window_drawn(int index, int timeout_ms);

/*
 * Get the number of gadgets attached to a tracked Intuition window.
 *
 * @param window_index  Window index (0-based)
 * @return Number of gadgets, or -1 if unavailable
 */
int lxa_get_gadget_count(int window_index);

/*
 * Get gadget information by window/gadget index.
 * Gadget coordinates are screen-relative so they can be used directly for clicks.
 *
 * @param window_index  Window index (0-based)
 * @param gadget_index  Gadget index (0-based)
 * @param info          Output gadget information
 * @return true on success
 */
bool lxa_get_gadget_info(int window_index, int gadget_index, lxa_gadget_info_t *info);

/*
 * Click the close gadget of a window.
 * This injects a click at the close gadget position.
 *
 * @param window_index  Index of window to close (0 = first/active window)
 * @return true on success
 */
bool lxa_click_close_gadget(int window_index);

/*
 * Get screen dimensions.
 *
 * @param width   Output: screen width (can be NULL)
 * @param height  Output: screen height (can be NULL)
 * @param depth   Output: screen depth (can be NULL)
 * @return true if screen is active
 */
bool lxa_get_screen_dimensions(int *width, int *height, int *depth);

/*
 * Screen information structure (extended info beyond dimensions)
 */
typedef struct lxa_screen_info {
    int width;            /* Screen width in pixels */
    int height;           /* Screen height in pixels */
    int depth;            /* Screen bit depth */
    int view_modes;       /* View mode flags (interlace, hires, etc.) */
    char title[256];      /* Screen title */
    int num_colors;       /* Number of palette entries */
} lxa_screen_info_t;

/*
 * Get extended screen information.
 *
 * @param info  Output: screen information structure
 * @return true if screen is active
 */
bool lxa_get_screen_info(lxa_screen_info_t *info);

/*
 * Read a pixel color at screen coordinates.
 * Returns the palette index (pen) at the given position.
 *
 * @param x      Screen X coordinate
 * @param y      Screen Y coordinate
 * @param pen    Output: palette index (0-255)
 * @return true on success, false if coordinates out of bounds or no screen
 */
bool lxa_read_pixel(int x, int y, int *pen);

/*
 * Read pixel RGB color at screen coordinates.
 * Returns the actual RGB color after palette lookup.
 *
 * @param x      Screen X coordinate
 * @param y      Screen Y coordinate
 * @param r      Output: red component (0-255)
 * @param g      Output: green component (0-255)
 * @param b      Output: blue component (0-255)
 * @return true on success
 */
bool lxa_read_pixel_rgb(int x, int y, uint8_t *r, uint8_t *g, uint8_t *b);

/*
 * Read a palette entry RGB value by pen index from the active display.
 *
 * @param pen    Palette index (0-255)
 * @param r      Output: red component (0-255)
 * @param g      Output: green component (0-255)
 * @param b      Output: blue component (0-255)
 * @return true on success
 */
bool lxa_get_palette_rgb(int pen, uint8_t *r, uint8_t *g, uint8_t *b);

/*
 * Check if the screen has content (non-background pixels).
 *
 * @return Number of non-background pixels, or -1 if no screen
 */
int lxa_get_content_pixels(void);

/* ========== Waiting API ========== */

/*
 * Manually trigger VBlank processing.
 * For test drivers that need immediate event processing without
 * waiting for the real-time SIGALRM timer.
 *
 * Call this after injecting events to ensure they're processed
 * on the next lxa_run_cycles() call.
 */
void lxa_trigger_vblank(void);

/*
 * Check whether all Exec tasks are in TS_WAIT state (idle).
 *
 * Returns true when the TaskReady list is empty, meaning every task
 * (including the currently running one) is blocked on WaitPort() or
 * Wait() and no task has pending work.  This is the signal that the
 * emulated system has processed all queued events and is waiting for
 * new input.
 *
 * Used by injection helpers to return early instead of burning
 * millions of cycles waiting for the app to finish processing.
 *
 * @return true if all tasks are idle
 */
bool lxa_is_idle(void);

/*
 * Run cycles with VBlank interrupts until idle or budget exhausted.
 *
 * Triggers VBlanks and runs cycles in a loop, returning early if all
 * Exec tasks enter TS_WAIT.  This replaces fixed-count cycle loops
 * with an adaptive approach that finishes as soon as the emulated
 * system has processed the pending event.
 *
 * @param max_iterations  Maximum VBlank+cycle iterations
 * @param cycles_per_iter Cycles to execute per iteration
 * @return Number of iterations actually executed (0 if already idle)
 */
int lxa_run_until_idle(int max_iterations, int cycles_per_iter);

/*
 * Wait until the event queue is empty.
 *
 * @param timeout_ms  Maximum time to wait (0 = don't wait, just check)
 * @return true if queue is empty, false on timeout
 */
bool lxa_wait_idle(int timeout_ms);

/*
 * Wait until N windows are open.
 *
 * @param count       Expected number of windows
 * @param timeout_ms  Maximum time to wait
 * @return true if windows opened, false on timeout
 */
bool lxa_wait_windows(int count, int timeout_ms);

/*
 * Wait until no windows are open (program exited).
 *
 * @param timeout_ms  Maximum time to wait
 * @return true if all windows closed, false on timeout
 */
bool lxa_wait_exit(int timeout_ms);

/**
 * Phase 220: has the program started by lxa_load_program() returned?  Other
 * tasks it created may still run (lxa_is_running() stays true then); this
 * is the moment the reference agent's WAIT_EXIT reports.  lxa_wait_program_exit()
 * waits for it (emulated-time timeout).
 */
bool lxa_program_exited(void);
bool lxa_wait_program_exit(int timeout_ms);

/**
 * Phase 237b: has the program been loaded (LoadSeg succeeded, about to be
 * started)?  The reference agent's RUN returns at this point, so run-time
 * budgets measured from here are equal on both backends.
 */
bool lxa_program_loaded(void);

/* ========== Output Capture API ========== */

/*
 * Get the console output from the program.
 * Returns the accumulated stdout output.
 *
 * @param buffer  Output buffer
 * @param size    Buffer size
 * @return Number of bytes written to buffer
 */
int lxa_get_output(char *buffer, int size);

/*
 * Clear the output buffer.
 */
void lxa_clear_output(void);

/* ========== Phase 131: Window/Screen Event Log API ========== */

/*
 * Intuition event types recorded in the circular event log.
 */
#define LXA_INTUI_EVENT_OPEN_WINDOW    1
#define LXA_INTUI_EVENT_CLOSE_WINDOW   2
#define LXA_INTUI_EVENT_OPEN_SCREEN    3
#define LXA_INTUI_EVENT_CLOSE_SCREEN   4
#define LXA_INTUI_EVENT_OPEN_REQUESTER 5
#define LXA_INTUI_EVENT_CLOSE_REQUESTER 6

/*
 * Single Intuition event record.
 */
typedef struct lxa_intui_event {
    int      type;          /* LXA_INTUI_EVENT_* constant */
    int      window_index;  /* For window events: host window index; -1 if unknown */
    char     title[128];    /* Window/screen title (may be empty) */
    int      x, y;         /* Position (window events) */
    int      width, height; /* Dimensions (window events) */
} lxa_intui_event_t;

/*
 * Maximum events stored before the oldest is overwritten.
 */
#define LXA_EVENT_LOG_SIZE 256

/*
 * Push one event into the circular log.
 * Called internally from the dispatch layer; safe to call from any context.
 */
void lxa_push_intui_event(int type, int window_index, const char *title,
                          int x, int y, int w, int h);

/*
 * Drain all pending events from the log.
 * Copies up to max_count events into the caller-supplied array and
 * returns the number of events copied.  Draining clears the log.
 *
 * @param events     Caller-supplied output array
 * @param max_count  Size of the array
 * @return Number of events copied (0 if log is empty)
 */
int lxa_drain_intui_events(lxa_intui_event_t *events, int max_count);

/*
 * Return the number of events currently pending in the log
 * (without draining them).
 */
int lxa_intui_event_count(void);

/* ========== Phase 131: Menu Introspection API ========== */

/*
 * Opaque handle for a menu strip traversal context.
 * Obtained via lxa_get_menu_strip(); freed via lxa_free_menu_strip().
 */
typedef struct lxa_menu_strip lxa_menu_strip_t;

/*
 * Per-menu-item information returned by lxa_get_menu_info().
 */
typedef struct lxa_menu_info {
    char     name[64];      /* Menu or item title (NUL-terminated) */
    bool     enabled;       /* True if ITEMENABLED is set (or it is a top-level menu) */
    bool     checked;       /* True if CHECKED flag is set */
    bool     has_submenu;   /* True if item has a sub-item chain */
    int      x, y;         /* Screen-relative position of the bounding box */
    int      width, height; /* Bounding box dimensions */
} lxa_menu_info_t;

/*
 * Obtain a snapshot of the MenuStrip attached to a tracked window.
 *
 * The returned handle is valid until lxa_free_menu_strip() is called or
 * lxa_shutdown() is called.  It is safe to call from the host side at
 * any point after the app has opened its menus via SetMenuStrip().
 *
 * @param window_index  Index into the tracked rootless window list (0-based)
 * @return Opaque handle, or NULL if the window has no menu strip.
 */
lxa_menu_strip_t *lxa_get_menu_strip(int window_index);

/*
 * Return the number of top-level menus in a strip.
 *
 * @param strip  Handle from lxa_get_menu_strip()
 * @return Number of menus, or 0 if strip is NULL.
 */
int lxa_get_menu_count(lxa_menu_strip_t *strip);

/*
 * Return the number of items under a top-level menu.
 *
 * @param strip     Handle from lxa_get_menu_strip()
 * @param menu_idx  0-based menu index
 * @return Number of items, or 0 on error.
 */
int lxa_get_item_count(lxa_menu_strip_t *strip, int menu_idx);

/*
 * Return information about a menu or item.
 *
 * Pass item_idx = -1 to query a top-level menu title.
 * Pass sub_idx  = -1 (or omit) to query an item (not a sub-item).
 *
 * @param strip     Handle from lxa_get_menu_strip()
 * @param menu_idx  0-based menu index
 * @param item_idx  0-based item index, or -1 for the menu title itself
 * @param sub_idx   0-based sub-item index, or -1 for the item itself
 * @param out       Output structure
 * @return true on success, false if indices are out of range.
 */
bool lxa_get_menu_info(lxa_menu_strip_t *strip,
                       int menu_idx, int item_idx, int sub_idx,
                       lxa_menu_info_t *out);

/* ========== Phase 204: menu selection by path, drags, qualifiers ========== */

/*
 * Screen-relative rectangle of a menu title (item_idx = -1), an item
 * (sub_idx = -1) or a sub-item of the MenuStrip of a tracked window, computed
 * from the live MenuStrip exactly the way Intuition lays out the drop-down
 * (BarHBorder + Menu.LeftEdge, BarHeight + 1 + MenuItem.TopEdge, sub-items to
 * the right of their parent item).  No hard-coded coordinates.
 */
bool lxa_get_menu_rect(int window_index, int menu_idx, int item_idx, int sub_idx,
                       int *x, int *y, int *width, int *height);

/*
 * Index of Intuition's active window for the window_index arguments of this
 * API, or -1 when no window of the program is active.  The indices follow the
 * order in which the windows were opened, not the activation.
 */
int lxa_get_active_window_index(void);

/*
 * Resolve a path like "Project/Save As..." or "Edit/Paste" (or
 * "Project/Print/Page" for a sub-item) to indices.  Matching is
 * case-insensitive and ignores leading/trailing blanks and a trailing "..."
 * or "…".  Returns true and fills the indices (sub = -1 when absent).
 */
bool lxa_find_menu_path(int window_index, const char *path,
                        int *menu_idx, int *item_idx, int *sub_idx);

/*
 * Select a menu entry the way a user does: press the right mouse button on
 * the menu title, move to the item (and sub-item), release.  Each step waits
 * until Intuition has rendered it (lxa_run_until_idle).
 */
bool lxa_select_menu(int window_index, int menu_idx, int item_idx, int sub_idx);
bool lxa_select_menu_path(int window_index, const char *path);

/*
 * Non-atomic drag: press `button` at (x, y), then move in any number of
 * steps, then release.  Each call settles before returning, so tests can
 * inspect state (e.g. menu pixels) in the middle of a drag.
 */
bool lxa_inject_drag_begin(int x, int y, int button);
bool lxa_inject_drag_step(int x, int y);
bool lxa_inject_drag_end(int x, int y);

/*
 * Qualifier (IEQUALIFIER_*) of the last input event delivered to the
 * emulated system - the value Intuition puts in IntuiMessage->Qualifier.
 */
int lxa_get_qualifier_state(void);

/*
 * The mouse pointer that Intuition shows: that of the active window, or the default
 * one.  Captures do not have it, because the host's cursor shows it.
 */
#define LXA_POINTER_DEFAULT 0
#define LXA_POINTER_WINDOW  1   /* SetPointer() */
#define LXA_POINTER_BUSY    2   /* WA_BusyPointer */
#define LXA_POINTER_OBJECT  3   /* pointerclass, WA_Pointer */
#define LXA_POINTER_MAX_WIDTH  64
#define LXA_POINTER_MAX_HEIGHT 255

typedef struct lxa_pointer
{
    int kind;                   /* LXA_POINTER_* */
    uint32_t window;            /* the active struct Window, 0: none */
    int width, height;          /* in its own pixels; height 0: nothing is seen */
    int left, top;              /* its upper left corner, in pixels of the front screen from the
                                 * mouse's: the hot spot is -left, -top from the corner */
    double pixel_width;         /* the size of one of its pixels, in pixels of the screen */
    double pixel_height;
    uint32_t colors[4];         /* 0xRRGGBB of the pixels 1 to 3; 0 is transparent */
    uint8_t pixels[LXA_POINTER_MAX_WIDTH * LXA_POINTER_MAX_HEIGHT];  /* 0 to 3, `width` in a row */
} lxa_pointer_t;

/* @return false: there is no screen, and `pointer` is empty */
bool lxa_get_pointer(lxa_pointer_t *pointer);

/*
 * Release the menu strip handle.
 * Must be called when finished with the handle to avoid leaking memory.
 *
 * @param strip  Handle from lxa_get_menu_strip() (may be NULL)
 */
void lxa_free_menu_strip(lxa_menu_strip_t *strip);

/* ========== Phase 130: Text() interception hook. ========== */

/*
 * Phase 130: Text() interception hook.
 *
 * Register a callback that is invoked by _graphics_Text() before each string
 * is rendered.  The callback receives a copy of the raw string bytes, the
 * character count, the RastPort pen position (cp_x / cp_y) at the time of
 * the call, and the opaque userdata pointer supplied here.
 *
 * The hook is called from within the emulator's main dispatch loop, so it must
 * not call any lxa_run_* or lxa_inject_* functions.  It may safely append to
 * a host-side container (std::vector, std::string, etc.).
 *
 * Call lxa_clear_text_hook() in TearDown() to avoid dangling pointers.
 *
 * Example (C++):
 *   std::vector<std::string> log;
 *   lxa_set_text_hook([](const char *s, int n, int, int, void *ud) {
 *       ((std::vector<std::string>*)ud)->push_back(std::string(s, n));
 *   }, &log);
 *   // ... run emulator ...
 *   lxa_clear_text_hook();
 *
 * @param hook      Callback function (NULL disables the hook)
 * @param userdata  Opaque pointer forwarded to the callback
 */
typedef void (*lxa_text_hook_t)(const char *str, int len, int x, int y, void *userdata);
void lxa_set_text_hook(lxa_text_hook_t hook, void *userdata);

/*
 * Unregister the text interception hook (equivalent to lxa_set_text_hook(NULL, NULL)).
 */
void lxa_clear_text_hook(void);

/*
 * Capture the screen to a file.
 *
 * @param filename  Output filename (PNG format)
 * @return true on success
 */
bool lxa_capture_screen(const char *filename);

/*
 * Capture a tracked rootless window to a file.
 *
 * @param window_index  Window index (0-based)
 * @param filename      Output filename (PNG format)
 * @return true on success
 */
bool lxa_capture_window(int window_index, const char *filename);

/*
 * Select which rootless window's pixel buffer lxa_read_pixel() / CountScreenContent()
 * reads from.  In rootless mode every window has its own display; after menu
 * operations the active display may have shifted away from the editor window.
 * Call this with index=0 (the first/only main window) before any pixel
 * sampling that must target a specific window.
 *
 * @param window_index  0-based index into the list of live rootless windows
 * @return true if the index was valid and the active display was switched
 */
bool lxa_set_active_window(int window_index);

/*
 * How many locks and files the programs and the system have open, for tests
 * that look for losses.  Either pointer may be NULL.  Returns how many locks
 * there can be at once.
 */
int lxa_get_dos_use(int *locks, int *files);

/*
 * Read a 32-bit value from emulated memory.
 * @param addr  Address in emulated memory space
 * @return 32-bit value at address
 */
uint32_t lxa_peek32(uint32_t addr);

/*
 * Read a 16-bit value from emulated memory.
 * @param addr  Address in emulated memory space
 * @return 16-bit value at address
 */
uint16_t lxa_peek16(uint32_t addr);

/*
 * Read an 8-bit value from emulated memory.
 * @param addr  Address in emulated memory space
 * @return 8-bit value at address
 */
uint8_t lxa_peek8(uint32_t addr);

/* ========== Profiling API ========== */

/*
 * Maximum number of distinct EMU_CALL IDs tracked by the profiler.
 * Covers the full range 0–5999 used in emucalls.h.
 */
#define LXA_PROFILE_MAX_EMUCALL  6000

/*
 * Per-call profiling record.
 */
typedef struct lxa_profile_entry {
    int      emucall_id;        /* EMU_CALL_* constant */
    uint64_t call_count;        /* Number of invocations */
    uint64_t total_ns;          /* Total wall-clock nanoseconds spent */
} lxa_profile_entry_t;

/*
 * Reset all profiling counters.
 * Safe to call at any time (including before lxa_init).
 */
void lxa_profile_reset(void);

/*
 * Get profiling data for all EMU_CALL IDs that were called at least once.
 *
 * @param entries   Caller-supplied array of lxa_profile_entry_t
 * @param max_count Size of the entries array
 * @return Number of entries filled (entries with call_count > 0)
 */
int lxa_profile_get(lxa_profile_entry_t *entries, int max_count);

/*
 * Write profiling data as JSON to a file.
 * The JSON is an array of objects:
 *   [{"id": 1000, "name": "EMU_CALL_DOS_OPEN", "calls": 42, "total_ns": 12345}, ...]
 * sorted by total_ns descending.
 *
 * @param path  Output file path (creates or truncates)
 * @return true on success
 */
bool lxa_profile_write_json(const char *path);

/*
 * Return the canonical name string for an EMU_CALL_* constant, or
 * "EMU_CALL_UNKNOWN_<id>" if the id is not recognized.
 *
 * @param emucall_id  EMU_CALL_* constant
 * @param buf         Caller-supplied buffer
 * @param buf_size    Size of buf
 */
void lxa_profile_emucall_name(int emucall_id, char *buf, int buf_size);

#ifdef __cplusplus
}
#endif

#endif /* LXA_API_H */
