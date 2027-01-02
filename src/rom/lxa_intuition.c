#include <exec/types.h>
#include <exec/memory.h>
//#include <exec/libraries.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <exec/initializers.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include <inline/alib.h>

#include <devices/inputevent.h>

#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <intuition/sghooks.h>
#include <intuition/preferences.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/imageclass.h>
#include <intuition/gadgetclass.h>
#include <intuition/icclass.h>
#include <intuition/cghooks.h>

#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <graphics/gfxmacros.h>
#include <graphics/view.h>
#include <graphics/clip.h>
#include <graphics/layers.h>
#include <graphics/layersext.h>
#include <clib/graphics_protos.h>
#include <graphics/videocontrol.h>
#include <graphics/gfxnodes.h>
#include <inline/graphics.h>
#include <clib/layers_protos.h>
#include <inline/layers.h>
#include <clib/utility_protos.h>
#include <inline/utility.h>
#include <clib/keymap_protos.h>
#include <inline/keymap.h>

#include "util.h"
#include "lxa_layers.h"
#include "lxa_images.h"
#include "lxa_look.h"
#include "lxa_iprefs.h"
#include "lxa_pointer.h"

#include <graphics/displayinfo.h>
#include <graphics/modeid.h>

extern struct InputEvent *_input_device_dispatch_event(struct InputEvent *event);
extern BOOL _input_device_is_task(struct Task *task);
extern void _input_device_wake(void);
extern void _keyboard_device_record_event(UWORD rawkey, UWORD qualifier);
extern VOID _gadtools_UpdateSliderLevelDisplay(register struct Gadget *gad __asm("a0"),
                                               register LONG level __asm("d0"));
extern BOOL _gadtools_IsCheckbox(register struct Gadget *gad __asm("a0"));
extern BOOL _gadtools_GetCheckboxState(register struct Gadget *gad __asm("a0"));
extern VOID _gadtools_SetCheckboxState(register struct Gadget *gad __asm("a0"),
                                       register BOOL checked __asm("d0"));
extern BOOL _gadtools_IsCycle(register struct Gadget *gad __asm("a0"));
extern BOOL _gadtools_IsPalette(register struct Gadget *gad __asm("a0"));
extern VOID _gadtools_MarkPalette(register struct Gadget *gad __asm("a0"), register LONG on __asm("d0"));
extern UWORD _gadtools_GetCycleState(register struct Gadget *gad __asm("a0"));
extern UWORD _gadtools_AdvanceCycleState(register struct Gadget *gad __asm("a0"));
extern STRPTR _gadtools_GetCycleLabel(register struct Gadget *gad __asm("a0"));
extern BOOL _gadtools_IsGadTools(register struct Gadget *gad __asm("a0"));
extern VOID _gadtools_PassBegin(register struct LxaGtDraw *d __asm("a0"));     /* and DrawEnd() */
extern VOID _gadtools_DrawEnd(register struct LxaGtDraw *d __asm("a0"));
extern LONG _gadtools_HandleClick(register struct Gadget *gad __asm("a0"),
                                  register LONG relx __asm("d0"),
                                  register LONG rely __asm("d1"));
extern BOOL _gadtools_RenderGadget(register struct Window *win __asm("a0"),
                                   register struct Gadget *gad __asm("a1"),
                                   register struct RastPort *rp __asm("a2"),
                                   register LONG gl __asm("d0"),
                                   register LONG gt __asm("d1"));
extern VOID graphics_screen_sync_viewport_bitmap(struct Screen *screen);

/*
 * Minimum usable screen/window height threshold.
 * When applications pass suspiciously small height values (< 50 pixels),
 * we expand them to the display mode's default height. This handles older
 * apps that relied on ViewModes-based height expansion (e.g., GFA Basic).
 */

/* LACE flag for interlaced display modes */
#define LACE_FLAG 0x0004

#define DEFAULT_MOUSEQUEUE 5
#define DEFAULT_RPTQUEUE 3
#define IDCMPUPDATE_TAG_LIMIT 256
#define LXA_WMF_IDCMP_USERPORT_OWNED  0x80000000UL
#define LXA_WMF_IDCMP_WINDOWPORT_OWNED 0x40000000UL
#define LXA_WMF_GADGETHELP            0x20000000UL
/* Screen.Flags: Picasso96's private bit of a hidden RTG screen */
#define LXA_SCREEN_RTG_HIDDEN         0x2000
static void _intuition_update_hidden(struct IntuitionBase *IntuitionBase);

#define LXA_GADTOOLS_CONTEXT_MAGIC    0x47544358UL

extern struct GfxBase *GfxBase;
extern struct Library *LayersBase;
extern struct UtilityBase *UtilityBase;
extern struct Library *KeymapBase;
extern struct ExecBase *SysBase;

#define LXA_RTG_M68K
#include "lxa_rtg.h"
extern ULONG graphics_rtg_call(ULONG op, ULONG a, ULONG b, ULONG c, ULONG d);

/* Global IntuitionBase (defined in exec.c) - used to avoid OpenLibrary from interrupt context */
extern struct IntuitionBase *IntuitionBase;

struct Window * _intuition_OpenWindowTagList ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register const struct NewWindow * newWindow __asm("a0"),
                                                        register const struct TagItem * tagList __asm("a1"));

/* Helper functions to bypass broken macros */
static inline void _call_MoveLayer(struct Library *base, struct Layer *layer, LONG dx, LONG dy) {
    register struct Library * _base __asm("a6") = base;
    register LONG _dummy __asm("a0") = 0;
    register struct Layer * _layer __asm("a1") = layer;
    register LONG _dx __asm("d0") = dx;
    register LONG _dy __asm("d1") = dy;
    __asm volatile ("jsr -60(%%a6)"
        :
        : "r"(_base), "r"(_dummy), "r"(_layer), "r"(_dx), "r"(_dy)
        : "d0", "d1", "a0", "a1", "memory", "cc");
}

static inline LONG _call_UpfrontLayer(struct Library *base, struct Layer *layer) {
    register struct Library * _base __asm("a6") = base;
    register LONG _dummy __asm("a0") = 0;
    register struct Layer * _layer __asm("a1") = layer;
    register LONG _res __asm("d0");
    __asm volatile ("jsr -48(%%a6)"
        : "=r"(_res)
        : "r"(_base), "r"(_dummy), "r"(_layer)
        : "d1", "a0", "a1", "memory", "cc");
    return _res;
}

static inline LONG _call_BehindLayer(struct Library *base, struct Layer *layer) {
    register struct Library * _base __asm("a6") = base;
    register LONG _dummy __asm("a0") = 0;
    register struct Layer * _layer __asm("a1") = layer;
    register LONG _res __asm("d0");
    __asm volatile ("jsr -54(%%a6)"
        : "=r"(_res)
        : "r"(_base), "r"(_dummy), "r"(_layer)
        : "d1", "a0", "a1", "memory", "cc");
    return _res;
}

static inline LONG _call_MoveLayerInFrontOf(struct Library *base,
                                            struct Layer *layer,
                                            struct Layer *other)
{
    register struct Library * _base __asm("a6") = base;
    register struct Layer * _layer __asm("a0") = layer;
    register struct Layer * _other __asm("a1") = other;
    register LONG _res __asm("d0");
    __asm volatile ("jsr -168(%%a6)"
        : "=r"(_res)
        : "r"(_base), "r"(_layer), "r"(_other)
        : "d1", "a0", "a1", "memory", "cc");
    return _res;
}

struct LXAWindowState {
    struct Node node;
    struct Window *window;
    ULONG host_window_handle;
    UWORD mouse_queue;
    UWORD pending_mousemoves;
    UWORD rpt_queue;            /* WA_RptQueue: so many updates of a held gadget wait at most */
    UWORD pending_updates;
    struct Window *lend_menus_to; /* LendMenus(): menus of this window are used */
    WORD open_left, open_top;     /* position at OpenWindow() time */
    WORD zip_box[4];              /* ZipWindow() alternate box (no WA_Zoom) */
    BOOL zip_valid;
    ULONG help_group;             /* WA_HelpGroup, WA_HelpGroupWindow; 0: none */
    WORD title_width;             /* pixels of the title bar the title was drawn on last */
    struct IntuiMessage *verify;  /* its IDCMP_MENUVERIFY or SIZEVERIFY that has no answer yet */
    BOOL menu_waits;              /* it was told MENUWAITING and will hear when the menus close */
    BOOL closing;                 /* CloseWindow() has begun: not open any more (_window_is_open()) */
    BOOL sizing;                  /* the window itself is being sized, which draws all of it */
    struct TextFont *font;        /* IFont, which the window has open (probe intuition/screenmem) */
    struct List console_units;          /* input ports of the console.device units on the window */
    struct MsgPort *console_port;       /* the one that gets the input: the unit opened last */
    struct MsgPort *console_reply_port; /* Intuition-owned reply port for it */
    struct MsgPort *idle_port;          /* its WindowPort while ModifyIDCMP(0) is in force */
};

/* the input events Intuition passes on to an attached console.device unit */
#define LXA_CONSOLE_INPUT_CLASSES (IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | \
                                   IDCMP_GADGETDOWN | IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | \
                                   IDCMP_NEWSIZE | IDCMP_REFRESHWINDOW | IDCMP_ACTIVEWINDOW | \
                                   IDCMP_INACTIVEWINDOW | IDCMP_CHANGEWINDOW | IDCMP_MENUPICK)

extern VOID _console_WindowSizing(struct Window *window, BOOL begin);  /* lxa_dev_console.c */

struct LXAIntuiMessage {
    struct IntuiMessage msg;
    APTR rawkey_prev_code_quals;
};

struct LXAGadgetContext {
    ULONG magic;
    struct Gadget *last;
};

struct LXAIntuitionBase {
    struct IntuitionBase ib;
    struct List ClassList;      /* List of public classes */
    struct IClass *RootClass;   /* Pointer to rootclass */
    struct IClass *ImageClass;  /* Pointer to imageclass */
    struct IClass *SysIClass;   /* Pointer to sysiclass */
    struct IClass *ICClass;     /* Pointer to icclass */
    struct IClass *ModelClass;  /* Pointer to modelclass */
    struct IClass *GadgetClass; /* Pointer to gadgetclass */
    struct IClass *ButtonGClass;/* Pointer to buttongclass */
    struct IClass *PropGClass;  /* Pointer to propgclass */
    struct IClass *StrGClass;   /* Pointer to strgclass */
    struct List PubScreenList;  /* List of public screens */
    struct List WindowStateList;/* Private per-window state */
    struct Screen *DefaultPubScreen;
    struct Preferences DefaultPrefs;
    struct Preferences ActivePrefs;
    struct Hook *EditHook;
    /* Phase 236: preferences installed by IPrefs through SetIPrefs() */
    ULONG PrefColors[11][3];        /* 0-7 Workbench colours, 8-10 pointer
                                     * colours 17-19 (32 bit components) */
    UWORD Pens4[NUMDRIPENS + 1];    /* Workbench pens below 8 colours */
    UWORD Pens8[NUMDRIPENS + 1];    /* Workbench pens from 8 colours on */
    struct LxaIScreenModePrefs ScreenModePrefs;
    BOOL HasScreenModePrefs;
    BOOL ScreenModeChosen;      /* by lxa's user: the preferences do not change it */
    struct TextFont *ScreenFont;    /* screen font prefs (NULL: topaz 8) */
    struct LxaIIControlPrefs IControlPrefs;
    BOOL HasPalettePrefs;       /* SetPrefs() does not change the colors any more */
    struct LxaPointerBase Pointer;
    BOOL PointerFromPrefs[2];   /* its data was allocated */
    struct MinList ScreenDataList; /* per-screen records (LXAPubScreenNode.all_node) */
    struct IClass *SysReqBodyClass; /* private: the system requester's body image */
};

/* Forward declarations */
VOID _intuition_RefreshGList ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Gadget * gadgets __asm("a0"),
                                                        register struct Window * window __asm("a1"),
                                                        register struct Requester * requester __asm("a2"),
                                                        register WORD numGad __asm("d0"));
static struct LXAWindowState *_intuition_find_window_state(struct LXAIntuitionBase *base,
                                                           const struct Window *window);
static struct Gadget *_intuition_public_gadget_list(struct Gadget *gadgets);
static ULONG _intuition_get_host_window_handle(struct LXAIntuitionBase *base,
                                               const struct Window *window);
static VOID _intuition_reset_runtime_state(VOID);
static VOID _pointer_set(struct Window *window, ULONG kind, const struct LxaPointerImage *image, BOOL later);
static VOID _pointer_tags(struct Window *window, const struct TagItem *tags, BOOL new);
static VOID _prefs_colors(const struct Preferences *prefs);
static VOID _pointer_init(struct LXAIntuitionBase *base);
static BOOL _menu_session_start(struct Window *window);
static VOID _menu_session_end(BOOL select, WORD mouseX, WORD mouseY, UWORD qualifier);
static VOID _menu_change_begin(VOID);
static VOID _session_break(VOID);
static VOID _frame_over(VOID);
static VOID _intuition_clear_window_runtime_state(struct Window *window);
#define NOINLINE __attribute__((noinline))      /* the ROM is nearly full */

/* a window or screen that a task has in use (see _hold_begin()) */
struct LxaUse
{
    struct LxaUse *next;
    const void *what;
    struct Task *task;
    BOOL idle;                  /* the task waits in _turn_begin() */
    struct LxaAsk locks;        /* _hold_begin(): what it has locked */
};
static UWORD _call_begin(VOID);
static VOID _call_end(UWORD turn);
static BOOL _use_begin(struct LxaUse *use, struct Screen *screen, struct Window *window);
static VOID _use_end(struct LxaUse *use);
static BOOL _hold_begin(struct LxaUse *use, struct Screen *screen, struct Window *window);
static VOID _hold_end(struct LxaUse *use);
static void _render_window_frame_ex(struct Window *window, UBYTE what);
static void _screen_title_changed(struct Screen *screen, UBYTE *title);
static VOID _intuition_clear_screen_runtime_state(struct IntuitionBase *IntuitionBase,
                                                  struct Screen *screen);
static volatile BOOL g_processing_events;
/* DisplayAlert() waits for a mouse button (Phase 237): set while an alert
 * is up, the button (SELECTDOWN/MENUDOWN) that answered it */
static volatile BOOL g_alert_waiting;
static volatile UWORD g_alert_button;
static BOOL g_screen_from_tags;     /* OpenScreen() called by OpenScreenTagList() */
static ULONG g_screen_display_id;   /* OpenScreenTagList(): SA_DisplayID + 1 (0: none) */
static BYTE g_screen_sysfont;       /* OpenScreenTagList(): SA_SysFont (-1: none) */
static BOOL g_screen_full_palette;  /* OpenScreenTagList(): SA_FullPalette */
static BOOL g_screen_interleaved;   /* OpenScreenTagList(): SA_Interleaved / SA_LikeWorkbench */

/* Intuition's private part behind every Screen: the block that holds the
 * screen's planes (one chip-RAM block, freed by CloseScreen() whatever
 * ChangeScreenBuffer() put into BitMap.Planes[]). */
struct LXAScreenPriv
{
    PLANEPTR planes;
    ULONG    planes_size;
    BOOL     closing;       /* CloseScreen() has begun (_screen_is_open()) */
    BOOL     own_bitmap;    /* its pixels belong to the program (CUSTOMBITMAP) */
    struct TextAttr font;   /* Screen.Font of a screen that was opened without one, or
                             * with that of another screen, which has closed */
    struct TextFont *opened[2]; /* its font, opened for the screen and for its bar: the
                             * program may have set others in the RastPorts */
};
#define LXA_SCREEN_ALLOC_SIZE (sizeof(struct Screen) + sizeof(struct LXAScreenPriv))
#define LXA_SCREEN_PRIV(s)    ((struct LXAScreenPriv *)((struct Screen *)(s) + 1))
static BOOL g_sysreq_layout;        /* BuildSysRequest(): body extent below */
static WORD g_sysreq_w, g_sysreq_h;
static struct IntuiText *g_sysreq_body, *g_sysreq_pos, *g_sysreq_neg;
static void _create_screen_sys_gadgets(struct Screen *screen);
static void _free_screen_sys_gadgets(struct Screen *screen);
APTR _intuition_NewObjectA(register struct IntuitionBase *IntuitionBase __asm("a6"),
                           register struct IClass *classPtr __asm("a0"),
                           register CONST_STRPTR classID __asm("a1"),
                           register const struct TagItem *tagList __asm("a2"));
VOID _intuition_DisposeObject(register struct IntuitionBase *IntuitionBase __asm("a6"),
                              register APTR object __asm("a0"));
struct DrawInfo *_intuition_GetScreenDrawInfo(register struct IntuitionBase *IntuitionBase __asm("a6"),
                                              register struct Screen *screen __asm("a0"));
VOID _intuition_FreeScreenDrawInfo(register struct IntuitionBase *IntuitionBase __asm("a6"),
                                   register struct Screen *screen __asm("a0"),
                                   register struct DrawInfo *drawInfo __asm("a1"));

/* Forward declaration for internal string gadget key handling */
enum { STRING_STAYS, STRING_ENDS, STRING_ENDS_REUSE };
static WORD _handle_string_gadget_key(struct Gadget *gad, struct Window *window, struct Requester *req,
                                      struct InputEvent *event);
static UBYTE _intuition_map_key(struct InputEvent *event);
static VOID _string_gadget_begin(struct Gadget *gad);
static VOID _string_gadget_leave(struct Window *window, struct Requester *req, struct Gadget *gad);
static struct Hook *_string_edit_hook(const struct Gadget *gad);
static struct StringExtend *_string_extend(const struct Gadget *gad);
static WORD _string_pos_at(struct Window *window, struct Gadget *gad, WORD x);
static VOID _string_edit_begin(struct Gadget *gad, struct SGWork *sg, struct InputEvent *event, struct Hook *hook);
static ULONG _string_edit_commit(struct Gadget *gad, struct Window *window, struct Requester *req,
                                 struct SGWork *sg, ULONG cmd, struct Hook *hook);
static ULONG _string_gadget_edit(struct Gadget *gad, struct Window *window, struct Requester *req,
                                 struct InputEvent *event, UWORD *code);

UWORD _intuition_RemoveGList ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * remPtr __asm("a0"),
                                                        register struct Gadget * gadget __asm("a1"),
                                                        register WORD numGad __asm("d0"));

VOID _intuition_MoveWindow ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register WORD dx __asm("d0"),
                                                        register WORD dy __asm("d1"));
VOID _intuition_ScreenToBack ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Screen * screen __asm("a0"));
VOID _intuition_ScreenToFront ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                         register struct Screen * screen __asm("a0"));
VOID _intuition_ZipWindow ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"));

static ULONG _idcmp_update_payload_size(APTR payload)
{
    const struct TagItem *tags = (const struct TagItem *)payload;
    ULONG count = 0;

    if (!tags)
    {
        return 0;
    }

    while (count < IDCMPUPDATE_TAG_LIMIT)
    {
        if (tags[count].ti_Tag == TAG_END)
        {
            return (count + 1) * sizeof(struct TagItem);
        }
        count++;
    }

    return 0;
}

/*
 * The menu button is down, and windows with IDCMP_MENUVERIFY are asked before
 * the menus open: the active one (MENUHOT), which can refuse, then all others
 * (MENUWAITING).  Input goes on meanwhile (probe intuition/menuverify).
 */
enum { VERIFY_NONE, VERIFY_CANCELLED, VERIFY_HOT, VERIFY_WAITING,
       /* the window has a requester for a double click (SetDMRequest()): the button
        * was pressed; it was let go; it was pressed again, IDCMP_REQVERIFY asked */
       VERIFY_DM, VERIFY_DM_UP, VERIFY_DM_ASKED };
static UBYTE g_verify_stage;
static LONG g_verify_frame;             /* when and where the button was pressed */
static UWORD g_verify_ticks;            /* timer events since the question */
static WORD g_verify_x, g_verify_y;
static struct Requester *volatile g_dm_opening;     /* by input.device's task: shown, for all others */
static BOOL g_verify_tells;             /* _menu_verify_end() */
static struct Window *g_verify_window;
static struct Window *g_late_window;    /* did not answer in time, and the button is still down */
static BOOL g_verify_menus;             /* the button was pressed on the window's own screen */

static VOID _dispose_idcmp_message(struct IntuiMessage *msg)
{
    struct LXAWindowState *state;
    ULONG msg_size;

    if (!msg)
    {
        return;
    }

    if (msg->Class == IDCMP_MOUSEMOVE && msg->IDCMPWindow)
    {
        state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, msg->IDCMPWindow);
        if (state && state->pending_mousemoves > 0)
            state->pending_mousemoves--;
    }
    if (msg->Class == IDCMP_IDCMPUPDATE && (msg->Qualifier & IEQUALIFIER_REPEAT) && msg->IDCMPWindow)
    {
        state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, msg->IDCMPWindow);
        if (state && state->pending_updates > 0)
            state->pending_updates--;
    }

    /* AmigaOS 3.1: WFLG_WINDOWTICKED stays set from the moment a tick is
     * sent until Intuition reaps its reply (tests/probes/intuition/ticks). */
    if (msg->Class == IDCMP_INTUITICKS && msg->IDCMPWindow)
        msg->IDCMPWindow->Flags &= ~WFLG_WINDOWTICKED;

    if ((msg->Class & (IDCMP_MENUVERIFY | IDCMP_SIZEVERIFY | IDCMP_REQVERIFY)) && msg->IDCMPWindow)
    {
        state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, msg->IDCMPWindow);
        if (state && state->verify == msg)
        {
            state->verify = NULL;
            if (g_verify_stage == VERIFY_HOT && g_verify_window == msg->IDCMPWindow && msg->Code == MENUCANCEL)
                g_verify_stage = VERIFY_CANCELLED;
        }
    }

    if (msg->Class == IDCMP_IDCMPUPDATE && msg->IAddress)
    {
        ULONG payload_size = _idcmp_update_payload_size(msg->IAddress);

        if (payload_size)
        {
            FreeMem(msg->IAddress, payload_size);
        }
    }

    msg_size = sizeof(struct IntuiMessage);
    if (msg->ExecMessage.mn_Length >= sizeof(struct IntuiMessage))
        msg_size = msg->ExecMessage.mn_Length;

    FreeMem(msg, msg_size);
}

static VOID _flush_idcmp_port(struct MsgPort *port)
{
    struct IntuiMessage *msg;

    if (!port)
    {
        return;
    }

    while ((msg = (struct IntuiMessage *)GetMsg(port)) != NULL)
    {
        _dispose_idcmp_message(msg);
    }
}

static VOID _dispose_window_idcmp_ports(struct Window *window)
{
    struct LXAWindowState *state;
    struct MsgPort *user_port;
    struct MsgPort *reply_port;
    ULONG owned_flags;

    if (!window)
    {
        return;
    }

    user_port = window->UserPort;
    reply_port = window->WindowPort;
    owned_flags = window->MoreFlags;
    state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, window);

    window->UserPort = NULL;
    window->WindowPort = NULL;
    window->MoreFlags &= ~(LXA_WMF_IDCMP_USERPORT_OWNED | LXA_WMF_IDCMP_WINDOWPORT_OWNED);

    if (state)
    {
        state->pending_mousemoves = 0;
        state->pending_updates = 0;
        state->verify = NULL;       /* its answer has nowhere to go (probe intuition/verifylost) */
    }

    if (owned_flags & LXA_WMF_IDCMP_WINDOWPORT_OWNED)
    {
        _flush_idcmp_port(reply_port);
        /* the program may still have messages that it replies to this port: it stays
         * as long as the window does (probe intuition/lateportreply) */
        if (state && !state->closing)
            state->idle_port = reply_port;
        else
            FreeMem(reply_port, sizeof(struct MsgPort));
    }

    if (owned_flags & LXA_WMF_IDCMP_USERPORT_OWNED)
    {
        _flush_idcmp_port(user_port);
        DeleteMsgPort(user_port);
    }
}

static BOOL _ensure_window_idcmp_ports(struct Window *window)
{
    if (!window)
    {
        return FALSE;
    }

    if (!window->UserPort)
    {
        window->UserPort = CreateMsgPort();
        if (!window->UserPort)
        {
            return FALSE;
        }
        window->MoreFlags |= LXA_WMF_IDCMP_USERPORT_OWNED;
    }

    if (!window->WindowPort)
    {
        struct LXAWindowState *state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, window);

        if (state && state->idle_port)
        {
            window->WindowPort = state->idle_port;
            state->idle_port = NULL;
            _flush_idcmp_port(window->WindowPort);  /* what was replied meanwhile (probe lateportreply) */
            window->MoreFlags |= LXA_WMF_IDCMP_WINDOWPORT_OWNED;
            return TRUE;
        }
        /* The reply port belongs to Intuition, not to the window's task:
         * it must not take a signal bit from the application (AmigaOS 3.1
         * opens 11+ IDCMP windows per task).  Replies are reaped by polling
         * (_reap_window_idcmp_replies), so the port never signals. */
        window->WindowPort = (struct MsgPort *)AllocMem(sizeof(struct MsgPort), MEMF_PUBLIC | MEMF_CLEAR);
        if (window->WindowPort)
        {
            window->WindowPort->mp_Flags = PA_IGNORE;
            NewList(&window->WindowPort->mp_MsgList);
        }
        if (!window->WindowPort)
        {
            if (window->MoreFlags & LXA_WMF_IDCMP_USERPORT_OWNED)
            {
                DeleteMsgPort(window->UserPort);
                window->UserPort = NULL;
                window->MoreFlags &= ~LXA_WMF_IDCMP_USERPORT_OWNED;
            }
            return FALSE;
        }
        window->MoreFlags |= LXA_WMF_IDCMP_WINDOWPORT_OWNED;
    }

    return TRUE;
}

static NOINLINE VOID _reap_window_idcmp_replies(struct Window *window)
{
    if (!window || !(window->MoreFlags & LXA_WMF_IDCMP_WINDOWPORT_OWNED))
    {
        return;
    }

    _flush_idcmp_port(window->WindowPort);
}

struct LXAClassNode {
    struct Node node;
    struct IClass *class_ptr;
};

/*
 * Per-screen record.  Every screen has one (linked through all_node into
 * ScreenDataList); only public screens (Workbench, SA_PubName screens) are
 * also linked through pub.psn_Node into the public screen list that
 * LockPubScreenList() exposes.
 */
struct LXAPubScreenNode {
    struct PubScreenNode pub;
    UWORD pens[NUMDRIPENS + 1];  /* Per-screen pen array (terminated with ~0) */
    struct DrawInfo drawInfo;     /* Pre-built DrawInfo for GetScreenDrawInfo() */
    BOOL has_custom_pens;         /* TRUE if SA_Pens was provided */
    struct MinNode all_node;      /* ScreenDataList link */
    BOOL is_public;               /* pub.psn_Node is in PubScreenList */
    BOOL default_font;            /* no NewScreen.Font/SA_Font: windows draw in
                                   * the system default font */
};

/* AmigaOS 3.1 reference: a custom screen opened without SA_Pens keeps the
 * pre-V36 pens and has DRIF_NEWLOOK clear. */
static VOID _intuition_set_oldlook_pens(struct LXAPubScreenNode *entry)
{
    /* AmigaOS 3.1 (tests/probes/intuition/screens): the old look pens come
     * from the screen's DetailPen D and BlockPen B: DETAILPEN = D,
     * BLOCKPEN = B, BACKGROUNDPEN = 0, FILLTEXTPEN and BARDETAILPEN = D and
     * every other pen = B - unless B is 0, then those two groups swap. */
    struct Screen *s = entry->pub.psn_Screen;
    UWORD d = s ? s->DetailPen : 0, b = s ? s->BlockPen : 1;
    UWORD fg = b ? b : d, detail = b ? d : b;
    UWORD i;

    for (i = 0; i < NUMDRIPENS; i++)
        entry->pens[i] = fg;
    entry->pens[DETAILPEN] = d;
    entry->pens[BLOCKPEN] = b;
    entry->pens[BACKGROUNDPEN] = 0;
    entry->pens[FILLTEXTPEN] = detail;
    entry->pens[BARDETAILPEN] = detail;
    entry->pens[NUMDRIPENS] = (UWORD)~0;
    entry->drawInfo.dri_Flags &= ~DRIF_NEWLOOK;
}

#define LXA_PUB_FROM_ALL_NODE(n) \
    ((struct LXAPubScreenNode *)((UBYTE *)(n) - (ULONG)&((struct LXAPubScreenNode *)0)->all_node))

static struct IClass *_intuition_find_class(struct LXAIntuitionBase *base, CONST_STRPTR classID);
static ULONG _intuition_dispatch_method(struct IClass *cl, Object *obj, Msg msg);

/*
 * Intuition calls a GTYP_CUSTOMGADGET through the hook in its MutualExclude
 * field (a0 = hook, a2 = gadget, a1 = message); for a BOOPSI gadget that is
 * its class (AmigaOS 3.1, probe intuition/customhook).  Programs build custom
 * gadgets by hand with their own hook and no BOOPSI object header (Fish
 * JukeBox).  Returns FALSE when the gadget has no hook to call.
 */
static BOOL _custom_gadget_call(struct Gadget *gad, Msg msg, ULONG *result)
{
    typedef ULONG (*HookEntry)(register struct Hook *h __asm("a0"),
                               register Object *obj __asm("a2"),
                               register Msg msg __asm("a1"));
    struct Hook *h = (struct Hook *)gad->MutualExclude;
    ULONG r;

    if (!h)
    {
        /* gadgets lxa created without the hook: dispatch on the class */
        struct IClass *cl = OCLASS((Object *)gad);
        if (!cl)
            return FALSE;
        h = &cl->cl_Dispatcher;
    }
    if (!h->h_Entry)
        return FALSE;
    r = ((HookEntry)h->h_Entry)(h, (Object *)gad, msg);
    if (result)
        *result = r;
    return TRUE;
}
VOID _intuition_DrawImageState ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"),
                                                        register struct Image * image __asm("a1"),
                                                        register WORD leftOffset __asm("d0"),
                                                        register WORD topOffset __asm("d1"),
                                                        register ULONG state __asm("d2"),
                                                        register const struct DrawInfo * drawInfo __asm("a2"));

static struct LXAWindowState *_intuition_find_window_state(struct LXAIntuitionBase *base,
                                                           const struct Window *window)
{
    struct LXAWindowState *found = NULL;
    struct Node *node;

    if (!base || !window)
        return NULL;

    /* other tasks open and close windows */
    Forbid();
    for (node = base->WindowStateList.lh_Head; node && node->ln_Succ; node = node->ln_Succ)
    {
        struct LXAWindowState *state = (struct LXAWindowState *)node;

        if (state->window == window)
        {
            found = state;
            break;
        }
    }
    Permit();

    return found;
}

static struct Gadget *_intuition_public_gadget_list(struct Gadget *gadgets)
{
    struct LXAGadgetContext *context;

    if (!gadgets || gadgets->GadgetType != GTYP_CUSTOMGADGET)
        return gadgets;

    context = (struct LXAGadgetContext *)gadgets->SpecialInfo;
    if (!context || context->magic != LXA_GADTOOLS_CONTEXT_MAGIC)
        return gadgets;

    return gadgets->NextGadget;
}

static ULONG _intuition_get_host_window_handle(struct LXAIntuitionBase *base,
                                               const struct Window *window)
{
    struct LXAWindowState *state;

    state = _intuition_find_window_state(base, window);
    if (!state)
        return 0;

    return state->host_window_handle;
}

/* ie_Prev1Down/ie_Prev2Down of the keyboard's next event (dead keys), and those
 * of the key event being handled: IDCMP_RAWKEY's IAddress points at a copy */
static ULONG g_key_history;
static ULONG g_rawkey_prev;

/* The keyboard's events carry the last two keys pressed, releases and qualifier
 * keys carry none; repeats and qualifier keys are not remembered (AmigaOS 3.1,
 * read from IDCMP_RAWKEY with a real keyboard) */
static ULONG _intuition_note_rawkey(UWORD rawkey, UWORD qualifier)
{
    ULONG prev = g_key_history;

    if (rawkey >= 0x60)
        return 0;
    if (!(qualifier & IEQUALIFIER_REPEAT))
        g_key_history = ((ULONG)(rawkey & 0xff) << 24) | ((ULONG)(qualifier & 0xff) << 16) | (prev >> 16);
    return prev;
}

static struct LXAWindowState *_intuition_ensure_window_state(struct LXAIntuitionBase *base,
                                                             struct Window *window)
{
    struct LXAWindowState *state;

    state = _intuition_find_window_state(base, window);
    if (state)
        return state;

    state = (struct LXAWindowState *)AllocMem(sizeof(*state), MEMF_PUBLIC | MEMF_CLEAR);
    if (!state)
        return NULL;

    state->window = window;
    state->mouse_queue = DEFAULT_MOUSEQUEUE;
    state->rpt_queue = DEFAULT_RPTQUEUE;
    NEWLIST(&state->console_units);
    Forbid();
    AddTail(&base->WindowStateList, &state->node);
    Permit();

    return state;
}

/*
 * LendMenus(): when the menu button is pressed in a window that lends its
 * menu activation to another window, that other window's menu strip is used.
 */
static struct Window *_intuition_menu_window(struct LXAIntuitionBase *base, struct Window *window)
{
    struct LXAWindowState *state = _intuition_find_window_state(base, window);

    if (state && state->lend_menus_to)
        return state->lend_menus_to;
    return window;
}

static VOID _intuition_remove_window_state(struct LXAIntuitionBase *base, const struct Window *window)
{
    struct LXAWindowState *state;
    struct Node *node;

    /* nobody may keep lending menus to a window that goes away */
    Forbid();
    for (node = base->WindowStateList.lh_Head; node && node->ln_Succ; node = node->ln_Succ)
    {
        if (((struct LXAWindowState *)node)->lend_menus_to == window)
            ((struct LXAWindowState *)node)->lend_menus_to = NULL;
    }

    state = _intuition_find_window_state(base, window);
    if (state)
        Remove(&state->node);
    Permit();
    if (!state)
        return;

    CloseFont(state->font);
    if (state->console_reply_port)
    {
        _flush_idcmp_port(state->console_reply_port);
        FreeMem(state->console_reply_port, sizeof(struct MsgPort));
    }
    if (state->idle_port)
    {
        _flush_idcmp_port(state->idle_port);
        FreeMem(state->idle_port, sizeof(struct MsgPort));
    }
    FreeMem(state, sizeof(*state));
}

static LONG _intuition_set_mouse_queue_value(struct LXAIntuitionBase *base,
                                             struct Window *window,
                                             UWORD queue_length)
{
    struct LXAWindowState *state;
    LONG old_value;

    state = _intuition_find_window_state(base, window);
    if (!state)
        return -1;

    old_value = state->mouse_queue;
    state->mouse_queue = queue_length;
    return old_value;
}

/* Forward declarations for internal calls */
struct DrawInfo * _intuition_GetScreenDrawInfo(
    register struct IntuitionBase * IntuitionBase __asm("a6"),
    register struct Screen * screen __asm("a0"));
VOID _intuition_FreeScreenDrawInfo(
    register struct IntuitionBase * IntuitionBase __asm("a6"),
    register struct Screen * screen __asm("a0"),
    register struct DrawInfo * drawInfo __asm("a1"));


/* Preferences of a freshly booted AmigaOS 3.1 (reference-verified, Phase
 * 236: tests/scenarios/gallery-prefs-default.yaml); GetDefPrefs() reports
 * a 9 pixel font and a 1.5 s double-click time, GetPrefs() 8 and 1.02 s. */
static VOID _intuition_init_preferences(struct Preferences *prefs)
{
    const struct LookPointer *pointer = &LOOK->pointer[LOOK_DEFAULT_POINTER];

    if (!prefs)
        return;

    memset(prefs, 0, sizeof(*prefs));

    prefs->FontHeight = 8;
    prefs->PrinterPort = 0;
    prefs->BaudRate = 5;

    prefs->KeyRptDelay.tv_secs = 0;
    prefs->KeyRptDelay.tv_micro = 600000;
    prefs->KeyRptSpeed.tv_secs = 0;
    prefs->KeyRptSpeed.tv_micro = 50000;

    prefs->DoubleClick.tv_secs = 1;
    prefs->DoubleClick.tv_micro = 20000;

    CopyMem((APTR)pointer->data, prefs->PointerMatrix, sizeof(prefs->PointerMatrix));
    prefs->XOffset = pointer->xoffset;
    prefs->YOffset = pointer->yoffset;
    prefs->PointerTicks = 1;

    prefs->color0 = 0x0AAA;
    prefs->color1 = 0x0000;
    prefs->color2 = 0x0FFF;
    prefs->color3 = 0x068B;

    prefs->color17 = 0x0E44;
    prefs->color18 = 0x0000;
    prefs->color19 = 0x0EEC;

    prefs->ViewXOffset = 0;
    prefs->ViewYOffset = 0;
    prefs->ViewInitX = 0x0081;
    prefs->ViewInitY = 0x002C;

    prefs->EnableCLI = TRUE | (1 << 14);

    prefs->PrinterType = 0x07;
    prefs->PrintPitch = 0;
    prefs->PrintQuality = 0;
    prefs->PrintSpacing = 0;
    prefs->PrintLeftMargin = 5;
    prefs->PrintRightMargin = 75;
    prefs->PrintImage = 0;
    prefs->PrintAspect = 0;
    prefs->PrintShade = 1;
    prefs->PrintThreshold = 7;

    prefs->PaperSize = 0;
    prefs->PaperLength = 66;
    prefs->PaperType = 0;

    prefs->SerRWBits = 0;
    prefs->SerStopBuf = 0x01;
    prefs->SerParShk = 0x02;

    prefs->LaceWB = 0;
}

static struct Preferences *_intuition_copy_prefs(struct Preferences *dst,
                                                 WORD size,
                                                 const struct Preferences *src)
{
    ULONG copy_size;

    if (!dst)
        return NULL;

    if (size <= 0 || !src)
        return dst;

    copy_size = (ULONG)size;
    if (copy_size > sizeof(struct Preferences))
        copy_size = sizeof(struct Preferences);

    CopyMem((APTR)src, dst, copy_size);
    return dst;
}

static int _intuition_ascii_casecmp(const char *a, const char *b)
{
    while (*a && *b)
    {
        char ca = *a;
        char cb = *b;

        if (ca >= 'A' && ca <= 'Z')
            ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z')
            cb = (char)(cb - 'A' + 'a');

        if (ca != cb)
            return (int)((unsigned char)ca - (unsigned char)cb);

        a++;
        b++;
    }

    return (int)((unsigned char)*a - (unsigned char)*b);
}

/*
 * Screens a program opened with NewScreen.Type WBENCHSCREEN: AmigaOS 3.1
 * opens a screen of their own (640x200, type WBENCHSCREEN in Flags; probe
 * intuition/wbtype - Fish Jed).  They carry the Workbench type but are not
 * the Workbench screen.
 */
#define LXA_MAX_WBTYPE_SCREENS 8
static struct Screen *g_wbtype_screens[LXA_MAX_WBTYPE_SCREENS];

static BOOL _intuition_screen_is_wb(const struct Screen *screen)
{
    int i;
    if (!screen || (screen->Flags & SCREENTYPE) != WBENCHSCREEN)
        return FALSE;
    for (i = 0; i < LXA_MAX_WBTYPE_SCREENS; i++)
        if (g_wbtype_screens[i] == screen)
            return FALSE;
    return TRUE;
}

static const char *_intuition_pubscreen_name_for_screen(const struct Screen *screen)
{
    if (!screen)
        return "Workbench";

    if (_intuition_screen_is_wb(screen))
        return "Workbench";

    if (screen->Title && screen->Title[0] != '\0')
        return (const char *)screen->Title;

    if (screen->DefaultTitle && screen->DefaultTitle[0] != '\0')
        return (const char *)screen->DefaultTitle;

    return "Screen";
}

static struct Screen *_intuition_find_workbench_screen(struct IntuitionBase *IntuitionBase)
{
    struct Screen *screen;

    if (!IntuitionBase)
        return NULL;

    for (screen = IntuitionBase->FirstScreen; screen; screen = screen->NextScreen)
    {
        if (_intuition_screen_is_wb(screen))
            return screen;
    }

    return NULL;
}

/* per-screen record of any screen (public or not) */
/* AmigaOS 3.1 reference (tests/probes/graphics/vpextra): every screen's
 * ColorMap has a ViewPortExtra whose DisplayClip is the OSCAN_TEXT
 * rectangle of the screen's mode (reqtools sizes its requesters from it) */
static void _intuition_update_display_clip(struct Screen *screen)
{
    struct ColorMap *cm = screen->ViewPort.ColorMap;
    struct ViewPortExtra *vpe;
    struct DimensionInfo dims;

    if (!cm)
        return;
    vpe = cm->cm_vpe;
    if (!vpe)
    {
        struct TagItem tags[2];

        vpe = (struct ViewPortExtra *)GfxNew(VIEWPORT_EXTRA_TYPE);
        if (!vpe)
            return;
        tags[0].ti_Tag = VTAG_VIEWPORTEXTRA_SET;
        tags[0].ti_Data = (ULONG)vpe;
        tags[1].ti_Tag = TAG_END;
        VideoControl(cm, tags);
    }
    if (GetDisplayInfoData(NULL, (UBYTE *)&dims, sizeof(dims), DTAG_DIMS, GetVPModeID(&screen->ViewPort)))
        vpe->DisplayClip = dims.TxtOScan;
}

static struct PubScreenNode *_intuition_find_pubscreen_by_screen(struct LXAIntuitionBase *base,
                                                                  const struct Screen *screen)
{
    struct MinNode *node;

    if (!base || !screen)
        return NULL;

    for (node = base->ScreenDataList.mlh_Head; node && node->mln_Succ; node = node->mln_Succ)
    {
        struct LXAPubScreenNode *entry = LXA_PUB_FROM_ALL_NODE(node);
        if (entry->pub.psn_Screen == screen)
            return &entry->pub;
    }

    return NULL;
}

/* record of a screen that is in the public screen list */
static struct PubScreenNode *_intuition_find_public_screen(struct LXAIntuitionBase *base,
                                                           const struct Screen *screen)
{
    struct PubScreenNode *pub = _intuition_find_pubscreen_by_screen(base, screen);

    if (pub && ((struct LXAPubScreenNode *)pub)->is_public)
        return pub;
    return NULL;
}

static struct PubScreenNode *_intuition_find_pubscreen_by_name(struct LXAIntuitionBase *base,
                                                                CONST_STRPTR name)
{
    struct Node *node;

    if (!base || !name)
        return NULL;

    for (node = base->PubScreenList.lh_Head; node && node->ln_Succ; node = node->ln_Succ)
    {
        struct PubScreenNode *pub = (struct PubScreenNode *)node;
        if (pub->psn_Node.ln_Name && _intuition_ascii_casecmp(pub->psn_Node.ln_Name, (const char *)name) == 0)
            return pub;
    }

    return NULL;
}

static struct PubScreenNode *_intuition_default_pubscreen_node(struct LXAIntuitionBase *base)
{
    struct PubScreenNode *pub;
    struct Node *node;

    if (!base)
        return NULL;

    if (base->DefaultPubScreen)
    {
        pub = _intuition_find_public_screen(base, base->DefaultPubScreen);
        if (pub && !(pub->psn_Flags & PSNF_PRIVATE))
            return pub;
    }

    pub = _intuition_find_pubscreen_by_name(base, (CONST_STRPTR)"Workbench");
    if (pub && !(pub->psn_Flags & PSNF_PRIVATE))
        return pub;

    for (node = base->PubScreenList.lh_Head; node && node->ln_Succ; node = node->ln_Succ)
    {
        pub = (struct PubScreenNode *)node;
        if (!(pub->psn_Flags & PSNF_PRIVATE))
            return pub;
    }

    return NULL;
}

struct LXAPubScreenNode;
static VOID _intuition_set_oldlook_pens(struct LXAPubScreenNode *entry);

/* ------------------------------------------------------------------------
 * Preferences installed by IPrefs (Phase 236, reference-verified with
 * tests/scenarios/gallery-prefs-*.yaml)
 * ------------------------------------------------------------------------ */

static const UWORD _intuition_newlook_pens[NUMDRIPENS] = {
    0, 1, 1, 2, 1, 3, 1, 0, 2, 1, 2, 1
};

static VOID _intuition_init_iprefs(struct LXAIntuitionBase *base)
{
    /* the Workbench palette of AmigaOS 3.1: colours 0-3, the four colours
     * the Workbench puts at the end of a palette of 8 or more, and the
     * pointer colours */
    static const UBYTE rgb[11][3] = {
        { 0xaa, 0xaa, 0xaa }, { 0x00, 0x00, 0x00 }, { 0xff, 0xff, 0xff }, { 0x66, 0x88, 0xbb },
        { 0xee, 0x44, 0x44 }, { 0x55, 0xdd, 0x55 }, { 0x00, 0x44, 0xdd }, { 0xee, 0x99, 0x00 },
        { 0xee, 0x44, 0x44 }, { 0x00, 0x00, 0x00 }, { 0xee, 0xee, 0xcc }
    };
    UWORD i, c;

    for (i = 0; i < 11; i++)
        for (c = 0; c < 3; c++)
            base->PrefColors[i][c] = rgb[i][c] * 0x01010101UL;
    for (i = 0; i < NUMDRIPENS; i++)
    {
        base->Pens4[i] = _intuition_newlook_pens[i];
        base->Pens8[i] = _intuition_newlook_pens[i];
    }
    base->Pens4[NUMDRIPENS] = (UWORD)~0;
    base->Pens8[NUMDRIPENS] = (UWORD)~0;
    {
        ULONG from = emucall1(EMU_CALL_WORKBENCH_MODE, (ULONG)&base->ScreenModePrefs);

        base->HasScreenModePrefs = from != 0;
        base->ScreenModeChosen = from == 2;
    }
    base->ScreenFont = NULL;
    /* IControl defaults as written by the 3.1 IControl editor */
    base->IControlPrefs.ic_TimeOut = 50;
    base->IControlPrefs.ic_MetaDrag = IEQUALIFIER_LCOMMAND;
    base->IControlPrefs.ic_Flags = 0x1e;
    base->IControlPrefs.ic_WBtoFront = 'N';
    base->IControlPrefs.ic_FrontToBack = 'M';
    base->IControlPrefs.ic_ReqTrue = 'V';
    base->IControlPrefs.ic_ReqFalse = 'B';
}

/* one colour into a ColorMap and the host palette */
static VOID _intuition_set_screen_color(struct Screen *screen, ULONG index, const ULONG *rgb)
{
    ULONG display_handle = (ULONG)screen->ExtData;

    if (!screen->ViewPort.ColorMap || index >= (ULONG)screen->ViewPort.ColorMap->Count)
        return;
    SetRGB32CM(screen->ViewPort.ColorMap, index, rgb[0], rgb[1], rgb[2]);
    if (display_handle)
        emucall3(EMU_CALL_GFX_SET_COLOR, display_handle, index,
                 ((rgb[0] >> 8) & 0xff0000) | ((rgb[1] >> 16) & 0xff00) | (rgb[2] >> 24));
}

/* The preferences colours of a screen (AmigaOS 3.1 reference): colours 0-3
 * and the pointer colours 17-19 on every screen, whatever its depth (probe
 * intuition/screenpalette), and on the Workbench (SA_FullPalette) colours 4-7
 * as the last four colours of a palette of 8 or more. */
static VOID _intuition_apply_pref_colors(struct Screen *screen, BOOL full_palette)
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    ULONG ncolors;
    ULONG i;

    if (!screen->ViewPort.ColorMap)
        return;
    ncolors = 1UL << screen->BitMap.Depth;
    for (i = 0; i < 4; i++)
        _intuition_set_screen_color(screen, i, base->PrefColors[i]);
    if (full_palette && ncolors >= 8)
        for (i = 0; i < 4; i++)
            _intuition_set_screen_color(screen, ncolors - 4 + i, base->PrefColors[4 + i]);
    for (i = 0; i < 3; i++)
        _intuition_set_screen_color(screen, 17 + i, base->PrefColors[8 + i]);
}

static struct Screen *_intuition_find_workbench_screen(struct IntuitionBase *IntuitionBase);
static VOID _intuition_register_pubscreen(struct IntuitionBase *IntuitionBase, struct Screen *screen);
ULONG _intuition_OpenWorkBench ( register struct IntuitionBase * IntuitionBase __asm("a6"));
LONG _intuition_CloseWorkBench ( register struct IntuitionBase * IntuitionBase __asm("a6"));

/* graphics.library SetDisplayInfoData() (-750, system private) */
static ULONG _intuition_set_display_info(APTR buf, ULONG size, ULONG tagID, ULONG displayID)
{
    register ULONG d0 __asm("d0") = size;
    register ULONG d1 __asm("d1") = tagID;
    register ULONG d2 __asm("d2") = displayID;
    register APTR a0 __asm("a0") = NULL;
    register APTR a1 __asm("a1") = buf;
    register struct GfxBase *a6 __asm("a6") = GfxBase;

    __asm__ __volatile__ ("jsr -750(%%a6)"
                          : "+r" (d0), "+r" (d1), "+r" (a0), "+r" (a1)
                          : "r" (d2), "r" (a6)
                          : "cc", "memory");
    return d0;
}

static VOID _intuition_set_wb_pens(struct LXAPubScreenNode *entry, struct Screen *screen)
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    const UWORD *src = (screen->BitMap.Depth >= 3) ? base->Pens8 : base->Pens4;
    UWORD i;

    for (i = 0; i < NUMDRIPENS; i++)
        entry->pens[i] = src[i];
    entry->pens[NUMDRIPENS] = (UWORD)~0;
}

/* SetIPrefs() (-576, private): IPrefs installs the preferences that belong
 * to Intuition (lxa_iprefs.h).  The values apply to screens opened from now
 * on; the Workbench screen, if open, gets the new palette and pens at once,
 * and a new screen mode reopens it when no windows are open on it. */
ULONG _intuition_SetIPrefs ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                             register APTR data __asm("a0"),
                             register ULONG length __asm("d0"),
                             register ULONG type __asm("d1"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    struct Screen *wb = _intuition_find_workbench_screen(IntuitionBase);

    DPRINTF(LOG_DEBUG, "_intuition: SetIPrefs() data=0x%08lx length=%lu type=%lu\n",
            (ULONG)data, length, type);
    if (!data)
        return FALSE;

    switch (type)
    {
        case LXA_IPREFS_SCREENMODE:
        {
            const struct LxaIScreenModePrefs *sm = (const struct LxaIScreenModePrefs *)data;

            if (base->ScreenModeChosen)
                return TRUE;
            if (base->HasScreenModePrefs &&
                base->ScreenModePrefs.smp_DisplayID == sm->smp_DisplayID &&
                base->ScreenModePrefs.smp_Width == sm->smp_Width &&
                base->ScreenModePrefs.smp_Height == sm->smp_Height &&
                base->ScreenModePrefs.smp_Depth == sm->smp_Depth &&
                base->ScreenModePrefs.smp_Control == sm->smp_Control)
                return TRUE;
            if (wb && wb->FirstWindow)
                return FALSE;           /* cannot reset the Workbench now */
            base->ScreenModePrefs = *sm;
            base->HasScreenModePrefs = TRUE;
            if (wb && _intuition_CloseWorkBench(IntuitionBase))
                _intuition_OpenWorkBench(IntuitionBase);
            return TRUE;
        }

        case LXA_IPREFS_FONT:
        {
            const struct LxaIFontPrefs *fp = (const struct LxaIFontPrefs *)data;
            struct TextAttr ta = fp->fp_TextAttr;
            struct TextFont *font;

            ta.ta_Name = (STRPTR)fp->fp_Name;
            font = OpenFont(&ta);
            if (!font)
                return FALSE;
            if (!fp->fp_ScrFont)
            {
                /* the system default font stays open for good */
                GfxBase->DefaultFont = font;
            }
            else
            {
                if (base->ScreenFont)
                    CloseFont(base->ScreenFont);
                base->ScreenFont = font;
            }
            return TRUE;
        }

        case LXA_IPREFS_OVERSCAN:
        {
            const struct LxaIOverscanPrefs *op = (const struct LxaIOverscanPrefs *)data;
            struct DimensionInfo dims;

            if (!GetDisplayInfoData(NULL, (UBYTE *)&dims, sizeof(dims), DTAG_DIMS, op->os_DisplayID))
                return FALSE;
            dims.TxtOScan.MinX = 0;
            dims.TxtOScan.MinY = 0;
            dims.TxtOScan.MaxX = op->os_Text.x - 1;
            dims.TxtOScan.MaxY = op->os_Text.y - 1;
            dims.StdOScan = op->os_Standard;
            return _intuition_set_display_info(&dims, sizeof(dims), DTAG_DIMS,
                                               op->os_DisplayID) ? TRUE : FALSE;
        }

        case LXA_IPREFS_ICONTROL:
            CopyMem(data, &base->IControlPrefs,
                    length < sizeof(base->IControlPrefs) ? length : sizeof(base->IControlPrefs));
            return TRUE;

        case LXA_IPREFS_POINTER:
        {
            const struct LxaIPointerPrefs *pp = (const struct LxaIPointerPrefs *)data;
            struct LxaPointerImage *image = &base->Pointer.image[pp->Which ? 1 : 0], new;
            UWORD *old = image->data;

            new.x = pp->XOffset;
            new.y = pp->YOffset;
            new.xres = pp->Size;
            new.yres = pp->YSize;
            if (lxa_pointer_image(&new, pp->BitMap, pp->BytesPerRow / 2))
            {
                Forbid();
                *image = new;
                emucall2(EMU_CALL_INT_POINTER, LXA_POINTER_READ, (ULONG)image);
                image->bitmap = NULL;
                Permit();
                if (base->PointerFromPrefs[pp->Which ? 1 : 0])
                    FreeVec(old);
                base->PointerFromPrefs[pp->Which ? 1 : 0] = TRUE;
            }
            /* the AmigaOS 3.x convention for this call */
            return (ULONG)-1;
        }

        case LXA_IPREFS_PALETTE:
        {
            const struct ColorSpec *cs = (const struct ColorSpec *)data;

            for (; cs->ColorIndex != -1; cs++)
            {
                if (cs->ColorIndex < 0 || cs->ColorIndex > 10)
                    continue;
                base->PrefColors[cs->ColorIndex][0] = (ULONG)cs->Red * 0x10001UL;
                base->PrefColors[cs->ColorIndex][1] = (ULONG)cs->Green * 0x10001UL;
                base->PrefColors[cs->ColorIndex][2] = (ULONG)cs->Blue * 0x10001UL;
            }
            base->HasPalettePrefs = TRUE;
            if (wb)
                _intuition_apply_pref_colors(wb, TRUE);
            return TRUE;
        }

        case LXA_IPREFS_PENS:
        {
            const struct LxaIPenPrefs *pp = (const struct LxaIPenPrefs *)data;
            UWORD *dst = pp->Type ? base->Pens8 : base->Pens4;
            UWORD i;

            for (i = 0; i < NUMDRIPENS && pp->PenTable[i] != (UWORD)~0; i++)
                dst[i] = pp->PenTable[i];
            if (wb && ((wb->BitMap.Depth >= 3) == (pp->Type != 0)))
            {
                struct PubScreenNode *pub = _intuition_find_pubscreen_by_screen(base, wb);
                if (pub)
                    _intuition_set_wb_pens((struct LXAPubScreenNode *)pub, wb);
            }
            return TRUE;
        }

        default:
            return FALSE;
    }
}

/* colors 0-3 and 17-19 of the preferences, which SetPrefs() has changed */
static NOINLINE VOID _prefs_colors(const struct Preferences *prefs)
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    struct Screen *wb = _intuition_find_workbench_screen(IntuitionBase);
    const UWORD *color = &prefs->color17;           /* 17-19, PointerTicks, 0-3 */
    WORD i, k;

    for (i = 0; i < 8; i++)
        for (k = 0; k < 3 && i != 3; k++)
            base->PrefColors[i < 3 ? 8 + i : i - 4][k] =
                (ULONG)((color[i] >> (8 - 4 * k)) & 15) * 0x11111111UL;
    if (wb)
        _intuition_apply_pref_colors(wb, FALSE);
}

/* the default pointers are lxa's own until IPrefs brings others */
static VOID _pointer_init(struct LXAIntuitionBase *base)
{
    struct LxaPointerBase *pb = &base->Pointer;
    WORD i;

    for (i = 0; i < 2; i++)
    {
        const struct LookPointer *p = &LOOK->pointer[i];
        struct LxaPointerImage *image = &pb->image[i];

        image->data = (UWORD *)p->data;
        image->x = p->xoffset;
        image->y = p->yoffset;
        image->height = LOOK_POINTER_ROWS;
        image->words = 1;
    }
    pb->sprites[0] = (struct SimpleSprite *)&pb->sprite;
    GfxBase->SimpleSprites = pb->sprites;
    emucall2(EMU_CALL_INT_POINTER, LXA_POINTER_INIT, (ULONG)pb);
}

/* the font a screen was opened with: also Intuition's own when the program sets
 * another in the screen's RastPort (AmigaOS 3.1, probe intuition/reqfont) */
static struct TextFont *_screen_font(struct Screen *screen)
{
    const struct PubScreenNode *pub = _intuition_find_pubscreen_by_screen(
        (struct LXAIntuitionBase *)IntuitionBase, screen);

    return pub && ((const struct LXAPubScreenNode *)pub)->drawInfo.dri_Font
        ? ((const struct LXAPubScreenNode *)pub)->drawInfo.dri_Font : screen->RastPort.Font;
}

static VOID _intuition_register_pubscreen(struct IntuitionBase *IntuitionBase, struct Screen *screen)
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    struct LXAPubScreenNode *entry;
    const char *name;
    char *namebuf;
    ULONG size;
    ULONG len;

    if (!base || !screen || _intuition_find_pubscreen_by_screen(base, screen))
        return;

    name = _intuition_pubscreen_name_for_screen(screen);
    len = strlen(name);
    size = sizeof(struct LXAPubScreenNode) + len + 1;

    entry = (struct LXAPubScreenNode *)AllocMem(size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!entry)
        return;

    namebuf = (char *)(entry + 1);
    strcpy(namebuf, name);

    entry->pub.psn_Node.ln_Name = namebuf;
    entry->pub.psn_Screen = screen;
    entry->pub.psn_Flags = 0;
    entry->pub.psn_Size = (WORD)size;
    entry->pub.psn_VisitorCount = 0;
    entry->pub.psn_SigTask = NULL;
    entry->pub.psn_SigBit = 0;

    /* Initialize default pen array.  AmigaOS 3.1 reference: the Workbench
     * and every screen opened with SA_Pens get the 3D "new look" pens; a
     * custom screen without SA_Pens keeps the pre-V36 pens (DRIF_NEWLOOK
     * clear, dri_Pens 0 1 1 1 1 1 0 0 1 0 1 1). */
    entry->pens[DETAILPEN]        = 0;
    entry->pens[BLOCKPEN]         = 1;
    entry->pens[TEXTPEN]          = 1;
    entry->pens[SHINEPEN]         = 2;
    entry->pens[SHADOWPEN]        = 1;
    entry->pens[FILLPEN]          = 3;
    entry->pens[FILLTEXTPEN]      = 1;
    entry->pens[BACKGROUNDPEN]    = 0;
    entry->pens[HIGHLIGHTTEXTPEN] = 2;
    entry->pens[BARDETAILPEN]     = 1;
    entry->pens[BARBLOCKPEN]      = 2;
    entry->pens[BARTRIMPEN]       = 1;
    entry->pens[BARCONTOURPEN]    = 1;
    entry->pens[NUMDRIPENS]       = (UWORD)~0;  /* Terminator */
    entry->has_custom_pens = FALSE;

    /* Pre-build DrawInfo for GetScreenDrawInfo() */
    entry->drawInfo.dri_Version    = 2;  /* V39 compatible */
    entry->drawInfo.dri_NumPens    = 12;     /* AmigaOS 3.1 (V40) */
    entry->drawInfo.dri_Pens       = entry->pens;
    entry->drawInfo.dri_Font       = screen->RastPort.Font;
    entry->drawInfo.dri_Depth      = screen->RastPort.BitMap ? screen->RastPort.BitMap->Depth : 2;
    /* reference: 22:44 on hires screens, 44:44 on lores screens (the modes of an RTG
     * screen are no such bits) */
    entry->drawInfo.dri_Resolution.X = (screen->ViewPort.Modes & SUPERHIRES) && !lxa_rtg_is(&screen->BitMap) ? 11 :
                                       (screen->Flags & SCREENHIRES) ? 22 : 44;
    entry->drawInfo.dri_Resolution.Y = (screen->ViewPort.Modes & LACE) ? 22 : 44;
    entry->drawInfo.dri_Flags      = DRIF_NEWLOOK;
    if (!_intuition_screen_is_wb(screen))
        _intuition_set_oldlook_pens(entry);
    else
        _intuition_set_wb_pens(entry, screen);
    entry->drawInfo.dri_CheckMark  = NULL;
    entry->drawInfo.dri_AmigaKey   = NULL;

    AddTail((struct List *)&base->ScreenDataList, (struct Node *)&entry->all_node);

    /* Only the Workbench screen is public by itself; a custom screen becomes
     * public through SA_PubName (AmigaOS 3.1 reference). */
    if (_intuition_screen_is_wb(screen))
    {
        AddTail(&base->PubScreenList, &entry->pub.psn_Node);
        entry->is_public = TRUE;
    }
}

/* SA_PubName: enter the screen into the public screen list, private until
 * PubScreenStatus() makes it public. */
static VOID _intuition_publish_screen(struct LXAIntuitionBase *base, struct LXAPubScreenNode *entry)
{
    if (!base || !entry || entry->is_public)
        return;

    entry->pub.psn_Flags = PSNF_PRIVATE;
    AddTail(&base->PubScreenList, &entry->pub.psn_Node);
    entry->is_public = TRUE;
}

static VOID _intuition_unregister_pubscreen(struct IntuitionBase *IntuitionBase, struct Screen *screen)
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    struct PubScreenNode *pub;

    if (!base || !screen)
        return;

    pub = _intuition_find_pubscreen_by_screen(base, screen);
    if (!pub)
        return;

    Remove((struct Node *)&((struct LXAPubScreenNode *)pub)->all_node);
    if (((struct LXAPubScreenNode *)pub)->is_public)
        Remove(&pub->psn_Node);

    if (base->DefaultPubScreen == screen)
        base->DefaultPubScreen = NULL;

    _intuition_DisposeObject(IntuitionBase, ((struct LXAPubScreenNode *)pub)->drawInfo.dri_CheckMark);
    _intuition_DisposeObject(IntuitionBase, ((struct LXAPubScreenNode *)pub)->drawInfo.dri_AmigaKey);
    FreeMem(pub, pub->psn_Size);

    if (!base->DefaultPubScreen)
    {
        struct PubScreenNode *default_pub = _intuition_default_pubscreen_node(base);
        if (default_pub)
            base->DefaultPubScreen = default_pub->psn_Screen;
    }
}

/* A window or a lock that visits a public screen: CloseScreen() refuses until
 * the last one is gone, which the screen's task is told (AmigaOS 3.1, probe
 * intuition/winscreen) */
static void _pubscreen_visit(struct PubScreenNode *pub)
{
    if (!pub)       /* a visitor on a screen without a public name */
        return;
    Forbid();
    pub->psn_VisitorCount++;
    Permit();
}

static void _pubscreen_leave(struct PubScreenNode *pub)
{
    Forbid();
    if (pub->psn_VisitorCount > 0 && --pub->psn_VisitorCount == 0 && pub->psn_SigTask)
        Signal(pub->psn_SigTask, 1UL << pub->psn_SigBit);
    Permit();
}

/* Rootclass dispatcher */
static ULONG rootclass_dispatch(
    register struct IClass *cl __asm("a0"),
    register Object *obj __asm("a2"),
    register Msg msg __asm("a1"))
{
    switch (msg->MethodID) {
        case OM_NEW:
        {
            /* AmigaOS convention (RKRM Libraries, BOOPSI): NewObject()
             * sends OM_NEW with the *true class* in place of the object.
             * rootclass allocates the instance for the whole class chain
             * and returns the new object; subclasses initialise their data
             * after DoSuperMethod() returned it.  (MUI walks the chain from
             * that true class itself.) */
            struct IClass *true_class = (struct IClass *)obj;
            ULONG size = SIZEOF_INSTANCE(true_class);
            struct _Object *o = AllocMem(size, MEMF_PUBLIC | MEMF_CLEAR);

            (void)cl;
            if (!o)
                return 0;
            o->o_Class = true_class;
            true_class->cl_ObjectCount++;
            return (ULONG)BASEOBJECT(o);
        }

        case OM_ADDTAIL:
        {
            struct opAddTail *opat = (struct opAddTail *)msg;
            if (!opat->opat_List)
                return 0;
            AddTail(opat->opat_List, (struct Node *)&_OBJECT(obj)->o_Node);
            return 1;
        }

        case OM_REMOVE:
            Remove((struct Node *)&_OBJECT(obj)->o_Node);
            return 1;
            
        case OM_DISPOSE:
        {
            /* rootclass frees the instance that its OM_NEW allocated */
            struct _Object *o = _OBJECT(obj);
            struct IClass *true_class = o->o_Class;

            if (true_class)
            {
                if (true_class->cl_ObjectCount > 0)
                    true_class->cl_ObjectCount--;
                FreeMem(o, SIZEOF_INSTANCE(true_class));
            }
            return 0;
        }

        case OM_SET:
        case OM_GET:
        case OM_UPDATE:
        case OM_NOTIFY:
            return 0;
    }
    return 0;
}

/* Forward declarations for BOOPSI class dispatchers */
static ULONG icclass_dispatch(register struct IClass *cl __asm("a0"),
                               register Object *obj __asm("a2"),
                               register Msg msg __asm("a1"));
static ULONG modelclass_dispatch(register struct IClass *cl __asm("a0"),
                                  register Object *obj __asm("a2"),
                                  register Msg msg __asm("a1"));
static ULONG gadgetclass_dispatch(register struct IClass *cl __asm("a0"),
                                  register Object *obj __asm("a2"),
                                  register Msg msg __asm("a1"));
static ULONG buttongclass_dispatch(register struct IClass *cl __asm("a0"),
                                   register Object *obj __asm("a2"),
                                   register Msg msg __asm("a1"));
static ULONG propgclass_dispatch(register struct IClass *cl __asm("a0"),
                                 register Object *obj __asm("a2"),
                                 register Msg msg __asm("a1"));
static ULONG frbuttonclass_dispatch(register struct IClass *cl __asm("a0"),
                                    register Object *obj __asm("a2"),
                                    register Msg msg __asm("a1"));
static ULONG groupgclass_dispatch(register struct IClass *cl __asm("a0"),
                                  register Object *obj __asm("a2"),
                                  register Msg msg __asm("a1"));
static ULONG sysreqbody_dispatch(register struct IClass *cl __asm("a0"),
                                 register Object *obj __asm("a2"),
                                 register Msg msg __asm("a1"));
static void _sysreq_itext_size(struct RastPort *srp, const struct IntuiText *it, WORD *w, WORD *h);
static ULONG strgclass_dispatch(register struct IClass *cl __asm("a0"),
                                register Object *obj __asm("a2"),
                                register Msg msg __asm("a1"));

#define VERSION    40
#define REVISION   85
#define EXLIBNAME  "intuition"
#define EXLIBVER   " 40.85 (5.5.93)\r\n"

char __aligned _g_intuition_ExLibName [] = EXLIBNAME ".library";
char __aligned _g_intuition_ExLibID   [] = EXLIBNAME EXLIBVER;
char __aligned _g_intuition_Copyright [] = "(C)opyright 2022 by G. Bartsch. Licensed under the MIT License.";

char __aligned _g_intuition_VERSTRING [] = "\0$VER: " EXLIBNAME EXLIBVER;

extern struct ExecBase      *SysBase;

/* Forward declarations */
ULONG _intuition_OpenWorkBench ( register struct IntuitionBase * IntuitionBase __asm("a6"));
struct Screen * _intuition_OpenScreen ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                        register const struct NewScreen * newScreen __asm("a0"));

/* Forward declaration for internal helper */
static BOOL _post_idcmp_message(struct Window *window, ULONG class, UWORD code, 
                                 UWORD qualifier, APTR iaddress, WORD mouseX, WORD mouseY);


/*
 * Proportional gadget geometry, as AmigaOS 3.1 lays it out
 * (tests/probes/intuition/propgad.ref.out):
 *  - the container is the whole gadget box (PropInfo CWidth/CHeight);
 *  - the knob moves inside it, inset by LeftBorder/TopBorder on each side:
 *    0/0 with PROPBORDERLESS, 1/1 with PROPNEWLOOK, 4/2 otherwise;
 *  - along a free axis the knob is range * Body / MAXBODY pixels, rounded up
 *    (probe intuition/propknob; at least KNOBHMIN/KNOBVMIN, at most the range),
 *    otherwise the range;
 *  - its offset is (range - knob) * Pot / MAXPOT.
 */
struct PropLayout
{
    WORD lb, tb;        /* knob range inset */
    WORD rw, rh;        /* knob range */
    WORD kx, ky;        /* knob offset in the range */
    WORD kw, kh;        /* knob size */
};

static WORD _prop_knob_size(WORD range, UWORD body, BOOL free_axis, WORD minimum)
{
    WORD k;

    if (range <= 0)
        return 0;
    if (!free_axis)
        return range;
    k = (WORD)(((ULONG)range * (ULONG)body + MAXBODY - 1) / MAXBODY);
    if (k < minimum)
        k = minimum;
    if (k > range)
        k = range;
    return k;
}

static void _prop_layout(const struct PropInfo *pi, WORD width, WORD height, struct PropLayout *pl)
{
    if (pi->Flags & PROPBORDERLESS)
        pl->lb = pl->tb = 0;
    else if (pi->Flags & PROPNEWLOOK)
        pl->lb = pl->tb = 1;
    else
    {
        pl->lb = 4;
        pl->tb = 2;
    }
    pl->rw = width - 2 * pl->lb;
    pl->rh = height - 2 * pl->tb;
    if (pl->rw < 0)
        pl->rw = 0;
    if (pl->rh < 0)
        pl->rh = 0;
    pl->kw = _prop_knob_size(pl->rw, pi->HorizBody, (pi->Flags & FREEHORIZ) != 0, KNOBHMIN);
    pl->kh = _prop_knob_size(pl->rh, pi->VertBody, (pi->Flags & FREEVERT) != 0, KNOBVMIN);
    /* what _prop_pot() made of a position gives that position again */
    pl->kx = (WORD)(((ULONG)(pl->rw - pl->kw) * ((ULONG)pi->HorizPot + 1)) >> 16);
    pl->ky = (WORD)(((ULONG)(pl->rh - pl->kh) * ((ULONG)pi->VertPot + 1)) >> 16);
}

static struct Gadget *g_active_gadget;
static struct Requester *g_active_req;  /* the one it is in, or NULL */
static struct Window *g_active_window;
/* the gadget the select button went down on, of any type, until the button is
 * released.  An active gadget need not be held: string gadgets, and whatever
 * ActivateGadget() made active. */
static struct Gadget *g_held_gadget;
static struct Window *g_held_window;
/* the screen whose depth gadget is held, and whether the pointer is over it */
static struct Screen *g_held_screen;
static BOOL g_held_screen_in;
/* left Amiga M and N while the user drags or sizes a window: done when he lets
 * go (see _screens_put_off) */
static struct Screen *g_back_later;     /* the screen that was in front at the M */
static BOOL g_wb_later;
static BOOL g_wb_later_first;           /* N was pressed before M */
/* the select button went down where there is no window: nobody hears of its
 * release either */
static BOOL g_select_unheard;

/* GACT_ACTIVEGADGET tells programs which gadget is active, whether held by the
 * mouse or for the keyboard (AmigaOS 3.1, probe intuition/propdrag) */
static NOINLINE void _set_active_gadget(struct Gadget *gad, struct Window *window, struct Requester *req)
{
    if (g_active_gadget)
        g_active_gadget->Activation &= ~GACT_ACTIVEGADGET;
    if (gad)
        gad->Activation |= GACT_ACTIVEGADGET;
    g_active_gadget = gad;
    g_active_window = window;
    g_active_req = req;
}

/* the pot of a knob whose offset in its range is pos, of max_move at most; an
 * axis without room gets MAXPOT (AmigaOS 3.1, probe intuition/propdrag) */
static UWORD _prop_pot(WORD pos, WORD max_move)
{
    if (max_move <= 0 || pos >= max_move)
        return MAXPOT;
    return pos <= 0 ? 0 : (UWORD)(((ULONG)pos << 16) / (ULONG)max_move);
}

/* move the knob so that its corner lies at x, y of the knob range: TRUE if that
 * changed a pot.  A locked axis stays where it is.  A knob that is there keeps
 * its pots as they were set, and so does an axis that does not move, except at
 * the start of the range (AmigaOS 3.1, probe intuition/propdrag) */
static BOOL _prop_move(struct PropInfo *pi, const struct PropLayout *pl, WORD x, WORD y)
{
    UWORD h = pi->HorizPot, v = pi->VertPot;

    if (x == pl->kx && y == pl->ky)
        return FALSE;
    if (!(pi->Flags & FREEHORIZ))
        x = pl->kx;
    if (!(pi->Flags & FREEVERT))
        y = pl->ky;
    if (x != pl->kx || x <= 0)
        pi->HorizPot = _prop_pot(x, pl->rw - pl->kw);
    if (y != pl->ky || y <= 0)
        pi->VertPot = _prop_pot(y, pl->rh - pl->kh);
    return pi->HorizPot != h || pi->VertPot != v;
}

/* the knob is an image of the program's own (no AUTOKNOB): it keeps its size,
 * the pots of the free axes move it as far as that leaves room, and along a
 * locked one it stands where its LeftEdge or TopEdge says (same probe) */
static struct Image *_prop_own_knob(const struct Gadget *gad, struct PropLayout *pl)
{
    const struct PropInfo *pi = (const struct PropInfo *)gad->SpecialInfo;
    struct Image *own = (struct Image *)gad->GadgetRender;

    if ((pi->Flags & AUTOKNOB) || !own)
        return NULL;
    pl->kw = own->Width;
    pl->kh = own->Height;
    pl->kx = own->LeftEdge;
    pl->ky = own->TopEdge;
    if (pi->Flags & FREEHORIZ)
        pl->kx = pl->rw > pl->kw ? (WORD)(((ULONG)(pl->rw - pl->kw) * ((ULONG)pi->HorizPot + 1)) >> 16) : 0;
    if (pi->Flags & FREEVERT)
        pl->ky = pl->rh > pl->kh ? (WORD)(((ULONG)(pl->rh - pl->kh) * ((ULONG)pi->VertPot + 1)) >> 16) : 0;
    return own;
}

/* a click at pos beside the knob moves it by what is visible: one page of the
 * part that is not (probe intuition/proppage) */
static void _prop_page(UWORD *pot, UWORD body, WORD pos, WORD knob, WORD size)
{
    ULONG page = body < MAXBODY ? ((ULONG)body << 16) / (MAXBODY - body) : MAXPOT;

    if (pos < knob)
        *pot = page < *pot ? *pot - page : 0;
    else if (pos >= knob + size)
        *pot = page < (ULONG)(MAXPOT - *pot) ? *pot + page : MAXPOT;
}

/* SELECTDOWN at x, y of the knob range: TRUE if it hits the knob, which counts
 * as larger than drawn by the range's inset on each side; else pages */
static BOOL _prop_click(struct PropInfo *pi, const struct PropLayout *pl, WORD x, WORD y)
{
    WORD kx = pl->kx - pl->lb, ky = pl->ky - pl->tb, kw = pl->kw + 2 * pl->lb, kh = pl->kh + 2 * pl->tb;

    if (x >= kx && x < kx + kw && y >= ky && y < ky + kh)
    {
        pi->Flags |= KNOBHIT;
        return TRUE;
    }
    pi->Flags &= ~KNOBHIT;
    if (pi->Flags & FREEHORIZ)
        _prop_page(&pi->HorizPot, pi->HorizBody, x, kx, kw);
    if (pi->Flags & FREEVERT)
        _prop_page(&pi->VertPot, pi->VertBody, y, ky, kh);
    return FALSE;
}

/* the level a GadTools slider, scroller or listview knob stands at, 0 for other
 * gadgets (lxa_gadtools.c) */
extern LONG _gadtools_PropLevel(register struct Gadget *gad __asm("a0"));
extern VOID _gadtools_SnapSlider(register struct Gadget *gad __asm("a0"));

/* Forward declarations for gadget rendering helpers */
static void _complement_gadget_area(struct Window *window, struct Requester *req, struct Gadget *gad);
static void _render_gadget(struct Window *window, struct Requester *req, struct Gadget *gad);
/* what of a gadget is drawn: all of it, all but its GFLG_GADGIMAGE imagery, or
 * only the knob, where it was and where it is */
enum { GADGET_ALL, GADGET_NO_IMAGE, GADGET_KNOB };
static void _render_gadget_as(struct Window *window, struct Requester *req, struct Gadget *gad, UWORD kind);
static void _render_gadget_ex(struct Window *window, struct Requester *req, struct Gadget *gad, UWORD kind, UBYTE what);
static void _render_gadget_locked(struct Window *window, struct Requester *req, struct Gadget *gad, UWORD kind, UBYTE what);
static void _own_rastport(struct RastPort *own, const struct RastPort *rp, struct TextFont *font);
static void _render_window_user_gadgets(struct Window *window);
static void _free_window_sys_gadgets(struct Window *window);
static BOOL _is_sys_gadget(const struct Gadget *gad);
static void _render_sys_gadget(struct Window *window, struct Gadget *gad);
static void _render_requester(struct Window *window, struct Requester *req);
static void _calculate_requester_box(struct Window *window, struct Requester *req,
                                     LONG *left, LONG *top,
                                     LONG *width, LONG *height);
static void _calculate_gadget_box(struct Window *window, struct Requester *req,
                                  struct Gadget *gad,
                                  LONG *left, LONG *top,
                                  LONG *width, LONG *height);
static void _gadget_hit_box(struct Window *window, struct Requester *req, struct Gadget *gad,
                            LONG *left, LONG *top, LONG *width, LONG *height);
static struct RastPort *_gadget_rport(struct Window *window, struct Requester *req, struct Gadget *gad);
static struct Layer *_window_layer_behind(struct Window *window, struct Layer *prev);
static void _render_window_damage(struct Window *window);
static void _move_window_layers(struct Window *window, WORD dx, WORD dy);
static void _gather_window_layers(struct Window *window);

/*
 * Which of the program's gadgets are drawn.  A selected gadget is complemented
 * with every drawing, so none is drawn that 3.1 leaves alone (AmigaOS 3.1,
 * probe intuition/gadredraw): all when the window opens, for
 * RefreshWindowFrame() and, in the damaged part only, when a window is sized
 * or repaired; otherwise the ones named here.
 */
#define LXA_GADGETS_ALL     0
#define LXA_GADGETS_BORDER  1       /* in the borders: activation */
#define LXA_GADGETS_TOP     2       /* in the title bar: a new title */
static struct Window * _find_window_at_pos(struct Screen *screen, WORD x, WORD y);
static struct Gadget * _find_gadget_at_pos(struct Window *window, WORD relX, WORD relY, struct Requester **req);
static BOOL _point_in_gadget(struct Window *window, struct Requester *req, struct Gadget *gad, WORD relX, WORD relY);
static struct Menu * _find_menu_at_x(struct Window *window, WORD screenX);
static struct MenuItem * _find_item_at_pos(struct Menu *menu, WORD x, WORD y);
static struct MenuItem * _find_item_in_chain_at_pos(struct MenuItem *firstItem, WORD x, WORD y);
static void _menu_item_origin(struct Screen *screen, struct Menu *menu, WORD *ox, WORD *oy);
static BOOL _get_menu_submenu_origin(struct Window *window, struct Menu *menu,
                                     struct MenuItem *item, WORD *ox, WORD *oy);
VOID _intuition_PrintIText ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                             register struct RastPort * rp __asm("a0"),
                             register const struct IntuiText * iText __asm("a1"),
                             register WORD left __asm("d0"),
                             register WORD top __asm("d1"));
static BOOL _get_active_submenu_box(struct Window *window,
                                    WORD *submenuX,
                                    WORD *submenuY,
                                    WORD *submenuWidth,
                                    WORD *submenuHeight);
static BOOL _menu_hover_redraw_can_repaint_in_place(struct Window *window,
                                                    struct Menu *oldMenu,
                                                    struct MenuItem *oldItem);
static void _restore_menu_dropdown_area(struct Screen *screen);
static void _save_dropdown_for_menu(struct Window *window, struct Menu *menu);
static void _render_menu_bar(struct Window *window);
static void _render_screen_depth(struct Screen *screen);
VOID _intuition_ScreenDepth(register struct IntuitionBase *IntuitionBase __asm("a6"),
                            register struct Screen *screen __asm("a0"),
                            register ULONG flags __asm("d0"),
                            register APTR reserved __asm("a1"));
LONG _intuition_WBenchToFront(register struct IntuitionBase *IntuitionBase __asm("a6"));
static const UWORD *_intuition_screen_pens(struct Screen *screen);
static void _render_menu_items(struct Window *window);
static void _render_menu_items_in_place(struct Window *window);
static UWORD _find_menu_commkey(struct Menu *strip, char key);
static void _menu_check_item(struct MenuItem *chain, struct MenuItem *item, BOOL mark_toggled);
static void _menu_sync_drawn_flags(void);
static void _menu_clear_session_flags(struct Menu *strip);
static void _handle_sys_gadget_verify(struct Window *window, struct Gadget *gadget, UWORD qualifier);
static void _compute_idcmp_mouse_coords(struct Window *window, ULONG class,
                                         WORD absX, WORD absY,
                                         WORD *outX, WORD *outY);

VOID _intuition_SizeWindow(register struct IntuitionBase *IntuitionBase __asm("a6"),
                           register struct Window *window __asm("a0"),
                           register WORD dx __asm("d0"),
                           register WORD dy __asm("d1"));

/* BOOPSI custom gadget input (Phase 252, defined before _intuition_ProcessInputEvents) */
static BOOL _cg_hit(struct Window *window, struct Requester *req, struct Gadget *gad, WORD relX, WORD relY);
static BOOL _cg_goactive(struct Window *window, struct Requester *req, struct Gadget *gad,
                         struct InputEvent *ie, WORD mouseX, WORD mouseY);
static BOOL _cg_handleinput(struct InputEvent *ie, WORD mouseX, WORD mouseY);
static void _cg_timer(struct InputEvent *ie);
static VOID _cg_end(BOOL abort);
static void _cg_ginfo(struct Window *window, struct Requester *req, struct Gadget *gad, struct GadgetInfo *gi);
static void _cg_ginfo_free(struct GadgetInfo *gi);
static void _cg_tab_cycle(struct Window *window, struct Requester *req, struct Gadget *from, BOOL prev);
static struct Gadget *g_cg_gad;
static const struct timeval *g_cg_time;     /* of the timer event that it is handling, or NULL */
static struct Window *g_cg_win;
static WORD g_prop_off_x, g_prop_off_y; /* pointer to the held knob's corner, in screen pixels */

/* the pointer's place in the knob range of a prop gadget, and its layout */
static void _prop_pointer(struct Window *window, struct Requester *req, struct Gadget *gad, WORD mouseX, WORD mouseY,
                          struct PropLayout *pl, WORD *x, WORD *y)
{
    LONG l, t, w, h;

    _gadget_hit_box(window, req, gad, &l, &t, &w, &h);
    _prop_layout((struct PropInfo *)gad->SpecialInfo, (WORD)w, (WORD)h, pl);
    _prop_own_knob(gad, pl);
    *x = mouseX - (WORD)(window->LeftEdge + l + pl->lb);
    *y = mouseY - (WORD)(window->TopEdge + t + pl->tb);
}

/* SELECTDOWN on a prop gadget: TRUE if the knob is held from here on; a click
 * beside it is done at once (AmigaOS 3.1, probe intuition/propdrag) */
static BOOL _prop_select_down(struct Window *window, struct Requester *req, struct Gadget *gad, WORD mouseX, WORD mouseY)
{
    struct PropInfo *pi = (struct PropInfo *)gad->SpecialInfo;
    struct PropLayout pl;
    WORD x, y;

    if (!pi || (!(pi->Flags & AUTOKNOB) && !gad->GadgetRender))
        return TRUE;
    _prop_pointer(window, req, gad, mouseX, mouseY, &pl, &x, &y);
    g_prop_off_x = x - pl.kx;
    g_prop_off_y = y - pl.ky;
    if (_prop_click(pi, &pl, x, y))
        return TRUE;
    _gadtools_UpdateSliderLevelDisplay(gad, _gadtools_PropLevel(gad));
    return FALSE;
}

/* pointer moved while the knob of a prop gadget is held: redraw it.
 * its program hears of the moves (_post_pointer_move()) */
static void _prop_drag(struct Window *window, struct Requester *req, struct Gadget *gad, WORD mouseX, WORD mouseY)
{
    struct PropInfo *pi = (struct PropInfo *)gad->SpecialInfo;
    struct PropLayout pl;
    WORD x, y;

    if (!pi || (!(pi->Flags & AUTOKNOB) && !gad->GadgetRender))
        return;
    _prop_pointer(window, req, gad, mouseX, mouseY, &pl, &x, &y);
    if (!_prop_move(pi, &pl, x - g_prop_off_x, y - g_prop_off_y))
        return;
    _gadtools_UpdateSliderLevelDisplay(gad, _gadtools_PropLevel(gad));
    _render_gadget(window, req, gad);
}

/* where a window of that size stands on a screen of that size when it is to go to
 * pos: windows do not leave their screen (AmigaOS 3.1, probes
 * intuition/dragedges, moveedges) */
static WORD _window_edge_pos(LONG pos, LONG size, LONG screen)
{
    if (pos > screen - size)
        pos = screen - size;
    return pos < 0 ? 0 : (WORD)pos;
}

/* the size a window at pos gets that is to be size: within its limits, and not
 * over the edge of its screen (same probes) */
static WORD _window_edge_size(LONG size, WORD min, UWORD max, LONG pos, LONG screen)
{
    if (size < min)
        size = min;
    if (size > max)
        size = max;
    if (size > screen - pos)
        size = screen - pos;
    return size < 1 ? 1 : (WORD)size;
}

/* the window that hears of the pointer's moves and the select button's release:
 * the active one, wherever the pointer is (AmigaOS 3.1, probe
 * intuition/reportmouse) */
static struct Window *_pointer_window(struct IntuitionBase *IntuitionBase)
{
    return g_active_gadget && g_active_window ? g_active_window : IntuitionBase->ActiveWindow;
}

/* where the pointer was when the active window last heard of it, or would have
 * with IDCMP_MOUSEMOVE (but not without WFLG_REPORTMOUSE, probe
 * intuition/latemove); not g_told: not since it is active */
static WORD g_told_x, g_told_y;
static BOOL g_told;

/* what IDCMP_GADGETHELP told last, NULL since another window is active.  Only
 * compared, on 3.1 also with what came to the same address (probe
 * intuition/helpgroup) */
static APTR g_help_object;

static BOOL _pointer_untold(WORD mouseX, WORD mouseY)
{
    return !g_told || mouseX != g_told_x || mouseY != g_told_y;
}

/* IDCMP_MOUSEMOVE needs WFLG_REPORTMOUSE or an active gadget with
 * GACT_FOLLOWMOUSE; IAddress is the window (same probe), also for a GadTools
 * knob: GT_FilterIMsg() makes its level of them (probe gadtools/filtercode).  The
 * same goes for a console.device unit (probe console/pointer). */
static void _post_pointer_move(struct IntuitionBase *IntuitionBase, WORD mouseX, WORD mouseY, UWORD qualifier)
{
    struct Window *window = _pointer_window(IntuitionBase);
    WORD msgX, msgY;
    struct Gadget *gad = g_cg_gad ? g_cg_gad : g_active_gadget;
    BOOL follow = gad && (gad->Activation & GACT_FOLLOWMOUSE);

    if (!window)
        return;
    window->MouseX = mouseX - window->LeftEdge;
    window->MouseY = mouseY - window->TopEdge;
    if (!(window->Flags & WFLG_REPORTMOUSE) && !follow)
        return;
    g_told = TRUE;
    g_told_x = mouseX;
    g_told_y = mouseY;
    _compute_idcmp_mouse_coords(window, IDCMP_MOUSEMOVE, mouseX, mouseY, &msgX, &msgY);
    _post_idcmp_message(window, IDCMP_MOUSEMOVE, IECODE_NOBUTTON, qualifier, window, msgX, msgY);
}

static LONG g_gt_down_code;     /* GADGETDOWN code of a GadTools MX click */
static UWORD g_current_qualifier;   /* last known input qualifier (for MENUVERIFY messages) */
static BOOL g_menu_mode;
static struct Window *g_menu_window;
static struct Window *g_menu_wanted;    /* its menus will be shown as soon as the screen's layers are free */
static struct Screen *volatile g_menu_locking;  /* input.device's task is about to get the layers of this one */
static struct Layer_Info *g_menu_layers; /* held by input.device's task: menus or a frame are shown */
static struct Window *g_menu_held;      /* menu button held for a window without menus */
static BOOL g_move_kept;                /* the pointer moved while the menu button was held */
static struct Window *g_activate_later; /* ActivateWindow() while the user holds something */
static struct Menu *g_active_menu;
static struct MenuItem *g_active_item;
static struct MenuItem *g_active_subitem;
/* the menu, item and sub-item whose MIDRAWN/HIGHITEM/ISDRAWN flags this
 * session set (only valid while g_menu_mode; see _menu_sync_drawn_flags) */
static struct Menu *g_flagged_menu;
static struct MenuItem *g_flagged_item;
static struct MenuItem *g_flagged_subitem;
static BOOL g_dragging_window;
static struct Window *g_drag_window;
static WORD g_drag_start_x;
static WORD g_drag_start_y;
static BOOL g_sizing_window;
static struct Window *g_size_window;
/* the frame that shows where the window goes, see g_menu_layers */
static BOOL g_frame;
static BOOL g_frame_asked;              /* first the program answers IDCMP_SIZEVERIFY */
static WORD g_frame_x, g_frame_y;       /* the pointer, as g_drag_start_x */
static struct Rectangle g_frame_box;
static BOOL g_bar_later;                /* an input handler called ShowTitle() meanwhile */

/* The pointer goes no further than the window the user drags or sizes with it
 * (AmigaOS 3.1, probe intuition/dragedges): x and y are where the mouse wants it,
 * on the display.  Gives the window's screen, or NULL if no window is held. */
static struct Screen *_window_drag_pointer(WORD *x, WORD *y)
{
    struct Window *w = g_dragging_window ? g_drag_window : g_sizing_window ? g_size_window : NULL;
    struct Screen *s = w ? w->WScreen : NULL;
    /* with the pointer there the window is as it is now; without a frame it has
     * followed already */
    BOOL shown = g_frame || g_frame_asked;
    WORD from_x = shown ? g_drag_start_x : g_frame_x, from_y = shown ? g_drag_start_y : g_frame_y;
    LONG dx, dy;

    if (!s)
        return NULL;
    dx = *x - s->LeftEdge;
    dy = *y - s->TopEdge;
    if (g_dragging_window)
    {
        dx = from_x + _window_edge_pos(w->LeftEdge + dx - from_x, w->Width, s->Width) - w->LeftEdge;
        dy = from_y + _window_edge_pos(w->TopEdge + dy - from_y, w->Height, s->Height) - w->TopEdge;
    }
    else
    {
        dx = from_x + _window_edge_size(w->Width + dx - from_x, w->MinWidth, w->MaxWidth, w->LeftEdge, s->Width) -
             w->Width;
        dy = from_y + _window_edge_size(w->Height + dy - from_y, w->MinHeight, w->MaxHeight, w->TopEdge, s->Height) -
             w->Height;
    }
    *x = (WORD)(dx + s->LeftEdge);
    *y = (WORD)(dy + s->TopEdge);
    return s;
}

static WORD g_prev_abs_mouse_x;  /* previous absolute mouse X for IDCMP_DELTAMOVE */
static WORD g_prev_abs_mouse_y;  /* previous absolute mouse Y for IDCMP_DELTAMOVE */

/* Forward declarations for EasyRequest infrastructure */
struct Window * _intuition_BuildEasyRequestArgs ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                   register struct Window * window __asm("a0"),
                                                  register const struct EasyStruct * easyStruct __asm("a1"),
                                                  register ULONG idcmp __asm("d0"),
                                                  register const APTR args __asm("a3"));
LONG _intuition_SysReqHandler ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                register struct Window * window __asm("a0"),
                                register ULONG * idcmpFlags __asm("a1"),
                                register LONG waitInput __asm("d0"));
VOID _intuition_FreeSysRequest ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                 register struct Window * window __asm("a0"));

/* Data stored in window->UserData for cleanup by FreeSysRequest */
struct EasyReqData {
    struct Gadget *first;           /* the frbuttonclass buttons, linked */
    struct Gadget  dummy;           /* 3.1's trailing empty gadget */
    Object        *frame;           /* their frameiclass image */
    Object        *body;            /* the dummy's image: dither, frame, text */
    struct Window *win;
    const UWORD   *pens;
    WORD   ix0, iy0, ix1, iy1;      /* the window's inner box */
    WORD   box_x, box_y, box_w, box_h;  /* the recessed text frame */
    WORD   text_x, text_y;          /* text origin */
    WORD   line_h, blank_h;         /* rows of a line of text, of an empty one */
    struct IntuiText *sys_body;     /* BuildSysRequest(): the caller's body */
    APTR   text_mem;
    LONG   text_mem_size;
    APTR   gadget_text_mem;
    LONG   gadget_text_mem_size;
    APTR   itext_mem;
    LONG   itext_mem_size;
    WORD   num_gadgets;
};

/******************************************************************************
 * BOOPSI Inter-Object Communication (IC) Data Structures
 *
 * ICData is embedded in gadgetclass and icclass instances to support
 * BOOPSI notification forwarding via ICA_TARGET / ICA_MAP.
 ******************************************************************************/

struct ICData {
    Object          *ic_Target;     /* Target object for OM_UPDATE forwarding */
    struct TagItem  *ic_Mapping;    /* Tag mapping list (shared, NOT cloned) */
    ULONG            ic_LoopCounter; /* Loop prevention counter */
};

/* Instance data for propgclass (allocated as part of the BOOPSI object) */
struct PropGData {
    struct PropInfo  propinfo;       /* Embedded PropInfo structure */
    struct Image     knob;           /* GadgetRender: the knob AUTOKNOB sizes */
    UWORD            top;            /* Logical top (scrollbar) */
    UWORD            visible;        /* Logical visible (scrollbar) */
    UWORD            total;          /* Logical total (scrollbar) */
    WORD             offx, offy;     /* where the knob was grabbed */
    WORD             mx, my;         /* where the pointer was then or later */
};

/* Instance data for strgclass (allocated as part of the BOOPSI object) */
struct StrGData {
    struct StringInfo   strinfo;     /* Embedded StringInfo structure */
    struct StringExtend ext;         /* its Extension (GACT_STRINGEXTEND) */
    UBYTE              *ownbuf;      /* buffers the class allocated */
    LONG                room;        /* bytes in each of them */
    UBYTE              *ownundo;
    UBYTE              *ownwork;
    UBYTE              *workbuffer;
};

/* Instance data for modelclass (allocated as part of icclass + model extension) */
struct ModelData {
    struct MinList   memberlist;     /* List of member objects */
};

/*
 * ZipWindow zoom data — stored via window->ExtData.
 * Holds the "alternate" position/size for ZipWindow toggling,
 * and a flag indicating which state the window is currently in.
 */
struct ZoomData {
    WORD   zd_Left;         /* Alternate left edge */
    WORD   zd_Top;          /* Alternate top edge */
    WORD   zd_Width;        /* Alternate width */
    WORD   zd_Height;       /* Alternate height */
    BOOL   zd_IsZoomed;     /* TRUE if currently in zoomed (alternate) state */
};

/*
 * Access the embedded ICData for a gadgetclass object.
 * In gadgetclass, cl_InstSize = sizeof(struct ExtGadget) + sizeof(struct ICData).
 * The Gadget struct starts at offset 0 (the public obj pointer), and the
 * ICData is located immediately after it. Subclasses (propgclass, strgclass)
 * do NOT contain their own ICData — they inherit it from gadgetclass.
 */
#define GADGET_ICDATA(obj) ((struct ICData *)((UBYTE *)(obj) + sizeof(struct ExtGadget)))

/*
 * _boopsi_do_notify - Forward OM_NOTIFY/OM_UPDATE to the IC target.
 *
 * This is the heart of BOOPSI inter-object communication.
 * It clones the tag list, maps tags via ICA_MAP, and sends
 * OM_UPDATE to the target object (or IDCMP_IDCMPUPDATE to the window).
 *
 * Loop prevention: ic_LoopCounter is incremented before forwarding
 * and decremented after. If counter > 0 on entry, notification is skipped.
 */
static void _boopsi_do_notify(struct IClass *cl, Object *obj, struct ICData *ic, struct opUpdate *msg)
{
    struct TagItem *tags;
    struct TagItem *clone;
    ULONG numTags;
    
    if (!ic || !ic->ic_Target || !msg->opu_AttrList)
        return;
    
    /* Loop prevention check */
    if (ic->ic_LoopCounter > 0)
        return;
    
    ic->ic_LoopCounter++;
    
    /* Count tags for cloning */
    numTags = 0;
    tags = msg->opu_AttrList;
    while (tags->ti_Tag != TAG_END) {
        if (tags->ti_Tag == TAG_IGNORE) {
            tags++;
            continue;
        }
        if (tags->ti_Tag == TAG_SKIP) {
            tags += 1 + tags->ti_Data;
            continue;
        }
        if (tags->ti_Tag == TAG_MORE) {
            tags = (struct TagItem *)tags->ti_Data;
            continue;
        }
        numTags++;
        tags++;
    }
    
    if (numTags == 0) {
        ic->ic_LoopCounter--;
        return;
    }
    
    /* Clone the tag list */
    clone = AllocMem((numTags + 1) * sizeof(struct TagItem), MEMF_PUBLIC);
    if (!clone) {
        ic->ic_LoopCounter--;
        return;
    }
    
    {
        ULONG i = 0;
        tags = msg->opu_AttrList;
        while (tags->ti_Tag != TAG_END && i < numTags) {
            if (tags->ti_Tag == TAG_IGNORE) {
                tags++;
                continue;
            }
            if (tags->ti_Tag == TAG_SKIP) {
                tags += 1 + tags->ti_Data;
                continue;
            }
            if (tags->ti_Tag == TAG_MORE) {
                tags = (struct TagItem *)tags->ti_Data;
                continue;
            }
            clone[i].ti_Tag = tags->ti_Tag;
            clone[i].ti_Data = tags->ti_Data;
            i++;
            tags++;
        }
        clone[i].ti_Tag = TAG_END;
        clone[i].ti_Data = 0;
    }
    
    /* Apply tag mapping if we have one */
    if (ic->ic_Mapping) {
        MapTags(clone, ic->ic_Mapping, MAP_KEEP_NOT_FOUND);
    }
    
    /* Forward to target */
    if ((ULONG)ic->ic_Target == ICTARGET_IDCMP) {
        /* Send as IDCMP_IDCMPUPDATE to the window from GadgetInfo */
        struct GadgetInfo *gi = msg->opu_GInfo;
        if (gi && gi->gi_Window) {
            /* the reply of the message frees the clone */
            if (_post_idcmp_message(gi->gi_Window, IDCMP_IDCMPUPDATE, 0,
                                    msg->opu_Flags & OPUF_INTERIM ? IEQUALIFIER_REPEAT : 0, (APTR)clone, 0, 0))
            {
                ic->ic_LoopCounter--;
                return;
            }
        }
    } else {
        /* Send OM_UPDATE to target object */
        struct opUpdate update;
        update.MethodID = OM_UPDATE;
        update.opu_AttrList = clone;
        update.opu_GInfo = msg->opu_GInfo;
        update.opu_Flags = msg->opu_Flags;
        
        struct _Object *target_obj = _OBJECT(ic->ic_Target);
        if (target_obj && target_obj->o_Class) {
            _intuition_dispatch_method(target_obj->o_Class, ic->ic_Target, (Msg)&update);
        }
    }
    
    FreeMem(clone, (numTags + 1) * sizeof(struct TagItem));
    ic->ic_LoopCounter--;
}

/*
 * _boopsi_set_icdata - Process ICA_TARGET and ICA_MAP tags.
 * Returns TRUE if any IC attributes were changed.
 */
static BOOL _boopsi_set_icdata(struct ICData *ic, struct TagItem *tags)
{
    struct TagItem *tag;
    BOOL changed = FALSE;
    
    if (!ic || !tags)
        return FALSE;
    
    while ((tag = NextTagItem(&tags))) {
        switch (tag->ti_Tag) {
            case ICA_TARGET:
                ic->ic_Target = (Object *)tag->ti_Data;
                changed = TRUE;
                break;
            case ICA_MAP:
                ic->ic_Mapping = (struct TagItem *)tag->ti_Data;
                changed = TRUE;
                break;
        }
    }
    return changed;
}

/*
 * _boopsi_free_icdata - Clean up IC data (reset loop counter).
 */
static void _boopsi_free_icdata(struct ICData *ic)
{
    if (!ic) return;
    ic->ic_LoopCounter = 0;
    ic->ic_Target = NULL;
    ic->ic_Mapping = NULL;
}

/******************************************************************************
 * BOOPSI icclass dispatcher — Interconnection class
 *
 * icclass is a subclass of rootclass that adds ICA_TARGET/ICA_MAP support.
 * It is the base class for inter-object communication.
 ******************************************************************************/

static ULONG icclass_dispatch(
    register struct IClass *cl __asm("a0"),
    register Object *obj __asm("a2"),
    register Msg msg __asm("a1"))
{
    struct ICData *ic = (struct ICData *)INST_DATA(cl, obj);
    
    switch (msg->MethodID) {
        case OM_NEW: {
            /* Call superclass first (rootclass) */
            struct IClass *super = cl->cl_Super;
            if (super && super->cl_Dispatcher.h_Entry) {
                typedef ULONG (*DispatchEntry)(register struct IClass *cl __asm("a0"),
                                                register Object *obj __asm("a2"),
                                                register Msg msg __asm("a1"));
                DispatchEntry entry = (DispatchEntry)super->cl_Dispatcher.h_Entry;
                /* AmigaOS: OM_NEW is sent with the true class as the
                 * object; rootclass allocates and returns the object */
                obj = (Object *)entry(super, obj, msg);
                if (!obj)
                    return 0;
                ic = (struct ICData *)INST_DATA(cl, obj);
            }
            
            /* Initialize IC data */
            ic->ic_Target = NULL;
            ic->ic_Mapping = NULL;
            ic->ic_LoopCounter = 0;
            
            /* Process ICA_TARGET/ICA_MAP from tags */
            {
                struct opSet *ops = (struct opSet *)msg;
                _boopsi_set_icdata(ic, ops->ops_AttrList);
            }
            
            return (ULONG)obj;
        }
        
        case OM_DISPOSE:
            _boopsi_free_icdata(ic);
            /* Call superclass */
            {
                struct IClass *super = cl->cl_Super;
                if (super && super->cl_Dispatcher.h_Entry) {
                    typedef ULONG (*DispatchEntry)(register struct IClass *cl __asm("a0"),
                                                    register Object *obj __asm("a2"),
                                                    register Msg msg __asm("a1"));
                    DispatchEntry entry = (DispatchEntry)super->cl_Dispatcher.h_Entry;
                    return entry(super, obj, msg);
                }
            }
            return 0;
        
        case OM_SET: {
            struct opSet *ops = (struct opSet *)msg;
            _boopsi_set_icdata(ic, ops->ops_AttrList);
            return 0;
        }
        
        case OM_NOTIFY:
        case OM_UPDATE:
            _boopsi_do_notify(cl, obj, ic, (struct opUpdate *)msg);
            return 0;
        
        case ICM_SETLOOP:
            ic->ic_LoopCounter++;
            return 0;
        
        case ICM_CLEARLOOP:
            if (ic->ic_LoopCounter > 0)
                ic->ic_LoopCounter--;
            return 0;
        
        case ICM_CHECKLOOP:
            return (ic->ic_LoopCounter > 0) ? TRUE : FALSE;
    }
    
    /* Call superclass for unhandled methods */
    {
        struct IClass *super = cl->cl_Super;
        if (super && super->cl_Dispatcher.h_Entry) {
            typedef ULONG (*DispatchEntry)(register struct IClass *cl __asm("a0"),
                                            register Object *obj __asm("a2"),
                                            register Msg msg __asm("a1"));
            DispatchEntry entry = (DispatchEntry)super->cl_Dispatcher.h_Entry;
            return entry(super, obj, msg);
        }
    }
    
    return 0;
}

/******************************************************************************
 * BOOPSI modelclass dispatcher — Broadcast model class
 *
 * modelclass is a subclass of icclass that broadcasts OM_UPDATE to a list
 * of member objects. Each member can be added/removed via OM_ADDMEMBER/OM_REMMEMBER.
 ******************************************************************************/

static ULONG modelclass_dispatch(
    register struct IClass *cl __asm("a0"),
    register Object *obj __asm("a2"),
    register Msg msg __asm("a1"))
{
    struct ModelData *md = (struct ModelData *)INST_DATA(cl, obj);
    
    switch (msg->MethodID) {
        case OM_NEW: {
            /* Call superclass first (icclass) */
            struct IClass *super = cl->cl_Super;
            if (super && super->cl_Dispatcher.h_Entry) {
                typedef ULONG (*DispatchEntry)(register struct IClass *cl __asm("a0"),
                                                register Object *obj __asm("a2"),
                                                register Msg msg __asm("a1"));
                DispatchEntry entry = (DispatchEntry)super->cl_Dispatcher.h_Entry;
                /* AmigaOS: OM_NEW is sent with the true class as the
                 * object; rootclass allocates and returns the object */
                obj = (Object *)entry(super, obj, msg);
                if (!obj)
                    return 0;
                md = (struct ModelData *)INST_DATA(cl, obj);
            }
            
            /* Initialize member list */
            NewList((struct List *)&md->memberlist);
            
            return (ULONG)obj;
        }
        
        case OM_DISPOSE: {
            /* Dispose all members first */
            struct MinNode *node = md->memberlist.mlh_Head;
            while (node->mln_Succ) {
                struct MinNode *next = node->mln_Succ;
                /* Remove and dispose member object */
                Remove((struct Node *)node);
                {
                    struct { ULONG MethodID; } dispose_msg;
                    dispose_msg.MethodID = OM_DISPOSE;
                    Object *member = (Object *)((UBYTE *)node + sizeof(struct _Object));
                    struct _Object *mobj = _OBJECT(member);
                    if (mobj && mobj->o_Class) {
                        _intuition_dispatch_method(mobj->o_Class, member, (Msg)&dispose_msg);
                    }
                }
                node = next;
            }
            /* Call superclass */
            {
                struct IClass *super = cl->cl_Super;
                if (super && super->cl_Dispatcher.h_Entry) {
                    typedef ULONG (*DispatchEntry)(register struct IClass *cl __asm("a0"),
                                                    register Object *obj __asm("a2"),
                                                    register Msg msg __asm("a1"));
                    DispatchEntry entry = (DispatchEntry)super->cl_Dispatcher.h_Entry;
                    return entry(super, obj, msg);
                }
            }
            return 0;
        }
        
        case OM_ADDMEMBER: {
            struct opMember *opm = (struct opMember *)msg;
            if (opm->opam_Object) {
                /* Use OM_ADDTAIL to add the member's node to our list */
                struct opAddTail at;
                at.MethodID = OM_ADDTAIL;
                at.opat_List = (struct List *)&md->memberlist;
                struct _Object *mobj = _OBJECT(opm->opam_Object);
                if (mobj && mobj->o_Class) {
                    /* AmigaOS 3.1 reference: returns the OM_ADDTAIL result (1) */
                    return _intuition_dispatch_method(mobj->o_Class, opm->opam_Object, (Msg)&at);
                }
            }
            return 0;
        }
        
        case OM_REMMEMBER: {
            struct opMember *opm = (struct opMember *)msg;
            if (opm->opam_Object) {
                /* Use OM_REMOVE to remove the member's node */
                struct { ULONG MethodID; } rm;
                rm.MethodID = OM_REMOVE;
                struct _Object *mobj = _OBJECT(opm->opam_Object);
                if (mobj && mobj->o_Class) {
                    /* AmigaOS 3.1 reference: returns the OM_REMOVE result (1) */
                    return _intuition_dispatch_method(mobj->o_Class, opm->opam_Object, (Msg)&rm);
                }
            }
            return 0;
        }
        
        case OM_NOTIFY:
        case OM_UPDATE: {
            /* Broadcast to all members first */
            struct opUpdate *opu = (struct opUpdate *)msg;
            struct MinNode *node;
            
            for (node = md->memberlist.mlh_Head; node->mln_Succ; node = node->mln_Succ) {
                /* Convert MinNode back to Object:
                 * In AmigaOS, the object's _Object header contains the node,
                 * so the Object pointer is after the _Object header */
                Object *member = (Object *)((UBYTE *)node + sizeof(struct _Object));
                struct _Object *mobj = _OBJECT(member);
                if (mobj && mobj->o_Class) {
                    struct opUpdate update;
                    update.MethodID = OM_UPDATE;
                    update.opu_AttrList = opu->opu_AttrList;
                    update.opu_GInfo = opu->opu_GInfo;
                    update.opu_Flags = opu->opu_Flags;
                    _intuition_dispatch_method(mobj->o_Class, member, (Msg)&update);
                }
            }
            
            /* Then pass to superclass (icclass) for primary target */
            {
                struct IClass *super = cl->cl_Super;
                if (super && super->cl_Dispatcher.h_Entry) {
                    typedef ULONG (*DispatchEntry)(register struct IClass *cl __asm("a0"),
                                                    register Object *obj __asm("a2"),
                                                    register Msg msg __asm("a1"));
                    DispatchEntry entry = (DispatchEntry)super->cl_Dispatcher.h_Entry;
                    entry(super, obj, msg);
                }
            }
            /* AmigaOS 3.1 reference: the broadcast returns 1 */
            return 1;
        }
    }
    
    /* Call superclass for unhandled methods */
    {
        struct IClass *super = cl->cl_Super;
        if (super && super->cl_Dispatcher.h_Entry) {
            typedef ULONG (*DispatchEntry)(register struct IClass *cl __asm("a0"),
                                            register Object *obj __asm("a2"),
                                            register Msg msg __asm("a1"));
            DispatchEntry entry = (DispatchEntry)super->cl_Dispatcher.h_Entry;
            return entry(super, obj, msg);
        }
    }
    
    return 0;
}

/******************************************************************************
 * BOOPSI Gadget Class Dispatchers
 ******************************************************************************/

/*
 * Intuition's public gadget classes (Phase 252).  What OM_NEW leaves in the
 * gadget and which attributes OM_GET answers follow AmigaOS 3.1
 * (tests/probes/intuition/gclassnew); their input follows the custom gadget
 * protocol of the reference (scenario interactive-custgad_input):
 *  - every class makes an ExtGadget of type GTYP_CUSTOMGADGET with
 *    GFLG_EXTENDED; gadgetclass gives it an 80x40 box at 0,0;
 *  - buttongclass adds nothing to the tags but takes its size from GA_Image;
 *  - frbuttonclass sizes a framed label with IM_FRAMEBOX;
 *  - propgclass and strgclass embed a PropInfo/StringInfo and drive
 *    Intuition's built-in prop and string code;
 *  - groupgclass collects member gadgets that move with it.
 */

VOID _intuition_DrawBorder(register struct IntuitionBase *IntuitionBase __asm("a6"),
                           register struct RastPort *rp __asm("a0"),
                           register const struct Border *border __asm("a1"),
                           register WORD leftOffset __asm("d0"),
                           register WORD topOffset __asm("d1"));
VOID _intuition_DisposeObject(register struct IntuitionBase *IntuitionBase __asm("a6"),
                              register APTR object __asm("a0"));
APTR _intuition_NextObject(register struct IntuitionBase *IntuitionBase __asm("a6"),
                           register APTR objectPtrPtr __asm("a0"));
static VOID _string_parse_longint(struct Gadget *gad);
#define DSUPER(cl, obj, msg) _intuition_dispatch_method((cl)->cl_Super, (Object *)(obj), (Msg)(msg))

/* a disabled gadget whose image shows that itself; otherwise Intuition ghosts
 * it, but not a gadget object: that is up to its class (probe
 * intuition/imagestate) */
static BOOL _image_draws_disabled(const struct Gadget *gad)
{
    return (gad->Flags & (GFLG_DISABLED | GFLG_IMAGEDISABLE)) == (GFLG_DISABLED | GFLG_IMAGEDISABLE);
}

/* draw a gadget of one of these classes again (from GM_HANDLEINPUT etc.) */
static void _gc_redraw(struct GadgetInfo *gi, struct Gadget *gad)
{
    if (gi && gi->gi_Window)
        _render_gadget(gi->gi_Window, gi->gi_Requester, gad);
}

/* the gadget's box in its window's RastPort */
static void _gc_box(struct GadgetInfo *gi, struct Gadget *gad, LONG *l, LONG *t, LONG *w, LONG *h)
{
    *l = gad->LeftEdge;
    *t = gad->TopEdge;
    *w = gad->Width;
    *h = gad->Height;
    if (gi && gi->gi_Window)
        _calculate_gadget_box(gi->gi_Window, gi->gi_Requester, gad, l, t, w, h);
}

static BOOL _gc_inside(struct gpInput *gpi, struct Gadget *gad)
{
    LONG l, t, w, h;

    _gc_box(gpi->gpi_GInfo, gad, &l, &t, &w, &h);
    return gpi->gpi_Mouse.X >= 0 && gpi->gpi_Mouse.Y >= 0 &&
           gpi->gpi_Mouse.X < w && gpi->gpi_Mouse.Y < h;
}

/* OM_NOTIFY of an attribute, sent to the object's own class */
static void _gc_notify(Object *obj, struct GadgetInfo *gi, ULONG flags,
                       ULONG tag, ULONG data)
{
    struct TagItem attrs[3];
    struct opUpdate opu;

    /* (strgclass names itself first; probe intuition/menuclass) */
    attrs[tag != PGA_Top].ti_Tag = tag;
    attrs[tag != PGA_Top].ti_Data = data;
    attrs[tag == PGA_Top].ti_Tag = GA_ID;
    attrs[tag == PGA_Top].ti_Data = ((struct Gadget *)obj)->GadgetID;
    attrs[2].ti_Tag = TAG_END;
    attrs[2].ti_Data = 0;
    opu.MethodID = OM_NOTIFY;
    opu.opu_AttrList = attrs;
    opu.opu_GInfo = gi;
    opu.opu_Flags = flags;
    _intuition_dispatch_method(OCLASS(obj), obj, (Msg)&opu);
}

/* the label of a button gadget: a string centred in the box, an IntuiText
 * or an image at the box's corner (centred too when `centre`) */
static void _gc_draw_label(struct RastPort *rp, struct Gadget *gad, struct DrawInfo *dri,
                           LONG l, LONG t, LONG w, LONG h, BOOL centre, UWORD pen)
{
    if (!gad->GadgetText)
        return;
    switch (gad->Flags & GFLG_LABELMASK)
    {
        case GFLG_LABELSTRING:
        {
            STRPTR s = (STRPTR)gad->GadgetText;
            WORD len = (WORD)strlen((char *)s);
            WORD tw = TextLength(rp, s, len);
            SetAPen(rp, pen);
            SetDrMd(rp, JAM1);
            Move(rp, l + (w - tw) / 2, t + (h - rp->TxHeight) / 2 + rp->TxBaseline);
            Text(rp, s, len);
            break;
        }
        case GFLG_LABELIMAGE:
        {
            struct Image *im = (struct Image *)gad->GadgetText;
            if (centre)
            {
                l += (w - im->Width) / 2 - im->LeftEdge;
                t += (h - im->Height) / 2 - im->TopEdge;
            }
            _intuition_DrawImageState(IntuitionBase, rp, im, l, t,
                                      (gad->Flags & GFLG_SELECTED) ? IDS_SELECTED : IDS_NORMAL, dri);
            break;
        }
        default:
        {
            struct IntuiText *it = gad->GadgetText;
            if (centre)
            {
                struct TextFont *old = rp->Font;
                struct TextFont *tf = NULL;
                WORD tw, th;
                if (it->ITextFont)
                    tf = OpenFont(it->ITextFont);
                if (tf)
                    SetFont(rp, tf);
                tw = TextLength(rp, it->IText, (WORD)strlen((char *)it->IText));
                th = rp->TxHeight;
                if (tf)
                {
                    SetFont(rp, old);
                    CloseFont(tf);
                }
                l += (w - tw) / 2 - it->LeftEdge;
                t += (h - th) / 2 - it->TopEdge;
            }
            _intuition_PrintIText(IntuitionBase, rp, it, l, t);
            break;
        }
    }
}

/*
 * gadgetclass attributes (OM_NEW / OM_SET): the GA_* tags of
 * intuition/gadgetclass.h map onto the Gadget fields and flags.
 */
static VOID _gadgetclass_set_attrs(Object *obj, struct Gadget *gadget, struct TagItem *taglist, BOOL init)
{
    struct ExtGadget *eg = (struct ExtGadget *)gadget;
    struct TagItem *tags = taglist;
    struct TagItem *tag;

#define GC_FLAG(field, bit) do { if (tag->ti_Data) gadget->field |= (bit); else gadget->field &= ~(bit); } while (0)
    while ((tag = NextTagItem(&tags)))
    {
        switch (tag->ti_Tag)
        {
            case GA_Left:      gadget->LeftEdge = (WORD)tag->ti_Data; gadget->Flags &= ~GFLG_RELRIGHT; break;
            case GA_RelRight:  gadget->LeftEdge = (WORD)tag->ti_Data; gadget->Flags |= GFLG_RELRIGHT; break;
            case GA_Top:       gadget->TopEdge = (WORD)tag->ti_Data; gadget->Flags &= ~GFLG_RELBOTTOM; break;
            case GA_RelBottom: gadget->TopEdge = (WORD)tag->ti_Data; gadget->Flags |= GFLG_RELBOTTOM; break;
            case GA_Width:     gadget->Width = (WORD)tag->ti_Data; gadget->Flags &= ~GFLG_RELWIDTH; break;
            case GA_RelWidth:  gadget->Width = (WORD)tag->ti_Data; gadget->Flags |= GFLG_RELWIDTH; break;
            case GA_Height:    gadget->Height = (WORD)tag->ti_Data; gadget->Flags &= ~GFLG_RELHEIGHT; break;
            case GA_RelHeight: gadget->Height = (WORD)tag->ti_Data; gadget->Flags |= GFLG_RELHEIGHT; break;
            case GA_RelSpecial: GC_FLAG(Flags, GFLG_RELSPECIAL); break;
            case GA_ID:        gadget->GadgetID = (UWORD)tag->ti_Data; break;
            case GA_UserData:  gadget->UserData = (APTR)tag->ti_Data; break;
            case GA_SpecialInfo: gadget->SpecialInfo = (APTR)tag->ti_Data; break;
            case GA_Disabled:  GC_FLAG(Flags, GFLG_DISABLED); break;
            case GA_Selected:  GC_FLAG(Flags, GFLG_SELECTED); break;
            case GA_Highlight:
                gadget->Flags = (gadget->Flags & ~GFLG_GADGHIGHBITS) | ((UWORD)tag->ti_Data & GFLG_GADGHIGHBITS);
                break;
            case GA_Image:
                gadget->GadgetRender = (APTR)tag->ti_Data;
                GC_FLAG(Flags, GFLG_GADGIMAGE);
                break;
            case GA_Border:
                gadget->GadgetRender = (APTR)tag->ti_Data;
                if (tag->ti_Data)
                    gadget->Flags &= ~GFLG_GADGIMAGE;
                break;
            case GA_SelectRender:
                gadget->SelectRender = (APTR)tag->ti_Data;
                if (tag->ti_Data)
                    gadget->Flags = (gadget->Flags & ~GFLG_GADGHIGHBITS) | GFLG_GADGHIMAGE;
                break;
            case GA_IntuiText:
                gadget->GadgetText = (struct IntuiText *)tag->ti_Data;
                gadget->Flags &= ~GFLG_LABELMASK;
                break;
            case GA_Text:
                gadget->GadgetText = (struct IntuiText *)tag->ti_Data;
                gadget->Flags = (gadget->Flags & ~GFLG_LABELMASK) | GFLG_LABELSTRING;
                break;
            case GA_LabelImage:
                gadget->GadgetText = (struct IntuiText *)tag->ti_Data;
                gadget->Flags = (gadget->Flags & ~GFLG_LABELMASK) | GFLG_LABELIMAGE;
                break;
            case GA_TabCycle:  GC_FLAG(Flags, GFLG_TABCYCLE); break;
            case GA_Immediate: GC_FLAG(Activation, GACT_IMMEDIATE); break;
            case GA_RelVerify: GC_FLAG(Activation, GACT_RELVERIFY); break;
            case GA_FollowMouse: GC_FLAG(Activation, GACT_FOLLOWMOUSE); break;
            case GA_RightBorder: GC_FLAG(Activation, GACT_RIGHTBORDER); break;
            case GA_LeftBorder: GC_FLAG(Activation, GACT_LEFTBORDER); break;
            case GA_TopBorder: GC_FLAG(Activation, GACT_TOPBORDER); break;
            case GA_BottomBorder: GC_FLAG(Activation, GACT_BOTTOMBORDER); break;
            case GA_ToggleSelect: GC_FLAG(Activation, GACT_TOGGLESELECT); break;
            case GA_EndGadget: GC_FLAG(Activation, GACT_ENDGADGET); break;
            case GA_GZZGadget: GC_FLAG(GadgetType, GTYP_GZZGADGET); break;
            case GA_SysGadget: GC_FLAG(GadgetType, GTYP_SYSGADGET); break;
            case GA_SysGType:
                gadget->GadgetType = (gadget->GadgetType & ~GTYP_SYSTYPEMASK) | ((UWORD)tag->ti_Data & GTYP_SYSTYPEMASK);
                break;
            case GA_GadgetHelp:
                if (tag->ti_Data)
                    eg->MoreFlags |= GMORE_GADGETHELP;
                else
                    eg->MoreFlags &= ~GMORE_GADGETHELP;
                break;
            case GA_Bounds:
                if (tag->ti_Data)
                {
                    struct IBox *b = (struct IBox *)tag->ti_Data;
                    eg->BoundsLeftEdge = b->Left;
                    eg->BoundsTopEdge = b->Top;
                    eg->BoundsWidth = b->Width;
                    eg->BoundsHeight = b->Height;
                    eg->MoreFlags |= GMORE_BOUNDS;
                }
                break;
            case GA_Previous:
                if (init && tag->ti_Data)
                {
                    /* link the new gadget after this one (OM_NEW only) */
                    struct Gadget *prev = (struct Gadget *)tag->ti_Data;
                    gadget->NextGadget = prev->NextGadget;
                    prev->NextGadget = gadget;
                }
                break;
            default:
                continue;
        }
    }
#undef GC_FLAG
    (void)obj;
}

static ULONG gadgetclass_dispatch(
    register struct IClass *cl __asm("a0"),
    register Object *obj __asm("a2"),
    register Msg msg __asm("a1"))
{
    struct Gadget *gadget = (struct Gadget *)obj;

    switch (msg->MethodID)
    {
        case OM_NEW:
        {
            struct opSet *ops = (struct opSet *)msg;
            struct ICData *ic;
            struct TagItem *tags, *tag;

            /* AmigaOS: OM_NEW is sent with the true class as the object;
             * rootclass allocates and returns the object */
            obj = (Object *)DSUPER(cl, obj, msg);
            if (!obj)
                return 0;
            gadget = (struct Gadget *)obj;

            gadget->GadgetType = GTYP_CUSTOMGADGET;
            /* AmigaOS 3.1: MutualExclude holds the hook Intuition calls for
             * a custom gadget - the object's class (probe intuition/customhook) */
            gadget->MutualExclude = (ULONG)OCLASS(obj);
            gadget->Flags = GFLG_EXTENDED;
            gadget->Width = 80;
            gadget->Height = 40;

            ic = GADGET_ICDATA(obj);
            ic->ic_Target = NULL;
            ic->ic_Mapping = NULL;
            ic->ic_LoopCounter = 0;

            _gadgetclass_set_attrs(obj, gadget, ops->ops_AttrList, TRUE);
            tags = ops->ops_AttrList;
            while ((tag = NextTagItem(&tags)))
            {
                if (tag->ti_Tag == ICA_TARGET)
                    ic->ic_Target = (Object *)tag->ti_Data;
                else if (tag->ti_Tag == ICA_MAP)
                    ic->ic_Mapping = (struct TagItem *)tag->ti_Data;
            }
            return (ULONG)obj;
        }

        case OM_DISPOSE:
            _boopsi_free_icdata(GADGET_ICDATA(obj));
            return DSUPER(cl, obj, msg);

        case OM_SET:
        case OM_UPDATE:
        {
            struct opSet *ops = (struct opSet *)msg;

            _boopsi_set_icdata(GADGET_ICDATA(obj), ops->ops_AttrList);
            _gadgetclass_set_attrs(obj, gadget, ops->ops_AttrList, FALSE);
            /* never "draw me again", whatever changed (AmigaOS 3.1, probe
             * intuition/gadsetresult) */
            return 0;
        }

        case OM_GET:
        {
            struct opGet *opg = (struct opGet *)msg;
            /* AmigaOS 3.1 reference: gadgetclass OM_GET answers none of
             * the GA_* attributes */
            switch (opg->opg_AttrID)
            {
                case ICA_TARGET:
                    *(opg->opg_Storage) = (ULONG)GADGET_ICDATA(obj)->ic_Target;
                    return 1;
                case ICA_MAP:
                    *(opg->opg_Storage) = (ULONG)GADGET_ICDATA(obj)->ic_Mapping;
                    return 1;
                default:
                    return 0;
            }
        }

        case OM_NOTIFY:
            _boopsi_do_notify(cl, obj, GADGET_ICDATA(obj), (struct opUpdate *)msg);
            return 0;

        case ICM_SETLOOP:
            GADGET_ICDATA(obj)->ic_LoopCounter++;
            return 0;

        case ICM_CLEARLOOP:
            GADGET_ICDATA(obj)->ic_LoopCounter--;
            return 0;

        case ICM_CHECKLOOP:
            return (GADGET_ICDATA(obj)->ic_LoopCounter > 0) ? TRUE : FALSE;

        case GM_RENDER:
            return 0;

        case GM_HITTEST:
            return GMR_GADGETHIT;

        case GM_HELPTEST:
            return GMR_HELPHIT;

        case GM_GOACTIVE:
        case GM_HANDLEINPUT:
            return GMR_NOREUSE;

        case GM_GOINACTIVE:
            return 0;
    }

    return DSUPER(cl, obj, msg);
}

static ULONG _gadget_image_state(struct Window *window, struct Requester *req, struct Gadget *gad);

/* the state in which a gadget class draws its image (probe intuition/btnstate) */
static ULONG _class_image_state(struct GadgetInfo *gi, struct Gadget *gad)
{
    return _gadget_image_state(gi ? gi->gi_Window : NULL, gi ? gi->gi_Requester : NULL, gad);
}

/* OM_NOTIFY of a button, sent to the object's own class: GA_ID, negative while the
 * pointer is beside the button (probe intuition/btnheld) */
static void _button_notify(Object *obj, struct gpInput *gpi, ULONG flags)
{
    struct TagItem attrs[2];
    struct opUpdate opu;
    LONG id = ((struct Gadget *)obj)->GadgetID;

    attrs[0].ti_Tag = GA_ID;
    attrs[0].ti_Data = _gc_inside(gpi, (struct Gadget *)obj) ? id : -id;
    attrs[1].ti_Tag = TAG_END;
    attrs[1].ti_Data = 0;
    opu.MethodID = OM_NOTIFY;
    opu.opu_AttrList = attrs;
    opu.opu_GInfo = gpi->gpi_GInfo;
    opu.opu_Flags = flags;
    _intuition_dispatch_method(OCLASS(obj), obj, (Msg)&opu);
}

/*
 * buttongclass: a push (or toggle) button drawn from its image or border
 * and its label.  While it is held it tells its target at the press, with every
 * timer event and at the release, also when that is beside it; the menu button
 * does not end it (probe intuition/btnheld).  OM_NEW adds no flags of its own; the
 * box takes the size of GA_Image, whatever GA_Width and GA_Height say (probe
 * intuition/arrowgad).
 */
static ULONG buttongclass_dispatch(
    register struct IClass *cl __asm("a0"),
    register Object *obj __asm("a2"),
    register Msg msg __asm("a1"))
{
    struct Gadget *gadget = (struct Gadget *)obj;

    switch (msg->MethodID)
    {
        case OM_NEW:
        {
            struct opSet *ops = (struct opSet *)msg;
            struct Image *im;

            obj = (Object *)DSUPER(cl, obj, msg);
            if (!obj)
                return 0;
            gadget = (struct Gadget *)obj;
            im = (struct Image *)GetTagData(GA_Image, 0, ops->ops_AttrList);
            if (im)
            {
                gadget->Width = im->Width;
                gadget->Height = im->Height;
            }
            return (ULONG)obj;
        }

        case OM_SET:
        case OM_UPDATE:
        {
            struct Image *im = (struct Image *)GetTagData(GA_Image, 0, ((struct opSet *)msg)->ops_AttrList);

            DSUPER(cl, obj, msg);
            if (im)
            {
                gadget->Width = im->Width;
                gadget->Height = im->Height;
            }
            return 0;
        }

        case GM_RENDER:
        {
            struct gpRender *gpr = (struct gpRender *)msg;
            struct RastPort *rp = gpr->gpr_RPort;
            struct DrawInfo *dri = gpr->gpr_GInfo ? gpr->gpr_GInfo->gi_DrInfo : NULL;
            BOOL sel = (gadget->Flags & GFLG_SELECTED) != 0;
            LONG l, t, w, h;

            if (!rp)
                return 0;
            _gc_box(gpr->gpr_GInfo, gadget, &l, &t, &w, &h);
            if (gadget->Flags & GFLG_GADGIMAGE)
            {
                struct Image *im = (struct Image *)gadget->GadgetRender;
                ULONG state = _class_image_state(gpr->gpr_GInfo, gadget);
                if (sel && gadget->SelectRender && (gadget->Flags & GFLG_GADGHIGHBITS) == GFLG_GADGHIMAGE)
                    im = (struct Image *)gadget->SelectRender;
                if (im)
                    _intuition_DrawImageState(IntuitionBase, rp, im, l, t, state, dri);
            }
            else if (gadget->GadgetRender)
            {
                struct Border *b = (struct Border *)gadget->GadgetRender;
                if (sel && gadget->SelectRender && (gadget->Flags & GFLG_GADGHIGHBITS) == GFLG_GADGHIMAGE)
                    b = (struct Border *)gadget->SelectRender;
                _intuition_DrawBorder(IntuitionBase, rp, b, l, t);
            }
            /* AmigaOS 3.1's buttongclass draws neither its label (GA_Text,
             * GA_IntuiText) nor a complement highlight: only the image in
             * IDS_SELECTED (probe intuition/btnrender) */
            (void)w;
            (void)h;
            return 0;
        }

        case GM_GOACTIVE:
        {
            struct gpInput *gpi = (struct gpInput *)msg;

            if (!gpi->gpi_IEvent)
                return GMR_NOREUSE;
            if (gadget->Activation & GACT_TOGGLESELECT)
                gadget->Flags ^= GFLG_SELECTED;
            else
                gadget->Flags |= GFLG_SELECTED;
            _gc_redraw(gpi->gpi_GInfo, gadget);
            _button_notify(obj, gpi, OPUF_INTERIM);
            return GMR_MEACTIVE;
        }

        case GM_HANDLEINPUT:
        {
            struct gpInput *gpi = (struct gpInput *)msg;
            struct InputEvent *ie = gpi->gpi_IEvent;
            BOOL inside = _gc_inside(gpi, gadget);
            BOOL toggle = (gadget->Activation & GACT_TOGGLESELECT) != 0;

            if (ie && ie->ie_Class == IECLASS_TIMER)
                _button_notify(obj, gpi, OPUF_INTERIM);
            if (!ie || ie->ie_Class != IECLASS_RAWMOUSE)
                return GMR_MEACTIVE;
            if (ie->ie_Code == SELECTUP)
            {
                if (!toggle && (gadget->Flags & GFLG_SELECTED))
                {
                    gadget->Flags &= ~GFLG_SELECTED;
                    _gc_redraw(gpi->gpi_GInfo, gadget);
                }
                _button_notify(obj, gpi, 0);
                return inside ? GMR_NOREUSE | GMR_VERIFY : GMR_NOREUSE;
            }
            if (!toggle && ie->ie_Code == IECODE_NOBUTTON &&
                inside != ((gadget->Flags & GFLG_SELECTED) != 0))
            {
                gadget->Flags ^= GFLG_SELECTED;
                _gc_redraw(gpi->gpi_GInfo, gadget);
            }
            return GMR_MEACTIVE;
        }

        case GM_GOINACTIVE:
            if (!(gadget->Activation & GACT_TOGGLESELECT) && (gadget->Flags & GFLG_SELECTED))
            {
                gadget->Flags &= ~GFLG_SELECTED;
                _gc_redraw(((struct gpGoInactive *)msg)->gpgi_GInfo, gadget);
            }
            return 0;
    }

    return DSUPER(cl, obj, msg);
}

/*
 * frbuttonclass: a buttongclass gadget whose GA_Image is a frame around
 * its label.  With a label, OM_NEW sizes the box to the frame IM_FRAMEBOX
 * puts around the label text (whatever GA_Width/GA_Height said).
 */
struct FrButtonData
{
    struct DrawInfo *dri;
};

static void _frbutton_label_size(struct Gadget *gad, struct DrawInfo *dri, WORD *w, WORD *h)
{
    struct RastPort rp;
    struct TextFont *tf = dri ? dri->dri_Font : GfxBase->DefaultFont;

    InitRastPort(&rp);
    if (tf)
        SetFont(&rp, tf);
    *w = 0;
    *h = rp.TxHeight;
    switch (gad->Flags & GFLG_LABELMASK)
    {
        case GFLG_LABELSTRING:
            *w = TextLength(&rp, (STRPTR)gad->GadgetText, (WORD)strlen((char *)gad->GadgetText));
            break;
        case GFLG_LABELIMAGE:
            *w = ((struct Image *)gad->GadgetText)->Width;
            *h = ((struct Image *)gad->GadgetText)->Height;
            break;
        default:
        {
            struct IntuiText *it = gad->GadgetText;
            struct TextFont *itf = it->ITextFont ? OpenFont(it->ITextFont) : NULL;
            if (itf)
                SetFont(&rp, itf);
            *w = TextLength(&rp, it->IText, (WORD)strlen((char *)it->IText));
            *h = rp.TxHeight;
            if (itf)
                CloseFont(itf);
            break;
        }
    }
}

static ULONG frbuttonclass_dispatch(
    register struct IClass *cl __asm("a0"),
    register Object *obj __asm("a2"),
    register Msg msg __asm("a1"))
{
    struct Gadget *gadget = (struct Gadget *)obj;

    switch (msg->MethodID)
    {
        case OM_NEW:
        {
            struct opSet *ops = (struct opSet *)msg;
            struct FrButtonData *data;

            obj = (Object *)DSUPER(cl, obj, msg);
            if (!obj)
                return 0;
            gadget = (struct Gadget *)obj;
            data = (struct FrButtonData *)INST_DATA(cl, obj);
            data->dri = (struct DrawInfo *)GetTagData(GA_DrawInfo, 0, ops->ops_AttrList);
            if (gadget->GadgetText && (gadget->Flags & GFLG_GADGIMAGE) && gadget->GadgetRender)
            {
                struct IBox in, out;
                struct impFrameBox fb;
                WORD tw, th;

                _frbutton_label_size(gadget, data->dri, &tw, &th);
                in.Left = 0;
                in.Top = 0;
                in.Width = tw;
                in.Height = th;
                out = in;
                fb.MethodID = IM_FRAMEBOX;
                fb.imp_ContentsBox = &in;
                fb.imp_FrameBox = &out;
                fb.imp_DrInfo = data->dri;
                fb.imp_FrameFlags = 0;
                if (_intuition_dispatch_method(OCLASS((Object *)gadget->GadgetRender),
                                               (Object *)gadget->GadgetRender, (Msg)&fb))
                {
                    gadget->Width = out.Width;
                    gadget->Height = out.Height;
                }
            }
            return (ULONG)obj;
        }

        case OM_SET:
        case OM_UPDATE:
        {
            struct opSet *ops = (struct opSet *)msg;
            struct FrButtonData *data = (struct FrButtonData *)INST_DATA(cl, obj);
            struct TagItem *t = FindTagItem(GA_DrawInfo, ops->ops_AttrList);
            if (t)
                data->dri = (struct DrawInfo *)t->ti_Data;
            return DSUPER(cl, obj, msg);
        }

        case GM_RENDER:
        {
            struct gpRender *gpr = (struct gpRender *)msg;
            struct RastPort *rp = gpr->gpr_RPort;
            struct DrawInfo *dri = gpr->gpr_GInfo ? gpr->gpr_GInfo->gi_DrInfo : NULL;
            BOOL sel = (gadget->Flags & GFLG_SELECTED) != 0;
            LONG l, t, w, h;
            UWORD pen;

            if (!rp)
                return 0;
            if (!(gadget->Flags & GFLG_GADGIMAGE) || !gadget->GadgetRender)
                return DSUPER(cl, obj, msg);
            _gc_box(gpr->gpr_GInfo, gadget, &l, &t, &w, &h);
            {
                struct impDraw imd;
                struct Image *im = (struct Image *)gadget->GadgetRender;
                imd.MethodID = IM_DRAWFRAME;
                imd.imp_RPort = rp;
                imd.imp_Offset.X = (WORD)l;
                imd.imp_Offset.Y = (WORD)t;
                imd.imp_State = _class_image_state(gpr->gpr_GInfo, gadget);
                imd.imp_DrInfo = dri;
                imd.imp_Dimensions.Width = (WORD)w;
                imd.imp_Dimensions.Height = (WORD)h;
                _intuition_dispatch_method(OCLASS((Object *)im), (Object *)im, (Msg)&imd);
            }
            pen = dri ? dri->dri_Pens[sel ? FILLTEXTPEN : TEXTPEN] : 1;
            if ((gadget->Flags & GFLG_LABELMASK) == GFLG_LABELITEXT && gadget->GadgetText)
            {
                /* an IntuiText label in TEXTPEN, JAM1, whatever its own
                 * pens say (AmigaOS 3.1, probe intuition/sysreq) */
                struct Gadget copy = *gadget;
                struct IntuiText one = *gadget->GadgetText;
                one.FrontPen = (UBYTE)pen;
                one.DrawMode = JAM1;
                copy.GadgetText = &one;
                _gc_draw_label(rp, &copy, dri, l, t, w, h, TRUE, pen);
            }
            else
                _gc_draw_label(rp, gadget, dri, l, t, w, h, TRUE, pen);
            return 0;
        }
    }

    return DSUPER(cl, obj, msg);
}

/*
 * propgclass: a GTYP_CUSTOMGADGET around an embedded PropInfo (AUTOKNOB,
 * FREEVERT unless PGA_Freedom says otherwise) and an empty knob Image.
 * PGA_Top/Visible/Total set the pot and body of the free axis, PGA_HorizPot
 * and its kin do nothing (AmigaOS 3.1, probe intuition/propgheld); dragging
 * the knob reports PGA_Top through OM_NOTIFY (interim while moving).
 */
static void _propg_pots(struct PropGData *d)
{
    struct PropInfo *pi = &d->propinfo;
    UWORD pot = 0, body = MAXBODY;

    if (d->total <= d->visible)
        d->top = 0;
    else
    {
        if (d->top > d->total - d->visible)
            d->top = d->total - d->visible;
        pot = (UWORD)(((ULONG)d->top * MAXPOT) / (ULONG)(d->total - d->visible));
        body = d->visible ? (UWORD)(((ULONG)(d->visible - 1) * MAXBODY) / (ULONG)(d->total - 1)) : 0;
    }
    if (pi->Flags & FREEVERT)
    {
        pi->VertPot = pot;
        pi->VertBody = body;
    }
    else
    {
        pi->HorizPot = pot;
        pi->HorizBody = body;
    }
}

/* PGA_Top for the current pot of the free axis */
static UWORD _propg_top(struct PropGData *d)
{
    struct PropInfo *pi = &d->propinfo;
    ULONG pot = (pi->Flags & FREEVERT) ? pi->VertPot : pi->HorizPot;

    if (d->total <= d->visible)
        return 0;
    return (UWORD)((pot * (ULONG)(d->total - d->visible) + MAXPOT / 2) / MAXPOT);
}

static BOOL _propg_set(struct PropGData *d, struct TagItem *taglist, BOOL init)
{
    struct TagItem *tags = taglist, *tag;
    UWORD top = d->top, visible = d->visible, total = d->total;
    BOOL pots = FALSE;

    while ((tag = NextTagItem(&tags)))
    {
        switch (tag->ti_Tag)
        {
            case PGA_Freedom:
                d->propinfo.Flags = (d->propinfo.Flags & ~(FREEHORIZ | FREEVERT)) |
                                    ((UWORD)tag->ti_Data & (FREEHORIZ | FREEVERT));
                break;
            case PGA_Borderless:
                if (tag->ti_Data) d->propinfo.Flags |= PROPBORDERLESS;
                else d->propinfo.Flags &= ~PROPBORDERLESS;
                break;
            case PGA_NewLook:
                if (tag->ti_Data) d->propinfo.Flags |= PROPNEWLOOK;
                else d->propinfo.Flags &= ~PROPNEWLOOK;
                break;
            case PGA_Top:     d->top = (UWORD)tag->ti_Data; pots = init; break;
            case PGA_Visible: d->visible = (UWORD)tag->ti_Data; pots = init; break;
            case PGA_Total:   d->total = (UWORD)tag->ti_Data; pots = init; break;
        }
    }
    /* what the program knows already leaves a held knob where the user has it
     * (AmigaOS 3.1, probe intuition/propgheld) */
    if (!pots && top == d->top && visible == d->visible && total == d->total)
        return FALSE;
    _propg_pots(d);
    return TRUE;
}

/* render a propgclass gadget with the built-in prop gadget code; its type must
 * stay as it is, another task may draw it at the same time */
static void _propg_render(struct GadgetInfo *gi, struct Gadget *gad)
{
    if (gi && gi->gi_Window)
        _render_gadget_as(gi->gi_Window, gi->gi_Requester, gad, GTYP_PROPGADGET);
}

/* a proportional gadget that is drawn already: the knob is drawn where it is now,
 * if that is another place or it looks different.  FALSE: more than the knob is to
 * be drawn */
static BOOL _prop_knob_moved(struct Window *window, struct Requester *req, struct Gadget *gad, BOOL look)
{
    const struct PropInfo *pi = (const struct PropInfo *)gad->SpecialInfo;
    const struct Image *knob = (const struct Image *)gad->GadgetRender;
    struct PropLayout pl;
    LONG left, top, width, height;

    _calculate_gadget_box(window, req, gad, &left, &top, &width, &height);
    if (!(pi->Flags & AUTOKNOB) || !knob || knob->Width <= 0 || pi->CWidth != width || pi->CHeight != height)
        return FALSE;
    _prop_layout(pi, (WORD)width, (WORD)height, &pl);
    if (look || knob->LeftEdge != pl.kx || knob->TopEdge != pl.ky || knob->Width != pl.kw || knob->Height != pl.kh)
        _render_gadget_ex(window, req, gad, GTYP_PROPGADGET, GADGET_KNOB);
    return TRUE;
}

/* ... while it is held: only the knob (AmigaOS 3.1, probe intuition/propgborder) */
static void _propg_render_knob(struct GadgetInfo *gi, struct Gadget *gad, BOOL look)
{
    if (gi && gi->gi_Window && !_prop_knob_moved(gi->gi_Window, gi->gi_Requester, gad, look))
        _propg_render(gi, gad);
}

static ULONG propgclass_dispatch(
    register struct IClass *cl __asm("a0"),
    register Object *obj __asm("a2"),
    register Msg msg __asm("a1"))
{
    struct Gadget *gadget = (struct Gadget *)obj;
    struct PropGData *data;

    switch (msg->MethodID)
    {
        case OM_NEW:
        {
            struct opSet *ops = (struct opSet *)msg;

            obj = (Object *)DSUPER(cl, obj, msg);
            if (!obj)
                return 0;
            gadget = (struct Gadget *)obj;
            data = (struct PropGData *)INST_DATA(cl, obj);
            data->propinfo.Flags = AUTOKNOB | FREEVERT;
            data->top = 0;
            data->visible = 1;
            data->total = 1;
            gadget->SpecialInfo = &data->propinfo;
            gadget->GadgetRender = &data->knob;
            gadget->Flags |= GFLG_GADGIMAGE;
            _propg_set(data, ops->ops_AttrList, TRUE);
            return (ULONG)obj;
        }

        case OM_SET:
        case OM_UPDATE:
        {
            struct opSet *ops = (struct opSet *)msg;

            DSUPER(cl, obj, msg);
            data = (struct PropGData *)INST_DATA(cl, obj);
            /* the gadget's own imagery stays: GA_Image does not apply */
            gadget->GadgetRender = &data->knob;
            gadget->Flags |= GFLG_GADGIMAGE;
            /* no more than the knob is drawn, and only if it is elsewhere now
             * (AmigaOS 3.1, probe intuition/propgheld) */
            if (_propg_set(data, ops->ops_AttrList, FALSE) && ops->ops_GInfo && ops->ops_GInfo->gi_Window)
                _prop_knob_moved(ops->ops_GInfo->gi_Window, ops->ops_GInfo->gi_Requester, gadget, FALSE);
            return 0;
        }

        case OM_GET:
        {
            struct opGet *opg = (struct opGet *)msg;
            data = (struct PropGData *)INST_DATA(cl, obj);
            /* AmigaOS 3.1 reference: PGA_Top and PGA_Freedom are gettable,
             * PGA_Visible and PGA_Total are not */
            switch (opg->opg_AttrID)
            {
                case PGA_Top:
                    *(opg->opg_Storage) = data->top;
                    return 1;
                case PGA_Freedom:
                    *(opg->opg_Storage) = data->propinfo.Flags & (FREEHORIZ | FREEVERT);
                    return 1;
            }
            return DSUPER(cl, obj, msg);
        }

        case GM_RENDER:
            _propg_render(((struct gpRender *)msg)->gpr_GInfo, gadget);
            return 0;

        case GM_GOACTIVE:
        {
            struct gpInput *gpi = (struct gpInput *)msg;
            struct PropLayout pl;
            LONG l, t, w, h;
            WORD x, y;

            if (!gpi->gpi_IEvent)
                return GMR_NOREUSE;
            data = (struct PropGData *)INST_DATA(cl, obj);
            _gc_box(gpi->gpi_GInfo, gadget, &l, &t, &w, &h);
            _prop_layout(&data->propinfo, (WORD)w, (WORD)h, &pl);
            x = gpi->gpi_Mouse.X - pl.lb;
            y = gpi->gpi_Mouse.Y - pl.tb;
            data->offx = x - pl.kx;
            data->offy = y - pl.ky;
            data->mx = gpi->gpi_Mouse.X;
            data->my = gpi->gpi_Mouse.Y;
            if (_prop_click(&data->propinfo, &pl, x, y))
            {
                gadget->Flags |= GFLG_SELECTED;
                _propg_render(gpi->gpi_GInfo, gadget);
                return GMR_MEACTIVE;
            }
            /* a click beside the knob has moved it by a page */
            data->top = _propg_top(data);
            _propg_render(gpi->gpi_GInfo, gadget);
            _gc_notify(obj, gpi->gpi_GInfo, 0, PGA_Top, data->top);
            if (gpi->gpi_Termination)
                *gpi->gpi_Termination = data->top;
            return GMR_NOREUSE | GMR_VERIFY;
        }

        case GM_HANDLEINPUT:
        {
            struct gpInput *gpi = (struct gpInput *)msg;
            struct InputEvent *ie = gpi->gpi_IEvent;
            struct PropLayout pl;
            LONG l, t, w, h;

            data = (struct PropGData *)INST_DATA(cl, obj);
            if (!ie || ie->ie_Class != IECLASS_RAWMOUSE)
                return GMR_MEACTIVE;
            _gc_box(gpi->gpi_GInfo, gadget, &l, &t, &w, &h);
            _prop_layout(&data->propinfo, (WORD)w, (WORD)h, &pl);
            /* the button alone moves nothing (probe intuition/propgheld) */
            if ((data->mx != gpi->gpi_Mouse.X || data->my != gpi->gpi_Mouse.Y) &&
                _prop_move(&data->propinfo, &pl, gpi->gpi_Mouse.X - pl.lb - data->offx,
                           gpi->gpi_Mouse.Y - pl.tb - data->offy))
            {
                UWORD top = _propg_top(data);

                _propg_render_knob(gpi->gpi_GInfo, gadget, FALSE);
                if (top != data->top)
                {
                    data->top = top;
                    _gc_notify(obj, gpi->gpi_GInfo, OPUF_INTERIM, PGA_Top, top);
                }
            }
            data->mx = gpi->gpi_Mouse.X;
            data->my = gpi->gpi_Mouse.Y;
            if (ie->ie_Code == SELECTUP)
            {
                data->propinfo.Flags &= ~KNOBHIT;
                gadget->Flags &= ~GFLG_SELECTED;
                _propg_render_knob(gpi->gpi_GInfo, gadget, TRUE);
                _gc_notify(obj, gpi->gpi_GInfo, 0, PGA_Top, data->top);
                if (gpi->gpi_Termination)
                    *gpi->gpi_Termination = data->top;
                return GMR_NOREUSE | GMR_VERIFY;
            }
            return GMR_MEACTIVE;
        }

        case GM_GOINACTIVE:
            data = (struct PropGData *)INST_DATA(cl, obj);
            if (gadget->Flags & GFLG_SELECTED)
            {
                data->propinfo.Flags &= ~KNOBHIT;
                gadget->Flags &= ~GFLG_SELECTED;
                _propg_render(((struct gpGoInactive *)msg)->gpgi_GInfo, gadget);
            }
            return 0;
    }

    return DSUPER(cl, obj, msg);
}

/*
 * strgclass: a GTYP_CUSTOMGADGET (GACT_STRINGEXTEND) around an embedded
 * StringInfo whose buffers it allocates unless STRINGA_Buffer and
 * STRINGA_UndoBuffer give them (MaxChars defaults to 1; above 128 there is no
 * undo buffer of the class).  Rendering and editing use Intuition's built-in
 * string gadget code; Return ends the session with GADGETUP code 0.
 *
 * AmigaOS 3.1 writes a value whole whatever MaxChars is, but of a text only
 * MaxChars - 2 characters if that is 2 or more, and leaves NumChars and the
 * positions alone (probe intuition/strgnew).  3.1 also writes past the end of
 * the class's own buffer; lxa stops there.
 */
static void _strg_settext(struct StrGData *d, CONST_STRPTR s, LONG max)
{
    UBYTE *to = d->strinfo.Buffer;

    if (to == d->ownbuf && max > d->room - 1)
        max = d->room - 1;
    while (s && *s && max-- > 0)
        *to++ = *s++;
    *to = '\0';
}

static void _strg_setlong(struct StrGData *d, LONG v)
{
    char tmp[12], *p = tmp + sizeof(tmp) - 1;
    ULONG u = v < 0 ? (ULONG)-v : (ULONG)v;

    *p = '\0';
    do
    {
        *--p = (char)('0' + u % 10);
        u /= 10;
    } while (u);
    if (v < 0)
        *--p = '-';
    _strg_settext(d, (CONST_STRPTR)p, sizeof(tmp));
}

static ULONG _strg_set(struct Gadget *gad, struct StrGData *d, struct TagItem *taglist)
{
    struct StringInfo *si = &d->strinfo;
    struct TagItem *tags = taglist, *tag;
    ULONG changed = 0;

    while ((tag = NextTagItem(&tags)))
    {
        switch (tag->ti_Tag)
        {
            case STRINGA_TextVal:
                _strg_settext(d, (CONST_STRPTR)tag->ti_Data, si->MaxChars < 2 ? 0x7fffffff : si->MaxChars - 2);
                gad->Activation &= ~GACT_LONGINT;
                si->LongInt = 0;
                break;
            case STRINGA_LongVal:
                gad->Activation |= GACT_LONGINT;
                _strg_setlong(d, (LONG)tag->ti_Data);
                si->LongInt = (LONG)tag->ti_Data;
                break;
            case STRINGA_BufferPos:
                si->BufferPos = (WORD)tag->ti_Data;
                break;
            case STRINGA_DispPos:
                si->DispPos = (WORD)tag->ti_Data;
                break;
            case STRINGA_Justification:
                gad->Activation = (gad->Activation & ~(GACT_STRINGCENTER | GACT_STRINGRIGHT)) |
                                  ((UWORD)tag->ti_Data & (GACT_STRINGCENTER | GACT_STRINGRIGHT));
                break;
            case STRINGA_AltKeyMap:
                si->AltKeyMap = (struct KeyMap *)tag->ti_Data;
                break;
            case STRINGA_Font:
                d->ext.Font = (struct TextFont *)tag->ti_Data;
                break;
            case STRINGA_Pens:
                d->ext.Pens[0] = (UBYTE)tag->ti_Data;
                d->ext.Pens[1] = (UBYTE)(tag->ti_Data >> 8);
                break;
            case STRINGA_ActivePens:
                d->ext.ActivePens[0] = (UBYTE)tag->ti_Data;
                d->ext.ActivePens[1] = (UBYTE)(tag->ti_Data >> 8);
                break;
            case STRINGA_EditHook:
                d->ext.EditHook = (struct Hook *)tag->ti_Data;
                break;
            case STRINGA_EditModes:
                d->ext.InitialModes = tag->ti_Data;
                break;
            case STRINGA_ReplaceMode:
                if (tag->ti_Data) d->ext.InitialModes |= SGM_REPLACE;
                else d->ext.InitialModes &= ~SGM_REPLACE;
                break;
            case STRINGA_FixedFieldMode:
                if (tag->ti_Data) d->ext.InitialModes |= SGM_FIXEDFIELD;
                else d->ext.InitialModes &= ~SGM_FIXEDFIELD;
                break;
            case STRINGA_NoFilterMode:
                if (tag->ti_Data) d->ext.InitialModes |= SGM_NOFILTER;
                else d->ext.InitialModes &= ~SGM_NOFILTER;
                break;
            case STRINGA_ExitHelp:
                if (tag->ti_Data) d->ext.InitialModes |= SGM_EXITHELP;
                else d->ext.InitialModes &= ~SGM_EXITHELP;
                break;
            default:
                continue;
        }
        changed = 1;
    }
    /* the user is typing into it: the cursor stays inside of the new text */
    if (changed && (gad->Flags & GFLG_SELECTED))
    {
        si->NumChars = (WORD)strlen((char *)si->Buffer);
        if (si->BufferPos > si->NumChars)
            si->BufferPos = si->NumChars;
        if (si->DispPos > si->BufferPos)
            si->DispPos = si->BufferPos;
    }
    return changed;
}

/* run the built-in string gadget code on a strgclass gadget */
static void _strg_render(struct GadgetInfo *gi, struct Gadget *gad)
{
    if (gi && gi->gi_Window)
        _render_gadget_as(gi->gi_Window, gi->gi_Requester, gad, GTYP_STRGADGET);
}

static WORD _strg_pos_at(struct GadgetInfo *gi, struct Gadget *gad, WORD x)
{
    struct StringInfo *si = (struct StringInfo *)gad->SpecialInfo;

    return gi && gi->gi_Window ? _string_pos_at(gi->gi_Window, gad, x) : (WORD)strlen((char *)si->Buffer);
}

static void _strg_leave(struct IClass *cl, Object *obj, struct GadgetInfo *gi)
{
    struct Gadget *gad = (struct Gadget *)obj;
    struct StrGData *d = (struct StrGData *)INST_DATA(cl, obj);

    if (!(gad->Flags & GFLG_SELECTED))
        return;
    gad->Flags &= ~GFLG_SELECTED;
    _string_parse_longint(gad);
    _strg_render(gi, gad);
    if (gad->Activation & GACT_LONGINT)
        _gc_notify(obj, gi, 0, STRINGA_LongVal, (ULONG)d->strinfo.LongInt);
    else
        _gc_notify(obj, gi, 0, STRINGA_TextVal, (ULONG)d->strinfo.Buffer);
}

static ULONG strgclass_dispatch(
    register struct IClass *cl __asm("a0"),
    register Object *obj __asm("a2"),
    register Msg msg __asm("a1"))
{
    struct Gadget *gadget = (struct Gadget *)obj;
    struct StrGData *data;

    switch (msg->MethodID)
    {
        case OM_NEW:
        {
            struct opSet *ops = (struct opSet *)msg;
            struct StringInfo *si;
            LONG max;

            obj = (Object *)DSUPER(cl, obj, msg);
            if (!obj)
                return 0;
            gadget = (struct Gadget *)obj;
            data = (struct StrGData *)INST_DATA(cl, obj);
            si = &data->strinfo;
            max = (LONG)GetTagData(STRINGA_MaxChars, 1, ops->ops_AttrList);
            if (max < 1)
                max = 1;
            si->MaxChars = (WORD)max;
            si->Buffer = (UBYTE *)GetTagData(STRINGA_Buffer, 0, ops->ops_AttrList);
            si->UndoBuffer = (UBYTE *)GetTagData(STRINGA_UndoBuffer, 0, ops->ops_AttrList);
            data->workbuffer = (UBYTE *)GetTagData(STRINGA_WorkBuffer, 0, ops->ops_AttrList);
            data->room = max < 128 ? 128 : max + 1;
            if (!si->Buffer)
                si->Buffer = data->ownbuf = AllocVec(data->room, MEMF_PUBLIC | MEMF_CLEAR);
            if (!si->UndoBuffer && max <= 128)
                si->UndoBuffer = data->ownundo = AllocVec(data->room, MEMF_PUBLIC | MEMF_CLEAR);
            if (!data->workbuffer)
                data->workbuffer = data->ownwork = AllocVec(data->room, MEMF_PUBLIC | MEMF_CLEAR);
            if (!si->Buffer || (!si->UndoBuffer && max <= 128) || !data->workbuffer)
            {
                struct Msg_dummy { ULONG MethodID; } dm = { OM_DISPOSE };
                _intuition_dispatch_method(OCLASS(obj), obj, (Msg)&dm);
                return 0;
            }
            /* whatever the DrawInfo says (probe intuition/gadgetpens) */
            data->ext.Pens[0] = data->ext.ActivePens[0] = 1;
            data->ext.WorkBuffer = data->workbuffer;
            si->Extension = &data->ext;
            gadget->SpecialInfo = si;
            gadget->Activation |= GACT_STRINGEXTEND;
            _strg_set(gadget, data, ops->ops_AttrList);
            return (ULONG)obj;
        }

        case OM_DISPOSE:
            data = (struct StrGData *)INST_DATA(cl, obj);
            if (data->ownbuf)
                FreeVec(data->ownbuf);
            if (data->ownundo)
                FreeVec(data->ownundo);
            if (data->ownwork)
                FreeVec(data->ownwork);
            data->ownbuf = data->ownundo = data->ownwork = NULL;
            return DSUPER(cl, obj, msg);

        case OM_SET:
        case OM_UPDATE:
        {
            struct opSet *ops = (struct opSet *)msg;
            ULONG r = DSUPER(cl, obj, msg);
            data = (struct StrGData *)INST_DATA(cl, obj);
            /* nothing to refresh without a window (probe intuition/setnowindow) */
            if (_strg_set(gadget, data, ops->ops_AttrList) && ops->ops_GInfo)
            {
                r = 1;
                if (msg->MethodID == OM_UPDATE)
                    _strg_render(ops->ops_GInfo, gadget);
            }
            return r;
        }

        case OM_GET:
        {
            struct opGet *opg = (struct opGet *)msg;
            data = (struct StrGData *)INST_DATA(cl, obj);
            switch (opg->opg_AttrID)
            {
                case STRINGA_TextVal:
                    *(opg->opg_Storage) = (ULONG)data->strinfo.Buffer;
                    return 1;
                case STRINGA_LongVal:
                    *(opg->opg_Storage) = (ULONG)data->strinfo.LongInt;
                    return 1;
            }
            return DSUPER(cl, obj, msg);
        }

        case GM_RENDER:
            _strg_render(((struct gpRender *)msg)->gpr_GInfo, gadget);
            return 0;

        case GM_GOACTIVE:
        {
            struct gpInput *gpi = (struct gpInput *)msg;
            struct StringInfo *si;
            WORD len;

            data = (struct StrGData *)INST_DATA(cl, obj);
            si = &data->strinfo;
            len = (WORD)strlen((char *)si->Buffer);
            si->NumChars = len;
            if (si->UndoBuffer)
            {
                WORD i;
                for (i = 0; i < len && i < (si->UndoBuffer == data->ownundo ? data->room - 1 : si->MaxChars - 1); i++)
                    si->UndoBuffer[i] = si->Buffer[i];
                si->UndoBuffer[i] = '\0';
                si->UndoPos = si->BufferPos;
            }
            if (gpi->gpi_IEvent)
                si->BufferPos = _strg_pos_at(gpi->gpi_GInfo, gadget, gpi->gpi_Mouse.X);
            else if (si->BufferPos > len)
                si->BufferPos = len;
            gadget->Flags |= GFLG_SELECTED;
            _strg_render(gpi->gpi_GInfo, gadget);
            return GMR_MEACTIVE;
        }

        case GM_HANDLEINPUT:
        {
            struct gpInput *gpi = (struct gpInput *)msg;
            struct InputEvent *ie = gpi->gpi_IEvent;
            struct GadgetInfo *gi = gpi->gpi_GInfo;

            data = (struct StrGData *)INST_DATA(cl, obj);
            if (!ie)
                return GMR_MEACTIVE;
            /* the menu button is for the menus (probe intuition/menuclass) */
            if (ie->ie_Class == IECLASS_RAWMOUSE && (ie->ie_Code == SELECTDOWN || ie->ie_Code == MENUDOWN))
            {
                if (ie->ie_Code == MENUDOWN || !_gc_inside(gpi, gadget))
                {
                    _strg_leave(cl, obj, gi);
                    return GMR_REUSE;
                }
                data->strinfo.BufferPos = _strg_pos_at(gi, gadget, gpi->gpi_Mouse.X);
                _strg_render(gi, gadget);
                return GMR_MEACTIVE;
            }
            if (ie->ie_Class == IECLASS_RAWKEY && !(ie->ie_Code & IECODE_UP_PREFIX))
            {
                UWORD code = ie->ie_Code;
                ULONG actions = 0;

                if (code == 0x45)                       /* Esc */
                {
                    _strg_leave(cl, obj, gi);
                    return GMR_NOREUSE;
                }
                if (gi && gi->gi_Window)
                    actions = _string_gadget_edit(gadget, gi->gi_Window, gi->gi_Requester, ie, &code);
                if (actions & SGA_END)
                {
                    _strg_leave(cl, obj, gi);
                    if (gpi->gpi_Termination)
                        *gpi->gpi_Termination = code;
                    return (actions & SGA_REUSE ? GMR_REUSE : GMR_NOREUSE) | GMR_VERIFY |
                           (actions & SGA_PREVACTIVE ? GMR_PREVACTIVE :
                            actions & SGA_NEXTACTIVE ? GMR_NEXTACTIVE : 0);
                }
                if (actions & SGA_REDISPLAY)
                    _strg_render(gi, gadget);
            }
            return GMR_MEACTIVE;
        }

        case GM_GOINACTIVE:
            _strg_leave(cl, obj, ((struct gpGoInactive *)msg)->gpgi_GInfo);
            return 0;
    }

    return DSUPER(cl, obj, msg);
}

/*
 * groupgclass: a gadget that owns member gadgets (OM_ADDMEMBER).  A member
 * moves by the group's position when it is added and whenever the group
 * moves; the group's box grows to hold its members.  The group draws its
 * members and passes input on to the member under the pointer.
 */
struct GroupGData
{
    struct MinList members;
    struct Gadget *active;      /* member that has the input */
};

static void _groupg_send(struct GroupGData *d, Msg msg)
{
    Object *ostate = (Object *)d->members.mlh_Head;
    Object *member;

    while ((member = (Object *)_intuition_NextObject(IntuitionBase, &ostate)))
        _intuition_dispatch_method(OCLASS(member), member, msg);
}

/* the pointer relative to a member instead of the group */
static void _groupg_mouse(struct Gadget *group, struct Gadget *m, struct gpInput *in, struct gpInput *out)
{
    *out = *in;
    out->gpi_Mouse.X = in->gpi_Mouse.X + group->LeftEdge - m->LeftEdge;
    out->gpi_Mouse.Y = in->gpi_Mouse.Y + group->TopEdge - m->TopEdge;
}

static ULONG groupgclass_dispatch(
    register struct IClass *cl __asm("a0"),
    register Object *obj __asm("a2"),
    register Msg msg __asm("a1"))
{
    struct Gadget *gadget = (struct Gadget *)obj;
    struct GroupGData *data;

    switch (msg->MethodID)
    {
        case OM_NEW:
        {
            struct opSet *ops = (struct opSet *)msg;

            obj = (Object *)DSUPER(cl, obj, msg);
            if (!obj)
                return 0;
            gadget = (struct Gadget *)obj;
            data = (struct GroupGData *)INST_DATA(cl, obj);
            NewList((struct List *)&data->members);
            data->active = NULL;
            if (!FindTagItem(GA_Width, ops->ops_AttrList) && !FindTagItem(GA_RelWidth, ops->ops_AttrList))
                gadget->Width = 0;
            if (!FindTagItem(GA_Height, ops->ops_AttrList) && !FindTagItem(GA_RelHeight, ops->ops_AttrList))
                gadget->Height = 0;
            return (ULONG)obj;
        }

        case OM_DISPOSE:
        {
            Object *ostate, *member;
            data = (struct GroupGData *)INST_DATA(cl, obj);
            ostate = (Object *)data->members.mlh_Head;
            while ((member = (Object *)_intuition_NextObject(IntuitionBase, &ostate)))
            {
                struct Msg_dummy { ULONG MethodID; } m = { OM_REMOVE };
                _intuition_dispatch_method(OCLASS(member), member, (Msg)&m);
                _intuition_DisposeObject(IntuitionBase, member);
            }
            return DSUPER(cl, obj, msg);
        }

        case OM_ADDMEMBER:
        {
            struct opMember *opm = (struct opMember *)msg;
            struct Gadget *m = (struct Gadget *)opm->opam_Object;
            struct { ULONG MethodID; struct List *list; } add;
            WORD r, b;

            if (!m)
                return 0;
            data = (struct GroupGData *)INST_DATA(cl, obj);
            m->LeftEdge += gadget->LeftEdge;
            m->TopEdge += gadget->TopEdge;
            add.MethodID = OM_ADDTAIL;
            add.list = (struct List *)&data->members;
            _intuition_dispatch_method(OCLASS((Object *)m), (Object *)m, (Msg)&add);
            r = m->LeftEdge + m->Width - gadget->LeftEdge;
            b = m->TopEdge + m->Height - gadget->TopEdge;
            if (r > gadget->Width)
                gadget->Width = r;
            if (b > gadget->Height)
                gadget->Height = b;
            return 1;
        }

        case OM_REMMEMBER:
        {
            struct opMember *opm = (struct opMember *)msg;
            struct Msg_dummy { ULONG MethodID; } m = { OM_REMOVE };
            data = (struct GroupGData *)INST_DATA(cl, obj);
            if (!opm->opam_Object)
                return 0;
            if (data->active == (struct Gadget *)opm->opam_Object)
                data->active = NULL;
            return _intuition_dispatch_method(OCLASS(opm->opam_Object), opm->opam_Object, (Msg)&m);
        }

        case OM_SET:
        case OM_UPDATE:
        {
            WORD ox = gadget->LeftEdge, oy = gadget->TopEdge;
            ULONG r = DSUPER(cl, obj, msg);
            WORD dx = gadget->LeftEdge - ox, dy = gadget->TopEdge - oy;

            if (dx || dy)
            {
                Object *ostate, *member;
                data = (struct GroupGData *)INST_DATA(cl, obj);
                ostate = (Object *)data->members.mlh_Head;
                while ((member = (Object *)_intuition_NextObject(IntuitionBase, &ostate)))
                {
                    ((struct Gadget *)member)->LeftEdge += dx;
                    ((struct Gadget *)member)->TopEdge += dy;
                }
            }
            return r;
        }

        case GM_RENDER:
            data = (struct GroupGData *)INST_DATA(cl, obj);
            _groupg_send(data, msg);
            return 0;

        case GM_HITTEST:
        {
            struct gpHitTest *ht = (struct gpHitTest *)msg;
            Object *ostate, *member;
            data = (struct GroupGData *)INST_DATA(cl, obj);
            ostate = (Object *)data->members.mlh_Head;
            while ((member = (Object *)_intuition_NextObject(IntuitionBase, &ostate)))
            {
                struct Gadget *m = (struct Gadget *)member;
                struct gpHitTest mht = *ht;
                mht.gpht_Mouse.X = ht->gpht_Mouse.X + gadget->LeftEdge - m->LeftEdge;
                mht.gpht_Mouse.Y = ht->gpht_Mouse.Y + gadget->TopEdge - m->TopEdge;
                if (mht.gpht_Mouse.X < 0 || mht.gpht_Mouse.Y < 0 ||
                    mht.gpht_Mouse.X >= m->Width || mht.gpht_Mouse.Y >= m->Height ||
                    (m->Flags & GFLG_DISABLED))
                    continue;
                if (_intuition_dispatch_method(OCLASS(member), member, (Msg)&mht) == GMR_GADGETHIT)
                {
                    data->active = m;
                    return GMR_GADGETHIT;
                }
            }
            data->active = NULL;
            return 0;
        }

        case GM_GOACTIVE:
        case GM_HANDLEINPUT:
        {
            struct gpInput mi;
            ULONG r;
            data = (struct GroupGData *)INST_DATA(cl, obj);
            if (!data->active)
                return GMR_NOREUSE;
            _groupg_mouse(gadget, data->active, (struct gpInput *)msg, &mi);
            r = _intuition_dispatch_method(OCLASS((Object *)data->active), (Object *)data->active, (Msg)&mi);
            if (r & (GMR_NOREUSE | GMR_REUSE | GMR_NEXTACTIVE | GMR_PREVACTIVE))
            {
                struct gpGoInactive gi;
                gi.MethodID = GM_GOINACTIVE;
                gi.gpgi_GInfo = mi.gpi_GInfo;
                gi.gpgi_Abort = 0;
                _intuition_dispatch_method(OCLASS((Object *)data->active), (Object *)data->active, (Msg)&gi);
                data->active = NULL;
            }
            return r;
        }

        case GM_GOINACTIVE:
            data = (struct GroupGData *)INST_DATA(cl, obj);
            if (data->active)
            {
                _intuition_dispatch_method(OCLASS((Object *)data->active), (Object *)data->active, msg);
                data->active = NULL;
            }
            return 0;
    }

    return DSUPER(cl, obj, msg);
}

// libBase: IntuitionBase
// baseType: struct IntuitionBase *
// libname: intuition.library

/* a public class of intuition.library (in the ClassList) */
static struct IClass *_intuition_make_public_class(struct LXAIntuitionBase *base, const char *name,
                                                   struct IClass *super, ULONG (*dispatch)(),
                                                   ULONG instsize)
{
    struct IClass *cl;
    struct LXAClassNode *node;
    UBYTE *id;

    if (!super)
        return NULL;
    cl = AllocMem(sizeof(struct IClass) + strlen(name) + 1, MEMF_PUBLIC | MEMF_CLEAR);
    if (!cl)
        return NULL;
    id = (UBYTE *)(cl + 1);
    strcpy((char *)id, name);
    cl->cl_ID = (ClassID)id;
    cl->cl_Super = super;
    cl->cl_Dispatcher.h_Entry = dispatch;
    cl->cl_InstOffset = super->cl_InstOffset + super->cl_InstSize;
    cl->cl_InstSize = instsize;
    super->cl_SubclassCount++;
    node = AllocMem(sizeof(struct LXAClassNode), MEMF_PUBLIC | MEMF_CLEAR);
    if (node)
    {
        node->class_ptr = cl;
        node->node.ln_Type = NT_UNKNOWN;
        node->node.ln_Name = (char *)id;
        AddTail(&base->ClassList, &node->node);
        cl->cl_Flags |= CLF_INLIST;
    }
    return cl;
}

struct IntuitionBase * __g_lxa_intuition_InitLib    ( register struct IntuitionBase *intuitionb    __asm("d0"),
                                                      register BPTR               seglist __asm("a0"),
                                                      register struct ExecBase   *sysb    __asm("a6"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)intuitionb;
    DPRINTF (LOG_DEBUG, "_intuition: InitLib() called.\n");

    _intuition_reset_runtime_state();

    /* Initialize ClassList (NewList inline) */
    NewList(&base->ClassList);
    NewList(&base->PubScreenList);
    NewList((struct List *)&base->ScreenDataList);
    NewList(&base->WindowStateList);
    base->DefaultPubScreen = NULL;
    _intuition_init_preferences(&base->ActivePrefs);
    _pointer_init(base);
    base->DefaultPrefs = base->ActivePrefs;
    base->DefaultPrefs.FontHeight = 9;
    base->DefaultPrefs.DoubleClick.tv_secs = 1;
    base->DefaultPrefs.DoubleClick.tv_micro = 500000;
    base->EditHook = NULL;
    _intuition_init_iprefs(base);

    /* Intuition's View is the one on display: the monitor's default view
     * position, sprites and extended modes (AmigaOS 3.1 on the reference,
     * probe exec/machine: GfxBase->ActiView Modes 0x5000, offsets 129,44) */
    intuitionb->ViewLord.DxOffset = 129;
    intuitionb->ViewLord.DyOffset = 44;
    intuitionb->ViewLord.Modes = SPRITES | EXTENDED_MODE;
    GfxBase->ActiView = &intuitionb->ViewLord;

    /* Create rootclass */
    struct IClass *root = AllocMem(sizeof(struct IClass) + sizeof("rootclass"), MEMF_PUBLIC | MEMF_CLEAR);
    if (root) {
        UBYTE *id = (UBYTE *)(root + 1);
        strcpy((char *)id, "rootclass");
        
        root->cl_ID = (ClassID)id;
        root->cl_Dispatcher.h_Entry = (ULONG (*)())rootclass_dispatch;
        root->cl_Dispatcher.h_Data = NULL;
        root->cl_Dispatcher.h_SubEntry = NULL; 
        root->cl_Reserved = 0;
        root->cl_InstOffset = 0;
        root->cl_InstSize = 0;
        
        /* Add to ClassList so it can be found */
        {
            struct LXAClassNode *node = AllocMem(sizeof(struct LXAClassNode), MEMF_PUBLIC | MEMF_CLEAR);
            if (node) {
                node->class_ptr = root;
                node->node.ln_Type = NT_UNKNOWN;
                node->node.ln_Name = (char *)id;
                AddTail(&base->ClassList, &node->node);
                root->cl_Flags |= CLF_INLIST;
            }
        }
        
        base->RootClass = root;
        DPRINTF(LOG_DEBUG, "_intuition: rootclass created at 0x%08lx\n", (ULONG)root);
    } else {
        DPRINTF(LOG_ERROR, "_intuition: Failed to allocate rootclass!\n");
    }

    /* Create imageclass (subclass of rootclass) */
    {
        struct IClass *imageclass = AllocMem(sizeof(struct IClass) + sizeof(IMAGECLASS), MEMF_PUBLIC | MEMF_CLEAR);
        if (imageclass && base->RootClass) {
            UBYTE *id = (UBYTE *)(imageclass + 1);
            strcpy((char *)id, IMAGECLASS);

            imageclass->cl_ID = (ClassID)id;
            imageclass->cl_Super = base->RootClass;
            imageclass->cl_Dispatcher.h_Entry = (ULONG (*)())lxa_imageclass_dispatch;
            imageclass->cl_Dispatcher.h_Data = NULL;
            imageclass->cl_Dispatcher.h_SubEntry = NULL;
            imageclass->cl_Reserved = 0;
            imageclass->cl_InstOffset = base->RootClass->cl_InstOffset + base->RootClass->cl_InstSize;
            imageclass->cl_InstSize = sizeof(struct Image);

            base->RootClass->cl_SubclassCount++;

            {
                struct LXAClassNode *node = AllocMem(sizeof(struct LXAClassNode), MEMF_PUBLIC | MEMF_CLEAR);
                if (node) {
                    node->class_ptr = imageclass;
                    node->node.ln_Type = NT_UNKNOWN;
                    node->node.ln_Name = (char *)id;
                    AddTail(&base->ClassList, &node->node);
                    imageclass->cl_Flags |= CLF_INLIST;
                }
            }

            base->ImageClass = imageclass;
            DPRINTF(LOG_DEBUG, "_intuition: imageclass created at 0x%08lx\n", (ULONG)imageclass);
        } else {
            DPRINTF(LOG_ERROR, "_intuition: Failed to allocate imageclass!\n");
        }
    }

    /* Create sysiclass (subclass of imageclass) */
    {
        struct IClass *sysiclass = AllocMem(sizeof(struct IClass) + sizeof(SYSICLASS), MEMF_PUBLIC | MEMF_CLEAR);
        if (sysiclass && base->ImageClass) {
            UBYTE *id = (UBYTE *)(sysiclass + 1);
            strcpy((char *)id, SYSICLASS);

            sysiclass->cl_ID = (ClassID)id;
            sysiclass->cl_Super = base->ImageClass;
            sysiclass->cl_Dispatcher.h_Entry = (ULONG (*)())lxa_sysiclass_dispatch;
            sysiclass->cl_Dispatcher.h_Data = NULL;
            sysiclass->cl_Dispatcher.h_SubEntry = NULL;
            sysiclass->cl_Reserved = 0;
            sysiclass->cl_InstOffset = base->ImageClass->cl_InstOffset + base->ImageClass->cl_InstSize;
            sysiclass->cl_InstSize = lxa_sysiclass_instsize;

            base->ImageClass->cl_SubclassCount++;

            {
                struct LXAClassNode *node = AllocMem(sizeof(struct LXAClassNode), MEMF_PUBLIC | MEMF_CLEAR);
                if (node) {
                    node->class_ptr = sysiclass;
                    node->node.ln_Type = NT_UNKNOWN;
                    node->node.ln_Name = (char *)id;
                    AddTail(&base->ClassList, &node->node);
                    sysiclass->cl_Flags |= CLF_INLIST;
                }
            }

            base->SysIClass = sysiclass;
            DPRINTF(LOG_DEBUG, "_intuition: sysiclass created at 0x%08lx\n", (ULONG)sysiclass);
        } else {
            DPRINTF(LOG_ERROR, "_intuition: Failed to allocate sysiclass!\n");
        }
    }

    /* Create frameiclass (subclass of imageclass) */
    {
        struct IClass *frameiclass = AllocMem(sizeof(struct IClass) + sizeof(FRAMEICLASS), MEMF_PUBLIC | MEMF_CLEAR);
        if (frameiclass && base->ImageClass) {
            UBYTE *id = (UBYTE *)(frameiclass + 1);
            strcpy((char *)id, FRAMEICLASS);

            frameiclass->cl_ID = (ClassID)id;
            frameiclass->cl_Super = base->ImageClass;
            frameiclass->cl_Dispatcher.h_Entry = (ULONG (*)())lxa_frameiclass_dispatch;
            frameiclass->cl_InstOffset = base->ImageClass->cl_InstOffset + base->ImageClass->cl_InstSize;
            frameiclass->cl_InstSize = lxa_frameiclass_instsize;
            base->ImageClass->cl_SubclassCount++;
            {
                struct LXAClassNode *node = AllocMem(sizeof(struct LXAClassNode), MEMF_PUBLIC | MEMF_CLEAR);
                if (node) {
                    node->class_ptr = frameiclass;
                    node->node.ln_Type = NT_UNKNOWN;
                    node->node.ln_Name = (char *)id;
                    AddTail(&base->ClassList, &node->node);
                    frameiclass->cl_Flags |= CLF_INLIST;
                }
            }
        }
    }

    /* Create fillrectclass (subclass of imageclass) */
    {
        struct IClass *fillrect = AllocMem(sizeof(struct IClass) + sizeof(FILLRECTCLASS), MEMF_PUBLIC | MEMF_CLEAR);
        if (fillrect && base->ImageClass) {
            UBYTE *id = (UBYTE *)(fillrect + 1);
            strcpy((char *)id, FILLRECTCLASS);

            fillrect->cl_ID = (ClassID)id;
            fillrect->cl_Super = base->ImageClass;
            fillrect->cl_Dispatcher.h_Entry = (ULONG (*)())lxa_fillrectclass_dispatch;
            fillrect->cl_InstOffset = base->ImageClass->cl_InstOffset + base->ImageClass->cl_InstSize;
            fillrect->cl_InstSize = lxa_fillrectclass_instsize;
            base->ImageClass->cl_SubclassCount++;
            {
                struct LXAClassNode *node = AllocMem(sizeof(struct LXAClassNode), MEMF_PUBLIC | MEMF_CLEAR);
                if (node) {
                    node->class_ptr = fillrect;
                    node->node.ln_Type = NT_UNKNOWN;
                    node->node.ln_Name = (char *)id;
                    AddTail(&base->ClassList, &node->node);
                    fillrect->cl_Flags |= CLF_INLIST;
                }
            }
        }
    }

    /* Create icclass (subclass of rootclass) */
    struct IClass *icclass = AllocMem(sizeof(struct IClass) + sizeof("icclass"), MEMF_PUBLIC | MEMF_CLEAR);
    if (icclass && base->RootClass)
    {
        UBYTE *id = (UBYTE *)(icclass + 1);
        strcpy((char *)id, "icclass");
        
        icclass->cl_ID = (ClassID)id;
        icclass->cl_Super = base->RootClass;
        icclass->cl_Dispatcher.h_Entry = (ULONG (*)())icclass_dispatch;
        icclass->cl_Dispatcher.h_Data = NULL;
        icclass->cl_Dispatcher.h_SubEntry = NULL;
        icclass->cl_Reserved = 0;
        icclass->cl_InstOffset = base->RootClass->cl_InstOffset + base->RootClass->cl_InstSize;
        icclass->cl_InstSize = sizeof(struct ICData);
        
        base->RootClass->cl_SubclassCount++;
        
        /* Add to ClassList */
        {
            struct LXAClassNode *node = AllocMem(sizeof(struct LXAClassNode), MEMF_PUBLIC | MEMF_CLEAR);
            if (node)
            {
                node->class_ptr = icclass;
                node->node.ln_Type = NT_UNKNOWN;
                node->node.ln_Name = (char *)id;
                AddTail(&base->ClassList, &node->node);
                icclass->cl_Flags |= CLF_INLIST;
            }
        }
        
        base->ICClass = icclass;
        DPRINTF(LOG_DEBUG, "_intuition: icclass created at 0x%08lx\n", (ULONG)icclass);
    }
    else
    {
        DPRINTF(LOG_ERROR, "_intuition: Failed to allocate icclass!\n");
    }

    /* Create modelclass (subclass of icclass) */
    struct IClass *modelclass = AllocMem(sizeof(struct IClass) + sizeof("modelclass"), MEMF_PUBLIC | MEMF_CLEAR);
    if (modelclass && base->ICClass)
    {
        UBYTE *id = (UBYTE *)(modelclass + 1);
        strcpy((char *)id, "modelclass");
        
        modelclass->cl_ID = (ClassID)id;
        modelclass->cl_Super = base->ICClass;
        modelclass->cl_Dispatcher.h_Entry = (ULONG (*)())modelclass_dispatch;
        modelclass->cl_Dispatcher.h_Data = NULL;
        modelclass->cl_Dispatcher.h_SubEntry = NULL;
        modelclass->cl_Reserved = 0;
        modelclass->cl_InstOffset = base->ICClass->cl_InstOffset + base->ICClass->cl_InstSize;
        modelclass->cl_InstSize = sizeof(struct ModelData);
        
        base->ICClass->cl_SubclassCount++;
        
        /* Add to ClassList */
        {
            struct LXAClassNode *node = AllocMem(sizeof(struct LXAClassNode), MEMF_PUBLIC | MEMF_CLEAR);
            if (node)
            {
                node->class_ptr = modelclass;
                node->node.ln_Type = NT_UNKNOWN;
                node->node.ln_Name = (char *)id;
                AddTail(&base->ClassList, &node->node);
                modelclass->cl_Flags |= CLF_INLIST;
            }
        }
        
        base->ModelClass = modelclass;
        DPRINTF(LOG_DEBUG, "_intuition: modelclass created at 0x%08lx\n", (ULONG)modelclass);
    }
    else
    {
        DPRINTF(LOG_ERROR, "_intuition: Failed to allocate modelclass!\n");
    }

    /* Create gadgetclass */
    struct IClass *gadgetclass = AllocMem(sizeof(struct IClass) + sizeof("gadgetclass"), MEMF_PUBLIC | MEMF_CLEAR);
    if (gadgetclass && base->RootClass) {
        UBYTE *id = (UBYTE *)(gadgetclass + 1);
        strcpy((char *)id, "gadgetclass");
        
        gadgetclass->cl_ID = (ClassID)id;
        gadgetclass->cl_Super = base->RootClass;
        gadgetclass->cl_Dispatcher.h_Entry = (ULONG (*)())gadgetclass_dispatch;
        gadgetclass->cl_Dispatcher.h_Data = NULL;
        gadgetclass->cl_Dispatcher.h_SubEntry = NULL;
        gadgetclass->cl_Reserved = 0;
        gadgetclass->cl_InstOffset = base->RootClass->cl_InstOffset + base->RootClass->cl_InstSize;
        gadgetclass->cl_InstSize = sizeof(struct ExtGadget) + sizeof(struct ICData);
        
        base->RootClass->cl_SubclassCount++;
        
        /* Add to ClassList */
        {
            struct LXAClassNode *node = AllocMem(sizeof(struct LXAClassNode), MEMF_PUBLIC | MEMF_CLEAR);
            if (node) {
                node->class_ptr = gadgetclass;
                node->node.ln_Type = NT_UNKNOWN;
                node->node.ln_Name = (char *)id;
                AddTail(&base->ClassList, &node->node);
                gadgetclass->cl_Flags |= CLF_INLIST;
            }
        }
        
        base->GadgetClass = gadgetclass;
        DPRINTF(LOG_DEBUG, "_intuition: gadgetclass created at 0x%08lx\n", (ULONG)gadgetclass);
    } else {
        DPRINTF(LOG_ERROR, "_intuition: Failed to allocate gadgetclass!\n");
    }

    /* Create buttongclass */
    struct IClass *buttongclass = AllocMem(sizeof(struct IClass) + sizeof("buttongclass"), MEMF_PUBLIC | MEMF_CLEAR);
    if (buttongclass && base->GadgetClass) {
        UBYTE *id = (UBYTE *)(buttongclass + 1);
        strcpy((char *)id, "buttongclass");
        
        buttongclass->cl_ID = (ClassID)id;
        buttongclass->cl_Super = base->GadgetClass;
        buttongclass->cl_Dispatcher.h_Entry = (ULONG (*)())buttongclass_dispatch;
        buttongclass->cl_Dispatcher.h_Data = NULL;
        buttongclass->cl_Dispatcher.h_SubEntry = NULL;
        buttongclass->cl_Reserved = 0;
        buttongclass->cl_InstOffset = base->GadgetClass->cl_InstOffset + base->GadgetClass->cl_InstSize;
        buttongclass->cl_InstSize = 0; /* No additional instance data beyond Gadget */
        
        base->GadgetClass->cl_SubclassCount++;
        
        /* Add to ClassList */
        {
            struct LXAClassNode *node = AllocMem(sizeof(struct LXAClassNode), MEMF_PUBLIC | MEMF_CLEAR);
            if (node) {
                node->class_ptr = buttongclass;
                node->node.ln_Type = NT_UNKNOWN;
                node->node.ln_Name = (char *)id;
                AddTail(&base->ClassList, &node->node);
                buttongclass->cl_Flags |= CLF_INLIST;
            }
        }
        
        base->ButtonGClass = buttongclass;
        DPRINTF(LOG_DEBUG, "_intuition: buttongclass created at 0x%08lx\n", (ULONG)buttongclass);
    } else {
        DPRINTF(LOG_ERROR, "_intuition: Failed to allocate buttongclass!\n");
    }

    /* Create propgclass */
    struct IClass *propgclass = AllocMem(sizeof(struct IClass) + sizeof("propgclass"), MEMF_PUBLIC | MEMF_CLEAR);
    if (propgclass && base->GadgetClass) {
        UBYTE *id = (UBYTE *)(propgclass + 1);
        strcpy((char *)id, "propgclass");
        
        propgclass->cl_ID = (ClassID)id;
        propgclass->cl_Super = base->GadgetClass;
        propgclass->cl_Dispatcher.h_Entry = (ULONG (*)())propgclass_dispatch;
        propgclass->cl_Dispatcher.h_Data = NULL;
        propgclass->cl_Dispatcher.h_SubEntry = NULL;
        propgclass->cl_Reserved = 0;
        propgclass->cl_InstOffset = base->GadgetClass->cl_InstOffset + base->GadgetClass->cl_InstSize;
        propgclass->cl_InstSize = sizeof(struct PropGData);
        
        base->GadgetClass->cl_SubclassCount++;
        
        /* Add to ClassList */
        {
            struct LXAClassNode *node = AllocMem(sizeof(struct LXAClassNode), MEMF_PUBLIC | MEMF_CLEAR);
            if (node) {
                node->class_ptr = propgclass;
                node->node.ln_Type = NT_UNKNOWN;
                node->node.ln_Name = (char *)id;
                AddTail(&base->ClassList, &node->node);
                propgclass->cl_Flags |= CLF_INLIST;
            }
        }
        
        base->PropGClass = propgclass;
        DPRINTF(LOG_DEBUG, "_intuition: propgclass created at 0x%08lx\n", (ULONG)propgclass);
    } else {
        DPRINTF(LOG_ERROR, "_intuition: Failed to allocate propgclass!\n");
    }

    /* Create strgclass */
    struct IClass *strgclass = AllocMem(sizeof(struct IClass) + sizeof("strgclass"), MEMF_PUBLIC | MEMF_CLEAR);
    if (strgclass && base->GadgetClass) {
        UBYTE *id = (UBYTE *)(strgclass + 1);
        strcpy((char *)id, "strgclass");
        
        strgclass->cl_ID = (ClassID)id;
        strgclass->cl_Super = base->GadgetClass;
        strgclass->cl_Dispatcher.h_Entry = (ULONG (*)())strgclass_dispatch;
        strgclass->cl_Dispatcher.h_Data = NULL;
        strgclass->cl_Dispatcher.h_SubEntry = NULL;
        strgclass->cl_Reserved = 0;
        strgclass->cl_InstOffset = base->GadgetClass->cl_InstOffset + base->GadgetClass->cl_InstSize;
        strgclass->cl_InstSize = sizeof(struct StrGData);
        
        base->GadgetClass->cl_SubclassCount++;
        
        /* Add to ClassList */
        {
            struct LXAClassNode *node = AllocMem(sizeof(struct LXAClassNode), MEMF_PUBLIC | MEMF_CLEAR);
            if (node) {
                node->class_ptr = strgclass;
                node->node.ln_Type = NT_UNKNOWN;
                node->node.ln_Name = (char *)id;
                AddTail(&base->ClassList, &node->node);
                strgclass->cl_Flags |= CLF_INLIST;
            }
        }
        
        base->StrGClass = strgclass;
        DPRINTF(LOG_DEBUG, "_intuition: strgclass created at 0x%08lx\n", (ULONG)strgclass);
    } else {
        DPRINTF(LOG_ERROR, "_intuition: Failed to allocate strgclass!\n");
    }

    _intuition_make_public_class(base, "itexticlass", base->ImageClass,
                                 (ULONG (*)())lxa_itexticlass_dispatch, 0);
    _intuition_make_public_class(base, "pointerclass", base->RootClass,
                                 (ULONG (*)())lxa_pointerclass_dispatch, lxa_pointerclass_instsize);
    _intuition_make_public_class(base, "frbuttonclass", base->ButtonGClass,
                                 (ULONG (*)())frbuttonclass_dispatch, sizeof(struct FrButtonData));
    _intuition_make_public_class(base, "groupgclass", base->GadgetClass,
                                 (ULONG (*)())groupgclass_dispatch, sizeof(struct GroupGData));
    /* the system requesters' body image (private, not in the ClassList) */
    if (base->ImageClass)
    {
        struct IClass *cl = AllocMem(sizeof(struct IClass), MEMF_PUBLIC | MEMF_CLEAR);
        if (cl)
        {
            cl->cl_Super = base->ImageClass;
            cl->cl_Dispatcher.h_Entry = (ULONG (*)())sysreqbody_dispatch;
            cl->cl_InstOffset = base->ImageClass->cl_InstOffset + base->ImageClass->cl_InstSize;
            cl->cl_InstSize = sizeof(struct EasyReqData *);
            base->ImageClass->cl_SubclassCount++;
            base->SysReqBodyClass = cl;
        }
    }

    return intuitionb;
}

struct IntuitionBase * __g_lxa_intuition_OpenLib ( register struct IntuitionBase  *IntuitionBase __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_intuition: OpenLib() called\n");
    /* AmigaOS 3.1 keeps lib_OpenCnt of this never-expunged ROM library
     * constant at 1 (reference-verified, Phase 220) */
    IntuitionBase->LibNode.lib_OpenCnt = 1;
    IntuitionBase->LibNode.lib_Flags &= ~LIBF_DELEXP;
    return IntuitionBase;
}

BPTR __g_lxa_intuition_CloseLib ( register struct IntuitionBase  *intuitionb __asm("a6"))
{
    (void)intuitionb;   /* lib_OpenCnt stays constant, see OpenLib */
    return (BPTR)0;
}

BPTR __g_lxa_intuition_ExpungeLib ( register struct IntuitionBase  *intuitionb      __asm("a6"))
{
    return (BPTR)0;
}

ULONG __g_lxa_intuition_ExtFuncLib(void)
{
    PRIVATE_FUNCTION_ERROR("_intuition", "ExtFuncLib");
    return 0;
}

VOID _intuition_OpenIntuition ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_intuition: OpenIntuition() called\n");

    if (!IntuitionBase)
        return;

    if (_intuition_find_workbench_screen(IntuitionBase))
        return;

    (void)_intuition_OpenWorkBench(IntuitionBase);
}

/* a window knows where the pointer is, also when it is new or the window itself
 * has moved (AmigaOS 3.1, probe intuition/msgmouse) */
static VOID _window_track_pointer(struct IntuitionBase *IntuitionBase, struct Window *w)
{
    w->MouseX = IntuitionBase->MouseX - w->WScreen->LeftEdge - w->LeftEdge;
    w->MouseY = IntuitionBase->MouseY - w->WScreen->TopEdge - w->TopEdge;
    w->GZZMouseX = w->MouseX - w->BorderLeft;
    w->GZZMouseY = w->MouseY - w->BorderTop;
}

static VOID _intuition_update_input_snapshot(struct IntuitionBase *IntuitionBase,
                                             WORD mouseX,
                                             WORD mouseY)
{
    struct timeval tv;

    if (!IntuitionBase)
        return;

    U_getSysTime(&tv);
    IntuitionBase->MouseX = mouseX;
    IntuitionBase->MouseY = mouseY;
    {
        /* every screen tracks the pointer in its own coordinates, and so
         * does every window, active or not, its GZZMouseX/Y relative to the
         * inner area (AmigaOS 3.1, probe intuition/mousepos; Personal Paint
         * reads its backdrop window's position after a requester closed) */
        struct Screen *scr;
        for (scr = IntuitionBase->FirstScreen; scr; scr = scr->NextScreen)
        {
            struct Window *w;

            scr->MouseX = mouseX - scr->LeftEdge;
            scr->MouseY = mouseY - scr->TopEdge;
            for (w = scr->FirstWindow; w; w = w->NextWindow)
                _window_track_pointer(IntuitionBase, w);
        }
    }
    IntuitionBase->Seconds = tv.tv_secs;
    IntuitionBase->Micros = tv.tv_micro;
}

VOID _intuition_ActivateWindow ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"));

static struct Window *_intuition_resolve_input_window(struct IntuitionBase *IntuitionBase,
                                                      struct Screen *screen,
                                                      WORD mouseX,
                                                      WORD mouseY)
{
    struct Window *window = NULL;

    if (screen)
        window = _find_window_at_pos(screen, mouseX, mouseY);

    if (!window && g_active_window && (!screen || g_active_window->WScreen == screen))
        window = g_active_window;

    if (!window && IntuitionBase && IntuitionBase->ActiveWindow &&
        (!screen || IntuitionBase->ActiveWindow->WScreen == screen))
    {
        window = IntuitionBase->ActiveWindow;
    }

    return window;
}

/* the screen whose host window the pointer event being processed came from;
 * NULL: the one at its position */
static struct Screen *g_event_screen;

static struct Screen *_intuition_event_screen(struct IntuitionBase *IntuitionBase)
{
    struct Screen *want = (struct Screen *)emucall0(EMU_CALL_INT_GET_EVENT_SCR);
    struct Screen *s = want ? IntuitionBase->FirstScreen : NULL;

    while (s && s != want)      /* it may be closed by now */
        s = s->NextScreen;
    return s;
}

static struct Screen *_intuition_resolve_input_screen(struct IntuitionBase *IntuitionBase,
                                                      const struct InputEvent *iEvent,
                                                      WORD mouseX,
                                                      WORD mouseY)
{
    struct Screen *screen;

    if (!IntuitionBase)
        return NULL;

    if (iEvent && iEvent->ie_Class == IECLASS_RAWKEY &&
        IntuitionBase->ActiveWindow && IntuitionBase->ActiveWindow->WScreen)
    {
        return IntuitionBase->ActiveWindow->WScreen;
    }

    if (g_event_screen)
        return g_event_screen;

    for (screen = IntuitionBase->FirstScreen; screen; screen = screen->NextScreen)
    {
        if (mouseX >= screen->LeftEdge &&
            mouseX < screen->LeftEdge + screen->Width &&
            mouseY >= screen->TopEdge &&
            mouseY < screen->TopEdge + screen->Height)
        {
            return screen;
        }
    }

    if (IntuitionBase->ActiveWindow && IntuitionBase->ActiveWindow->WScreen)
        return IntuitionBase->ActiveWindow->WScreen;

    if (IntuitionBase->ActiveScreen)
        return IntuitionBase->ActiveScreen;

    return IntuitionBase->FirstScreen;
}

static NOINLINE BOOL _gadget_in_list(const struct Gadget *gad, const struct Gadget *first, const struct Gadget *last)
{
    while (first && first != gad && first != last)
        first = first->NextGadget;
    return gad && first == gad;
}

static BOOL _is_string_gadget(const struct Gadget *gad)
{
    return (gad->GadgetType & GTYP_GTYPEMASK) == GTYP_STRGADGET;
}

/* the user holds a gadget, a window or the menus with a mouse button (also the
 * menu button alone, without menus: probe intuition/screendepth) */
static NOINLINE BOOL _menu_button_held(void)
{
    return g_menu_mode || g_menu_wanted || g_menu_held || g_verify_stage >= VERIFY_HOT;
}

static BOOL _user_holds(void)
{
    return g_held_gadget || g_held_screen || _menu_button_held() || g_dragging_window || g_sizing_window;
}

/* ... something of this window */
static BOOL _user_holds_window(const struct Window *window)
{
    return (g_held_gadget && g_held_window == window) || (g_menu_mode && g_menu_window == window) ||
           (g_dragging_window && g_drag_window == window) || (g_sizing_window && g_size_window == window) ||
           g_late_window == window;
}

/* an active gadget that is not held ends: a click elsewhere, or its window is no
 * longer the active one (AmigaOS 3.1, probes intuition/gadactive, actgadget) */
static VOID _active_gadget_end(void)
{
    struct Gadget *gad;
    struct Requester *req;
    struct Window *window;
    struct LxaUse use;

    if (g_held_gadget)
        return;
    _cg_end(TRUE);
    window = g_active_window;
    if (!g_active_gadget || !_hold_begin(&use, NULL, window))
        return;
    gad = g_active_gadget;
    req = g_active_req;
    if (gad && window == g_active_window)
    {
        _set_active_gadget(NULL, NULL, NULL);
        _string_gadget_leave(window, req, gad);
    }
    _hold_end(&use);
}

/* Not open any more from the moment that CloseWindow() begins, although it is
 * in the screen's list until its layers are gone: from then on nobody may click
 * on it, activate it, ask it or keep a pointer to it, for its memory is freed. */
static NOINLINE BOOL _window_is_open(struct Window *window)
{
    struct LXAWindowState *state = window ?
        _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, window) : NULL;

    return state && !state->closing;
}

/* it leaves the screen's list, which changes under Forbid(); FALSE: not in it */
static NOINLINE BOOL _window_unlink(struct Window *window)
{
    struct Window **link = &window->WScreen->FirstWindow;

    while (*link && *link != window)
        link = &(*link)->NextWindow;
    if (!*link)
        return FALSE;
    *link = window->NextWindow;
    return TRUE;
}

static NOINLINE BOOL _screen_is_open(struct Screen *screen)
{
    struct Screen *s = IntuitionBase->FirstScreen;

    while (s && s != screen)
        s = s->NextScreen;
    return s && !LXA_SCREEN_PRIV(s)->closing;
}

/*
 * Windows, screens and gadgets that another task may close or remove at any
 * moment, the active window for example.  One rule for all of Intuition:
 *
 * - Who draws one or keeps a pointer to it over anything that may wait has it in
 *   use, and CloseWindow(), CloseScreen(), RemoveGList() and EndRequest() wait
 *   until no other task has.  From the first step of CloseWindow() on nobody else
 *   can begin to.
 * - To draw takes _hold_begin(): in use, and with the locks, so that nothing
 *   changes between two drawing calls.  It gets all of them in one step
 *   (lxa_locks.c); while it waits it has none and nothing in use, and who frees a
 *   lock tells it (lxa_lock_gone(), lxa_retire_lock()).
 * - To call a program's code (methods of a gadget class but GM_RENDER) or to work
 *   on an input event takes _use_begin(), and no locks: the methods draw for
 *   themselves, and a key reaches the gadget also while a program holds the layer
 *   (AmigaOS 3.1, probes intuition/gadlocks, gadbusy; it has a lock of its own for
 *   that, IntuitionBase's).
 * - Who waits for the others to finish lends them the layers that he has locked
 *   himself (_wait_unused()), or gives them back (CloseWindow() between
 *   BeginRefresh() and EndRefresh()): 3.1 hangs for good there.  One exception: he
 *   keeps the layers of a screen that somebody has locked with LockLayers(), for
 *   what he does to them needs them all.  Whoever closes or removes something
 *   between LockLayers() and UnlockLayers() while a method that he has to wait for
 *   draws on that screen hangs for good here, too.
 *
 * - The methods for input (GM_GOACTIVE, GM_HANDLEINPUT, GM_GOINACTIVE) and the edit
 *   hooks of string gadgets may close and remove, too, and wait for the uses of
 *   others then.  So they run in one task at a time (_turn_begin()), as on 3.1; a
 *   method may call the next one itself.  Who waits for his turn is no user
 *   meanwhile, or the two would wait for each other: whoever has called something
 *   that takes a turn looks whether his window is still open (_window_is_open())
 *   and his gadget still there, also because the method itself may have closed it.
 *
 * What a method waits for is its program's business, as on 3.1: until it returns
 * its window stays, and when it runs in input.device's task so does all input.
 *
 * Without this a drawing call finds the memory of a window that was, and waits for
 * ever for its layer (tests/intuition/screenstress, closebusy).
 */
static struct LxaUse *g_uses;

static NOINLINE VOID _use_add(struct LxaUse *use, const void *what)
{
    Forbid();
    use->what = what;
    use->task = FindTask(NULL);
    use->idle = FALSE;
    use->next = g_uses;
    g_uses = use;
    Permit();
}

/* FALSE: the window (NULL: the screen) is not open, or being closed; _use_end()
 * does no harm then */
static NOINLINE BOOL _use_begin(struct LxaUse *use, struct Screen *screen, struct Window *window)
{
    BOOL open;

    Forbid();
    open = window ? _window_is_open(window) : _screen_is_open(screen);
    if (open)
        _use_add(use, window ? (void *)window : (void *)screen);
    Permit();
    return open;
}

static NOINLINE VOID _use_end(struct LxaUse *use)
{
    struct LxaUse **link;

    Forbid();
    for (link = &g_uses; *link && *link != use; link = &(*link)->next)
        ;
    if (*link)
        *link = use->next;
    Permit();
}

static NOINLINE BOOL _used_by_others(const void *what)
{
    struct LxaUse *use = g_uses;

    while (use && (use->what != what || use->idle || use->task == FindTask(NULL)))
        use = use->next;
    return use != NULL;
}

static NOINLINE BOOL _is_own_lock(const struct SignalSemaphore *lock)
{
    return lock->ss_NestCount > 0 && lock->ss_Owner == FindTask(NULL);
}

/* all of the caller's locks of it */
static NOINLINE WORD _give_back(struct SignalSemaphore *lock)
{
    WORD n = 0;

    while (_is_own_lock(lock))
    {
        ReleaseSemaphore(lock);
        n++;
    }
    return n;
}

/* the locks of all screens and their layers, one after the other */
static struct SignalSemaphore *_next_lock(struct Screen **screen, struct Layer **layer)
{
    if (*layer)
        *layer = (*layer)->back;
    else if (*screen)
        *layer = (*screen)->LayerInfo.top_layer;
    if (*layer)
        return &(*layer)->Lock;
    *screen = *screen ? (*screen)->NextScreen : IntuitionBase->FirstScreen;
    return *screen ? &(*screen)->LayerInfo.Lock : NULL;
}

static BOOL _lock_exists(const struct SignalSemaphore *lock)
{
    struct Screen *s = NULL;
    struct Layer *l = NULL;
    struct SignalSemaphore *have;

    while ((have = _next_lock(&s, &l)) && have != lock)
        ;
    return have != NULL;
}

/*
 * A frame passes.  Called in Forbid() by who waits for another task to finish with
 * a window or a method.  That one may be waiting for a layer that this task has locked: it gets
 * it meanwhile.
 */
static NOINLINE VOID _wait_lending(VOID)
{
    struct SignalSemaphore *lock;
    struct LxaAsk had;
    WORD nest[LXA_LOCKS], n = 0, i;
    struct Layer *updated[LXA_LOCKS];   /* between BeginUpdate() and EndUpdate() */
    struct Layer *layers[LXA_LOCKS];
    struct LxaUnclip *unclip[LXA_LOCKS];        /* Intuition draws in it without its clip region */
    BOOL wanted = FALSE;
    struct Screen *s = NULL;
    struct Layer *l = NULL;

    /* a handler or class waits here: who works on a window may want to draw */
    if (g_menu_layers && _input_device_is_task(FindTask(NULL)))
        _session_break();
    memset(&had, 0, sizeof(had));
    had.some = TRUE;                    /* but for a layer that is deleted meanwhile */
    while (n < LXA_LOCKS && (lock = _next_lock(&s, &l)))
        if (_is_own_lock(lock) && !s->LayerInfo.LockLayersCount)
        {
            layers[n] = l;
            unclip[n] = l ? LXA_LAYER_UNCLIP(l) : NULL;
            updated[n] = l && (l->Flags & LAYERUPDATING) ? l : NULL;
            had.set[n++] = lock;
            if (LXA_LOCK_WANTED(lock))
                wanted = TRUE;
        }
    if (!wanted)
        n = 0;
    for (i = 0; i < n; i++)
    {
        if (unclip[i])
            lxa_clip_on(layers[i], unclip[i]);
        /* its ClipRects are the damage alone: others draw in all of it */
        if (updated[i])
            EndUpdate(updated[i], FALSE);
        nest[i] = _give_back(had.set[i]);
    }
    Permit();
    WaitTOF();
    Forbid();
    if (!n)
        return;
    for (i = 0; i < n; i++)
        if (!_lock_exists(had.set[i]))
            had.set[i] = NULL;
    lxa_lock_all(&had, TRUE);
    for (i = 0; i < n; i++)
    {
        if (!had.set[i])
            continue;
        if (updated[i])
            BeginUpdate(updated[i]);    /* locks it as well */
        if (!nest[i]--)
            ReleaseSemaphore(had.set[i]);
        while (nest[i]-- > 0)
            ObtainSemaphore(had.set[i]);
        if (unclip[i])
            lxa_clip_off(layers[i], unclip[i]);
    }
}

/* Called in Forbid(), and returns in it when no other task has it in use */
static VOID _wait_unused(const void *what)
{
    while (_used_by_others(what))
        _wait_lending();
}

/* The methods and hooks that may close and remove: one task at a time, in the order
 * they came */
static struct Task *g_turn_task;
static UWORD g_turn_next, g_turn_now;
static WORD g_turn_nest;

static NOINLINE VOID _uses_idle(BOOL idle)
{
    struct LxaUse *use;

    for (use = g_uses; use; use = use->next)
        if (use->task == FindTask(NULL))
            use->idle = idle;
}

static NOINLINE VOID _turn_begin(VOID)
{
    UWORD mine;

    Forbid();
    if (g_turn_task != FindTask(NULL))
    {
        mine = g_turn_next++;
        _uses_idle(TRUE);
        while (mine != g_turn_now)
            _wait_lending();
        _uses_idle(FALSE);
        g_turn_task = FindTask(NULL);
    }
    g_turn_nest++;
    Permit();
}

static NOINLINE VOID _turn_end(VOID)
{
    Forbid();
    if (!--g_turn_nest)
    {
        g_turn_task = NULL;
        g_turn_now++;
    }
    Permit();
}

/* The active BOOPSI gadget ends for a caller in Forbid(), who then looks again.
 * FALSE: its class activates one whenever one ends; that is not called any more. */
static NOINLINE BOOL _cg_end_for(WORD *ended)
{
    if (++*ended > 4)
    {
        g_cg_gad = NULL;
        g_cg_win = NULL;
        return FALSE;
    }
    Permit();
    _cg_end(TRUE);
    Forbid();
    return TRUE;
}

/*
 * The program may free the gadgets first ... last of its window as soon as they are
 * out of the list.  Called in Forbid(); TRUE: it had to wait, and the caller looks
 * again.  Otherwise nobody uses them and none of them is active, but for a string
 * gadget: that is returned and drawn by the caller without its cursor (AmigaOS
 * 3.1, probes intuition/gadheld, actgadget, gadbusy).
 */
static BOOL _gadgets_busy(struct Window *window, struct Gadget *first, struct Gadget *last, struct Gadget **string,
                          WORD *ended)
{
    if (_used_by_others(window))
    {
        _wait_unused(window);
        return TRUE;
    }
    if (_gadget_in_list(g_cg_gad, first, last) && _cg_end_for(ended))
        return TRUE;
    if (_gadget_in_list(g_held_gadget, first, last))
        g_held_gadget = NULL;
    *string = NULL;
    if (_gadget_in_list(g_active_gadget, first, last))
    {
        *string = g_active_gadget;
        _set_active_gadget(NULL, NULL, NULL);
    }
    return FALSE;
}

/* the window that was clicked on is still open, and its gadget (NULL: none) there, in
 * req if that is given */
static NOINLINE BOOL _click_goes_on(struct Window *window, struct Requester *req, struct Gadget *gad)
{
    BOOL there;

    Forbid();
    there = _window_is_open(window) &&
            (!gad || (req ? window->FirstRequest == req && _gadget_in_list(gad, req->ReqGadget, NULL) :
                      _gadget_in_list(gad, window->FirstGadget, NULL) ||
                      _gadget_in_list(gad, window->WScreen->FirstGadget, NULL)));
    Permit();
    return there;
}

/* the shown requester that the gadget is in, or NULL */
static NOINLINE struct Requester *_gadget_requester(struct Window *window, const struct Gadget *gad)
{
    struct Requester *r;

    Forbid();
    for (r = window->FirstRequest; r && !_gadget_in_list(gad, r->ReqGadget, NULL); r = r->OlderRequest)
        ;
    Permit();
    return r;
}

/* Where a gadget is drawn: a requester's gadget there, whatever the caller says, and
 * nowhere (FALSE) when it is not shown (AmigaOS 3.1, probe intuition/reqnull) */
static NOINLINE BOOL _draws_in_requester(struct Window *window, struct Requester **req, const struct Gadget *gad)
{
    BOOL given = *req || (gad->GadgetType & GTYP_REQGADGET);

    *req = _gadget_requester(window, gad);
    return *req || !given;
}

/* The gadget is in the window's list or in that of one of its requesters, and req
 * (NULL: none) is shown.  Neither is looked into before it is found: they may be
 * gone.  Who waits for his turn asks before and after: one that was in no list at
 * all is activated all the same (AmigaOS 3.1), one that is no longer is not. */
static NOINLINE BOOL _gadget_there(struct Window *window, const struct Requester *req, const struct Gadget *gad)
{
    struct Requester *r;
    BOOL there, shown = !req;

    Forbid();
    there = _gadget_in_list(gad, window->FirstGadget, NULL);
    for (r = window->FirstRequest; r; r = r->OlderRequest)
    {
        if (r == req)
            shown = TRUE;
        if (_gadget_in_list(gad, r->ReqGadget, NULL))
            there = TRUE;
    }
    Permit();
    return there && shown;
}

static NOINLINE VOID _ask_layer(struct LxaAsk *ask, struct Layer *layer)
{
    WORD i = 0;

    while (ask->set[i])
        i++;
    ask->set[i] = layer ? &layer->Lock : NULL;
}

/* The locks of the window, or of the screen's title bar.  FALSE: it is gone, or
 * being closed.  input.device's task does not wait while it shows menus: FALSE,
 * too, and nothing is drawn. */
static BOOL _hold_begin(struct LxaUse *use, struct Screen *screen, struct Window *window)
{
    BOOL wait = !(g_menu_layers && _input_device_is_task(FindTask(NULL))), ok;

    Forbid();
    for (;;)
    {
        /* _active_gadget_end() draws in the requester's layer, which may go or come
         * while this waits; then once more */
        struct Requester *req = window && window == g_active_window ? g_active_req : NULL;
        struct Layer *layer = req ? req->ReqLayer : NULL;

        ok = window ? _window_is_open(window) : _screen_is_open(screen);
        if (!ok)
            break;
        if (window)
            screen = window->WScreen;
        memset(&use->locks, 0, sizeof(use->locks));
        use->locks.set[0] = &screen->LayerInfo.Lock;
        _ask_layer(&use->locks, screen->BarLayer);
        if (window)
        {
            _ask_layer(&use->locks, window->WLayer);
            _ask_layer(&use->locks, window->BorderRPort ? window->BorderRPort->Layer : NULL);
        }
        _ask_layer(&use->locks, layer);
        ok = lxa_lock_all(&use->locks, wait);
        if (window && window == g_active_window && g_active_req ? g_active_req->ReqLayer == layer : ok || !layer || !wait)
            break;
        if (ok)
            lxa_unlock_all(&use->locks);
    }
    if (ok)
    {
        /* (closed meanwhile: the locks were free before its layers went) */
        if (!_use_begin(use, screen, window))
        {
            lxa_unlock_all(&use->locks);
            ok = FALSE;
        }
    }
    Permit();
    return ok;
}

static VOID _hold_end(struct LxaUse *use)
{
    _use_end(use);
    lxa_unlock_all(&use->locks);
}

/* The window is no longer the active one: its frame, and the title of its screen
 * unless the active one (now) is there, too */
static VOID _draw_deactivated(struct Window *window, struct Screen *now)
{
    struct LxaUse use;

    if (!_hold_begin(&use, NULL, window))
        return;
    _render_window_frame_ex(window, LXA_GADGETS_BORDER);
    if (window->WScreen != now)
        _screen_title_changed(window->WScreen, window->WScreen->DefaultTitle);
    _hold_end(&use);
}

/* The active window becomes another one (NULL: none), in one step: drawing the old one waits
 * for locks, and meanwhile another task may close it, or the new one.  Returns
 * the old one, or the new one if that is not open any more. */
static struct Window *_active_window_change(struct IntuitionBase *IntuitionBase, struct Window *window)
{
    struct Window *old;

    Forbid();
    if (window && !_window_is_open(window))
    {
        Permit();
        return window;
    }
    old = IntuitionBase->ActiveWindow;
    if (old && old != window)
    {
        old->Flags &= ~WFLG_WINDOWACTIVE;
        _post_idcmp_message(old, IDCMP_INACTIVEWINDOW, 0, 0, old, 0, 0);
    }
    /* ActiveScreen is the screen of the active window (intuition/intuitionbase.h) */
    if (IntuitionBase->ActiveWindow != window)
    {
        g_told = FALSE;
        g_help_object = NULL;
    }
    IntuitionBase->ActiveWindow = window;
    if (window)
    {
        IntuitionBase->ActiveScreen = window->WScreen;
        window->Flags |= WFLG_WINDOWACTIVE;
    }
    Permit();
    return old == window ? NULL : old;
}

/* While the user holds a gadget, the menus or a window, another window is not
 * activated: that is done when he lets go (autodoc, same probe) */
static NOINLINE BOOL _activation_waits(struct Window *window)
{
    if (!_user_holds())
        return FALSE;
    Forbid();
    /* (not at all while a double click of the menu button is possible or its
     * requester is about to come, probe intuition/dmactivate) */
    if (_window_is_open(window) && g_verify_stage < VERIFY_DM)
        g_activate_later = window;
    Permit();
    return TRUE;
}

/* The window is no longer dragged or sized: the screens change places, for the
 * key pressed last first (AmigaOS 3.1, probe intuition/screendepth) */
static VOID _screens_put_off(struct IntuitionBase *IntuitionBase)
{
    struct Screen *back = g_back_later;
    BOOL wb = g_wb_later;

    if (g_menu_mode || g_dragging_window || g_sizing_window || (!back && !wb))
        return;
    g_back_later = NULL;
    g_wb_later = FALSE;
    if (wb && !g_wb_later_first)
        _intuition_WBenchToFront(IntuitionBase);
    if (back)
        _intuition_ScreenToBack(IntuitionBase, back);
    if (wb && g_wb_later_first)
        _intuition_WBenchToFront(IntuitionBase);
}

/* he let go, or what he held is gone */
static VOID _activate_put_off(struct IntuitionBase *IntuitionBase)
{
    struct Window *window = g_activate_later;

    _screens_put_off(IntuitionBase);
    if (!window || _activation_waits(window))
        return;
    g_activate_later = NULL;
    _intuition_ActivateWindow(IntuitionBase, window);
}

/* SELECTDOWN on a string gadget: the cursor goes to the character under the
 * pointer, else to the end of the text (AmigaOS 3.1, same probe and scenario
 * gallery-asl-screenmode) */
static VOID _string_gadget_click(struct Window *window, struct Requester *req, struct Gadget *gad, struct InputEvent *event, WORD relX)
{
    struct StringInfo *si;
    LONG l, t, w, h, pos;

    _turn_begin();
    if (!_click_goes_on(window, req, gad))
    {
        _turn_end();
        return;
    }
    si = (struct StringInfo *)gad->SpecialInfo;
    if (si && si->Buffer && window->RPort)
    {
        _gadget_hit_box(window, req, gad, &l, &t, &w, &h);
        pos = _string_pos_at(window, gad, (WORD)(relX - l));
        {
            struct Hook *hook = _string_edit_hook(gad);
            struct SGWork sg;

            _string_edit_begin(gad, &sg, event, hook);
            sg.BufferPos = (WORD)pos;
            _string_edit_commit(gad, window, req, &sg, SGH_CLICK, hook);
        }
    }
    if (_click_goes_on(window, req, gad))
        _render_gadget(window, req, gad);
    _turn_end();
}

/* Boolean gadgets under a held button (AmigaOS 3.1, probe intuition/relverify):
 * one with GACT_RELVERIFY is shown pressed while the pointer is over it and as
 * it was while it is beside it; one without is done with the press, which
 * toggles it or leaves it alone.  The window's system gadgets are shown that way
 * too (probe intuition/ownsysgad). */
static BOOL g_bool_before;      /* GFLG_SELECTED at the press */

static BOOL _is_tracked_boolean(const struct Gadget *gad)
{
    if (_is_sys_gadget(gad))        /* (but for the sizing gadget: probe intuition/dragframe) */
        return (gad->Activation & GACT_RELVERIFY) && (gad->GadgetType & GTYP_SYSTYPEMASK) != GTYP_SIZING;
    if ((gad->GadgetType & GTYP_GTYPEMASK) != GTYP_BOOLGADGET || (gad->GadgetType & GTYP_SYSGADGET))
        return FALSE;
    /* what is left is a member of an MX group, which GadTools selects */
    return !_gadtools_IsGadTools((struct Gadget *)gad) || (gad->Activation & GACT_RELVERIFY);
}

static VOID _boolean_select(struct Window *window, struct Requester *req, struct Gadget *gad, BOOL on)
{
    if (((gad->Flags & GFLG_SELECTED) != 0) == (on != 0))
        return;
    gad->Flags ^= GFLG_SELECTED;
    if (_gadtools_IsGadTools(gad) || (gad->Flags & GFLG_GADGHIGHBITS) == GFLG_GADGHIMAGE)
        _render_gadget(window, req, gad);
    else
        _complement_gadget_area(window, req, gad);
}

static VOID _boolean_press(struct Window *window, struct Requester *req, struct Gadget *gad)
{
    g_bool_before = (gad->Flags & GFLG_SELECTED) != 0;
    if (gad->Activation & GACT_TOGGLESELECT)
        _boolean_select(window, req, gad, !g_bool_before);
    else if (gad->Activation & GACT_RELVERIFY)
        _boolean_select(window, req, gad, TRUE);
}

static VOID _boolean_track(struct Window *window, struct Requester *req, struct Gadget *gad, BOOL inside)
{
    if (gad->Activation & GACT_RELVERIFY)
        _boolean_select(window, req, gad, !inside ? g_bool_before :
                        gad->Activation & GACT_TOGGLESELECT ? !g_bool_before : TRUE);
}

/* The depth gadget in a screen's title bar (AmigaOS 3.1, probe
 * intuition/screendepth).  screen: under the pointer, x, y: on it */
static BOOL _screen_depth_hit(struct Screen *screen, WORD x, WORD y)
{
    struct Gadget *gad = screen ? screen->FirstGadget : NULL;
    struct Layer *layer;

    while (gad && (gad->GadgetType & (GTYP_SCRGADGET | GTYP_SYSTYPEMASK)) != (GTYP_SCRGADGET | GTYP_SDEPTH))
        gad = gad->NextGadget;
    if (!gad || x < screen->Width - 1 + gad->LeftEdge || x >= screen->Width || y < 0 || y >= gad->Height)
        return FALSE;
    /* windows may be in front of the title bar */
    layer = WhichLayer(&screen->LayerInfo, x, y);
    return !layer || layer == screen->BarLayer;
}

/* screen: under the pointer.  The held one may be behind it by now (left Amiga
 * M); what counts is where its gadget would be */
static VOID _screen_depth_track(struct Screen *screen, WORD x, WORD y)
{
    BOOL in;

    if (screen)
    {
        x += screen->LeftEdge - g_held_screen->LeftEdge;
        y += screen->TopEdge - g_held_screen->TopEdge;
    }
    in = _screen_depth_hit(g_held_screen, x, y);
    if (in == g_held_screen_in)
        return;
    g_held_screen_in = in;
    _render_screen_depth(g_held_screen);
}

/* it is no longer held, and nothing happens */
static VOID _screen_depth_drop(void)
{
    struct Screen *held = g_held_screen;

    if (held && g_held_screen_in)
    {
        g_held_screen_in = FALSE;
        _render_screen_depth(held);
    }
    g_held_screen = NULL;
}

/* TRUE: the button was for the depth gadget */
static BOOL _screen_depth_button(struct IntuitionBase *IntuitionBase, struct Screen *screen, WORD x, WORD y,
                                 UWORD code)
{
    struct Screen *held = g_held_screen;

    if (code == SELECTDOWN)
    {
        _screen_depth_drop();       /* still held: its release was lost */
        if (_user_holds() || !_screen_depth_hit(screen, x, y))
            return FALSE;
        _active_gadget_end();
        if (!_screen_is_open(screen))
            return TRUE;
        g_held_screen = screen;
        _screen_depth_track(screen, x, y);
        return TRUE;
    }
    if (!held)
        return FALSE;
    if (code != SELECTUP)
        return TRUE;    /* no menus meanwhile */
    _screen_depth_track(screen, x, y);
    if (g_held_screen_in)
    {
        g_held_screen_in = FALSE;
        _render_screen_depth(held);
        _intuition_ScreenDepth(IntuitionBase, held,
                               held == IntuitionBase->FirstScreen ? SDEPTH_TOBACK : SDEPTH_TOFRONT, NULL);
    }
    g_held_screen = NULL;
    return TRUE;
}

/* a held palette selects the colour nearest to the pointer (same probe) */
static VOID _palette_track(struct Window *window, struct Requester *req, struct Gadget *gad, WORD relX, WORD relY)
{
    LONG x, y, w, h, code;

    _gadget_hit_box(window, req, gad, &x, &y, &w, &h);
    code = _gadtools_HandleClick(gad, relX - x, relY - y);
    if (code < 0 || code == g_gt_down_code)
        return;
    g_gt_down_code = code;
    _render_gadget(window, req, gad);
}

/* The frame of a window that is dragged or sized: two columns and one row wide,
 * all planes inverted (AmigaOS 3.1, probe intuition/dragframe) */
static VOID _frame_invert(struct Screen *screen)
{
    const struct Rectangle *b = &g_frame_box;
    struct RastPort rp;

    InitRastPort(&rp);
    rp.BitMap = screen->RastPort.BitMap;
    SetDrMd(&rp, COMPLEMENT);
    RectFill(&rp, b->MinX, b->MinY, b->MaxX, b->MinY);
    RectFill(&rp, b->MinX, b->MaxY, b->MaxX, b->MaxY);
    RectFill(&rp, b->MinX, b->MinY + 1, b->MinX + 1, b->MaxY - 1);
    RectFill(&rp, b->MaxX - 1, b->MinY + 1, b->MaxX, b->MaxY - 1);
}

/* The select button is pressed.  The frame starts as the window is now, whatever
 * the program makes of it before it answers IDCMP_SIZEVERIFY and wherever the
 * pointer goes meanwhile (AmigaOS 3.1, probe intuition/dragsized). */
static VOID _frame_init(const struct Window *window, WORD x, WORD y)
{
    struct Rectangle *b = &g_frame_box;

    g_drag_start_x = g_frame_x = x;
    g_drag_start_y = g_frame_y = y;
    b->MinX = window->LeftEdge;
    b->MinY = window->TopEdge;
    b->MaxX = b->MinX + window->Width - 1;
    b->MaxY = b->MinY + window->Height - 1;
}

/* The user drags or sizes a window: as soon as its screen's layers are free they
 * are held and the frame is shown.  Nothing else is held meanwhile; the window
 * may be closed. */
static VOID _frame_begin(VOID)
{
    struct Window *window;
    struct Layer_Info *li;

    Forbid();
    window = g_dragging_window ? g_drag_window : g_size_window;
    if (!window)
    {
        Permit();
        return;
    }
    li = &window->WScreen->LayerInfo;
    g_menu_locking = window->WScreen;
    Permit();
    lxa_lock_layers(li);
    Forbid();
    g_menu_locking = NULL;
    if (window == (g_dragging_window ? g_drag_window : g_size_window))
    {
        g_frame = TRUE;
        g_menu_layers = li;
    }
    Permit();
    if (!g_frame)
    {
        UnlockLayers(li);
        return;
    }
    _frame_invert(window->WScreen);
}

VOID _intuition_ShowTitle ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Screen * screen __asm("a0"),
                                                        register BOOL showIt __asm("d0"));

/* The button is up, or (done: FALSE) the drag is over without a result: only now
 * the window moves or gets its size, once */
static VOID _frame_end(struct IntuitionBase *IntuitionBase, BOOL done)
{
    struct Window *window = g_dragging_window ? g_drag_window : g_size_window;
    struct Screen *screen = window ? window->WScreen : NULL;
    BOOL size = g_sizing_window;
    BOOL asked = g_frame_asked;
    WORD dx = g_frame_x - g_drag_start_x, dy = g_frame_y - g_drag_start_y;
    struct LxaUse use;

    use.what = NULL;
    if (window && !_use_begin(&use, NULL, window))
        window = NULL;
    g_dragging_window = g_sizing_window = g_frame_asked = FALSE;
    g_drag_window = g_size_window = NULL;
    if (g_frame)
    {
        struct Layer_Info *li = g_menu_layers;

        _frame_invert(screen);
        g_frame = FALSE;
        g_menu_layers = NULL;
        UnlockLayers(li);
        if (g_bar_later)
        {
            g_bar_later = FALSE;
            _intuition_ShowTitle(IntuitionBase, screen, (screen->Flags & SHOWTITLE) != 0);
        }
    }
    else if (!asked)
        done = FALSE;       /* (rootless) */
    if (window && done)
    {
        if (asked)          /* no answer: the size stays (probe intuition/dragmsgs) */
            _post_idcmp_message(window, IDCMP_NEWSIZE, 0, 0, window, window->MouseX, window->MouseY);
        else if (!dx && !dy)
            ;
        else if (size)
            _intuition_SizeWindow(IntuitionBase, window, dx, dy);
        else
            _intuition_MoveWindow(IntuitionBase, window, dx, dy);
    }
    _use_end(&use);
}

/* the pointer has moved, no further than the window can (_window_drag_pointer()) */
static VOID _frame_move(struct IntuitionBase *IntuitionBase, WORD x, WORD y)
{
    struct Window *window = g_dragging_window ? g_drag_window : g_size_window;
    WORD dx = x - g_frame_x, dy = y - g_frame_y;

    if (!window || (!dx && !dy))
        return;
    if (g_frame)
        _frame_invert(window->WScreen);
    g_frame_x = x;
    g_frame_y = y;
    if (g_frame)
    {
        g_frame_box.MaxX += dx;
        g_frame_box.MaxY += dy;
        if (g_dragging_window)
        {
            g_frame_box.MinX += dx;
            g_frame_box.MinY += dy;
        }
        _frame_invert(window->WScreen);
    }
    else if (!g_frame_asked)        /* rootless: the window itself follows */
    {
        if (g_dragging_window)
            _intuition_MoveWindow(IntuitionBase, window, dx, dy);
        else
            _intuition_SizeWindow(IntuitionBase, window, dx, dy);
    }
}

/* the menu button while a window is dragged or sized: it stays where and how it
 * was, and the select button holds nothing any more (AmigaOS 3.1, probe
 * intuition/screendepth) */
static VOID _window_drag_cancel(struct IntuitionBase *IntuitionBase)
{
    struct Window *window = g_dragging_window ? g_drag_window : g_size_window;
    struct Gadget *gad = g_held_gadget;

    if (!g_frame && !g_frame_asked)
        _frame_move(IntuitionBase, g_drag_start_x, g_drag_start_y);
    _frame_end(IntuitionBase, FALSE);
    if (gad && gad == g_active_gadget)      /* the sizing gadget */
    {
        gad->Flags &= ~GFLG_SELECTED;
        if (!_is_sys_gadget(gad) && (gad->Flags & GFLG_GADGHIGHBITS) == GFLG_GADGHCOMP)
            _complement_gadget_area(window, NULL, gad);
        _set_active_gadget(NULL, NULL, NULL);
    }
    g_held_gadget = NULL;
}

static VOID _request_wait(struct Window *window);
static VOID _end_request(struct Requester *requester, struct Window *window);
static VOID _screen_wait(UBYTE stage);
static BOOL _button_wanted(const struct Window *closes);
static void _menu_verify_end(struct IntuitionBase *IntuitionBase, UWORD qualifier);
static void _menu_verify_step(struct IntuitionBase *IntuitionBase);
LONG _intuition_Request ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Requester * requester __asm("a0"),
                                                        register struct Window * window __asm("a1"));

/* ask the window (IDCMP_MENUVERIFY, IDCMP_SIZEVERIFY), if it wants that; its
 * message is kept in mind */
static BOOL _menu_verify_ask(struct IntuitionBase *IntuitionBase, struct Window *window, ULONG class, UWORD code)
{
    struct LXAWindowState *state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, window);

    if (!state || state->closing)
        return FALSE;
    state->verify = NULL;       /* one that was never answered counts no longer (probe intuition/verifylost) */
    if (!(window->IDCMPFlags & class))
        return FALSE;
    Forbid();
    if (_post_idcmp_message(window, class, code, g_current_qualifier, NULL,
                            window->MouseX, window->MouseY))
        state->verify = (struct IntuiMessage *)window->UserPort->mp_MsgList.lh_TailPred;
    Permit();
    return TRUE;
}

/* the window has not answered yet */
static BOOL _menu_verify_open(struct IntuitionBase *IntuitionBase, struct Window *window)
{
    struct LXAWindowState *state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, window);

    if (!state || state->closing || !state->verify)
        return FALSE;
    _reap_window_idcmp_replies(window);
    return state->verify != NULL;
}

/* A question that nobody answers ends with the 31st timer event of input.device
 * (every 6 frames), but for MENUWAITING: that waits for the button (AmigaOS 3.1,
 * probes intuition/verifylimit, verifytime, verifywaits).  An answer after that
 * event counts no longer, so this is asked first. */
static BOOL _menu_verify_late(void)
{
    return g_verify_ticks > 30;
}

/* the windows have answered: its menus */
static void _menu_verify_menus(struct Window *window)
{
    g_verify_stage = VERIFY_NONE;
    g_verify_window = NULL;
    if (!g_verify_menus || !_menu_session_start(window))
    {
        /* no menus: only the button is held */
        Forbid();
        if (_window_is_open(window) && !window->FirstRequest)
        {
            g_menu_held = window;
            window->Flags |= WFLG_MENUSTATE;
        }
        Permit();
    }
}

/* the lower limit counts more */
static NOINLINE WORD _between(LONG n, LONG low, LONG high)
{
    return n > high && high > low ? high : n < low || high <= low ? low : n;
}

/* nothing was selected, and the button holds nothing any more */
static NOINLINE void _menu_verify_nothing(struct IntuitionBase *IntuitionBase)
{
    struct Window *window;

    Forbid();
    window = g_verify_window;       /* (NULL: closed) */
    if (window)
        _post_idcmp_message(window, IDCMP_MENUPICK, MENUNULL, g_current_qualifier, NULL, window->MouseX,
                            window->MouseY);
    Permit();
    _menu_verify_end(IntuitionBase, g_current_qualifier);
}

/* the menus are to come: the other windows are asked */
static NOINLINE void _menu_verify_others(struct IntuitionBase *IntuitionBase)
{
    struct Window *w;

    Forbid();
    if (g_verify_window)
        g_verify_stage = VERIFY_WAITING;
    for (w = g_verify_window ? g_verify_window->WScreen->FirstWindow : NULL; w; w = w->NextWindow)
    {
        struct LXAWindowState *state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, w);

        if (w != g_verify_window && _menu_verify_ask(IntuitionBase, w, IDCMP_MENUVERIFY, MENUWAITING))
            state->menu_waits = TRUE;
    }
    Permit();
}

/*
 * The menu button in a window with a requester of SetDMRequest() (AmigaOS 3.1,
 * probes intuition/dmrequest, dmtiming): a second press within the time of a double
 * click opens it, once IDCMP_REQVERIFY is answered.  Until then nobody hears of
 * keys and buttons.  When the time is over, or the pointer goes too far, the menus
 * come, or if the button is up the window hears that nothing was selected.
 */
static void _dm_step(struct IntuitionBase *IntuitionBase, BOOL moved)
{
    const struct timeval *limit = &((struct LXAIntuitionBase *)IntuitionBase)->ActivePrefs.DoubleClick;
    struct Window *window = g_verify_window;
    struct Requester *req;
    struct LxaUse use;

    if (g_verify_stage == VERIFY_DM_ASKED)
    {
        if (_menu_verify_late())
        {
            _menu_verify_end(IntuitionBase, g_current_qualifier);
            return;
        }
        if (_menu_verify_open(IntuitionBase, window))
            return;
        g_dm_opening = req = window->DMRequest;
        _menu_verify_end(IntuitionBase, g_current_qualifier);
        if (!req)
            return;
        if (req->Flags & POINTREL)      /* at the pointer, inside the borders */
        {
            WORD ox = window->Flags & WFLG_GIMMEZEROZERO ? window->BorderLeft : 0;
            WORD oy = window->Flags & WFLG_GIMMEZEROZERO ? window->BorderTop : 0;

            req->LeftEdge = _between(window->MouseX + req->RelLeft, window->BorderLeft,
                                     window->Width - window->BorderRight - req->Width) - ox;
            req->TopEdge = _between(window->MouseY + req->RelTop, window->BorderTop,
                                    window->Height - window->BorderBottom - req->Height) - oy;
            req->Flags |= REQACTIVE;    /* (it stays there) */
        }
        /* (it may wait for the layers, and the program close the window) */
        if (_use_begin(&use, NULL, window))
        {
            _intuition_Request(IntuitionBase, req, window);
            _use_end(&use);
        }
        g_dm_opening = NULL;
    }
    else if (moved || (LONG)(emucall0(EMU_CALL_TIMER_FRAMES) - g_verify_frame) >
                      (LONG)(limit->tv_secs * 50 + limit->tv_micro / 20000))
    {
        if (g_verify_stage == VERIFY_DM)
        {
            _menu_verify_others(IntuitionBase);
            _menu_verify_step(IntuitionBase);
        }
        else
            _menu_verify_nothing(IntuitionBase);
    }
}

/* what the answers that have come allow; input.device's task comes here with
 * every VBlank as long as one is missing */
static void _menu_verify_step(struct IntuitionBase *IntuitionBase)
{
    struct Window *window = g_verify_window, *w;
    struct LxaUse use;

    if (g_frame_asked)
    {
        if (_menu_verify_late())
        {
            if (_use_begin(&use, NULL, g_size_window))
            {
                g_late_window = g_size_window;
                _window_drag_cancel(IntuitionBase);
                _use_end(&use);
            }
        }
        else if (!_menu_verify_open(IntuitionBase, g_size_window))
        {
            g_frame_asked = FALSE;
            _frame_begin();
        }
    }
    if (g_verify_stage == VERIFY_HOT)
    {
        if (_menu_verify_late())
        {
            g_late_window = window;
            _menu_verify_nothing(IntuitionBase);
            return;
        }
        if (_menu_verify_open(IntuitionBase, window))
            return;
        Forbid();
        /* (a double click is waited for before the others are asked, probe
         * intuition/dmothers) */
        if (g_verify_stage == VERIFY_HOT && g_verify_menus && window->DMRequest)
            g_verify_stage = VERIFY_DM;
        else if (g_verify_stage == VERIFY_HOT)
            _menu_verify_others(IntuitionBase);
        Permit();
    }
    Forbid();
    window = g_verify_window;
    w = NULL;
    if (g_verify_stage == VERIFY_WAITING)
        for (w = window->WScreen->FirstWindow; w && !_menu_verify_open(IntuitionBase, w); w = w->NextWindow)
            ;
    Permit();
    if (g_verify_stage == VERIFY_WAITING)
    {
        if (!w)
            _menu_verify_menus(window);
    }
    else if (g_verify_stage >= VERIFY_DM)
        _dm_step(IntuitionBase, FALSE);
}

static void _menu_verify_start(struct IntuitionBase *IntuitionBase, struct Window *window, BOOL menus)
{
    Forbid();
    if (!_window_is_open(window))
    {
        Permit();
        return;
    }
    g_verify_menus = menus;
    g_verify_stage = VERIFY_HOT;
    g_verify_window = window;
    g_verify_frame = emucall0(EMU_CALL_TIMER_FRAMES);
    g_verify_ticks = 0;
    g_verify_x = window->WScreen->MouseX;
    g_verify_y = window->WScreen->MouseY;
    _menu_verify_ask(IntuitionBase, window, IDCMP_MENUVERIFY, MENUHOT);
    Permit();
    _menu_verify_step(IntuitionBase);
}

/* the menu button is up: who was told to wait hears of it */
static void _menu_verify_end(struct IntuitionBase *IntuitionBase, UWORD qualifier)
{
    struct Screen *screen;
    struct Window *w;

    g_verify_stage = VERIFY_NONE;
    g_verify_window = NULL;
    Forbid();
    for (screen = IntuitionBase->FirstScreen; screen; screen = screen->NextScreen)
        for (w = screen->FirstWindow; w; w = w->NextWindow)
        {
            struct LXAWindowState *state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, w);

            if (state && state->menu_waits)
            {
                state->menu_waits = FALSE;
                /* also over a requester (probe intuition/reqinput) */
                g_verify_tells = TRUE;
                _post_idcmp_message(w, IDCMP_MOUSEBUTTONS, MENUUP, qualifier, NULL, w->MouseX, w->MouseY);
                g_verify_tells = FALSE;
            }
        }
    Permit();
}

/* VBlank interrupt */
BOOL _intuition_menu_verify_pending(void)
{
    return g_frame_asked || g_verify_stage >= VERIFY_HOT;
}

static VOID _intuition_do_mouse_button(struct IntuitionBase *IntuitionBase,
                                       struct LxaUse *use,
                                       struct Screen *screen,
                                       struct Window *window,
                                       WORD mouseX,
                                       WORD mouseY,
                                       UWORD code,
                                       UWORD qualifier,
                                       BOOL dispatch_input_device)
{
    struct InputEvent input_event;

    input_event.ie_NextEvent = NULL;
    input_event.ie_Class = IECLASS_RAWMOUSE;
    input_event.ie_SubClass = 0;
    input_event.ie_Code = code;
    input_event.ie_Qualifier = qualifier;
    /* (ie_X/ie_Y and ie_EventAddress are one field); deltas: none left */
    input_event.ie_X = qualifier & IEQUALIFIER_RELATIVEMOUSE ? 0 : mouseX;
    input_event.ie_Y = qualifier & IEQUALIFIER_RELATIVEMOUSE ? 0 : mouseY;

    if (dispatch_input_device)
        _input_device_dispatch_event(&input_event);
    /* a window that is being closed is hit, but nobody's any more; another one
     * and its gadgets stay until the event is done */
    if (!_use_begin(&use[0], NULL, window))
        window = NULL;
    if (!_use_begin(&use[1], screen, NULL))
        screen = NULL;
    _use_begin(&use[2], g_held_screen, NULL);

    DPRINTF(LOG_DEBUG, "_intuition: MouseButton code=0x%02x qual=0x%04x at (%d,%d)\n",
            code, qualifier, mouseX, mouseY);

    if (code == SELECTDOWN)
        g_select_unheard = FALSE;
    if (code & IECODE_UP_PREFIX)
        g_late_window = NULL;

    /* an active BOOPSI gadget gets every button (GM_HANDLEINPUT) */
    if (g_cg_gad && !g_menu_mode)
    {
        if (_cg_handleinput(&input_event, mouseX, mouseY))
            return;
        if (!_window_is_open(window))
            window = NULL;
        if (!_screen_is_open(screen))
            screen = NULL;
    }

    if (_screen_depth_button(IntuitionBase, screen, mouseX, mouseY, code))
        return;

    /* the select button does nothing while the menu button is held, but what it
     * held before ends (probe intuition/screendepth) */
    if (code == SELECTDOWN && (g_dragging_window || g_sizing_window))
        return;         /* a handler took the release: the next one ends it */
    if (_menu_button_held() &&
        (code == SELECTDOWN || (code == SELECTUP && !g_held_gadget && !g_dragging_window && !g_sizing_window)))
        return;

    if (code == MENUDOWN && (g_dragging_window || g_sizing_window))
    {
        _window_drag_cancel(IntuitionBase);
        if (_pointer_untold(mouseX, mouseY))
            _post_pointer_move(IntuitionBase, mouseX, mouseY, qualifier);
        return;
    }

    /* the pointer is over no window: what is held ends all the same.  The menu
     * button and releases are the active window's, a press of the select button
     * is nobody's, and then its release is not either (probe
     * intuition/screendepth) */
    if (!window && code == SELECTDOWN)
    {
        g_select_unheard = TRUE;
        /* behind all windows and the title bar: none is active any more (probe
         * intuition/depthlist) */
        if (screen && !_user_holds() && !WhichLayer(&screen->LayerInfo, mouseX, mouseY))
        {
            _active_gadget_end();
            _draw_deactivated(_active_window_change(IntuitionBase, NULL), NULL);
        }
    }
    if (code == SELECTUP && g_select_unheard && !_user_holds())
        return;
    if (!window)
        window = g_dragging_window ? g_drag_window : g_menu_mode ? g_menu_window :
                 code == MENUDOWN && g_menu_held ? g_menu_held :
                 code == SELECTUP && g_held_gadget ? g_held_window :
                 code == MENUUP && g_menu_held ? g_menu_held :
                 code == MENUUP && g_verify_window ? g_verify_window :
                 code != SELECTDOWN ? _pointer_window(IntuitionBase) : NULL;
    if (!window)
        return;

    BOOL gadgetUsed = FALSE;    /* what a gadget, the drag bar or the menus use is no IDCMP_MOUSEBUTTONS */
    BOOL move = FALSE;          /* a pointer move is to be reported after the button */

    {
        WORD relX = mouseX - window->LeftEdge;
        WORD relY = mouseY - window->TopEdge;

        DPRINTF(LOG_DEBUG, "_intuition: MouseButton: window=0x%08lx at (%d,%d) size=(%d,%d) rel=(%d,%d)\n",
                (ULONG)window, window->LeftEdge, window->TopEdge, window->Width, window->Height, relX, relY);

        if (code == SELECTDOWN && g_held_gadget)
        {
            /* a second press without a release: nothing (AmigaOS 3.1, probe
             * intuition/gadheld) */
            gadgetUsed = TRUE;
        }
        else if (code == SELECTDOWN)
        {
            if (!(window->Flags & WFLG_WINDOWACTIVE))
            {
                _intuition_ActivateWindow(IntuitionBase, window);
                if (!_window_is_open(window))
                    return;     /* closed by a gadget class */
                move = TRUE;    /* the first it hears of the pointer (probe intuition/gadactive) */
            }

            struct Requester *req;
            struct Gadget *gad = _find_gadget_at_pos(window, relX, relY, &req);
            DPRINTF(LOG_DEBUG, "_intuition: SELECTDOWN relX=%d relY=%d gad=0x%08lx firstGad=0x%08lx type=0x%04x\n",
                    relX, relY, (ULONG)gad, (ULONG)window->FirstGadget,
                    gad ? gad->GadgetType : 0xFFFF);
            if (gad != g_active_gadget)
            {
                _active_gadget_end();
                if (!_click_goes_on(window, req, gad))
                    return;
            }
            if (_is_sys_gadget(gad) && (gad->GadgetType & GTYP_SYSTYPEMASK) == GTYP_WDRAGGING)
            {
                gad = NULL;
                gadgetUsed = TRUE;
                g_dragging_window = TRUE;
                g_drag_window = window;
                _frame_init(window, mouseX, mouseY);
            }
            if (gad)
                gadgetUsed = TRUE;
            if (gad && _cg_goactive(window, req, gad, &input_event, mouseX, mouseY))
            {
                /* a BOOPSI custom gadget handles the click itself */
                if (g_cg_gad == gad)
                {
                    g_held_gadget = gad;
                    g_held_window = window;
                    /* where the pointer went before the press (probe intuition/reqcust) */
                    if (_pointer_untold(mouseX, mouseY))
                    {
                        move = FALSE;
                        _post_pointer_move(IntuitionBase, mouseX, mouseY, qualifier);
                        input_event.ie_Code = IECODE_NOBUTTON;
                        _cg_handleinput(&input_event, mouseX, mouseY);
                    }
                }
            }
            else if (gad && gad == g_active_gadget && _is_string_gadget(gad))
            {
                /* active already: no second GADGETDOWN */
                g_held_gadget = gad;
                g_held_window = window;
                _string_gadget_click(window, req, gad, &input_event, relX);
            }
            else if (gad)
            {
                DPRINTF(LOG_DEBUG, "_intuition: SELECTDOWN on gadget type=0x%04x\n",
                        gad->GadgetType);

                BOOL held = TRUE;
                BOOL already = gad == g_active_gadget;      /* by ActivateGadget() */

                _set_active_gadget(gad, window, req);
                g_held_gadget = gad;
                g_held_window = window;

                BOOL tracked = _is_tracked_boolean(gad);

                g_gt_down_code = 0;
                if (tracked)
                {
                    _boolean_press(window, req, gad);
                    held = (gad->Activation & GACT_RELVERIFY) != 0;
                }
                else if ((gad->GadgetType & GTYP_GTYPEMASK) != GTYP_CUSTOMGADGET)
                    gad->Flags |= GFLG_SELECTED;

                if (tracked)
                    ;
                else if ((gad->GadgetType & GTYP_GTYPEMASK) == GTYP_PROPGADGET)
                {
                    held = _prop_select_down(window, req, gad, mouseX, mouseY);
                    if (!held)
                    {
                        gad->Flags &= ~GFLG_SELECTED;
                        _gadtools_SnapSlider(gad);
                    }
                    _render_gadget(window, req, gad);
                    g_gt_down_code = _gadtools_PropLevel(gad);
                }
                else if (_gadtools_IsGadTools(gad))
                {
                    if (gad->Activation & GACT_IMMEDIATE)
                    {
                        LONG gbl, gbt, gbw, gbh;
                        _gadget_hit_box(window, req, gad, &gbl, &gbt, &gbw, &gbh);
                        g_gt_down_code = _gadtools_HandleClick(gad, relX - gbl, relY - gbt);
                        if (g_gt_down_code < 0)
                            g_gt_down_code = 0;
                        _gadtools_MarkPalette(gad, TRUE);
                    }
                    _render_gadget(window, req, gad);
                }

                if ((gad->GadgetType & GTYP_SYSGADGET) &&
                    (gad->GadgetType & GTYP_SYSTYPEMASK) == GTYP_SIZING)
                {
                    DPRINTF(LOG_DEBUG, "_intuition: Starting window resize: window=0x%08lx size=(%d,%d)\n",
                            (ULONG)window, window->Width, window->Height);

                    g_sizing_window = TRUE;
                    g_size_window = window;
                    _frame_init(window, mouseX, mouseY);
                }

                if ((gad->GadgetType & GTYP_GTYPEMASK) == GTYP_STRGADGET)
                {
                    _string_gadget_begin(gad);
                    _string_gadget_click(window, req, gad, &input_event, relX);
                    if (g_active_gadget != gad)
                        return;     /* its edit hook, or another task meanwhile */
                }

                if ((gad->Activation & GACT_IMMEDIATE) && !already)
                {
                    _post_idcmp_message(window, IDCMP_GADGETDOWN, (UWORD)g_gt_down_code,
                                       qualifier, gad, relX, relY);
                }
                /* where the pointer went before the press, unless that ended at
                 * once (probes gadtools/filtercode, intuition/reqbool) */
                if (held && !already && (gad->Activation & GACT_FOLLOWMOUSE) &&
                    !(window->Flags & WFLG_REPORTMOUSE) && _pointer_untold(mouseX, mouseY))
                    _post_pointer_move(IntuitionBase, mouseX, mouseY, qualifier);

                if (!tracked && (gad->Flags & GFLG_GADGHIGHBITS) == GFLG_GADGHCOMP &&
                    (gad->GadgetType & GTYP_GTYPEMASK) != GTYP_CUSTOMGADGET &&
                    (gad->GadgetType & GTYP_GTYPEMASK) != GTYP_PROPGADGET &&
                    (gad->GadgetType & GTYP_GTYPEMASK) != GTYP_STRGADGET)
                {
                    _complement_gadget_area(window, req, gad);
                }

                if (!held)
                {
                    BOOL ends = req && (gad->Activation & GACT_ENDGADGET);

                    /* beside the knob, or without GACT_RELVERIFY: done, the
                     * button's release is no gadget's, and when it ends its requester
                     * the press is the window's, too (probe intuition/reqbool) */
                    _set_active_gadget(NULL, NULL, NULL);
                    if (gad->Activation & GACT_RELVERIFY)
                        _post_idcmp_message(window, IDCMP_GADGETUP, (UWORD)g_gt_down_code,
                                            qualifier, gad, relX, relY);
                    else if (ends)
                        gadgetUsed = FALSE;
                    g_held_gadget = NULL;
                    if (ends)
                        _end_request(req, window);
                }
            }
        }
        else if (code == SELECTUP)
        {
            if (g_active_gadget && !g_held_gadget)
            {
                /* active for the keyboard only, the press was not its */
                gadgetUsed = TRUE;
            }
            else if (g_active_gadget && g_active_window)
            {
                gadgetUsed = TRUE;
                struct Gadget *gad = g_active_gadget;
                struct Window *activeWin = g_active_window;
                struct Requester *req = g_active_req;
                WORD activeRelX = mouseX - activeWin->LeftEdge;
                WORD activeRelY = mouseY - activeWin->TopEdge;
                BOOL inside = _point_in_gadget(activeWin, req, gad, activeRelX, activeRelY);
                BOOL ends = req && (gad->Activation & GACT_ENDGADGET) && (gad->Activation & GACT_RELVERIFY) &&
                            !_is_string_gadget(gad) &&
                            (inside || (gad->GadgetType & GTYP_GTYPEMASK) == GTYP_PROPGADGET);

                DPRINTF(LOG_DEBUG, "_intuition: SELECTUP gadtype=0x%04x inside=%d isSys=%d isStr=%d\n",
                        gad->GadgetType, inside,
                        (gad->GadgetType & GTYP_SYSGADGET) ? 1 : 0,
                        ((gad->GadgetType & GTYP_GTYPEMASK) == GTYP_STRGADGET) ? 1 : 0);

                DPRINTF(LOG_DEBUG, "_intuition: SELECTUP on gadget type=0x%04x inside=%d\n",
                        gad->GadgetType, inside);

                if ((gad->GadgetType & GTYP_GTYPEMASK) == GTYP_STRGADGET)
                {
                    /* it stays active, for the keyboard */
                    _render_gadget(activeWin, req, gad);
                }
                else if ((gad->GadgetType & GTYP_GTYPEMASK) == GTYP_PROPGADGET)
                {
                    struct PropInfo *pi = (struct PropInfo *)gad->SpecialInfo;
                    UWORD level_code = 0;

                    gad->Flags &= ~GFLG_SELECTED;

                    if (pi)
                    {
                        LONG level = _gadtools_PropLevel(gad);
                        _gadtools_UpdateSliderLevelDisplay(gad, level);
                        level_code = (UWORD)level;

                        DPRINTF(LOG_DEBUG, "_intuition: Prop SELECTUP: pot=%u level=%ld\n", pi->HorizPot, level);
                    }
                    _gadtools_SnapSlider(gad);
                    _render_gadget(activeWin, req, gad);

                    if (gad->Activation & GACT_RELVERIFY)
                    {
                        _post_idcmp_message(activeWin, IDCMP_GADGETUP, level_code,
                                           qualifier, gad, activeRelX, activeRelY);
                    }

                    _set_active_gadget(NULL, NULL, NULL);
                }
                else
                {
                    BOOL tracked = _is_tracked_boolean(gad);

                    if (tracked)
                        _boolean_track(activeWin, req, gad, inside);
                    if (_gadtools_IsCheckbox(gad))
                    {
                        if (inside)
                        {
                            _gadtools_SetCheckboxState(gad,
                                                       _gadtools_GetCheckboxState(gad) ? FALSE : TRUE);
                        }
                        /* a checked GadTools checkbox stays GFLG_SELECTED (AmigaOS 3.1) */
                        if (_gadtools_GetCheckboxState(gad))
                            gad->Flags |= GFLG_SELECTED;
                        else
                            gad->Flags &= ~GFLG_SELECTED;
                    }
                    else if (_gadtools_IsCycle(gad))
                    {
                        UWORD active = _gadtools_GetCycleState(gad);

                        if (inside)
                            active = _gadtools_AdvanceCycleState(gad);

                        gad->Flags &= ~GFLG_SELECTED;

                        if (inside && (gad->Activation & GACT_RELVERIFY))
                        {
                            _post_idcmp_message(activeWin, IDCMP_GADGETUP, active,
                                               qualifier, gad, activeRelX, activeRelY);
                        }
                    }
                    else if (tracked)
                    {
                        if (inside && !(gad->Activation & GACT_TOGGLESELECT) && (gad->Activation & GACT_RELVERIFY))
                            _boolean_select(activeWin, req, gad, FALSE);
                    }
                    else
                    {
                        gad->Flags &= ~GFLG_SELECTED;
                    }

                    /* released beside it, or without GACT_RELVERIFY: for the
                     * window that is a button event (AmigaOS 3.1, probes
                     * intuition/reportmouse, relverify) */
                    if ((!inside || !(gad->Activation & GACT_RELVERIFY)) &&
                        !(gad->GadgetType & GTYP_SYSGADGET) && !_is_sys_gadget(gad))
                        gadgetUsed = FALSE;

                    if (_gadtools_IsPalette(gad))
                        _palette_track(activeWin, req, gad, activeRelX, activeRelY);

                    /* a palette reports wherever it is released */
                    if (!inside && _gadtools_IsPalette(gad))
                    {
                        gadgetUsed = TRUE;
                        _post_idcmp_message(activeWin, IDCMP_GADGETUP, (UWORD)g_gt_down_code,
                                            qualifier, gad, activeRelX, activeRelY);
                    }

                    /* a cycle gadget posted its GADGETUP above (once, as on 3.1) */
                    if (inside && !_gadtools_IsCycle(gad))
                    {
                        LONG up_code = 0;
                        if (_gadtools_IsPalette(gad))
                            up_code = g_gt_down_code;
                        else if (_gadtools_IsCheckbox(gad))
                            up_code = _gadtools_GetCheckboxState(gad);
                        else if (_gadtools_IsGadTools(gad) && !(gad->Activation & GACT_IMMEDIATE))
                        {
                            LONG gbl, gbt, gbw, gbh;
                            _gadget_hit_box(activeWin, req, gad, &gbl, &gbt, &gbw, &gbh);
                            up_code = _gadtools_HandleClick(gad, activeRelX - gbl, activeRelY - gbt);
                            if (up_code < 0)
                                up_code = 0;
                        }
                        if (gad->GadgetType & GTYP_SYSGADGET)
                        {
                            _handle_sys_gadget_verify(activeWin, gad, qualifier);
                        }
                        else if (gad->Activation & GACT_RELVERIFY)
                        {
                            _post_idcmp_message(activeWin, IDCMP_GADGETUP, (UWORD)up_code,
                                               qualifier, gad, activeRelX, activeRelY);
                        }
                    }

                    if (_gadtools_IsGadTools(gad))
                    {
                        _gadtools_MarkPalette(gad, FALSE);
                        _render_gadget(activeWin, req, gad);
                    }
                    else if (!tracked && (gad->Flags & GFLG_GADGHIGHBITS) == GFLG_GADGHCOMP &&
                             (gad->GadgetType & GTYP_GTYPEMASK) != GTYP_CUSTOMGADGET)
                    {
                        _complement_gadget_area(activeWin, req, gad);
                    }

                    _set_active_gadget(NULL, NULL, NULL);
                }
                if (ends)
                {
                    g_held_gadget = NULL;
                    _end_request(req, activeWin);
                }
            }

            if (g_dragging_window || g_sizing_window)
            {
                gadgetUsed = TRUE;
                /* a dragged window has the pointer where it had it before */
                if (g_dragging_window)
                {
                    g_told_x += g_frame_x - g_drag_start_x;
                    g_told_y += g_frame_y - g_drag_start_y;
                }
                _frame_end(IntuitionBase, TRUE);
                move = _pointer_untold(mouseX, mouseY);
            }
        }
        else if (code == MENUDOWN && g_verify_stage == VERIFY_DM_UP)
        {
            gadgetUsed = TRUE;
            g_verify_stage = VERIFY_DM_ASKED;
            g_verify_ticks = 0;
            _menu_verify_ask(IntuitionBase, g_verify_window, IDCMP_REQVERIFY, 0);
            _dm_step(IntuitionBase, FALSE);
        }
        else if ((code == MENUDOWN || code == MENUUP) && g_held_gadget && !_is_string_gadget(g_held_gadget) &&
                 !_menu_button_held())
        {
            /* while the user holds a gadget there are no menus, and nobody hears of
             * the button (probe intuition/gadmenu) */
            gadgetUsed = TRUE;
        }
        else if (code == MENUDOWN && _menu_button_held())
        {
            /* a second press without a release: nothing (AmigaOS 3.1, probe
             * intuition/menusession) */
            gadgetUsed = TRUE;
        }
        else if (code == MENUDOWN)
        {
            /* the menus are the active window's, wherever the pointer is
             * (probe intuition/gadactive), and it has none with WFLG_RMBTRAP, the
             * menu bar included (probe intuition/menuverify) */
            struct Window *menuWin = NULL;
            struct Window *owner;

            /* before that an active gadget ends, also with WFLG_RMBTRAP (probe
             * intuition/menukeys), a string gadget that is held as well (gadmenu) */
            g_held_gadget = NULL;
            _active_gadget_end();
            owner = IntuitionBase->ActiveWindow;
            if (!_window_is_open(owner))
                return;

            /* none under a requester: nobody is asked, and nothing waits for the
             * layers (probe intuition/menureq) */
            if (!(owner->Flags & (WFLG_RMBTRAP | WFLG_INREQUEST)))
            {
                menuWin = _intuition_menu_window((struct LXAIntuitionBase *)IntuitionBase, owner);
                gadgetUsed = TRUE;
            }
            g_move_kept = FALSE;
            if (menuWin)
                _menu_verify_start(IntuitionBase, menuWin, menuWin->WScreen == screen);
        }
        else if (code == MENUUP)
        {
             DPRINTF(LOG_DEBUG, "_intuition: MENUUP at (%d,%d), g_menu_mode=%d, g_active_menu=0x%08lx, g_active_item=0x%08lx\n",
                     mouseX, mouseY, g_menu_mode, (ULONG)g_active_menu, (ULONG)g_active_item);

            if (g_verify_stage >= VERIFY_DM)
                return;
            if (g_menu_mode && g_menu_window)
            {
                gadgetUsed = TRUE;
                _menu_session_end(TRUE, mouseX, mouseY, qualifier);
            }
            else if (g_verify_stage == VERIFY_HOT || g_verify_stage == VERIFY_WAITING)
            {
                /* nobody waits for the answers any more */
                struct Window *asked = g_verify_window;

                gadgetUsed = TRUE;
                _post_idcmp_message(asked, IDCMP_MOUSEBUTTONS, MENUUP, qualifier, NULL,
                                    mouseX - asked->LeftEdge, mouseY - asked->TopEdge);
                _post_idcmp_message(asked, IDCMP_MENUPICK, MENUNULL, qualifier, NULL,
                                    mouseX - asked->LeftEdge, mouseY - asked->TopEdge);
            }
            else if (g_menu_held)
            {
                gadgetUsed = TRUE;
                _post_idcmp_message(g_menu_held, IDCMP_MENUPICK, MENUNULL, qualifier, NULL,
                                    mouseX - g_menu_held->LeftEdge, mouseY - g_menu_held->TopEdge);
                g_menu_held->Flags &= ~WFLG_MENUSTATE;
                g_menu_held = NULL;
            }
            _menu_verify_end(IntuitionBase, qualifier);
            /* also a move before that which nobody heard of (probe intuition/nowindow) */
            move = gadgetUsed && (g_move_kept || _pointer_untold(mouseX, mouseY));
        }

        /* buttons are the active window's, wherever the pointer is; without one
         * nobody hears of them (probe intuition/gadactive) */
        window = _pointer_window(IntuitionBase);
        if (!gadgetUsed && window)
        {
            WORD btnMsgX, btnMsgY;

            _compute_idcmp_mouse_coords(window, IDCMP_MOUSEBUTTONS, mouseX, mouseY, &btnMsgX, &btnMsgY);
            _post_idcmp_message(window, IDCMP_MOUSEBUTTONS, code,
                               qualifier, window, btnMsgX, btnMsgY);
            /* a program that calls ReportMouse() when the pointer has moved
             * already hears of it with the next button (probe
             * intuition/latemove): AmigaWriter marks text so */
            move = _pointer_untold(mouseX, mouseY);
        }
        if (move)
            _post_pointer_move(IntuitionBase, mouseX, mouseY, qualifier);
    }
}

/* a window was taken to be dragged or sized (input.device's task holds nothing) */
static VOID _frame_press(struct IntuitionBase *IntuitionBase)
{
    struct Window *window;

    if (g_frame || g_frame_asked || (!g_dragging_window && !g_sizing_window))
        return;
    Forbid();
    window = g_size_window;
    if (window && _menu_verify_ask(IntuitionBase, window, IDCMP_SIZEVERIFY, 0))
    {
        g_frame_asked = TRUE;
        g_verify_ticks = 0;
    }
    Permit();
    /* rootless: a frame would end where the window's host window does, so the
     * window itself follows the pointer */
    if (emucall0(EMU_CALL_INT_GET_ROOTLESS))
        g_frame_asked = FALSE;
    else if (g_frame_asked)
        _menu_verify_step(IntuitionBase);
    else
        _frame_begin();
}

static VOID _intuition_handle_mouse_button_event(struct IntuitionBase *IntuitionBase,
                                                 struct Screen *screen,
                                                 struct Window *window,
                                                 WORD mouseX,
                                                 WORD mouseY,
                                                 UWORD code,
                                                 UWORD qualifier,
                                                 BOOL dispatch_input_device)
{
    struct LxaUse use[3];
    WORD i;

    use[0].what = use[1].what = use[2].what = NULL;
    _intuition_do_mouse_button(IntuitionBase, use, screen, window, mouseX, mouseY, code, qualifier,
                               dispatch_input_device);
    for (i = 0; i < 3; i++)
        _use_end(&use[i]);
    /* Whoever used the button up in there (a BOOPSI gadget may) and wherever it
     * returned: nothing stays held longer than its button.  Only now:
     * RemoveGList() and CloseWindow() may be waiting for it. */
    if (code == SELECTDOWN)
        _frame_press(IntuitionBase);
    else if (code == SELECTUP)
    {
        g_held_gadget = NULL;
        _frame_end(IntuitionBase, TRUE);
        _screen_depth_drop();
    }
    else if (code == MENUUP)
    {
        _menu_session_end(TRUE, mouseX, mouseY, qualifier);
        g_menu_held = NULL;
        if (g_verify_stage == VERIFY_DM)
            g_verify_stage = VERIFY_DM_UP;
        else if (g_verify_stage < VERIFY_DM)
            _menu_verify_end(IntuitionBase, qualifier);
    }
    _activate_put_off(IntuitionBase);
}

/* the pointer is in the open sub-menu: over which of its items, if any */
static BOOL _menu_in_submenu(WORD mouseX, WORD mouseY, struct MenuItem **subitem)
{
    WORD x, y, width, height, ox = 0, oy = 0;

    *subitem = NULL;
    if (!_get_active_submenu_box(g_menu_window, &x, &y, &width, &height) ||
        mouseX < x || mouseX >= x + width || mouseY < y || mouseY >= y + height)
        return FALSE;
    _get_menu_submenu_origin(g_menu_window, g_active_menu, g_active_item, &ox, &oy);
    *subitem = _find_item_in_chain_at_pos(g_active_item->SubItem, mouseX - ox, mouseY - oy);
    return TRUE;
}

/* Menu tracking while the menu button is held: pointer at screen (mouseX, mouseY). */
static void _menu_track_pointer(struct Screen *screen, WORD mouseX, WORD mouseY)
{
    BOOL needRedraw = FALSE;
    struct Menu *oldMenu = g_active_menu;
    struct MenuItem *oldItem = g_active_item;

    DPRINTF(LOG_DEBUG, "_intuition: pointerpos in menu_mode: mouse=(%d,%d) BarH=%d g_active_menu=0x%08lx g_active_item=0x%08lx\n",
            mouseX, mouseY, (int)screen->BarHeight, (ULONG)g_active_menu, (ULONG)g_active_item);

    if (mouseY < screen->BarHeight + 1)
    {
        struct Menu *newMenu = _find_menu_at_x(g_menu_window, mouseX);
        /* AmigaOS 3.1 keeps the last menu open while the pointer is
         * over a part of the bar without a menu title */
        if (!newMenu)
            newMenu = g_active_menu;
        /* none of the items is selected, also back on the open menu's title
         * (golden kickpascal-submenus) */
        if (newMenu != g_active_menu || g_active_item || g_active_subitem)
        {
            g_active_menu = newMenu;
            g_active_item = NULL;
            g_active_subitem = NULL;
            needRedraw = TRUE;
        }
    }
    else if (g_active_menu && g_active_menu->FirstItem)
    {
        struct MenuItem *newSubItem;

        if (_menu_in_submenu(mouseX, mouseY, &newSubItem))
        {
            if (newSubItem != g_active_subitem)
            {
                g_active_subitem = newSubItem;
                needRedraw = TRUE;
            }
        }
        else
        {
            WORD menuTop, menuLeft;
            WORD itemX, itemY;
            _menu_item_origin(screen, g_active_menu, &menuLeft, &menuTop);
            itemX = mouseX - menuLeft;
            itemY = mouseY - menuTop;
            struct MenuItem *newItem = _find_item_at_pos(g_active_menu, itemX, itemY);

            DPRINTF(LOG_DEBUG, "_intuition: menu_item_hit: menuTop=%d menuLeft=%d itemX=%d itemY=%d newItem=0x%08lx BarHBorder=%d LeftEdge=%d\n",
                    (int)menuTop, (int)menuLeft, (int)itemX, (int)itemY, (ULONG)newItem, (int)screen->BarHBorder, (int)g_active_menu->LeftEdge);

            if (newItem != g_active_item)
            {
                g_active_item = newItem;
                /* a sub-menu that opens under the pointer */
                _menu_in_submenu(mouseX, mouseY, &g_active_subitem);
                needRedraw = TRUE;
            }
            else if (g_active_subitem)
            {
                g_active_subitem = NULL;
                needRedraw = TRUE;
            }
        }
    }
    else
    {
        if (g_active_item || g_active_subitem)
        {
            g_active_item = NULL;
            g_active_subitem = NULL;
            needRedraw = TRUE;
        }
    }

    if (needRedraw)
    {
        _menu_sync_drawn_flags();
        if (_menu_hover_redraw_can_repaint_in_place(g_menu_window,
                                                    oldMenu,
                                                    oldItem))
        {
            _render_menu_items_in_place(g_menu_window);
        }
        else
        {
            if (oldMenu || g_active_menu)
                _restore_menu_dropdown_area(g_menu_window->WScreen);

            _render_menu_bar(g_menu_window);

            if (g_active_menu)
            {
                _save_dropdown_for_menu(g_menu_window, g_active_menu);
                _render_menu_items(g_menu_window);
            }
        }
    }
}

static VOID _intuition_handle_pointerpos_event(struct IntuitionBase *IntuitionBase,
                                               struct Screen *screen,
                                               WORD mouseX,
                                               WORD mouseY,
                                               UWORD qualifier,
                                               BOOL dispatch_input_device)
{
    struct InputEvent input_event;
    struct LxaUse use[2];
    BOOL told = FALSE;

    input_event.ie_NextEvent = NULL;
    input_event.ie_Class = IECLASS_POINTERPOS;
    input_event.ie_SubClass = 0;
    input_event.ie_Code = 0;
    input_event.ie_Qualifier = qualifier;
    input_event.ie_X = mouseX;
    input_event.ie_Y = mouseY;

    if (dispatch_input_device)
        _input_device_dispatch_event(&input_event);
    if (!_use_begin(&use[0], screen, NULL))
        screen = NULL;
    _use_begin(&use[1], g_held_screen, NULL);

    if (g_cg_gad && !g_menu_mode)
    {
        struct InputEvent move = input_event;
        move.ie_Class = IECLASS_RAWMOUSE;
        move.ie_Code = IECODE_NOBUTTON;
        /* the window hears of it before what the gadget says (AmigaOS 3.1,
         * probe intuition/propgheld) */
        told = !_menu_button_held();
        if (told && _pointer_untold(mouseX, mouseY))
            _post_pointer_move(IntuitionBase, mouseX, mouseY, qualifier);
        _cg_handleinput(&move, mouseX, mouseY);
        if (!_screen_is_open(screen))
            screen = NULL;
    }

    if (g_verify_stage == VERIFY_DM || g_verify_stage == VERIFY_DM_UP)
    {
        WORD dx = g_verify_window->WScreen->MouseX - g_verify_x, dy = g_verify_window->WScreen->MouseY - g_verify_y;

        if (dx < -10 || dx > 10 || dy < -5 || dy > 5)
            _dm_step(IntuitionBase, TRUE);
    }

    if (g_menu_mode && g_menu_window && screen)
        _menu_track_pointer(screen, mouseX, mouseY);

    /* (the pointer stays where the window can follow: _window_drag_pointer()) */
    _frame_move(IntuitionBase, mouseX, mouseY);

    if (g_active_gadget && g_active_window &&
        (g_active_gadget->GadgetType & GTYP_GTYPEMASK) == GTYP_PROPGADGET)
        _prop_drag(g_active_window, g_active_req, g_active_gadget, mouseX, mouseY);

    if (g_held_gadget && g_held_gadget == g_active_gadget && _gadtools_IsPalette(g_held_gadget))
        _palette_track(g_active_window, g_active_req, g_held_gadget, mouseX - g_active_window->LeftEdge,
                       mouseY - g_active_window->TopEdge);
    if (g_held_gadget && g_held_gadget == g_active_gadget && !g_sizing_window && _is_tracked_boolean(g_held_gadget))
        _boolean_track(g_active_window, g_active_req, g_held_gadget,
                       _point_in_gadget(g_active_window, g_active_req, g_held_gadget, mouseX - g_active_window->LeftEdge,
                                        mouseY - g_active_window->TopEdge));

    if (g_held_screen)
        _screen_depth_track(screen, mouseX, mouseY);

    /* nothing while the menus or a window are held (probe intuition/gadactive) */
    if (_menu_button_held())
        g_move_kept = TRUE;
    else if (!g_dragging_window && !g_sizing_window && !told && (mouseX != g_prev_abs_mouse_x || mouseY != g_prev_abs_mouse_y ||
                                             (!g_told && IntuitionBase->ActiveWindow &&
                                              (IntuitionBase->ActiveWindow->Flags & WFLG_REPORTMOUSE))))
        _post_pointer_move(IntuitionBase, mouseX, mouseY, qualifier);

    /* Update previous absolute position for DELTAMOVE calculations */
    g_prev_abs_mouse_x = mouseX;
    g_prev_abs_mouse_y = mouseY;
    _use_end(&use[0]);
    _use_end(&use[1]);
}

/* the character a key gives with the default keymap; 0: none, or several, which
 * Intuition ignores whatever their number (AmigaOS 3.1, probe intuition/keystrings) */
static UBYTE _intuition_map_key(struct InputEvent *event)
{
    UBYTE buf[8];

    return MapRawKey(event, (STRPTR)buf, sizeof(buf), NULL) == 1 ? buf[0] : 0;
}

/* event: its class, code, qualifier and the keys pressed before (dead keys) */
static VOID _intuition_handle_rawkey_event(struct IntuitionBase *IntuitionBase,
                                           WORD mouseX,
                                           WORD mouseY,
                                           const struct InputEvent *event,
                                           BOOL dispatch_input_device)
{
    struct InputEvent input_event = *event;
    struct Window *window;
    UWORD rawkey = event->ie_Code;
    UWORD qualifier = event->ie_Qualifier;

    input_event.ie_NextEvent = NULL;
    if (dispatch_input_device)
        _input_device_dispatch_event(&input_event);

    /* left Amiga N: the Workbench to the front, M: the front screen to the
     * back, whatever is active; not again while held, not while the menu button
     * is, and later while a window is moved (probe intuition/screendepth) */
    if ((qualifier & IEQUALIFIER_LCOMMAND) && (rawkey == 0x36 || rawkey == 0x37))
    {
        if ((qualifier & IEQUALIFIER_REPEAT) || _menu_button_held())
            ;
        else if (g_dragging_window || g_sizing_window)
        {
            if (rawkey == 0x37 && !g_back_later)
                g_back_later = IntuitionBase->FirstScreen;
            else if (rawkey == 0x36 && !g_wb_later)
            {
                g_wb_later = TRUE;
                g_wb_later_first = !g_back_later;
            }
        }
        else if (rawkey == 0x36)
            _intuition_WBenchToFront(IntuitionBase);
        else
            _intuition_ScreenToBack(IntuitionBase, IntuitionBase->FirstScreen);
        return;
    }

    /* nobody hears of keys while menus are shown (AmigaOS 3.1, probe
     * intuition/menukeys) */
    if (g_menu_mode || g_verify_stage >= VERIFY_DM)
        return;

    /* an active BOOPSI gadget gets every key (GM_HANDLEINPUT) */
    if (g_cg_gad && _cg_handleinput(&input_event, mouseX, mouseY))
        return;

    if (g_active_gadget && g_active_window && _is_string_gadget(g_active_gadget))
    {
        struct Window *active;
        struct Gadget *gad;
        struct Requester *req;
        struct LxaUse use;
        WORD result = STRING_ENDS_REUSE;

        _turn_begin();
        Forbid();
        active = g_active_window;
        gad = g_active_gadget;
        req = g_active_req;
        if (gad && _use_begin(&use, NULL, active))
        {
            Permit();
            result = _handle_string_gadget_key(gad, active, req, &input_event);
            _use_end(&use);
        }
        else
            Permit();
        _turn_end();
        if (result != STRING_ENDS_REUSE)
            return;
    }
    /* nobody hears of keys while another gadget is active or the user holds
     * something (AmigaOS 3.1, probes intuition/gadheld, actgadget) */
    if (g_active_gadget || _user_holds())
        return;

    /* keys go to the active window, wherever the pointer is; without one nobody
     * hears of them (AmigaOS 3.1, probe intuition/nowindow) */
    window = IntuitionBase->ActiveWindow;
    if (_window_is_open(window))        /* the handlers and the gadget took their time */
    {
        WORD relX = window->MouseX, relY = window->MouseY;     /* (it may be on another screen) */
        UBYTE ch = _intuition_map_key(&input_event);
        BOOL posted = FALSE;

        /* Menu keyboard shortcuts (Right-Amiga + key): they fire even for
         * disabled items, and WFLG_RMBTRAP suppresses them. */
        if (ch && (qualifier & IEQUALIFIER_RCOMMAND) && window->MenuStrip &&
            !(window->Flags & (WFLG_RMBTRAP | WFLG_INREQUEST)))
        {
            UWORD menuCode = _find_menu_commkey(window->MenuStrip, (char)ch);

            /* whether or not anybody listens (AmigaOS 3.1, probe console/rawmenu) */
            if (menuCode != MENUNULL)
            {
                _post_idcmp_message(window, IDCMP_MENUPICK, menuCode, qualifier, NULL, relX, relY);
                posted = TRUE;
            }
        }

        if (!posted && ch && (window->IDCMPFlags & IDCMP_VANILLAKEY))
            posted = _post_idcmp_message(window, IDCMP_VANILLAKEY, ch, qualifier, NULL, relX, relY);

        if (!posted)
        {
            g_rawkey_prev = (ULONG)event->ie_EventAddress;      /* = ie_Prev1DownCode ... ie_Prev2DownQual */
            _post_idcmp_message(window, IDCMP_RAWKEY, rawkey, qualifier, NULL, relX, relY);
        }
    }
}

static VOID _intuition_handle_event_class_event(struct IntuitionBase *IntuitionBase,
                                                struct Window *window,
                                                WORD mouseX,
                                                WORD mouseY,
                                                UWORD code,
                                                BOOL dispatch_input_device)
{
    struct InputEvent input_event;

    input_event.ie_NextEvent = NULL;
    input_event.ie_Class = IECLASS_EVENT;
    input_event.ie_SubClass = 0;
    input_event.ie_Code = code;
    input_event.ie_Qualifier = 0;
    input_event.ie_X = mouseX;
    input_event.ie_Y = mouseY;
    input_event.ie_EventAddress = NULL;

    if (dispatch_input_device)
        _input_device_dispatch_event(&input_event);

    if (_window_is_open(window))
    {
        WORD relX = mouseX - window->LeftEdge;
        WORD relY = mouseY - window->TopEdge;
        _post_idcmp_message(window, IDCMP_CLOSEWINDOW, 0,
                           0, window, relX, relY);
    }
}

static VOID _timer_input(struct InputEvent *event);

static VOID _intuition_process_input_events(struct IntuitionBase *IntuitionBase,
                                            struct InputEvent *iEvent,
                                            BOOL dispatch_input_device)
{
    while (IntuitionBase && iEvent)
    {
        struct InputEvent current_event = *iEvent;
        struct Screen *screen;
        struct Window *window;
        struct InputEvent *next_event = iEvent->ie_NextEvent;
        WORD mouseX = IntuitionBase->MouseX;
        WORD mouseY = IntuitionBase->MouseY;

        current_event.ie_NextEvent = NULL;

        if (current_event.ie_Class == IECLASS_TIMER)
        {
            _timer_input(&current_event);
            iEvent = next_event;
            continue;
        }

        if (current_event.ie_Class == IECLASS_RAWMOUSE &&
            (current_event.ie_Qualifier & IEQUALIFIER_RELATIVEMOUSE))
        {
            /* mouse driver events carry deltas */
            mouseX = IntuitionBase->MouseX + current_event.ie_X;
            mouseY = IntuitionBase->MouseY + current_event.ie_Y;
        }
        else if (current_event.ie_Class == IECLASS_RAWMOUSE ||
                 current_event.ie_Class == IECLASS_POINTERPOS)
        {
            mouseX = current_event.ie_X;
            mouseY = current_event.ie_Y;
        }
        else if (current_event.ie_Class == IECLASS_NEWPOINTERPOS)
        {
            /* V36 pointer positioning: IESUBCLASS_PIXEL gives a position on
             * a screen (ie_EventAddress -> IEPointerPixel) */
            struct IEPointerPixel *pp = (struct IEPointerPixel *)current_event.ie_EventAddress;
            if (current_event.ie_SubClass == IESUBCLASS_PIXEL && pp)
            {
                mouseX = pp->iepp_Position.X + (pp->iepp_Screen ? pp->iepp_Screen->LeftEdge : 0);
                mouseY = pp->iepp_Position.Y + (pp->iepp_Screen ? pp->iepp_Screen->TopEdge : 0);
            }
            current_event.ie_Class = IECLASS_POINTERPOS;
        }
        else if (current_event.ie_Class != IECLASS_RAWKEY &&     /* ie_Prev1DownCode ... */
                 (current_event.ie_X != 0 || current_event.ie_Y != 0))
        {
            mouseX = current_event.ie_X;
            mouseY = current_event.ie_Y;
        }

        screen = _window_drag_pointer(&mouseX, &mouseY);
        if (!screen)
            screen = _intuition_resolve_input_screen(IntuitionBase, &current_event, mouseX, mouseY);
        _intuition_update_input_snapshot(IntuitionBase, mouseX, mouseY);
        /* from here on: the position on the screen (3.1, probe
         * intuition/screendrag) */
        if (screen)
        {
            mouseX -= screen->LeftEdge;
            mouseY -= screen->TopEdge;
        }
        window = _intuition_resolve_input_window(IntuitionBase, screen, mouseX, mouseY);

        switch (current_event.ie_Class)
        {
            case IECLASS_RAWMOUSE:
                if (current_event.ie_Code == IECODE_NOBUTTON)
                {
                    /* pure mouse motion */
                    _intuition_handle_pointerpos_event(IntuitionBase, screen,
                                                       mouseX, mouseY,
                                                       current_event.ie_Qualifier,
                                                       dispatch_input_device);
                }
                else
                {
                    window = _find_window_at_pos(screen, mouseX, mouseY);
                    _intuition_handle_mouse_button_event(IntuitionBase, screen, window,
                                                         mouseX, mouseY,
                                                         current_event.ie_Code,
                                                         current_event.ie_Qualifier,
                                                         dispatch_input_device);
                }
                break;

            case IECLASS_POINTERPOS:
                _intuition_handle_pointerpos_event(IntuitionBase, screen,
                                                   mouseX, mouseY,
                                                   current_event.ie_Qualifier,
                                                   dispatch_input_device);
                break;

            case IECLASS_RAWKEY:
                _keyboard_device_record_event(current_event.ie_Code, current_event.ie_Qualifier);
                _intuition_handle_rawkey_event(IntuitionBase, mouseX, mouseY,
                                               &current_event, dispatch_input_device);
                break;

            case IECLASS_EVENT:
                if (current_event.ie_Code == IECODE_NEWACTIVE)
                {
                    _intuition_handle_event_class_event(IntuitionBase, window,
                                                        mouseX, mouseY,
                                                        current_event.ie_Code,
                                                        dispatch_input_device);
                }
                break;

            default:
                break;
        }

        iEvent = next_event;
    }
}

VOID _intuition_Intuition ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct InputEvent * iEvent __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_intuition: Intuition() called iEvent=0x%08lx\n", (ULONG)iEvent);

    _intuition_process_input_events(IntuitionBase, iEvent, TRUE);
}

/*
 * Events written to input.device (IND_WRITEEVENT / IND_ADDEVENT) by
 * applications or mouse/keyboard drivers reach Intuition's input handler
 * after the input.device handler chain has seen them (as on AmigaOS, where
 * Intuition is a handler in that chain).
 */
VOID _intuition_input_device_events(struct InputEvent *iEvent)
{
    _intuition_process_input_events(IntuitionBase, iEvent, FALSE);
}

UWORD _intuition_AddGList ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                            register struct Window * window __asm("a0"),
                            register struct Gadget * gadget __asm("a1"),
                            register UWORD position __asm("d0"),
                            register WORD numGad __asm("d1"),
                            register struct Requester * requester __asm("a2"));

/* AddGadget() is AddGList() for one gadget (autodoc); it initialises the
 * gadget like AddGList() does (GACT_BORDERSNIFF, probe intuition/bordersniff) */
UWORD _intuition_AddGadget ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register struct Gadget * gadget __asm("a1"),
                                                        register UWORD position __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_intuition: AddGadget() window=0x%08lx gadget=0x%08lx pos=%d\n",
             (ULONG)window, (ULONG)gadget, position);

    if (!window || !gadget)
        return 0;

    /* Ensure gadget is not linked to another list */
    gadget->NextGadget = NULL;
    return _intuition_AddGList(IntuitionBase, window, gadget, position, 1, NULL);
}

/* FALSE: the one it has is shown */
static NOINLINE LONG _dm_set(struct Window *window, struct Requester *req)
{
    BOOL ok;

    Forbid();
    ok = !window->DMRequest || (window->DMRequest != g_dm_opening && !(window->DMRequest->Flags & REQACTIVE));
    if (ok)
        window->DMRequest = req;
    Permit();
    return ok;
}

LONG _intuition_ClearDMRequest ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_intuition: ClearDMRequest() window=0x%08lx\n", (ULONG)window);

    if (!window)
        return FALSE;

    return _dm_set(window, NULL);
}

VOID _intuition_ClearMenuStrip ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_intuition: ClearMenuStrip() window=0x%08lx\n", (ULONG)window);

    if (!window)
    {
        LPRINTF (LOG_ERROR, "_intuition: ClearMenuStrip() called with NULL window\n");
        return;
    }

    _menu_change_begin();
    window->MenuStrip = NULL;
    Permit();
}

/* The window has another pointer from now on, or with `later` from the third timer event
 * of input.device on.  Its fields Pointer to YOffset say what SetPointer() was given, and
 * nothing about the others (AmigaOS 3.1, probes intuition/pointer*). */
static NOINLINE VOID _pointer_set(struct Window *window, ULONG kind, const struct LxaPointerImage *image, BOOL later)
{
    if (!window)
        return;
    Forbid();
    if (_window_is_open(window))
        emucall5(EMU_CALL_INT_POINTER, LXA_POINTER_SET, (ULONG)window, kind, (ULONG)image, later);
    Permit();
}

/* WA_Pointer, WA_BusyPointer and WA_PointerDelay.  Without the first two a new window has
 * the default pointer already. */
static NOINLINE VOID _pointer_tags(struct Window *window, const struct TagItem *tags, BOOL new)
{
    /* rootclass has no instance data: that of pointerclass is where the object is */
    const struct LxaPointerImage *image =
        (const struct LxaPointerImage *)GetTagData(WA_Pointer, 0, (struct TagItem *)tags);
    BOOL busy = GetTagData(WA_BusyPointer, 0, (struct TagItem *)tags) != 0;

    if (!new || image || busy)
        _pointer_set(window, busy ? LXA_POINTERKIND_BUSY : image ? LXA_POINTERKIND_OBJECT : LXA_POINTERKIND_DEFAULT,
                     image, GetTagData(WA_PointerDelay, 0, (struct TagItem *)tags) != 0);
}

VOID _intuition_ClearPointer ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_intuition: ClearPointer() window=0x%08lx\n", (ULONG)window);

    _pointer_set(window, LXA_POINTERKIND_DEFAULT, NULL, FALSE);
}

/* OpenScreen() as programs call it: a NewScreen Type of 0 opens a
 * CUSTOMSCREEN (AmigaOS 3.1, probe intuition/wbtype).  Intuition's own
 * callers keep the type they pass. */
struct Screen * _intuition_OpenScreen_lvo ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                            register const struct NewScreen * newScreen __asm("a0"))
{
    struct Screen *screen = _intuition_OpenScreen(IntuitionBase, newScreen);

    if (screen && newScreen && (newScreen->Type & SCREENTYPE) == 0 && (screen->Flags & SCREENTYPE) == 0)
        screen->Flags |= CUSTOMSCREEN;
    return screen;
}

LONG _intuition_CloseScreen ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Screen * screen __asm("a0"))
{
    ULONG display_handle;
    UBYTE i;
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    struct PubScreenNode *pub;
    BOOL was_processing_events;

    DPRINTF (LOG_DEBUG, "_intuition: CloseScreen() screen=0x%08lx\n", (ULONG)screen);

    if (!screen)
    {
        LPRINTF (LOG_ERROR, "_intuition: CloseScreen() called with NULL screen\n");
        return FALSE;
    }
    _screen_wait(VERIFY_DM_UP);

    if (screen->FirstWindow)
    {
        DPRINTF (LOG_DEBUG, "_intuition: CloseScreen() refusing to close screen with open windows\n");
        return FALSE;
    }

    pub = _intuition_find_pubscreen_by_screen(base, screen);
    if (pub && pub->psn_VisitorCount > 0)
    {
        DPRINTF (LOG_DEBUG, "_intuition: CloseScreen() refusing to close screen with visitor count %d\n",
                 pub->psn_VisitorCount);
        return FALSE;
    }

    /* the last window closed while its menus were about to be shown: the task
     * that waits for the screen's layers still has to find that out */
    while (g_menu_locking == screen && !_input_device_is_task(FindTask(NULL)))
        WaitTOF();
    /* from here on nobody starts to draw its title (_hold_begin()) */
    Forbid();
    _wait_unused(screen);
    if (screen->FirstWindow)
    {
        Permit();
        return FALSE;
    }
    LXA_SCREEN_PRIV(screen)->closing = TRUE;
    if (g_back_later == screen)
        g_back_later = NULL;
    if (g_held_screen == screen)
    {
        g_held_screen = NULL;
        g_held_screen_in = FALSE;
    }
    Permit();
    lxa_retire_lock(&screen->LayerInfo.Lock);
    ReleaseSemaphore(&screen->LayerInfo.Lock);

    was_processing_events = g_processing_events;
    g_processing_events = TRUE;

    _intuition_clear_screen_runtime_state(IntuitionBase, screen);

    /* Delete the BarLayer before tearing down the rest of the screen */
    if (screen->BarLayer)
    {
        DeleteLayer(0, screen->BarLayer);
        screen->BarLayer = NULL;
        /* the program's own bitmap loses the title bar, also one that was
         * never drawn (probe intuition/custbitmap) */
        if (LXA_SCREEN_PRIV(screen)->own_bitmap)
        {
            struct RastPort rp;

            InitRastPort(&rp);
            rp.BitMap = &screen->BitMap;
            SetAPen(&rp, 0);
            RectFill(&rp, 0, 0, screen->Width - 1, screen->BarHeight);
        }
    }

    /* Get the display handle */
    display_handle = (ULONG)screen->ExtData;

    /* Close host display */
    if (display_handle)
    {
        emucall1(EMU_CALL_INT_CLOSE_SCREEN, display_handle);
    }

    /* Free bitplanes (RTG: the chunky bitmap) */
    if (lxa_rtg_is(&screen->BitMap))
    {
        if (LXA_SCREEN_PRIV(screen)->own_bitmap)
            lxa_rtg_keep_colors(&screen->BitMap, screen->ViewPort.ColorMap);
        if (screen->ViewPort.ColorMap)
            graphics_rtg_call(RTG_OP_SET_SCREEN_CM, 0, 0, 0, 0);
        if (!LXA_SCREEN_PRIV(screen)->own_bitmap)
            lxa_rtg_free_bitmap(&screen->BitMap);
    }
    else if (LXA_SCREEN_PRIV(screen)->planes)
        FreeMem(LXA_SCREEN_PRIV(screen)->planes, LXA_SCREEN_PRIV(screen)->planes_size);

    /* Unlink its ViewPort from Intuition's View */
    Forbid();
    {
        struct ViewPort **vpp = &IntuitionBase->ViewLord.ViewPort;
        while (*vpp && *vpp != &screen->ViewPort)
            vpp = &(*vpp)->Next;
        if (*vpp)
            *vpp = screen->ViewPort.Next;
        screen->ViewPort.Next = NULL;
    }

    /* Unlink screen from IntuitionBase screen list */
    if (IntuitionBase->FirstScreen == screen)
    {
        IntuitionBase->FirstScreen = screen->NextScreen;
    }
    else
    {
        struct Screen *prev = IntuitionBase->FirstScreen;
        while (prev && prev->NextScreen != screen)
        {
            prev = prev->NextScreen;
        }
        if (prev)
        {
            prev->NextScreen = screen->NextScreen;
        }
    }
    /* Screens that were opened with this one's Font: on AmigaOS 3.1 theirs
     * points to freed memory from now on, and is read */
    {
        struct TextAttr *font = &LXA_SCREEN_PRIV(screen)->font;
        struct Screen *other;

        for (other = IntuitionBase->FirstScreen; other; other = other->NextScreen)
            if (other->Font == font)
            {
                LXA_SCREEN_PRIV(other)->font = *font;
                other->Font = &LXA_SCREEN_PRIV(other)->font;
            }
    }
    Permit();
    
    _intuition_update_hidden(IntuitionBase);

    /* Update active screen if necessary */
    if (IntuitionBase->ActiveScreen == screen)
    {
        IntuitionBase->ActiveScreen = IntuitionBase->FirstScreen;
    }
    
    _free_screen_sys_gadgets(screen);

    /* Free the RasInfo if allocated */
    if (screen->ViewPort.RasInfo)
    {
        FreeMem(screen->ViewPort.RasInfo, sizeof(struct RasInfo));
    }

    /* also the user copper list that the program gave it (probe graphics/coplist) */
    FreeVPortCopLists(&screen->ViewPort);

    if (screen->ViewPort.ColorMap)
    {
        if (screen->ViewPort.ColorMap->cm_vpe)
            GfxFree((struct ExtendedNode *)screen->ViewPort.ColorMap->cm_vpe);
        FreeColorMap(screen->ViewPort.ColorMap);
    }

    _intuition_unregister_pubscreen(IntuitionBase, screen);

    for (i = 0; i < LXA_MAX_WBTYPE_SCREENS; i++)
        if (g_wbtype_screens[i] == screen)
            g_wbtype_screens[i] = NULL;

    /* what is left of the layers it had */
    ThinLayerInfo(&screen->LayerInfo);
    CloseFont(LXA_SCREEN_PRIV(screen)->opened[0]);
    CloseFont(LXA_SCREEN_PRIV(screen)->opened[1]);

    /* Free the Screen structure */
    FreeMem(screen, LXA_SCREEN_ALLOC_SIZE);

    g_processing_events = was_processing_events;

    DPRINTF (LOG_DEBUG, "_intuition: CloseScreen() done\n");

    return TRUE;
}

/* The caller is done with what he has locked of his window, also between
 * BeginRefresh() and EndRefresh() */
static VOID _window_give_back(struct Window *window)
{
    struct Layer *own[2];
    struct Requester *rq;
    WORD i;

    own[0] = window->WLayer;
    own[1] = window->BorderRPort ? window->BorderRPort->Layer : NULL;
    for (i = 0; i < 2; i++)
        if (own[i] && _is_own_lock(&own[i]->Lock))
        {
            if (LXA_LAYER_UNCLIP(own[i]))
                lxa_clip_on(own[i], LXA_LAYER_UNCLIP(own[i]));
            if (own[i]->Flags & LAYERUPDATING)
                EndUpdate(own[i], TRUE);
            _give_back(&own[i]->Lock);
        }
    for (rq = window->FirstRequest; rq; rq = rq->OlderRequest)
        if (rq->ReqLayer)
        {
            if (LXA_LAYER_UNCLIP(rq->ReqLayer))
                lxa_clip_on(rq->ReqLayer, LXA_LAYER_UNCLIP(rq->ReqLayer));
            _give_back(&rq->ReqLayer->Lock);
        }
}

VOID _intuition_CloseWindow ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"))
{
    struct LXAWindowState *state;
    struct Layer *border_layer = NULL;
    struct Layer *content_layer = NULL;
    BOOL was_processing_events;
    struct Window *reactivate = NULL;
    struct Screen *was_on = NULL;       /* the screen that it was active on */
    struct Requester *rq;
    struct LxaUse use;
    WORD ended = 0;
    UWORD turn;

    DPRINTF (LOG_DEBUG, "_intuition: CloseWindow() window=0x%08lx\n", (ULONG)window);

    if (!window)
    {
        LPRINTF (LOG_ERROR, "_intuition: CloseWindow() called with NULL window\n");
        return;
    }
    _frame_over();

    /* the user is let finish with what he holds of the window: it stays until
     * the button is released (AmigaOS 3.1, probes intuition/gadactive, gadheld).
     * Then, in the same step, nobody can get at it any more: everything below
     * waits for locks, and meanwhile the user presses buttons and other tasks
     * open windows, which must not become a child of this one (probes
     * intuition/closechain, menuclose, menuclick).  A handler that closes it is
     * in input.device's task, where the menus just end.  Nor does another task
     * have it in use then (_hold_begin()), and its BOOPSI gadget has ended. */
    Forbid();
    _window_give_back(window);
    for (;;)
    {
        if (_input_device_is_task(FindTask(NULL)))
        {
            if (g_menu_window == window)
                _menu_session_end(FALSE, 0, 0, 0);
        }
        else if (_user_holds_window(window) || _button_wanted(window))
        {
            _wait_lending();
            continue;
        }
        if (_used_by_others(window))
            _wait_unused(window);
        else if (!g_cg_gad || g_cg_win != window || !_cg_end_for(&ended))
            break;
    }
    state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, window);
    if (state)
        state->closing = TRUE;
    if (g_menu_wanted == window)
        g_menu_wanted = NULL;
    if (g_menu_held == window)
        g_menu_held = NULL;
    if (g_verify_window == window)
    {
        g_verify_stage = VERIFY_NONE;
        g_verify_window = NULL;
    }
    if (g_late_window == window)
        g_late_window = NULL;
    if (g_activate_later == window)
        g_activate_later = NULL;
    /* closing the active window activates its parent (AmigaOS 3.1, probes
     * intuition/activation, parentwin; the chain: OpenWindow()) */
    if (IntuitionBase->ActiveWindow == window)
    {
        was_on = window->WScreen;
        reactivate = window->Parent;
        IntuitionBase->ActiveWindow = NULL;
    }
    /* another one was made the active one, but the screen still has the title of
     * this: who did that finds it closing */
    else if (window->WScreen->Title == window->ScreenTitle)
        was_on = window->WScreen;
    if (window->Parent)
        window->Parent->Descendant = window->Descendant;
    if (window->Descendant)
        window->Descendant->Parent = window->Parent;
    window->Parent = window->Descendant = NULL;
    emucall2(EMU_CALL_INT_POINTER, LXA_POINTER_GONE, (ULONG)window);
    turn = _call_begin();
    Permit();

    was_processing_events = g_processing_events;
    g_processing_events = TRUE;

    /* another task may be repairing the window: from here on none starts to
     * (lxa_repair_window(), probe intuition/closerace) */
    if (window->WLayer)
    {
        LockLayerInfo(&window->WScreen->LayerInfo);
        window->WLayer->Window = NULL;
        if (window->BorderRPort && window->BorderRPort->Layer)
            window->BorderRPort->Layer->Window = NULL;
        for (rq = window->FirstRequest; rq; rq = rq->OlderRequest)
            if (rq->ReqLayer)
                rq->ReqLayer->Window = NULL;
        UnlockLayerInfo(&window->WScreen->LayerInfo);
    }

    _intuition_clear_window_runtime_state(window);

    if (state)
    {
        /* console units still open: they stop drawing, and what they have not
         * read is freed here, the reply port goes away with the window */
        struct Node *port;

        /* the ports belong to the units, which another task may close */
        Forbid();
        state->console_port = NULL;
        for (;;)
        {
            Disable();
            port = RemHead(&state->console_units);
            Enable();
            if (!port)
                break;
            _flush_idcmp_port((struct MsgPort *)port);
        }
        Permit();
    }

    /* Close the tracked host window if one exists. */
    if (state && state->host_window_handle)
    {
        DPRINTF (LOG_DEBUG, "_intuition: CloseWindow() closing host window_handle=0x%08lx\n",
                 state->host_window_handle);
        emucall1(EMU_CALL_INT_CLOSE_WINDOW, state->host_window_handle);
        state->host_window_handle = 0;
    }

    /* Dispose any pending and replied IDCMP messages, then remove both ports. */
    _dispose_window_idcmp_ports(window);

    /* requesters still up: their layers go with the window */
    for (rq = window->FirstRequest; rq; rq = rq->OlderRequest)
        if (rq->ReqLayer)
        {
            DeleteLayer(0, rq->ReqLayer);
            rq->ReqLayer = NULL;
        }

    if (window->BorderRPort)
        border_layer = window->BorderRPort->Layer;
    content_layer = window->WLayer;

    if (content_layer)
    {
        DeleteLayer(0, content_layer);
        window->WLayer = NULL;
    }

    if (border_layer && border_layer != content_layer)
        DeleteLayer(0, border_layer);

    window->RPort = NULL;
    window->BorderRPort = NULL;

    /* Free system gadgets we created */
    _free_window_sys_gadgets(window);
    window->FirstGadget = NULL;

    _intuition_remove_window_state((struct LXAIntuitionBase *)IntuitionBase, window);

    Forbid();
    _window_unlink(window);
    if (window->Flags & WFLG_VISITOR)
    {
        struct PubScreenNode *pub = _intuition_find_pubscreen_by_screen((struct LXAIntuitionBase *)IntuitionBase,
                                                                        window->WScreen);
        if (pub)
            _pubscreen_leave(pub);
    }
    Permit();

    /* Free ZoomData if we allocated it (via WA_Zoom / ExtData) */
    if (window->ExtData)
    {
        FreeMem(window->ExtData, sizeof(struct ZoomData));
        window->ExtData = NULL;
    }

    /* Free the Window structure */
    FreeMem(window, sizeof(struct Window));

    _activate_put_off(IntuitionBase);
    if (reactivate && reactivate != window && !IntuitionBase->ActiveWindow && _window_is_open(reactivate))
        _intuition_ActivateWindow(IntuitionBase, reactivate);
    if (was_on && _hold_begin(&use, was_on, NULL))
    {
        if (!IntuitionBase->ActiveWindow || IntuitionBase->ActiveScreen != was_on)
            _screen_title_changed(was_on, was_on->DefaultTitle);
        _hold_end(&use);
    }

    g_processing_events = was_processing_events;
    _call_end(turn);

    DPRINTF (LOG_DEBUG, "_intuition: CloseWindow() done\n");
}

LONG _intuition_CloseWorkBench ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    struct Screen *wbscreen;

    DPRINTF (LOG_DEBUG, "_intuition: CloseWorkBench()\n");

    wbscreen = _intuition_find_workbench_screen(IntuitionBase);
    if (!wbscreen)
        return FALSE;

    return _intuition_CloseScreen(IntuitionBase, wbscreen) ? TRUE : FALSE;
}

VOID _intuition_CurrentTime ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register ULONG * seconds __asm("a0"),
                                                        register ULONG * micros __asm("a1"))
{
    struct timeval tv;
    emucall1(EMU_CALL_GETSYSTIME, (ULONG)&tv);
    
    if (seconds)
        *seconds = tv.tv_secs;
    if (micros)
        *micros = tv.tv_micro;
    
    DPRINTF(LOG_DEBUG, "_intuition: CurrentTime() -> seconds=%lu, micros=%lu\n",
            tv.tv_secs, tv.tv_micro);
}

LONG _intuition_DisplayAlert ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register ULONG alertNumber __asm("d0"),
                                                        register CONST_STRPTR string __asm("a0"),
                                                        register UWORD height __asm("d1"))
{
    /*
     * DisplayAlert() shows an alert and waits until the user presses a
     * mouse button: left = TRUE (continue), right = FALSE.  A dead-end
     * alert returns FALSE (AmigaOS reboots).  AmigaOS 3.1 blocks until the
     * click (Fish VMK on the reference); lxa used to answer "continue" at
     * once, which made VMK and DirWork reboot through Supervisor().
     * The string is a list of (x.w, y.b, text, continuation.b) entries.
     */
    LXA_UNIMPLEMENTED("intuition", "DisplayAlert", "partial: the alert box is not drawn (logged), waits for a mouse button");
    LPRINTF (LOG_WARNING, "_intuition: DisplayAlert() alertNumber=0x%08lx height=%u\n",
             alertNumber, (unsigned)height);
    if (string)
    {
        const UBYTE *p = (const UBYTE *)string;
        for (;;)
        {
            p += 3;                         /* x (WORD), y (BYTE) */
            LPRINTF (LOG_WARNING, "_intuition: DisplayAlert(): %s\n", (const char *)p);
            while (*p)
                p++;
            p++;
            if (!*p++)                      /* continuation byte */
                break;
        }
    }

    g_alert_button = 0;
    g_alert_waiting = TRUE;
    while (!g_alert_button)
        WaitTOF();
    g_alert_waiting = FALSE;

    if (alertNumber & DEADEND_ALERT)
        return FALSE;
    return g_alert_button == SELECTDOWN;
}

VOID _intuition_DisplayBeep ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Screen * screen __asm("a0"))
{
    LXA_UNIMPLEMENTED("intuition", "DisplayBeep", "stub: no screen flash or bell (Phase 256)");

    /*
     * DisplayBeep() flashes the screen colors as an audio/visual alert.
     * We just log it as a no-op.
     */
    DPRINTF (LOG_DEBUG, "_intuition: DisplayBeep() screen=0x%08lx (no-op)\n", (ULONG)screen);
}

LONG _intuition_DoubleClick ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register ULONG sSeconds __asm("d0"),
                                                        register ULONG sMicros __asm("d1"),
                                                        register ULONG cSeconds __asm("d2"),
                                                        register ULONG cMicros __asm("d3"))
{
    /* intuition.doc DoubleClick(): TRUE when the second click (current
     * time) follows the first one (start time) within the preferences'
     * double-click interval.  The order of the two times does not matter.
     * Clicks more than four seconds apart never count, which also keeps
     * the microsecond arithmetic below in range. */
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    ULONG earlier, later, startUs, currentUs, gapUs, limitUs;

    DPRINTF (LOG_DEBUG, "_intuition: DoubleClick(s=%lu.%06lu c=%lu.%06lu)\n",
             sSeconds, sMicros, cSeconds, cMicros);

    earlier = sSeconds < cSeconds ? sSeconds : cSeconds;
    later   = sSeconds < cSeconds ? cSeconds : sSeconds;
    if (later - earlier > 4)
        return FALSE;

    /* both times in microseconds since the earlier full second */
    startUs   = sMicros + (sSeconds - earlier) * 1000000UL;
    currentUs = cMicros + (cSeconds - earlier) * 1000000UL;
    gapUs     = currentUs >= startUs ? currentUs - startUs : startUs - currentUs;

    limitUs = base->ActivePrefs.DoubleClick.tv_micro +
              base->ActivePrefs.DoubleClick.tv_secs * 1000000UL;
    if (limitUs == 0)
        limitUs = 500000;   /* no preferences yet: half a second */

    DPRINTF (LOG_DEBUG, "_intuition: DoubleClick gap=%lu limit=%lu\n", gapUs, limitUs);

    return gapUs <= limitUs;
}

VOID _intuition_DrawBorder ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"),
                                                        register const struct Border * border __asm("a1"),
                                                        register WORD leftOffset __asm("d0"),
                                                        register WORD topOffset __asm("d1"))
{
    /* intuition.doc DrawBorder(): stroke every Border of the chain as a
     * polyline of Count points (XY pairs relative to LeftEdge/TopEdge plus
     * the offsets) in its own pens and draw mode.  The RastPort's pens and
     * draw mode are the same afterwards. */
    const struct Border *b;
    UBYTE oldFg, oldBg, oldMode;

    DPRINTF (LOG_DEBUG, "_intuition: DrawBorder(rp=%p, border=%p, off=%d,%d)\n",
             rp, border, (int)leftOffset, (int)topOffset);

    if (!rp || !border)
        return;

    oldFg   = rp->FgPen;
    oldBg   = rp->BgPen;
    oldMode = rp->DrawMode;

    if (rp->Layer)
        LockLayerRom(rp->Layer);

    for (b = border; b; b = b->NextBorder)
    {
        const WORD *xy = b->XY;
        WORD originX, originY, point;

        SetAPen(rp, b->FrontPen);
        SetBPen(rp, b->BackPen);
        SetDrMd(rp, b->DrawMode);

        if (!xy || b->Count <= 0)
            continue;

        originX = b->LeftEdge + leftOffset;
        originY = b->TopEdge + topOffset;

        Move(rp, originX + xy[0], originY + xy[1]);
        for (point = 1; point < b->Count; point++)
            Draw(rp, originX + xy[2 * point], originY + xy[2 * point + 1]);
    }

    SetAPen(rp, oldFg);
    SetBPen(rp, oldBg);
    SetDrMd(rp, oldMode);

    if (rp->Layer)
        UnlockLayerRom(rp->Layer);
}

VOID _intuition_DrawImage ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"),
                                                        register struct Image * image __asm("a1"),
                                                        register WORD leftOffset __asm("d0"),
                                                        register WORD topOffset __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_intuition: DrawImage() rp=0x%08lx image=0x%08lx at %d,%d\n",
             (ULONG)rp, (ULONG)image, (int)leftOffset, (int)topOffset);

    _intuition_DrawImageState(IntuitionBase, rp, image, leftOffset, topOffset,
                              IDS_NORMAL, NULL);
}

VOID _intuition_EndRequest ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Requester * requester __asm("a0"),
                                                        register struct Window * window __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_intuition: EndRequest() req=0x%08lx win=0x%08lx\n", (ULONG)requester, (ULONG)window);

    if (!requester || !window) return;
    _request_wait(window);
    _end_request(requester, window);
}

/* also for a gadget with GACT_ENDGADGET: then the requester, if there is one, ends as soon
 * as the gadget has said what it has to say.  Its program may have ended it
 * already, and freed it: it is looked for first. */
static VOID _end_request(struct Requester *requester, struct Window *window)
{
    struct Requester *curr, *prev;
    struct Layer *layer;
    struct Gadget *string;
    WORD ended = 0;

    /* Find and unlink */
    Forbid();
    /* (3.1 hangs when the caller has locked a layer, test intuition/dmlayer) */
    while (requester == g_dm_opening && !_input_device_is_task(FindTask(NULL)))
        _wait_lending();
    do
    {
        prev = NULL;
        curr = window->FirstRequest;
        while (curr && curr != requester)
        {
            prev = curr;
            curr = curr->OlderRequest;
        }
        if (!curr) /* Not found */
        {
            Permit();
            return;
        }
    }
    while (_gadgets_busy(window, requester->ReqGadget, NULL, &string, &ended));

    if (prev)
    {
        prev->OlderRequest = requester->OlderRequest;
    }
    else
    {
        window->FirstRequest = requester->OlderRequest;
    }
    /* all of it before anything waits: its program may use it again as soon as
     * REQACTIVE is gone, when a gadget ends it (test intuition/dragstress).  AmigaOS
     * 3.1 clears ReqLayer but keeps RWindow */
    layer = requester->ReqLayer;
    requester->ReqLayer = NULL;
    requester->OlderRequest = NULL;
    requester->Flags &= ~REQACTIVE;
    if (window->ReqCount > 0)
        window->ReqCount--;
    if (!window->ReqCount)
        window->Flags &= ~WFLG_INREQUEST;
    Permit();
    if (string)
        _string_gadget_leave(NULL, NULL, string);

    /* deleting the layer uncovers the window: its backing store (smart refresh) or
     * a refresh message (simple refresh) restores it */
    if (layer)
        DeleteLayer(0, layer);

    /* Post IDCMP_REQCLEAR to notify the window that a requester was removed.
     * Per RKRM: one REQCLEAR is sent for each requester closed in the window. */
    _post_idcmp_message(window, IDCMP_REQCLEAR, 0, 0, window,
                        window->MouseX, window->MouseY);
}

struct Preferences * _intuition_GetDefPrefs ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Preferences * preferences __asm("a0"),
                                                        register WORD size __asm("d0"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;

    DPRINTF (LOG_DEBUG, "_intuition: GetDefPrefs() preferences=0x%08lx size=%d\n",
             (ULONG)preferences, (int)size);

    if (!preferences)
        return NULL;

    return _intuition_copy_prefs(preferences, size, &base->DefaultPrefs);
}

struct Preferences * _intuition_GetPrefs ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Preferences * preferences __asm("a0"),
                                                        register WORD size __asm("d0"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;

    DPRINTF (LOG_DEBUG, "_intuition: GetPrefs() preferences=0x%08lx size=%d\n",
             (ULONG)preferences, (int)size);

    if (!preferences)
        return NULL;

    return _intuition_copy_prefs(preferences, size, &base->ActivePrefs);
}

VOID _intuition_InitRequester ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Requester * requester __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_intuition: InitRequester() req=0x%08lx\n", (ULONG)requester);
    
    if (!requester) return;

    memset(requester, 0, sizeof(*requester));
}

struct MenuItem * _intuition_ItemAddress ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register const struct Menu * menuStrip __asm("a0"),
                                                        register UWORD menuNumber __asm("d0"))
{
    struct Menu *menu;
    struct MenuItem *item = NULL;
    WORD i;
    WORD menuNum;
    WORD itemNum;
    WORD subNum;

    DPRINTF (LOG_DEBUG, "_intuition: ItemAddress() menuStrip=0x%08lx menuNumber=0x%04x\n",
             (ULONG)menuStrip, (UWORD)menuNumber);

    /* MENUNULL means no menu selected */
    if (menuNumber == MENUNULL)
    {
        return NULL;
    }

    if (!menuStrip)
    {
        LPRINTF (LOG_ERROR, "_intuition: ItemAddress() called with NULL menuStrip\n");
        return NULL;
    }

    /* Extract menu, item, and sub-item numbers from packed value */
    menuNum = MENUNUM(menuNumber);
    itemNum = ITEMNUM(menuNumber);
    subNum = SUBNUM(menuNumber);

    DPRINTF (LOG_DEBUG, "_intuition: ItemAddress() menu=%d item=%d sub=%d\n",
             menuNum, itemNum, subNum);

    /* Navigate to the correct Menu */
    menu = (struct Menu *)menuStrip;
    for (i = 0; menu && i < menuNum; i++)
    {
        menu = menu->NextMenu;
    }

    if (!menu)
    {
        DPRINTF (LOG_DEBUG, "_intuition: ItemAddress() menu not found\n");
        return NULL;
    }

    /* Navigate to the correct MenuItem */
    item = menu->FirstItem;
    for (i = 0; item && i < itemNum; i++)
    {
        item = item->NextItem;
    }

    if (!item)
    {
        DPRINTF (LOG_DEBUG, "_intuition: ItemAddress() item not found\n");
        return NULL;
    }

    /* If there's a sub-item and it's specified, navigate to it */
    if (subNum != NOSUB && item->SubItem)
    {
        item = item->SubItem;
        for (i = 0; item && i < subNum; i++)
        {
            item = item->NextItem;
        }
    }

    DPRINTF (LOG_DEBUG, "_intuition: ItemAddress() returning 0x%08lx\n", (ULONG)item);
    return item;
}

LONG _intuition_ModifyIDCMP ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register ULONG flags __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_intuition: ModifyIDCMP() window=0x%08lx flags=0x%08lx\n",
             (ULONG)window, (ULONG)flags);

    if (!window)
    {
        LPRINTF (LOG_ERROR, "_intuition: ModifyIDCMP() called with NULL window\n");
        return FALSE;
    }

    if (flags != 0)
    {
        if (!_ensure_window_idcmp_ports(window))
        {
            LPRINTF (LOG_ERROR, "_intuition: ModifyIDCMP() failed to create port\n");
            return FALSE;
        }
    }
    else
    {
        _dispose_window_idcmp_ports(window);
    }

    /* Update the flags */
    window->IDCMPFlags = flags;

    return TRUE;
}

/*
 * Find the window at a given screen position
 * Returns the topmost window containing the point, or NULL if none
 */
static struct Window * _find_window_at_pos(struct Screen *screen, WORD x, WORD y)
{
    struct Window *window = NULL;
    struct Layer *layer;

    if (!screen)
        return NULL;

    /* the frontmost layer there, NULL if it is the title bar's.  Screen.FirstWindow says
     * nothing about depth (AmigaOS 3.1, probe intuition/depthlist) */
    Forbid();
    for (layer = screen->LayerInfo.top_layer; layer; layer = layer->back)
        if (x >= layer->bounds.MinX && x <= layer->bounds.MaxX &&
            y >= layer->bounds.MinY && y <= layer->bounds.MaxY)
        {
            window = (struct Window *)layer->Window;
            break;
        }
    Permit();
    return window;
}

/*
 * Find a gadget at a given position within a window
 * Coordinates are window-relative
 * Returns the gadget or NULL if none found
 */
static void _calculate_gadget_box(struct Window *window, struct Requester *req,
                                  struct Gadget *gad,
                                  LONG *left, LONG *top,
                                  LONG *width, LONG *height)
{
    LONG calc_left;
    LONG calc_top;
    LONG calc_width;
    LONG calc_height;

    if (!window || !gad)
    {
        if (left)
            *left = 0;
        if (top)
            *top = 0;
        if (width)
            *width = 0;
        if (height)
            *height = 0;
        return;
    }

    calc_left = gad->LeftEdge;
    calc_top = gad->TopEdge;
    calc_width = gad->Width;
    calc_height = gad->Height;

    if (gad->Flags & GFLG_RELRIGHT)
    {
        LONG container_width;
        if (req)
            container_width = req->Width;
        else if ((window->Flags & WFLG_GIMMEZEROZERO) &&
                 !(gad->GadgetType & (GTYP_GZZGADGET | GTYP_SYSGADGET)))
            container_width = window->GZZWidth;
        else
            container_width = window->Width;
        calc_left += container_width - 1;
    }

    if (gad->Flags & GFLG_RELBOTTOM)
    {
        LONG container_height;
        if (req)
            container_height = req->Height;
        else if ((window->Flags & WFLG_GIMMEZEROZERO) &&
                 !(gad->GadgetType & (GTYP_GZZGADGET | GTYP_SYSGADGET)))
            container_height = window->GZZHeight;
        else
            container_height = window->Height;
        calc_top += container_height - 1;
    }

    if (gad->Flags & GFLG_RELWIDTH)
    {
        LONG container_width;
        if (req)
            container_width = req->Width;
        else if ((window->Flags & WFLG_GIMMEZEROZERO) &&
                 !(gad->GadgetType & (GTYP_GZZGADGET | GTYP_SYSGADGET)))
            container_width = window->GZZWidth;
        else
            container_width = window->Width;
        calc_width += container_width;
    }

    if (gad->Flags & GFLG_RELHEIGHT)
    {
        LONG container_height;
        if (req)
            container_height = req->Height;
        else if ((window->Flags & WFLG_GIMMEZEROZERO) &&
                 !(gad->GadgetType & (GTYP_GZZGADGET | GTYP_SYSGADGET)))
            container_height = window->GZZHeight;
        else
            container_height = window->Height;
        calc_height += container_height;
    }

    if (left)
        *left = calc_left;
    if (top)
        *top = calc_top;
    if (width)
        *width = calc_width;
    if (height)
        *height = calc_height;
}

/* what a gadget is drawn with; its box has these coordinates.  NULL: a requester that
 * is not shown, or nothing of it */
static struct RastPort *_gadget_rport(struct Window *window, struct Requester *req, struct Gadget *gad)
{
    if (req)
        return req->ReqLayer ? req->ReqLayer->rp : NULL;
    if ((window->Flags & WFLG_GIMMEZEROZERO) && window->BorderRPort &&
        (gad->GadgetType & (GTYP_GZZGADGET | GTYP_SYSGADGET)))
        return window->BorderRPort;
    return window->RPort;
}

/* its box where the pointer and the messages have it: in the whole window, with its borders */
static void _gadget_hit_box(struct Window *window, struct Requester *req, struct Gadget *gad,
                            LONG *left, LONG *top, LONG *width, LONG *height)
{
    LONG x, y;

    _calculate_gadget_box(window, req, gad, left, top, width, height);
    if (req)
    {
        _calculate_requester_box(window, req, &x, &y, NULL, NULL);
        *left += x;
        *top += y;
    }
    else if ((window->Flags & WFLG_GIMMEZEROZERO) && !(gad->GadgetType & (GTYP_GZZGADGET | GTYP_SYSGADGET)))
    {
        *left += window->BorderLeft;
        *top += window->BorderTop;
    }
}

/* a box in the coordinates of a RastPort's layer has to be drawn again; what of
 * it is outside of the layer stays in the damage (probe intuition/sizemsgs) */
static void _damage_box(struct RastPort *rp, LONG left, LONG top, LONG width, LONG height)
{
    struct Layer *layer = rp->Layer;
    struct Rectangle r;

    if (!layer || !layer->DamageList)
        return;
    left -= layer->Scroll_X;
    top -= layer->Scroll_Y;
    r.MinX = left > 0 ? left : 0;
    r.MinY = top > 0 ? top : 0;
    r.MaxX = left + width - 1;
    r.MaxY = top + height - 1;
    if (r.MinX <= r.MaxX && r.MinY <= r.MaxY)
        OrRectRegion(layer->DamageList, &r);
}

/*
 * What a new size changes joins the damage the program has not refreshed yet
 * (AmigaOS 3.1, probe intuition/gadsizing): the gadgets placed by it, where
 * they were and where they are, those said to be in a border, the right and
 * the bottom border, and for a new width the title bar.  Where the gadgets
 * were is cleared.
 */
static void _damage_sized_window(struct Window *window, WORD dx, WORD dy)
{
    struct RastPort *frame = window->BorderRPort ? window->BorderRPort : window->RPort;
    struct Gadget *gad;

    for (gad = window->FirstGadget; gad; gad = gad->NextGadget)
    {
        LONG left, top, width, height, old_left, old_top, old_width, old_height;
        struct RastPort *rp;
        BOOL border = (gad->Activation & (GACT_RIGHTBORDER | GACT_LEFTBORDER | GACT_TOPBORDER |
                                          GACT_BOTTOMBORDER)) && !_is_sys_gadget(gad);

        if (!border && !(gad->Flags & (GFLG_RELRIGHT | GFLG_RELBOTTOM | GFLG_RELWIDTH | GFLG_RELHEIGHT |
                                       GFLG_RELSPECIAL)))
            continue;
        _calculate_gadget_box(window, NULL, gad, &left, &top, &width, &height);
        old_left = left - ((gad->Flags & GFLG_RELRIGHT) ? dx : 0);
        old_top = top - ((gad->Flags & GFLG_RELBOTTOM) ? dy : 0);
        old_width = width - ((gad->Flags & GFLG_RELWIDTH) ? dx : 0);
        old_height = height - ((gad->Flags & GFLG_RELHEIGHT) ? dy : 0);
        if (!border && !(gad->Flags & GFLG_RELSPECIAL) && old_left == left && old_top == top &&
            old_width == width && old_height == height)
            continue;

        /* border gadgets of a GimmeZeroZero window are in the border layer */
        rp = (gad->GadgetType & (GTYP_GZZGADGET | GTYP_SYSGADGET)) ? frame : window->RPort;
        if (old_width > 0 && old_height > 0)
        {
            struct RastPort own;

            _own_rastport(&own, rp, NULL);
            SetAPen(&own, 0);
            RectFill(&own, old_left, old_top, old_left + old_width - 1, old_top + old_height - 1);
        }
        _damage_box(rp, old_left, old_top, old_width, old_height);
        _damage_box(rp, left, top, width, height);
    }
    {
        WORD x = window->Width - window->BorderRight - (dx > 0 ? dx : 0);

        if (dx)
            _damage_box(frame, 0, 0, window->Width, window->BorderTop - 1);
        _damage_box(frame, x, window->BorderTop, window->Width - x, window->Height - window->BorderTop);
    }
    {
        WORD y = window->Height - window->BorderBottom - (dy > 0 ? dy : 0);

        _damage_box(frame, 0, y, window->Width, window->Height - y);
        /* a smaller window: where these borders were (probe intuition/sizemsgs) */
        if (dy < 0)
            _damage_box(frame, 0, y - dy, window->Width - window->BorderRight + 1, window->BorderBottom);
        if (dx < 0)
            _damage_box(frame, window->Width - dx - window->BorderRight, window->BorderTop,
                        window->BorderRight, window->Height - window->BorderTop);
    }
}

static void _clear_resized_window_exposed_areas(struct Window *window,
                                                WORD old_width,
                                                WORD old_height)
{
    struct RastPort *rp, own;
    WORD old_inner_right;
    WORD new_inner_right;
    WORD old_inner_bottom;
    WORD new_inner_bottom;

    if (!window || !window->RPort)
        return;

    /* the coordinates are the window's: a GimmeZeroZero window's own RastPort
     * starts inside the borders, and its layer clears what it gains */
    if (window->Flags & WFLG_GIMMEZEROZERO)
        return;

    _own_rastport(&own, window->RPort, NULL);
    rp = &own;
    SetAPen(rp, 0);

    old_inner_right = old_width - window->BorderRight - 1;
    new_inner_right = window->Width - window->BorderRight - 1;
    old_inner_bottom = old_height - window->BorderBottom - 1;
    new_inner_bottom = window->Height - window->BorderBottom - 1;

    if (new_inner_right > old_inner_right &&
        window->BorderTop <= new_inner_bottom)
    {
        RectFill(rp,
                 old_inner_right + 1,
                 window->BorderTop,
                 new_inner_right,
                 new_inner_bottom);
    }

    if (new_inner_bottom > old_inner_bottom &&
        window->BorderLeft <= new_inner_right)
    {
        RectFill(rp,
                 window->BorderLeft,
                 old_inner_bottom + 1,
                 new_inner_right,
                 new_inner_bottom);
    }
}

static struct Gadget *_find_gadget_at_pos_in_list(struct Window *window,
                                                  struct Requester *req,
                                                  struct Gadget *first_gadget,
                                                  WORD relX,
                                                  WORD relY)
{
    struct Gadget *gad;
    LONG gx0, gy0, width, height;

    for (gad = first_gadget; gad; gad = gad->NextGadget)
    {
        /* screen title bar gadgets are handled by the screen code */
        if ((gad->GadgetType & (GTYP_SYSGADGET | GTYP_SCRGADGET)) == (GTYP_SYSGADGET | GTYP_SCRGADGET))
            continue;

        _gadget_hit_box(window, req, gad, &gx0, &gy0, &width, &height);

        DPRINTF(LOG_DEBUG, "_intuition: _find_gadget_at_pos() checking gad=0x%08lx type=0x%04x bounds=(%d,%d)-(%d,%d) point=(%d,%d)\n",
                (ULONG)gad, gad->GadgetType,
                (int)gx0, (int)gy0, (int)(gx0 + width), (int)(gy0 + height),
                relX, relY);
        
        /* Check if point is inside gadget bounds; a custom gadget decides
         * itself with GM_HITTEST (AmigaOS 3.1) */
        if (relX >= gx0 && relX < gx0 + width && relY >= gy0 && relY < gy0 + height &&
            _cg_hit(window, req, gad, relX, relY))
        {
            DPRINTF(LOG_DEBUG, "_intuition: _find_gadget_at_pos() hit gadget type=0x%04x at (%d,%d)\n",
                    gad->GadgetType, (int)relX, (int)relY);
            return gad;
        }
    }

    return NULL;
}

static NOINLINE BOOL _in_requester(struct Window *window, struct Requester *req, WORD relX, WORD relY)
{
    struct Layer *l = req->ReqLayer;
    WORD x = relX + window->LeftEdge, y = relY + window->TopEdge;

    return l && x >= l->bounds.MinX && x <= l->bounds.MaxX && y >= l->bounds.MinY && y <= l->bounds.MaxY;
}

/*
 * Whose is a press of the select button?  (AmigaOS 3.1, probes intuition/gadcovers,
 * barpress, barpressback, bargadget, reqplace, reqclose)
 *
 * One gadget decides: the first of the list whose box the pointer is in and that does not
 * deny it (GM_HITTEST).  What comes behind it in the list is not reached, whatever that
 * first one does with the press:
 *  - a disabled one: nothing, the press is the window's (IDCMP_MOUSEBUTTONS);
 *  - the drag bar, which is the last of the system gadgets: the window is dragged.  So a
 *    program's gadget in the title bar works before the bar (AddGList() at 0) and not
 *    behind it (WA_Gadgets, AddGList() at the end); below the bar both do;
 *  - any other one is pressed.
 * On a requester the list is that of the newest one, and older ones have nothing to press.
 * Beside it the window's list decides in the same way, but only depth, zoom, sizing gadget
 * and drag bar do something: the close gadget and the program's gadgets are like disabled
 * ones, and MOUSEBUTTONS come with NOISYREQ only (_post_idcmp_message()).
 * A backdrop window has no drag bar (_window_effective_flags()), so nothing hides its
 * program's gadgets.
 *
 * Returns that gadget, also the drag bar, or NULL; in: the requester it is in, or NULL.
 */
static struct Gadget * _find_gadget_at_pos(struct Window *window, WORD relX, WORD relY, struct Requester **in)
{
    struct Requester *req;
    struct Gadget *gad = NULL;
    BOOL covered = FALSE;

    *in = NULL;
    Forbid();
    for (req = window->FirstRequest; req && !covered; req = req->OlderRequest)
        if (_in_requester(window, req, relX, relY))
        {
            covered = TRUE;
            if (req == window->FirstRequest)
                *in = req;
        }
    Permit();
    req = *in;
    if (covered)
        gad = req ? _find_gadget_at_pos_in_list(window, req, req->ReqGadget, relX, relY) : NULL;
    else
    {
        gad = _find_gadget_at_pos_in_list(window, NULL, window->FirstGadget, relX, relY);
        if (gad && window->FirstRequest &&
            (!_is_sys_gadget(gad) || (gad->GadgetType & GTYP_SYSTYPEMASK) == GTYP_CLOSE))
            return NULL;
        if (!gad && window->WScreen->FirstGadget != window->FirstGadget)
            gad = _find_gadget_at_pos_in_list(window, NULL, window->WScreen->FirstGadget, relX, relY);
    }
    return gad && !(gad->Flags & GFLG_DISABLED) ? gad : NULL;
}

/*
 * Check if a point is inside a gadget (for RELVERIFY validation)
 * Used when mouse button is released to verify we're still inside the gadget
 */
static BOOL _point_in_gadget(struct Window *window, struct Requester *req, struct Gadget *gad, WORD relX, WORD relY)
{
    LONG gx0, gy0, width, height;
    
    if (!window || !gad)
        return FALSE;
    
    _gadget_hit_box(window, req, gad, &gx0, &gy0, &width, &height);
    
    return (relX >= gx0 && relX < gx0 + width && relY >= gy0 && relY < gy0 + height);
}

/*
 * A window is several layers: its requesters, newest in front, its contents
 * and, GimmeZeroZero, its border.  They move together (AmigaOS 3.1, probe
 * intuition/gadredraw), the one in front first.  prev: NULL for that one.
 */
static struct Layer *_window_layer_behind(struct Window *window, struct Layer *prev)
{
    struct Layer *border = window->BorderRPort ? window->BorderRPort->Layer : NULL;
    struct Requester *req;
    BOOL next = prev == NULL;

    if (prev && prev == window->WLayer)
        return border != prev ? border : NULL;
    if (prev && prev == border)
        return NULL;
    for (req = window->FirstRequest; req; req = req->OlderRequest)
    {
        if (!req->ReqLayer)
            continue;
        if (next)
            return req->ReqLayer;
        next = req->ReqLayer == prev;
    }
    return window->WLayer;
}

static void _move_window_layers(struct Window *window, WORD dx, WORD dy)
{
    struct Layer *l = NULL;

    while ((l = _window_layer_behind(window, l)))
        _call_MoveLayer(LayersBase, l, dx, dy);
}

/* the front one is where it belongs: the others directly behind it */
static void _gather_window_layers(struct Window *window)
{
    struct Layer *front = _window_layer_behind(window, NULL), *l;

    while (front && (l = _window_layer_behind(window, front)))
    {
        if (front->back && front->back != l)
            _call_MoveLayerInFrontOf(LayersBase, l, front->back);
        else if (!front->back)
            _call_BehindLayer(LayersBase, l);
        front = l;
    }
}

/* Forward declarations for WindowToBack/WindowToFront (used by depth gadget handler) */
VOID _intuition_WindowToBack(register struct IntuitionBase *IntuitionBase __asm("a6"),
                             register struct Window *window __asm("a0"));
VOID _intuition_WindowToFront(register struct IntuitionBase *IntuitionBase __asm("a6"),
                              register struct Window *window __asm("a0"));

static BOOL _window_is_covered(struct Window *window)
{
    struct Layer *l = NULL;
    BOOL covered = FALSE;

    Forbid();
    if (window->WLayer)
        for (l = window->WScreen->LayerInfo.top_layer; l && l->Window != window; l = l->back)
            if (l->bounds.MinX < window->LeftEdge + window->Width && l->bounds.MaxX >= window->LeftEdge &&
                l->bounds.MinY < window->TopEdge + window->Height && l->bounds.MaxY >= window->TopEdge)
                covered = TRUE;
    Permit();
    return covered;
}

/*
 * Handle system gadget action when mouse is released inside the gadget
 * This is called after RELVERIFY confirms the click
 */
static void _handle_sys_gadget_verify(struct Window *window, struct Gadget *gadget, UWORD qualifier)
{
    UWORD sysType;
    
    if (!window || !gadget)
        return;
    
    /* Must be a system gadget */
    if (!(gadget->GadgetType & GTYP_SYSGADGET))
        return;
    
    sysType = gadget->GadgetType & GTYP_SYSTYPEMASK;
    
    DPRINTF(LOG_DEBUG, "_intuition: _handle_sys_gadget_verify() sysType=0x%04x\n", sysType);
    
    switch (sysType)
    {
        case GTYP_CLOSE:
            /* Fire IDCMP_CLOSEWINDOW message */
            DPRINTF(LOG_DEBUG, "_intuition: Close gadget clicked - posting IDCMP_CLOSEWINDOW\n");
            _post_idcmp_message(window, IDCMP_CLOSEWINDOW, 0, qualifier, window, 
                               window->MouseX, window->MouseY);
            break;
        
        case GTYP_WDEPTH:
        {
            /* to the front when another layer covers a part of it, else to
             * the back (AmigaOS 3.1, probe intuition/depthlist) */
            if (_window_is_covered(window))
                _intuition_WindowToFront(IntuitionBase, window);
            else
                _intuition_WindowToBack(IntuitionBase, window);
            _post_idcmp_message(window, IDCMP_CHANGEWINDOW, CWCODE_DEPTH, 0,
                                window, window->MouseX, window->MouseY);
            break;
        }
        
        case GTYP_WDRAGGING:
            /* Drag bar - handled separately during mouse move */
            break;
        
        case GTYP_SIZING:
            /* Resize gadget - handled separately during mouse move */
            break;
        
        case GTYP_WZOOM:
            /* Zoom gadget — toggle window between normal and zoomed size */
            DPRINTF(LOG_DEBUG, "_intuition: Zoom gadget clicked - ZipWindow\n");
            _intuition_ZipWindow(IntuitionBase, window);
            break;
    }
}

/* where a requester is in the whole window, with its borders (AmigaOS 3.1, probe
 * intuition/reqplace) */
static void _calculate_requester_box(struct Window *window, struct Requester *req,
                                     LONG *left, LONG *top,
                                     LONG *width, LONG *height)
{
    LONG x = req->LeftEdge, y = req->TopEdge;

    /* (once it is shown LeftEdge and TopEdge say where: _intuition_Request()) */
    if ((req->Flags & (POINTREL | REQACTIVE)) == POINTREL)
    {
        x = ((LONG)window->Width - req->Width) / 2 + req->RelLeft;
        y = ((LONG)window->Height - req->Height) / 2 + req->RelTop;
    }
    else if (window->Flags & WFLG_GIMMEZEROZERO)
    {
        x += window->BorderLeft;
        y += window->BorderTop;
    }
    *left = x;
    *top = y;
    if (width)
        *width = req->Width;
    if (height)
        *height = req->Height;
}

static UWORD g_menu_selection;              /* Encoded menu selection */

/* Menu drop-down save-behind and off-screen composition bitmaps.
 *
 * Phase 112 (v0.8.77) replaced the byte-aligned planar save/restore with a
 * pair of off-screen BitMaps allocated via AllocBitMap():
 *
 *   g_menu_save_bm      Saves the screen content beneath the dropdown so it
 *                       can be restored verbatim when the menu closes.
 *                       BltBitMap() handles non-byte-aligned X coordinates
 *                       correctly via shifting, eliminating the previous
 *                       1-7 pixel edge artifact.
 *
 * NOTE: No initializers — .bss must be in RAM, not ROM .data section. */
static struct BitMap *g_menu_save_bm;       /* save-behind, sized w x h */
static WORD   g_menu_save_x;               /* Left edge of saved area on screen */
static WORD   g_menu_save_y;               /* Top edge of saved area on screen */
static WORD   g_menu_save_w;               /* Width of saved area in pixels */
static WORD   g_menu_save_h;               /* Height of saved area in pixels */
static struct BitMap *g_menu_bar_bm;       /* what the menu bar covers: windows may lie over the title bar */

/* Phase 133: off-screen compose BitMap for atomic menu rendering.
 *
 * Menu bar and drop-down chains are rendered into this off-screen
 * BitMap with origin (0,0); the result is BltBitMap'd onto the screen
 * in a single operation, eliminating the visible "blank then redraw"
 * flicker that direct-to-screen rendering produced.
 *
 * The bitmap is allocated lazily on first menu activation and grown
 * (re-allocated) when a render request exceeds its current size. It
 * is freed when menu mode exits via _menu_session_end()
 * or _exit_menu_mode().
 *
 * .bss must be in RAM, not ROM .data section — no initializers. */
static struct BitMap *g_menu_compose_bm;
static WORD   g_menu_compose_w;
static WORD   g_menu_compose_h;
static WORD   g_menu_compose_depth;

/*
 * A menu session: the menus of a window are shown, and all layers of its screen
 * are held.  Whoever draws, opens or closes a window there waits until the menus
 * are gone, and what they covered can be put back (AmigaOS 3.1, probe
 * intuition/menuhold).  What must never happen is that the layers stay locked or
 * that the session outlives its window or its strip.  Hence these rules:
 *
 * - Only input.device's task starts a session (_menu_session_start(), at the
 *   press of the menu button once MENUVERIFY is answered) and only that task
 *   ends it (_menu_session_end()): it owns the locks.
 * - The release of the menu button ends it, and nothing else does (AmigaOS 3.1,
 *   probe intuition/menusession): no second press, no other button, key or
 *   pointer move, no ActivateWindow(), ModifyIDCMP(), WFLG_RMBTRAP or moved
 *   screen.  When the release is lost, a handler took it, the user's next press
 *   changes nothing and its release ends the session.
 * - Who would take the window or its strip away waits for the end:
 *   CloseWindow(), and with it CloseScreen(), ClearMenuStrip(), SetMenuStrip(),
 *   ResetMenuStrip(), OnMenu(), OffMenu() (_menu_change_begin()).  They look
 *   again and act in one Forbid().  A handler that calls them is in
 *   input.device's task and cannot wait: the session ends first, without a
 *   selection.  A program that goes away without closing its window leaves the
 *   window, and the release ends the session as usual.
 * - The locks are taken before the session exists, with nothing held while
 *   input.device's task waits for one (lxa_lock_layers()): their holder may need
 *   any of the others first.  The window may be closed or lose its strip
 *   meanwhile; g_menu_wanted and the strip are looked at again afterwards, and
 *   g_menu_mode is set in the same Forbid().
 * - During the session the task waits for no layer, Layer_Info or console unit
 *   of any screen, for a program may have it and wait for this one.  An active
 *   gadget has ended before (probe intuition/menukeys), keys, moves and timer
 *   events reach none, screens stay where they are, activations are put off,
 *   IntuiTicks and what the host asks for are messages only, console.device
 *   takes only what is free, and _hold_begin() refuses rather than wait.  Not
 *   in our hands is an input handler or commodity that itself waits for something.
 *
 * The frame of a window that the user drags or sizes (g_frame) follows the same
 * rules: _frame_begin() after the press of the select button, once
 * IDCMP_SIZEVERIFY is answered, _frame_end() at its release or when the menu button
 * is pressed.  Until then the window itself stays as it is and its program is
 * told nothing.  Who moves, sizes, arranges, opens or closes a window or screen
 * waits before he changes anything (_frame_over()), for the frame is made of
 * what the window was.  g_menu_layers is set for both.
 */
/* console.device's service runs in the task that holds them */
BOOL _intuition_menus_shown(const struct Screen *screen)
{
    return g_menu_layers == &screen->LayerInfo;
}

/* a handler or class does in input.device's task what cannot be done meanwhile */
static NOINLINE VOID _session_break(VOID)
{
    if (g_frame)
        _window_drag_cancel(IntuitionBase);
    else
        _menu_session_end(FALSE, 0, 0, 0);
}

/* Before the menus of a window, or what is in them, change: returns with
 * Forbid(), and neither menus nor a frame are shown */
static VOID _menu_change_begin(VOID)
{
    BOOL handler = _input_device_is_task(FindTask(NULL));

    Forbid();
    while (g_menu_layers)
    {
        if (handler)
            _session_break();
        else
        {
            Permit();
            WaitTOF();
            Forbid();
        }
    }
}

/* Before windows or screens change their places: while the user drags or sizes a
 * window, of whatever screen, that waits until he lets go (AmigaOS 3.1, probes
 * intuition/dragcalls, dragother).  At the start of a call: what it reads or
 * notes before may be different then (probe intuition/dragzip). */
static NOINLINE VOID _frame_over(VOID)
{
    if (g_frame)
    {
        _menu_change_begin();
        Permit();
    }
}

/* Request(), EndRequest(), OpenWindow() and CloseWindow() wait also while the user
 * holds the menu button, but with WFLG_RMBTRAP, and while a question about it or
 * about a new size is open (AmigaOS 3.1, probes intuition/reqinput, verifytime,
 * verifywaits, menuheld, verifyclose); what closes is not the window that is asked
 * whether its requester may come.  Not while input.device's task waits for the
 * layers: their holder may be the one who calls.  Who waits lends his locks: that
 * task needs them to draw a gadget before it gets to the release of the button. */
static NOINLINE BOOL _button_wanted(const struct Window *closes)
{
    return (_menu_button_held() || g_frame_asked) && !g_menu_wanted && !_input_device_is_task(FindTask(NULL)) &&
           !(closes && g_verify_stage == VERIFY_DM_ASKED && g_verify_window == closes);
}

static NOINLINE VOID _request_wait(struct Window *window)
{
    WORD ended = 0;

    _frame_over();
    if (_input_device_is_task(FindTask(NULL)))
        return;
    Forbid();
    /* nor while he holds a gadget of the window; an active one that is not held
     * ends (AmigaOS 3.1, probes intuition/reqheld, reqends) */
    for (;;)
    {
        if (_button_wanted(NULL) || (window && g_held_gadget && g_held_window == window))
            _wait_lending();
        else if (window && ((g_cg_gad && g_cg_win == window) || (g_active_gadget && g_active_window == window)) &&
                 ++ended < 4)
        {
            Permit();
            _active_gadget_end();
            Forbid();
        }
        else
            break;
    }
    Permit();
}

/* screens wait only while the menus are shown or the button is held in a window
 * without menus, or in this stage (probes intuition/menuheld, gadmenu) */
static NOINLINE VOID _screen_wait(UBYTE stage)
{
    _frame_over();
    Forbid();
    while ((g_menu_mode || g_menu_held || (stage && g_verify_stage == stage)) && !_input_device_is_task(FindTask(NULL)))
        _wait_lending();
    Permit();
}

/* the same for the calls that 3.1 leaves to input.device */
static NOINLINE VOID _frame_over_late(const char *call)
{
    if (g_frame && !_input_device_is_task(FindTask(NULL)))
        LXA_UNIMPLEMENTED("intuition", call,
                          "partial: called while the user drags a window it returns only when he lets go (Phase 283)");
    _frame_over();
}

static VOID _intuition_clear_window_runtime_state(struct Window *window)
{
    if (!window)
        return;

    if (g_active_window == window)
    {
        if (g_active_gadget && _is_string_gadget(g_active_gadget))
            g_active_gadget->Flags &= ~GFLG_SELECTED;
        _set_active_gadget(NULL, NULL, NULL);
    }
    if (g_held_window == window)
    {
        g_held_gadget = NULL;
        g_held_window = NULL;
    }

    if (g_drag_window == window)
    {
        g_dragging_window = FALSE;
        g_drag_window = NULL;
    }

    if (g_size_window == window)
    {
        g_sizing_window = g_frame_asked = FALSE;
        g_size_window = NULL;
    }
}

static VOID _intuition_clear_screen_runtime_state(struct IntuitionBase *IntuitionBase,
                                                  struct Screen *screen)
{
    struct Window *window;

    if (!screen)
        return;

    for (window = screen->FirstWindow; window; window = window->NextWindow)
        _intuition_clear_window_runtime_state(window);

    if (IntuitionBase && IntuitionBase->ActiveWindow && IntuitionBase->ActiveWindow->WScreen == screen)
        IntuitionBase->ActiveWindow = NULL;
    _activate_put_off(IntuitionBase);
}

static VOID _intuition_reset_runtime_state(VOID)
{
    g_menu_mode = FALSE;
    g_menu_window = g_menu_wanted = g_menu_held = NULL;
    g_menu_layers = NULL;
    g_verify_stage = VERIFY_NONE;
    g_verify_window = g_late_window = NULL;
    g_move_kept = FALSE;
    g_activate_later = NULL;
    g_held_screen = NULL;
    g_held_screen_in = FALSE;
    g_back_later = NULL;
    g_wb_later = FALSE;
    g_key_history = 0;

    _set_active_gadget(NULL, NULL, NULL);
    g_held_gadget = NULL;
    g_held_window = NULL;
    g_dragging_window = FALSE;
    g_drag_window = NULL;
    g_sizing_window = FALSE;
    g_size_window = NULL;
    g_frame = g_frame_asked = g_bar_later = FALSE;
    g_processing_events = FALSE;
}

/* Forward declarations for functions used by the input event handler */
static void _render_window_frame(struct Window *window);
VOID _intuition_SizeWindow(register struct IntuitionBase *IntuitionBase __asm("a6"),
                           register struct Window *window __asm("a0"),
                           register WORD dx __asm("d0"),
                            register WORD dy __asm("d1"));

/*
 * Initialize StringInfo fields for string gadgets in a gadget list.
 * Per RKRM, Intuition initializes NumChars when the gadget is added to a window.
 * This must be called when gadgets are first linked to a window (OpenWindow, AddGList).
 */
static VOID _init_string_gadget_info(struct Gadget *gadget)
{
    if (!gadget)
        return;
    
    if ((gadget->GadgetType & GTYP_GTYPEMASK) == GTYP_STRGADGET)
    {
        struct StringInfo *si = (struct StringInfo *)gadget->SpecialInfo;
        if (si && si->Buffer)
        {
            /* AmigaOS 3.1 leaves NumChars alone here; rendering the gadget
             * recomputes it (tests/probes/intuition/strgad) */
            WORD len = 0;
            while (si->Buffer[len] != '\0' && len < si->MaxChars)
                len++;

            if (si->BufferPos < 0)
                si->BufferPos = 0;
            else if (si->BufferPos > len)
                si->BufferPos = len;

            if (si->DispPos < 0)
                si->DispPos = 0;
            else if (si->DispPos > len)
                si->DispPos = len;
        }
    }
}

/*
 * gi_Domain of the GadgetInfo Intuition passes to BOOPSI gadgets (AmigaOS
 * 3.1, tests/probes/intuition/gadinfo): the whole window, or the inner
 * area of a GIMMEZEROZERO window - for every method (GM_LAYOUT, GM_RENDER,
 * SetGadgetAttrsA's OM_SET, DoGadgetMethodA) - or the requester.
 */
static VOID _intuition_gadget_domain(struct Window *window, struct Requester *req, struct IBox *domain)
{
    if (req)            /* (probe intuition/reqcust) */
        *domain = *(struct IBox *)&req->LeftEdge;
    else if (window->Flags & WFLG_GIMMEZEROZERO)
    {
        domain->Left = window->BorderLeft;
        domain->Top = window->BorderTop;
        domain->Width = window->Width - window->BorderLeft - window->BorderRight;
        domain->Height = window->Height - window->BorderTop - window->BorderBottom;
    }
    else
    {
        domain->Left = 0;
        domain->Top = 0;
        domain->Width = window->Width;
        domain->Height = window->Height;
    }
}

/*
 * GM_LAYOUT for BOOPSI gadgets whose size depends on the window
 * (GFLG_REL*): sent when the gadget joins a window and after every size
 * change (gpl_Initial FALSE), as Intuition V39 does.
 */
static VOID _layout_custom_gadget(struct Window *window, struct Requester *req, struct Gadget *gad,
                                  BOOL initial)
{
    struct GadgetInfo gi;
    struct gpLayout gpl;

    if (!window || !gad || (gad->GadgetType & GTYP_GTYPEMASK) != GTYP_CUSTOMGADGET ||
        (gad->GadgetType & GTYP_SYSGADGET) ||
        !(gad->Flags & (GFLG_RELRIGHT | GFLG_RELBOTTOM | GFLG_RELWIDTH | GFLG_RELHEIGHT | GFLG_RELSPECIAL)))
        return;
    _cg_ginfo(window, req, gad, &gi);
    gpl.MethodID = GM_LAYOUT;
    gpl.gpl_GInfo = &gi;
    gpl.gpl_Initial = initial;
    _custom_gadget_call(gad, (Msg)&gpl, NULL);
    _cg_ginfo_free(&gi);
}

/*
 * OpenWindow widens the borders around the application's border gadgets
 * (GACT_*BORDER, the window's initial gadget list only; AddGList() does
 * not resize).  Each border grows to reach the gadget's far edge: a
 * GACT_BOTTOMBORDER gadget whose top row is y makes BorderBottom at least
 * Height - y, a GACT_TOPBORDER gadget BorderTop at least y + height, and
 * likewise for the side borders (probe intuition/bordersniff: SIGMAth's
 * 10 pixel bottom border, BECKERtext II's 20 pixel top border).  The
 * window's own size counts, also on a GimmeZeroZero window.
 */
static VOID _sniff_window_borders(struct Window *window, WORD *bl, WORD *bt, WORD *br, WORD *bb)
{
    struct Gadget *gad;

    for (gad = window->FirstGadget; gad; gad = gad->NextGadget)
    {
        LONG x, y, w, h;
        UWORD act = gad->Activation;

        if ((gad->GadgetType & GTYP_SYSGADGET) ||
            !(act & (GACT_RIGHTBORDER | GACT_LEFTBORDER | GACT_TOPBORDER | GACT_BOTTOMBORDER)))
            continue;
        x = gad->LeftEdge + ((gad->Flags & GFLG_RELRIGHT) ? window->Width - 1 : 0);
        y = gad->TopEdge + ((gad->Flags & GFLG_RELBOTTOM) ? window->Height - 1 : 0);
        w = gad->Width + ((gad->Flags & GFLG_RELWIDTH) ? window->Width : 0);
        h = gad->Height + ((gad->Flags & GFLG_RELHEIGHT) ? window->Height : 0);
        if ((act & GACT_TOPBORDER) && y + h > *bt)
            *bt = (WORD)(y + h);
        if ((act & GACT_BOTTOMBORDER) && window->Height - y > *bb)
            *bb = (WORD)(window->Height - y);
        if ((act & GACT_LEFTBORDER) && x + w > *bl)
            *bl = (WORD)(x + w);
        if ((act & GACT_RIGHTBORDER) && window->Width - x > *br)
            *br = (WORD)(window->Width - x);
    }
}

#define LXA_GACT_BORDERS (GACT_RIGHTBORDER | GACT_LEFTBORDER | GACT_TOPBORDER | GACT_BOTTOMBORDER)

/* A gadget that joins a window: GFLG_IMAGEDISABLE when its BOOPSI image says
 * that it draws the disabled state itself.  Intuition never takes the flag
 * away, and does not ask for a requester's gadgets (probe
 * intuition/imagestate). */
static VOID _gadget_ask_image(struct Requester *req, struct Gadget *gad)
{
    struct Image *im = (struct Image *)gad->GadgetRender;
    struct opGet get;
    ULONG supports = FALSE;

    if (req || !(gad->Flags & GFLG_GADGIMAGE) || !im || im->Depth != CUSTOMIMAGEDEPTH ||
        (gad->GadgetType & GTYP_SYSGADGET))
        return;
    get.MethodID = OM_GET;
    get.opg_AttrID = IA_SupportsDisable;
    get.opg_Storage = &supports;
    if (_intuition_dispatch_method(OCLASS((Object *)im), (Object *)im, (Msg)&get) && supports)
        gad->Flags |= GFLG_IMAGEDISABLE;
}

/* a gadget of the border: one that says so, that lies in it, or a system gadget,
 * also a program's own (GACT_BORDERSNIFF: probes intuition/bordersniff,
 * borderimage) */
static BOOL _gadget_in_border(const struct Gadget *gad)
{
    return (gad->Activation & (GACT_BORDERSNIFF | LXA_GACT_BORDERS)) != 0;
}

/* the state a gadget's image is drawn in; only a border gadget looks
 * different in an inactive window (same probe) */
static ULONG _gadget_image_state(struct Window *window, struct Requester *req, struct Gadget *gad)
{
    BOOL selected = (gad->Flags & GFLG_SELECTED) != 0;

    if (window && !req && _gadget_in_border(gad) && !(window->Flags & WFLG_WINDOWACTIVE))
        return selected ? IDS_INACTIVESELECTED : IDS_INACTIVENORMAL;
    if (_image_draws_disabled(gad))
        return selected ? IDS_SELECTEDDISABLED : IDS_DISABLED;
    return selected ? IDS_SELECTED : IDS_NORMAL;
}

/*
 * AmigaOS 3.1 marks every gadget that reaches into the window border with
 * GACT_BORDERSNIFF when it joins a window (reference: dopus-startup and
 * devpac-edit goldens): border gadgets (GACT_*BORDER) and gadgets whose box
 * leaves the window's inner area.
 */
static VOID _sniff_border_gadget(struct Window *window, struct Requester *req, struct Gadget *gad)
{
    LONG l, t, w, h;

    if (!window || req || !gad || (gad->GadgetType & GTYP_SYSGADGET))
        return;
    /* found out anew each time (probe intuition/sniffneg) */
    gad->Activation &= ~GACT_BORDERSNIFF;
    /* so is a drag, size, depth, zoom or close gadget of the program's own,
     * wherever it is (probe intuition/arrowgad) */
    if ((gad->Activation & (GACT_RIGHTBORDER | GACT_LEFTBORDER | GACT_TOPBORDER | GACT_BOTTOMBORDER)) ||
        (gad->GadgetType & GTYP_SYSTYPEMASK))
    {
        gad->Activation |= GACT_BORDERSNIFF;
        return;
    }
    if (window->Flags & WFLG_GIMMEZEROZERO)
        return;
    _calculate_gadget_box(window, NULL, gad, &l, &t, &w, &h);
    /* a gadget that lies against a border is marked: it ends at most 3
     * pixels inside the left/top border's inner edge or starts at most 4
     * pixels before the right/bottom border's (probe intuition/bordersniff;
     * DirectoryOpus' lister scroll strips), and then it leaves the window by at
     * most 4 pixels (probe intuition/borderimage).  One side has to have 2
     * pixels, the other may be negative (probe intuition/sniffneg) */
    if ((w >= 2 || h >= 2) &&
        (l + w <= window->BorderLeft + 3 ||
         t + h <= window->BorderTop + 3 ||
         (l >= window->Width - window->BorderRight - 4 && l + w <= window->Width + 4) ||
         (t >= window->Height - window->BorderBottom - 4 && t + h <= window->Height + 4)))
        gad->Activation |= GACT_BORDERSNIFF;
}

/*
 * Find a menu item with a matching CommKey (command key shortcut).
 *
 * Scans the entire menu strip for items/subitems that have the COMMSEQ
 * flag set and whose Command field matches the given ASCII character
 * (case-insensitive).  When found, returns the encoded FULLMENUNUM
 * code.  If no match is found, returns MENUNULL.
 *
 * Per AmigaOS convention keyboard shortcuts fire even when the menu or
 * item is disabled, so MENUENABLED/ITEMENABLED are NOT checked here.
 * CHECKIT toggle / mutual-exclude handling is applied when a match is
 * found, as for a menu selection with the mouse.
 */
static UWORD _find_menu_commkey(struct Menu *strip, char key)
{
    struct Menu     *menu;
    struct MenuItem *item;
    struct MenuItem *sub;
    WORD             menuNum, itemNum, subNum;
    char             ukey;

    if (!strip || !key)
        return MENUNULL;

    /* Case-insensitive comparison */
    ukey = key;
    if (ukey >= 'a' && ukey <= 'z')
        ukey -= ('a' - 'A');

    for (menu = strip, menuNum = 0; menu; menu = menu->NextMenu, menuNum++)
    {
        for (item = menu->FirstItem, itemNum = 0; item;
             item = item->NextItem, itemNum++)
        {
            /* Check sub-items first (subitems take precedence if any) */
            if (item->SubItem)
            {
                for (sub = item->SubItem, subNum = 0; sub;
                     sub = sub->NextItem, subNum++)
                {
                    if (sub->Flags & COMMSEQ)
                    {
                        char cmd = sub->Command;
                        if (cmd >= 'a' && cmd <= 'z')
                            cmd -= ('a' - 'A');
                        if (cmd == ukey)
                        {
                            _menu_check_item(item->SubItem, sub, FALSE);
                            sub->NextSelect = MENUNULL;
                            return (UWORD)((menuNum & 0x1F) |
                                          ((itemNum & 0x3F) << 5) |
                                          ((subNum & 0x1F) << 11));
                        }
                    }
                }
            }

            /* Check the item itself */
            if (item->Flags & COMMSEQ)
            {
                char cmd = item->Command;
                if (cmd >= 'a' && cmd <= 'z')
                    cmd -= ('a' - 'A');
                if (cmd == ukey)
                {
                    _menu_check_item(menu->FirstItem, item, FALSE);
                    item->NextSelect = MENUNULL;
                    return (UWORD)((menuNum & 0x1F) |
                                  ((itemNum & 0x3F) << 5) |
                                  ((WORD)NOSUB << 11));
                }
            }
        }
    }

    return MENUNULL;
}

/*
 * Encode menu selection into FULLMENUNUM format
 * menuNum: 0-31, itemNum: 0-63, subNum: 0-31
 */
static UWORD _encode_menu_selection(WORD menuNum, WORD itemNum, WORD subNum)
{
    if (menuNum == NOMENU || itemNum == NOITEM)
        return MENUNULL;
    
    /* Encode using the same layout as FULLMENUNUM():
     * Bits 0-4:   menu number (SHIFTMENU)
     * Bits 5-10:  item number (SHIFTITEM)
     * Bits 11-15: sub-item number (SHIFTSUB)
     * When subNum is NOSUB (0x1F), bits 11-15 are all 1s.
     */
    UWORD code = (menuNum & 0x1F);              /* Bits 0-4: menu number */
    code |= ((itemNum & 0x3F) << 5);            /* Bits 5-10: item number */
    code |= ((subNum & 0x1F) << 11);            /* Bits 11-15: sub-item number */
    
    return code;
}

/*
 * Find which menu title is at a given screen X position
 * Returns the menu or NULL if no menu at that position
 */
static struct Menu * _find_menu_at_x(struct Window *window, WORD screenX)
{
    struct Menu *menu;
    struct Screen *screen;
    WORD barHBorder;
    
    if (!window || !window->MenuStrip || !window->WScreen)
        return NULL;
    
    screen = window->WScreen;
    barHBorder = screen->BarHBorder;
    
    for (menu = window->MenuStrip; menu; menu = menu->NextMenu)
    {
        /* Menu positions are stored relative to screen left edge */
        WORD menuLeft = barHBorder + menu->LeftEdge;
        WORD menuRight = menuLeft + menu->Width;
        
        if (screenX >= menuLeft && screenX < menuRight)
            return menu;
    }
    
    return NULL;
}

/*
 * Find which menu item is at a given position within the menu drop-down
 * x, y are relative to the menu drop-down origin
 */
static struct MenuItem * _find_item_at_pos(struct Menu *menu, WORD x, WORD y)
{
    /* x, y relative to the menu's item origin (_menu_item_origin) */
    if (!menu || !(menu->Flags & MENUENABLED))
        return NULL;
    return _find_item_in_chain_at_pos(menu->FirstItem, x, y);
}

static struct MenuItem * _find_item_in_chain_at_pos(struct MenuItem *firstItem, WORD x, WORD y)
{
    struct MenuItem *item;

    for (item = firstItem; item; item = item->NextItem)
    {
        if (x >= item->LeftEdge && x < item->LeftEdge + item->Width &&
            y >= item->TopEdge && y < item->TopEdge + item->Height)
            return (item->Flags & ITEMENABLED) ? item : NULL;
    }

    return NULL;
}

/*
 * AmigaOS 3.1 drop-down geometry (reference: tests/scenarios/gallery-menus.yaml).
 * The items of a menu are placed relative to the "item origin"
 *   x = Menu.LeftEdge + 1 + MenuHBorder,  y = BarHeight + MenuVBorder - 1;
 * the box around them has a 2 pixel frame left and right and a 1 pixel
 * frame at the top and the bottom, MenuHBorder/2 of padding left and right,
 * MenuVBorder - 1 at the top and 1 at the bottom.  The items of a sub-menu are
 * relative to the origin of their parent item.
 */
/* pens of the menu imagery: NewLook menus use the screen's bar pens, the
 * classic look the window's DetailPen (text, frame) and BlockPen (fill) */
static void _menu_pens(struct Window *window, UWORD *pens)
{
    const UWORD *sp = _intuition_screen_pens(window->WScreen);
    UWORD i;

    for (i = 0; i < NUMDRIPENS; i++)
        pens[i] = sp[i];
    if (!(window->Flags & WFLG_NEWLOOKMENUS))
    {
        pens[BARDETAILPEN] = window->DetailPen;
        pens[BARBLOCKPEN] = window->BlockPen;
        pens[BARTRIMPEN] = window->DetailPen;
    }
}

/* What the pointer is on is inverted.  In new-look menus that swaps the two
 * pens of the bar, whatever they are and however many colours the screen has;
 * in old-look menus every plane is inverted (3.1, probe intuition/menulook) */
static void _menu_invert(struct RastPort *rp, struct Window *window, const UWORD *pens,
                         WORD x0, WORD y0, WORD x1, WORD y1)
{
    UBYTE mask = rp->Mask;

    if (window->Flags & WFLG_NEWLOOKMENUS)
        rp->Mask = pens[BARDETAILPEN] ^ pens[BARBLOCKPEN];
    SetDrMd(rp, COMPLEMENT);
    RectFill(rp, x0, y0, x1, y1);
    SetDrMd(rp, JAM1);
    rp->Mask = mask;
}

static void _menu_item_origin(struct Screen *screen, struct Menu *menu, WORD *ox, WORD *oy)
{
    *ox = menu->LeftEdge + 1 + screen->MenuHBorder;
    *oy = screen->BarHeight + screen->MenuVBorder - 1;
}

/*
 * Get the index of a menu in the menu strip (0-based)
 */
static WORD _get_menu_index(struct Window *window, struct Menu *targetMenu)
{
    struct Menu *menu;
    WORD index = 0;
    
    if (!window || !window->MenuStrip)
        return NOMENU;
    
    for (menu = window->MenuStrip; menu; menu = menu->NextMenu, index++)
    {
        if (menu == targetMenu)
            return index;
    }
    
    return NOMENU;
}

/*
 * Get the index of an item in a menu (0-based)
 */
static WORD _get_item_index(struct Menu *menu, struct MenuItem *targetItem)
{
    struct MenuItem *item;
    WORD index = 0;
    
    if (!menu || !menu->FirstItem)
        return NOITEM;
    
    for (item = menu->FirstItem; item; item = item->NextItem, index++)
    {
        if (item == targetItem)
            return index;
    }
    
    return NOITEM;
}

static WORD _get_item_chain_index(struct MenuItem *firstItem, struct MenuItem *targetItem)
{
    struct MenuItem *item;
    WORD index;

    if (!firstItem || !targetItem)
        return NOITEM;

    index = 0;
    for (item = firstItem; item; item = item->NextItem, index++)
    {
        if (item == targetItem)
            return index;
    }

    return NOITEM;
}

/* The box around the items reaches to where they belong (scenario
 * gallery-menubox): a drop-down's to the title bar and the item origin, a
 * sub-menu's to the edge of its parent item. */
static void _get_menu_item_chain_box(struct Screen *screen, struct MenuItem *firstItem, struct MenuItem *parent,
                                     WORD originX, WORD originY, WORD extra,
                                     WORD *boxX, WORD *boxY,
                                     WORD *boxWidth, WORD *boxHeight)
{
    struct MenuItem *item;
    WORD minx = 0, miny = 0, maxx = 0, maxy = 0;
    WORD hb = screen ? screen->MenuHBorder : 4;
    WORD vb = screen ? screen->MenuVBorder : 2;

    for (item = firstItem; item; item = item->NextItem)
    {
        if (item == firstItem || item->LeftEdge < minx)
            minx = item->LeftEdge;
        if (item == firstItem || item->TopEdge < miny)
            miny = item->TopEdge;
        if (item == firstItem || item->LeftEdge + item->Width > maxx)
            maxx = item->LeftEdge + item->Width;
        if (item == firstItem || item->TopEdge + item->Height > maxy)
            maxy = item->TopEdge + item->Height;
    }
    /* from here on the box, its right and bottom edge excluded */
    minx -= hb;
    maxx += hb + extra;
    miny -= vb;
    maxy += 2;
    if (parent)
    {
        if (minx > parent->Width - 1)
            minx = parent->Width - 1;
        if (maxx < 1)
            maxx = 1;
        if (miny > parent->Height - 1)
            miny = parent->Height - 1;
        if (maxy < 1)
            maxy = 1;
    }
    else
    {
        if (minx > 0)
            minx = 0;
        if (miny > -vb)
            miny = -vb;
    }

    if (boxX)
        *boxX = originX + minx;
    if (boxY)
        *boxY = originY + miny;
    if (boxWidth)
        *boxWidth = maxx - minx;
    if (boxHeight)
        *boxHeight = maxy - miny;
}

static BOOL _get_menu_submenu_origin(struct Window *window, struct Menu *menu,
                                     struct MenuItem *item, WORD *ox, WORD *oy)
{
    if (!window || !window->WScreen || !menu || !item || !item->SubItem)
        return FALSE;
    _menu_item_origin(window->WScreen, menu, ox, oy);
    *ox += item->LeftEdge;
    *oy += item->TopEdge;
    return TRUE;
}

static BOOL _get_menu_submenu_box(struct Window *window,
                                  struct Menu *menu,
                                  struct MenuItem *item,
                                  WORD *boxX, WORD *boxY,
                                  WORD *boxWidth, WORD *boxHeight)
{
    WORD ox, oy;

    if (boxX)
        *boxX = 0;
    if (boxY)
        *boxY = 0;
    if (boxWidth)
        *boxWidth = 0;
    if (boxHeight)
        *boxHeight = 0;

    if (!_get_menu_submenu_origin(window, menu, item, &ox, &oy))
        return FALSE;

    _get_menu_item_chain_box(window->WScreen, item->SubItem, item, ox, oy, 0,
                             boxX, boxY, boxWidth, boxHeight);
    return TRUE;
}

static BOOL _get_active_submenu_box(struct Window *window,
                                    WORD *boxX, WORD *boxY,
                                    WORD *boxWidth, WORD *boxHeight)
{
    return _get_menu_submenu_box(window,
                                 g_active_menu,
                                 g_active_item,
                                 boxX,
                                 boxY,
                                 boxWidth,
                                 boxHeight);
}

static BOOL _menu_hover_redraw_can_repaint_in_place(struct Window *window,
                                                    struct Menu *oldMenu,
                                                    struct MenuItem *oldItem)
{
    WORD oldX;
    WORD oldY;
    WORD oldWidth;
    WORD oldHeight;
    WORD newX;
    WORD newY;
    WORD newWidth;
    WORD newHeight;
    BOOL hadOldSubmenu;
    BOOL hasNewSubmenu;

    if (!window || !oldMenu || oldMenu != g_active_menu)
        return FALSE;

    hadOldSubmenu = _get_menu_submenu_box(window, oldMenu, oldItem,
                                          &oldX, &oldY, &oldWidth, &oldHeight);
    hasNewSubmenu = _get_active_submenu_box(window,
                                            &newX, &newY, &newWidth, &newHeight);

    if (hadOldSubmenu != hasNewSubmenu)
        return FALSE;

    if (!hadOldSubmenu)
        return TRUE;

    return oldX == newX && oldY == newY &&
           oldWidth == newWidth && oldHeight == newHeight;
}

/*
 * Save a rectangular area of the screen's BitMap into an off-screen
 * BitMap (g_menu_save_bm) using BltBitMap. Used to save the area under a
 * menu drop-down before drawing it, so it can be restored when the menu
 * closes.
 *
 * Pixel-accurate: BltBitMap handles arbitrary X coordinates correctly via
 * shifting, eliminating the byte-aligned 0-7 pixel fringe artifact present
 * in the previous planar memcpy implementation.
 */
static void _save_menu_dropdown_area(struct Screen *screen, WORD x, WORD y, WORD w, WORD h)
{
    struct BitMap *bm;
    WORD depth;

    if (!screen)
        return;

    bm = &screen->BitMap;
    if (!bm->Planes[0])
        return;

    /* Clamp to screen bounds */
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > screen->Width) w = screen->Width - x;
    if (y + h > screen->Height) h = screen->Height - y;
    if (w <= 0 || h <= 0)
        return;

    /* Free any previous save BitMap */
    if (g_menu_save_bm)
    {
        FreeBitMap(g_menu_save_bm);
        g_menu_save_bm = NULL;
    }

    depth = bm->Depth;

    g_menu_save_bm = AllocBitMap(w, h, depth, BMF_CLEAR, lxa_rtg_is(bm) ? bm : NULL);
    if (!g_menu_save_bm)
    {
        DPRINTF(LOG_ERROR, "_intuition: _save_menu_dropdown_area() AllocBitMap(save) failed\n");
        return;
    }

    g_menu_save_x = x;
    g_menu_save_y = y;
    g_menu_save_w = w;
    g_menu_save_h = h;

    /* Save: screen (x,y) -> save BitMap (0,0). Plain copy minterm 0xC0. */
    BltBitMap(bm, x, y, g_menu_save_bm, 0, 0, w, h, 0xC0, 0xFF, NULL);
}

/*
 * Restore the previously saved menu drop-down area to the screen's BitMap
 * via BltBitMap. Called when the menu closes or switches.
 *
 * Also frees the off-screen save BitMap.
 */
static void _restore_menu_dropdown_area(struct Screen *screen)
{
    struct BitMap *bm;

    if (!screen || !g_menu_save_bm)
        return;

    bm = &screen->BitMap;
    if (!bm->Planes[0])
        return;

    /* Restore: save BitMap (0,0) -> screen (g_menu_save_x, g_menu_save_y). */
    BltBitMap(g_menu_save_bm, 0, 0, bm, g_menu_save_x, g_menu_save_y,
              g_menu_save_w, g_menu_save_h, 0xC0, 0xFF, NULL);

    DPRINTF(LOG_DEBUG, "_intuition: _restore_menu_dropdown_area() restored %dx%d at (%d,%d)\n",
            (int)g_menu_save_w, (int)g_menu_save_h,
            (int)g_menu_save_x, (int)g_menu_save_y);

    FreeBitMap(g_menu_save_bm);
    g_menu_save_bm = NULL;
    g_menu_save_w = 0;
    g_menu_save_h = 0;
}

/* the rows of the screen that the menu bar covers, before it is drawn and at the
 * end: windows may lie over the title bar (probe intuition/menubar) */
static void _save_menu_bar_area(struct Screen *screen)
{
    struct BitMap *bm = &screen->BitMap;

    if (g_menu_bar_bm || !bm->Planes[0])
        return;
    g_menu_bar_bm = AllocBitMap(screen->Width, screen->BarHeight + 1, bm->Depth, 0, lxa_rtg_is(bm) ? bm : NULL);
    if (g_menu_bar_bm)
        BltBitMap(bm, 0, 0, g_menu_bar_bm, 0, 0, screen->Width, screen->BarHeight + 1, 0xC0, 0xFF, NULL);
}

static void _restore_menu_bar_area(struct Screen *screen)
{
    if (!g_menu_bar_bm)
        return;
    if (screen->BitMap.Planes[0])
        BltBitMap(g_menu_bar_bm, 0, 0, &screen->BitMap, 0, 0, screen->Width, screen->BarHeight + 1,
                  0xC0, 0xFF, NULL);
    FreeBitMap(g_menu_bar_bm);
    g_menu_bar_bm = NULL;
}

/*
 * Render the screen title bar (shown when not in menu mode)
 * This restores the title bar after menu mode ends
 */
static const UWORD *_intuition_screen_pens(struct Screen *screen);
static UWORD _screen_sysi_size(struct Screen *screen);

static void _render_screen_title_bar(struct Screen *screen)
{
    struct RastPort *rp, barrp;
    const UWORD *pens;
    UWORD dw = 23;
    UBYTE oldpen, olddm;

    if (!screen)
        return;

    rp = &screen->RastPort;

    /* Validate RastPort has a valid BitMap */
    if (!rp->BitMap || !rp->BitMap->Planes[0])
        return;

    /* through the bar layer: the bar is clipped by the windows in front of
     * it (all backdrop windows once ShowTitle(FALSE) moved it behind them);
     * a copy of the screen's RastPort (font, mask) bound to that layer, so
     * the state of BarLayer->rp the application sees stays as it is */
    if (screen->BarLayer)
    {
        barrp = screen->RastPort;
        barrp.Layer = screen->BarLayer;
        barrp.BitMap = screen->BarLayer->rp->BitMap;
        rp = &barrp;
    }

    /* AmigaOS 3.1 reference: BARBLOCKPEN bar, BARTRIMPEN line below it,
     * the title in BARDETAILPEN, the screen depth gadget at the right */
    pens = _intuition_screen_pens(screen);
    oldpen = rp->FgPen;
    olddm = rp->DrawMode;
    SetAPen(rp, pens[BARBLOCKPEN]);
    RectFill(rp, 0, 0, screen->Width - 1, screen->BarHeight - 1);
    SetAPen(rp, pens[BARTRIMPEN]);
    RectFill(rp, 0, screen->BarHeight, screen->Width - 1, screen->BarHeight);

    lxa_sysi_dims(SDEPTHIMAGE, _screen_sysi_size(screen), &dw, NULL);
    if (screen->Title)
    {
        WORD len = strlen((const char *)screen->Title);
        WORD avail = screen->Width - dw - screen->BarHBorder;
        WORD fit = (avail > 0) ? lxa_text_fit(rp, (STRPTR)screen->Title, len, avail) : 0;

        SetAPen(rp, pens[BARDETAILPEN]);
        SetDrMd(rp, JAM1);
        Move(rp, screen->BarHBorder, screen->BarVBorder + rp->TxBaseline);
        if (fit > 0)
            Text(rp, (STRPTR)screen->Title, fit);
    }
    lxa_sysi_draw_h(rp, SDEPTHIMAGE, _screen_sysi_size(screen), screen->Width - dw, 0,
                    screen->BarHeight + 1, screen == g_held_screen && g_held_screen_in ? IDS_SELECTED : IDS_NORMAL,
                    pens);
    SetAPen(rp, oldpen);
    SetDrMd(rp, olddm);

    DPRINTF(LOG_DEBUG, "_intuition: _render_screen_title_bar() screen=0x%08lx title='%s'\n",
            (ULONG)screen, screen->Title ? (const char *)screen->Title : "(none)");
}

/* sets and draws it, also when only the text behind the pointer is new */
static void _screen_title_set(struct Screen *screen, UBYTE *title)
{
    screen->Title = title;
    if ((screen->Flags & SHOWTITLE) && !(screen->Flags & SCREENQUIET) && !g_menu_mode)
        _render_screen_title_bar(screen);
}

/* The screen shows the screen title of the active window if that is on it,
 * otherwise its own (probe intuition/scrtitle). */
static void _screen_title_changed(struct Screen *screen, UBYTE *title)
{
    if (!screen || screen->Title == title)
        return;
    _screen_title_set(screen, title);
}

/* its depth gadget was pressed or let go */
static void _render_screen_depth(struct Screen *screen)
{
    struct LxaUse use;

    if (g_menu_mode || !_hold_begin(&use, screen, NULL))
        return;
    if (!(screen->Flags & SCREENQUIET))
        _render_screen_title_bar(screen);
    _hold_end(&use);
}

/*
 * Render the menu bar background on the screen's title bar area
 */
static void _render_menu_bar(struct Window *window)
{
    struct Screen *screen;
    struct RastPort *rp;
    const UWORD *pens;
    UWORD mpens[NUMDRIPENS + 1];
    struct Menu *menu;
    UBYTE oldpen, olddm;

    if (!window || !window->WScreen)
        return;

    screen = window->WScreen;
    rp = &screen->RastPort;
    if (!rp->BitMap || !rp->BitMap->Planes[0])
        return;

    /* AmigaOS 3.1: the screen bar shows the menu titles (BARDETAILPEN on
     * BARBLOCKPEN, no depth gadget); the selected title is inverted over
     * Menu.LeftEdge+1 .. LeftEdge+Width; disabled titles are ghosted */
    _menu_pens(window, mpens);
    pens = mpens;
    oldpen = rp->FgPen;
    olddm = rp->DrawMode;
    SetAPen(rp, pens[BARBLOCKPEN]);
    RectFill(rp, 0, 0, screen->Width - 1, screen->BarHeight - 1);
    /* the line below stays the screen's, also with old-look menus */
    SetAPen(rp, _intuition_screen_pens(screen)[BARTRIMPEN]);
    RectFill(rp, 0, screen->BarHeight, screen->Width - 1, screen->BarHeight);
    SetDrMd(rp, JAM1);

    for (menu = window->MenuStrip; menu; menu = menu->NextMenu)
    {
        WORD tx = screen->BarHBorder + menu->LeftEdge;
        BOOL active = (menu == g_active_menu);

        if (menu->MenuName)
        {
            SetAPen(rp, pens[BARDETAILPEN]);
            Move(rp, tx, screen->BarVBorder + rp->TxBaseline);
            Text(rp, (STRPTR)menu->MenuName, strlen((const char *)menu->MenuName));
        }
        if (!(menu->Flags & MENUENABLED))
            lxa_ghost_rect_pen(rp, tx, screen->BarVBorder, tx + menu->Width - 1,
                               screen->BarVBorder + rp->TxHeight - 1, pens[BARBLOCKPEN],
                               screen->BarVBorder);   /* pattern phase: 3.1 reference */
        if (active && (menu->Flags & MENUENABLED))
        {
            _menu_invert(rp, window, pens, menu->LeftEdge + 1, 0,
                         menu->LeftEdge + menu->Width, screen->BarHeight - 1);
        }
    }
    SetAPen(rp, oldpen);
    SetDrMd(rp, olddm);
}

/*
 * Save the screen area that would be covered by the drop-down for the given menu.
 * Must be called BEFORE _render_menu_items() when opening a new drop-down.
 */
static void _save_dropdown_for_menu(struct Window *window, struct Menu *menu)
{
    struct Screen *screen;
    WORD ox, oy, bx, by, bw, bh;
    WORD sx, sy, sw, sh;
    WORD saveRight, saveBottom;

    if (!window || !window->WScreen || !menu || !menu->FirstItem)
        return;

    screen = window->WScreen;
    _menu_item_origin(screen, menu, &ox, &oy);
    _get_menu_item_chain_box(screen, menu->FirstItem, NULL, ox, oy, 0,
                             &bx, &by, &bw, &bh);
    saveRight = bx + bw;
    saveBottom = by + bh;

    if (_get_active_submenu_box(window, &sx, &sy, &sw, &sh))
    {
        if (sx < bx)
            bx = sx;
        if (sy < by)
            by = sy;
        if (sx + sw > saveRight)
            saveRight = sx + sw;
        if (sy + sh > saveBottom)
            saveBottom = sy + sh;
    }

    _save_menu_dropdown_area(screen, bx, by, saveRight - bx, saveBottom - by);
}

/*
 * The shortcut of an item: the Amiga key, scaled for the screen's font, and the
 * letter from x on.  Both follow the item's text (AmigaOS 3.1, probe
 * intuition/menulook): the letter stands in its row and its font; the key at
 * the row's top, or lower, where it ends on the baseline of a font the text has
 * of its own.
 */
static void _render_menu_key(struct Screen *screen, struct RastPort *rp, const struct MenuItem *item,
                             WORD x, WORD iy, const UWORD *pens)
{
    UBYTE c[2] = { (UBYTE)item->Command, 0 };
    struct IntuiText letter = { (UBYTE)pens[BARDETAILPEN], 0, JAM1, 0, 1, NULL, c, NULL };
    UWORD aw = 23, ah = 8;
    WORD lower = 0;

    lxa_sysi_menu_size(AMIGAKEY, _screen_font(screen), &aw, &ah);
    if (item->ItemFill && (item->Flags & ITEMTEXT))
    {
        const struct IntuiText *text = (const struct IntuiText *)item->ItemFill;
        struct TextFont *font = text->ITextFont ? OpenFont(text->ITextFont) : NULL;

        letter.TopEdge = text->TopEdge;
        letter.ITextFont = text->ITextFont;
        if (font)
        {
            lower = (WORD)font->tf_Baseline + 1 - (WORD)ah;
            CloseFont(font);
        }
    }
    else if (item->ItemFill)
        letter.TopEdge = ((const struct Image *)item->ItemFill)->TopEdge;

    lxa_sysi_menu_draw(rp, AMIGAKEY, aw, ah, x - aw - 4, iy + letter.TopEdge + (lower > 0 ? lower : 0), pens);
    /* the letter ends 2 pixels inside the item, 2 right of the key */
    _intuition_PrintIText(IntuitionBase, rp, &letter, x - 2, iy);
}

static void _render_menu_item_chain(struct Screen *screen, struct RastPort *rp,
                                    struct MenuItem *firstItem,
                                    struct MenuItem *highlightedItem,
                                    WORD ox, WORD oy, struct Window *window, BOOL all_ghosted,
                                    struct MenuItem *parent)
{
    struct MenuItem *item, *boxed = NULL;
    UWORD pens[NUMDRIPENS + 1];
    WORD bx, by, bw, bh, key_width = 0;
    UBYTE oldpen, olddm;

    if (!rp || !firstItem || !window)
        return;

    _menu_pens(window, pens);
    oldpen = rp->FgPen;
    olddm = rp->DrawMode;
    _get_menu_item_chain_box(screen, firstItem, parent, ox, oy, 0, &bx, &by, &bw, &bh);

    /* box: BARBLOCKPEN inside, BARDETAILPEN frame (2 pixels left/right) */
    SetAPen(rp, pens[BARBLOCKPEN]);
    RectFill(rp, bx, by, bx + bw - 1, by + bh - 1);
    SetAPen(rp, pens[BARDETAILPEN]);
    RectFill(rp, bx, by, bx + bw - 1, by);
    RectFill(rp, bx, by + bh - 1, bx + bw - 1, by + bh - 1);
    RectFill(rp, bx, by, bx + 1, by + bh - 1);
    RectFill(rp, bx + bw - 2, by, bx + bw - 1, by + bh - 1);

    /* the letters stand below each other: the widest one counts (3.1, probe
     * intuition/menulook) */
    for (item = firstItem; item; item = item->NextItem)
        if (item->Flags & COMMSEQ)
        {
            UBYTE c = (UBYTE)item->Command;
            WORD w = TextLength(rp, (STRPTR)&c, 1);
            if (w > key_width)
                key_width = w;
        }

    for (item = firstItem; item; item = item->NextItem)
    {
        WORD ix = ox + item->LeftEdge;
        WORD iy = oy + item->TopEdge;
        BOOL highlighted = (item == highlightedItem && (item->Flags & ITEMENABLED));

        if (highlighted && (item->Flags & HIGHFLAGS) == HIGHIMAGE && item->SelectFill)
        {
            if (item->Flags & ITEMTEXT)
                _intuition_PrintIText(IntuitionBase, rp, (struct IntuiText *)item->SelectFill, ix, iy);
            else
                _intuition_DrawImage(IntuitionBase, rp, (struct Image *)item->SelectFill, ix, iy);
        }
        else if (item->ItemFill)
        {
            if (item->Flags & ITEMTEXT)
                _intuition_PrintIText(IntuitionBase, rp, (struct IntuiText *)item->ItemFill, ix, iy);
            else
                _intuition_DrawImage(IntuitionBase, rp, (struct Image *)item->ItemFill, ix, iy);
        }

        if ((item->Flags & CHECKIT) && (item->Flags & CHECKED))
        {
            struct Image *cm = window ? window->CheckMark : NULL;
            if (cm)
                _intuition_DrawImage(IntuitionBase, rp, cm, ix, iy + 1);
            else
            {
                /* scaled for the screen font (probe intuition/sysiscaled) */
                UWORD mw = 15, mh = 8;
                lxa_sysi_menu_size(MENUCHECK, _screen_font(screen), &mw, &mh);
                /* one row below the item top, like the text (3.1
                 * reference: topaz 8 and topaz 11 menus) */
                lxa_sysi_menu_draw(rp, MENUCHECK, mw, mh, ix, iy + 1, pens);
            }
        }

        if (item->Flags & COMMSEQ)
            _render_menu_key(screen, rp, item, ix + item->Width - key_width, iy, pens);

        if (!(item->Flags & ITEMENABLED) || all_ghosted)
            lxa_ghost_rect_pen(rp, ix, iy, ix + item->Width - 1, iy + item->Height - 1, pens[BARBLOCKPEN],
                               screen->BarHeight);
        else if (highlighted)
        {
            switch (item->Flags & HIGHFLAGS)
            {
                case HIGHCOMP:
                    _menu_invert(rp, window, pens, ix, iy, ix + item->Width - 1, iy + item->Height - 1);
                    break;
                case HIGHBOX:
                    boxed = item;
                    break;
                default:
                    break;
            }
        }
    }
    if (boxed)
    {
        /* the box lies around the item, over its neighbours and the frame */
        WORD h = screen->MenuHBorder, v = screen->MenuVBorder;
        WORD x0 = ox + boxed->LeftEdge, x1 = x0 + boxed->Width - 1;
        WORD y0 = oy + boxed->TopEdge, y1 = y0 + boxed->Height - 1;

        _menu_invert(rp, window, pens, x0 - h, y0 - v, x1 + h, y0 - 1);
        _menu_invert(rp, window, pens, x0 - h, y1 + 1, x1 + h, y1 + v);
        _menu_invert(rp, window, pens, x0 - h, y0, x0 - 1, y1);
        _menu_invert(rp, window, pens, x1 + 1, y0, x1 + h, y1);
    }
    SetAPen(rp, oldpen);
    SetDrMd(rp, olddm);
}

/*
 * Render the drop-down menu for the active menu.
 *
 * Phase 133 (v0.9.7): off-screen composition. Each item chain (main +
 * optional submenu) is rendered into a shared off-screen compose BitMap
 * (allocated lazily by _menu_ensure_compose_bitmap()), then BltBitMap'd
 * onto the screen in a single operation. This eliminates the visible
 * "blank then redraw" flash that direct-to-screen rendering produced
 * on every hover transition (the symptom previously documented for
 * ASM-One and MaxonBASIC).
 *
 * Earlier history: Phase 112 (v0.8.77) attempted compose but reverted
 * due to per-event cycle cost concerns; Phase 133 keeps the BitMap
 * allocated for the lifetime of the menu session so the only per-event
 * cost is the BltBitMap itself, which is acceptable.
 *
 * Falls back to direct screen rendering if the compose BitMap cannot
 * be allocated.
 */
static void _render_menu_items(struct Window *window)
{
    struct Screen *screen;
    struct Menu *menu;
    WORD ox, oy, sx, sy;

    if (!window || !window->WScreen || !g_active_menu)
        return;

    screen = window->WScreen;
    if (!screen->RastPort.BitMap || !screen->RastPort.BitMap->Planes[0])
        return;

    menu = g_active_menu;
    _menu_item_origin(screen, menu, &ox, &oy);
    _render_menu_item_chain(screen, &screen->RastPort, menu->FirstItem, g_active_item, ox, oy, window,
                            !(menu->Flags & MENUENABLED), NULL);

    if (g_active_item && g_active_item->SubItem &&
        _get_menu_submenu_origin(window, menu, g_active_item, &sx, &sy))
        _render_menu_item_chain(screen, &screen->RastPort, g_active_item->SubItem,
                                g_active_subitem, sx, sy, window, FALSE, g_active_item);
}

/*
 * Render the drop-down menu for the active menu.
 *
 * Phase 133 (v0.9.7): off-screen composition restored. Each item chain
 * (main + optional submenu) is rendered into a shared off-screen
 * compose BitMap (allocated lazily by _menu_ensure_compose_bitmap()),
 * then BltBitMap'd onto the screen in a single operation. This
 * eliminates the visible "blank then redraw" flash that direct-to-
 * screen rendering produced on every hover transition.
 *
 * Falls back to direct screen rendering if the compose BitMap cannot
 * be allocated.
 *
 * The hover-redraw fast path (_render_menu_items_in_place) and the
 * full-repaint path both come through here; with composition active
 * the cost difference is small enough that no separate fast path is
 * needed.
 */
static void _render_menu_items_in_place(struct Window *window)
{
    _render_menu_items(window);
}

/*
 * Enter menu mode - called on MENUDOWN
 */
/*
 * Menu drawn-state flags, as AmigaOS 3.1 keeps them (tests/scenarios/
 * gallery-menus-select.yaml): the menu whose items are shown has MIDRAWN,
 * the highlighted (enabled) item or sub-item has HIGHITEM, an item whose
 * sub-items are shown has ISDRAWN.  When the menu button is released the
 * flags of the final state stay set; the next menu session clears them,
 * together with MENUTOGGLED, on the whole strip.
 */
static void _menu_clear_session_flags(struct Menu *strip)
{
    struct Menu *menu;
    struct MenuItem *item, *sub;

    for (menu = strip; menu; menu = menu->NextMenu)
    {
        menu->Flags &= ~MIDRAWN;
        for (item = menu->FirstItem; item; item = item->NextItem)
        {
            item->Flags &= ~(HIGHITEM | ISDRAWN | MENUTOGGLED);
            for (sub = item->SubItem; sub; sub = sub->NextItem)
                sub->Flags &= ~(HIGHITEM | ISDRAWN | MENUTOGGLED);
        }
    }
    g_flagged_menu = NULL;
    g_flagged_item = NULL;
    g_flagged_subitem = NULL;
}

static void _menu_sync_drawn_flags(void)
{
    if (g_flagged_menu)
        g_flagged_menu->Flags &= ~MIDRAWN;
    if (g_flagged_item)
        g_flagged_item->Flags &= ~(HIGHITEM | ISDRAWN);
    if (g_flagged_subitem)
        g_flagged_subitem->Flags &= ~HIGHITEM;

    g_flagged_menu = g_active_menu;
    g_flagged_item = g_active_menu ? g_active_item : NULL;
    g_flagged_subitem = g_flagged_item && g_flagged_item->SubItem ? g_active_subitem : NULL;

    if (g_flagged_menu)
        g_flagged_menu->Flags |= MIDRAWN;
    if (g_flagged_item)
    {
        if (g_flagged_item->Flags & ITEMENABLED)
            g_flagged_item->Flags |= HIGHITEM;
        if (g_flagged_item->SubItem)
            g_flagged_item->Flags |= ISDRAWN;
    }
    if (g_flagged_subitem && (g_flagged_subitem->Flags & ITEMENABLED))
        g_flagged_subitem->Flags |= HIGHITEM;
}

/*
 * A selected CHECKIT item: MENUTOGGLE items toggle, others become checked;
 * then MutualExclude unchecks the checked CHECKIT items of the same chain, the
 * selected one too if its own bit is set (probe intuition/menuexclude)
 * (bit n = n-th item of the menu, or sub-item of the parent item).
 * mark_toggled: the mouse path flags the item MENUTOGGLED (AmigaOS 3.1).
 */
static void _menu_check_item(struct MenuItem *chain, struct MenuItem *item, BOOL mark_toggled)
{
    struct MenuItem *other;
    WORD i;

    if (!(item->Flags & CHECKIT))
        return;

    if (item->Flags & MENUTOGGLE)
        item->Flags ^= CHECKED;
    else
        item->Flags |= CHECKED;
    if (mark_toggled)
        item->Flags |= MENUTOGGLED;

    if (item->MutualExclude)
    {
        for (other = chain, i = 0; other && i < 32; other = other->NextItem, i++)
        {
            if ((item->MutualExclude & (1UL << i)) &&
                (other->Flags & (CHECKIT | CHECKED)) == (CHECKIT | CHECKED))
                other->Flags &= ~CHECKED;
        }
    }
}

/* FALSE: it shows no menus */
static BOOL _menu_session_start(struct Window *window)
{
    struct Screen *screen = window->WScreen;
    WORD mouseX, mouseY;
    BOOL ok;

    if (!window->MenuStrip)
        return FALSE;

    /* WFLG_RMBTRAP is looked at by the MENUDOWN handler */

    g_menu_wanted = window;
    g_menu_locking = screen;
    lxa_lock_layers(&screen->LayerInfo);
    Forbid();
    g_menu_locking = NULL;
    ok = g_menu_wanted == window && window->MenuStrip && !window->FirstRequest;
    g_menu_wanted = NULL;
    if (ok)
    {
        g_menu_mode = TRUE;
        g_menu_window = window;
        g_menu_layers = &screen->LayerInfo;
    }
    Permit();
    if (!ok)
    {
        UnlockLayers(&screen->LayerInfo);
        return FALSE;
    }
    mouseX = screen->MouseX;
    mouseY = screen->MouseY;
    window->Flags |= WFLG_MENUSTATE;
    g_active_menu = NULL;
    g_active_item = NULL;
    g_active_subitem = NULL;
    g_menu_selection = MENUNULL;
    _menu_clear_session_flags(window->MenuStrip);
    
    /* Render the menu bar */
    _save_menu_bar_area(screen);
    _render_menu_bar(window);
    
    /* Check if mouse is already over a menu */
    if (mouseY < screen->BarHeight + 1)
    {
        struct Menu *menu = _find_menu_at_x(window, mouseX);
        /* AmigaOS 3.1 opens disabled menus too (all items ghosted) */
        if (menu)
        {
            g_active_menu = menu;
            _render_menu_bar(window);
            _save_dropdown_for_menu(window, menu);
            _render_menu_items(window);
        }
    }
    _menu_sync_drawn_flags();
    return TRUE;
}

/*
 * select: the button was released, there and with that qualifier (AmigaOS 3.1,
 * probe console/rawmenu).  Otherwise the window or its menus
 * go away, and the program hears nothing.
 */
static VOID _menu_session_end(BOOL select, WORD mouseX, WORD mouseY, UWORD qualifier)
{
    UWORD menuCode = MENUNULL;
    struct Screen *screen = NULL;
    
    if (!g_menu_mode)
        return;
    
    /* Save screen pointer before we clear g_menu_window */
    if (g_menu_window)
        screen = g_menu_window->WScreen;
    
    DPRINTF(LOG_DEBUG, "_intuition: Exiting menu mode, active_menu=0x%08lx active_item=0x%08lx mouseXY=(%d,%d)\n",
            (ULONG)g_active_menu, (ULONG)g_active_item, (int)mouseX, (int)mouseY);
    
    /* Calculate menu selection code if we have a valid selection */
    if (select && g_active_menu && g_active_item)
    {
        WORD menuNum = _get_menu_index(g_menu_window, g_active_menu);
        WORD itemNum = _get_item_index(g_active_menu, g_active_item);
        WORD subNum = NOSUB;
        struct MenuItem *selected_item = g_active_item;

        if (g_active_subitem && (g_active_subitem->Flags & ITEMENABLED))
        {
            subNum = _get_item_chain_index(g_active_item->SubItem, g_active_subitem);
            selected_item = g_active_subitem;
        }

        if (selected_item->Flags & ITEMENABLED)
        {
            _menu_check_item(subNum != NOSUB ? g_active_item->SubItem : g_active_menu->FirstItem,
                             selected_item, TRUE);
            menuCode = _encode_menu_selection(menuNum, itemNum, subNum);
            selected_item->NextSelect = MENUNULL;

            DPRINTF(LOG_DEBUG, "_intuition: Menu selection: menu=%d item=%d sub=%d code=0x%04x enabled=0x%04x\n",
                    (int)menuNum, (int)itemNum, (int)subNum, menuCode, selected_item->Flags);
        }
        else
        {
            DPRINTF(LOG_DEBUG, "_intuition: Menu item NOT enabled: flags=0x%04x\n", selected_item->Flags);
        }
    }
    
    /* IDCMP_MENUPICK, with MENUNULL when nothing was selected (AmigaOS 3.1,
     * probe intuition/gadactive) */
    if (select)
    {
        WORD relX = mouseX - g_menu_window->LeftEdge;
        WORD relY = mouseY - g_menu_window->TopEdge;
        DPRINTF(LOG_DEBUG, "_intuition: posting MENUPICK code=0x%04x to window 0x%08lx IDCMPFlags=0x%08lx UserPort=0x%08lx SigBit=%d\n",
                menuCode, (ULONG)g_menu_window, g_menu_window->IDCMPFlags,
                (ULONG)g_menu_window->UserPort,
                g_menu_window->UserPort ? (int)g_menu_window->UserPort->mp_SigBit : -1);
        _post_idcmp_message(g_menu_window, IDCMP_MENUPICK, menuCode,
                           qualifier, NULL, relX, relY);
    }
    
    /* Clear menu mode state (the drawn-state flags of the final state
     * stay set, as on AmigaOS 3.1) */
    g_menu_mode = FALSE;
    if (g_menu_window)
        g_menu_window->Flags &= ~WFLG_MENUSTATE;
    g_menu_window = NULL;
    g_active_menu = NULL;
    g_active_item = NULL;
    g_active_subitem = NULL;
    g_flagged_menu = NULL;
    g_flagged_item = NULL;
    g_flagged_subitem = NULL;
    g_menu_selection = MENUNULL;
    
    /* Restore the menu drop-down area and redraw screen title bar */
    if (screen)
    {
        _restore_menu_dropdown_area(screen);
        _restore_menu_bar_area(screen);
        _render_screen_title_bar(screen);
    }
    else
    {
        LPRINTF(LOG_WARNING, "_intuition: NO screen to restore menu area!\n");
    }
    g_menu_layers = NULL;
    UnlockLayers(&screen->LayerInfo);

    /* Phase 133: free the off-screen compose BitMap; it will be lazily
     * re-allocated next time menu mode is entered. */
    if (g_menu_compose_bm)
    {
        FreeBitMap(g_menu_compose_bm);
        g_menu_compose_bm = NULL;
        g_menu_compose_w = 0;
        g_menu_compose_h = 0;
        g_menu_compose_depth = 0;
    }
}

/*
 * Handle keyboard input for an active string gadget
 * Returns TRUE if the gadget handled the input and remains active
 * Returns FALSE if the gadget deactivated (Return/Escape pressed or focus lost)
 * 
 * NOTE: This function may be called from interrupt context (via VBlank hook)
 * so it uses the global IntuitionBase instead of calling OpenLibrary().
 */
/* Is it a number of 32 bits, with a sign or not?  Nothing, or a sign alone, is 0;
 * what is no number changes nothing. */
static BOOL _string_number(CONST_STRPTR s, LONG *number)
{
    BOOL minus = *s == '-';
    const ULONG limit = 0x80000000UL;   /* without '-', too: it becomes negative */
    ULONG v = 0;

    if (minus || *s == '+')
        s++;
    for (; *s; s++)
    {
        UWORD digit = (UWORD)(*s - '0');

        if (digit > 9 || v > limit / 10 || v * 10 > limit - digit)
            return FALSE;
        v = v * 10 + digit;
    }
    *number = minus ? -(LONG)v : (LONG)v;
    return TRUE;
}

/* A GACT_LONGINT gadget's StringInfo->LongInt follows its text when the
 * gadget is left (Return, Tab, a click elsewhere): asl.library reads the
 * value from LongInt (AmigaOS 3.1, scenario gallery-asl-screenmode). */
static VOID _string_update_longint(struct Gadget *gad)
{
    if (gad && (gad->GadgetType & GTYP_GTYPEMASK) == GTYP_STRGADGET)
        _string_parse_longint(gad);
}

static VOID _string_parse_longint(struct Gadget *gad)
{
    struct StringInfo *si = (struct StringInfo *)gad->SpecialInfo;

    if ((gad->Activation & GACT_LONGINT) && si && si->Buffer)
        _string_number(si->Buffer, &si->LongInt);
}

/* width of the part of a string gadget that shows text: whole character cells
 * with a fixed width font */
WORD lxa_string_box(struct RastPort *rp, WORD width)
{
    UWORD cw = rp->TxWidth;

    if (cw && rp->Font && !(rp->Font->tf_Flags & FPF_PROPORTIONAL))
        width = (WORD)((UWORD)width / cw * cw);
    return width;
}

/* The cursor behind the last character is as wide as an "n": that is tf_XSize
 * in every Workbench font (probe intuition/gadgetpens), but not in Final
 * Writer's (goldens FinalWriter_D) */
static WORD _string_end_cell(struct RastPort *rp)
{
    return TextLength(rp, (STRPTR)"n", 1);
}

/*
 * What a string gadget shows (probes intuition/strwidth, strscroll, strgad):
 * the buffer as it is now.  The cursor needs a cell of its own behind the last
 * character; DispPos moves no further than needed to keep the cursor visible
 * and the cells filled.  Sets NumChars, BufferPos, DispPos, DispCount and CLeft
 * and returns the number of characters shown.
 */
WORD lxa_string_layout(struct RastPort *rp, struct Gadget *gad, WORD box)
{
    struct StringInfo *si = (struct StringInfo *)gad->SpecialInfo;
    STRPTR buf = (STRPTR)si->Buffer;
    WORD len = 0, disp, pos, fit, cursor, cell, used;

    while (buf[len] != '\0' && len < si->MaxChars)
        len++;
    pos = si->BufferPos;
    if (pos > len)
        pos = len;
    if (pos < 0)
        pos = 0;
    disp = si->DispPos;
    if (disp < 0)
        disp = 0;
    if (disp > pos)
        disp = pos;
    cell = _string_end_cell(rp);
    cursor = pos == len ? cell : TextLength(rp, buf + pos, 1);
    while (disp < len && disp <= pos && TextLength(rp, buf + disp, (UWORD)(pos - disp)) + cursor > box)
        disp++;
    while (disp > 0 && TextLength(rp, buf + disp - 1, (UWORD)(len - disp + 1)) + (pos == len ? cell : 0) <= box)
        disp--;
    fit = lxa_text_fit(rp, buf + disp, (WORD)(len - disp), box);
    if (fit < 0)
        fit = 0;
    used = (fit ? TextLength(rp, buf + disp, (UWORD)fit) : 0) + (pos == len ? cell : 0);

    si->NumChars = len;
    si->BufferPos = pos;
    si->DispPos = disp;
    si->DispCount = fit;
    si->CLeft = 0;
    si->CTop = 0;
    if (gad->Activation & GACT_STRINGCENTER)
        si->CLeft = (box - used) / 2;
    else if (gad->Activation & GACT_STRINGRIGHT)
        si->CLeft = box - used;
    return fit;
}

/* where the cursor is, from the first character shown, and its width.  In a box
 * narrower than the character under it DispPos is one further: then it is left
 * of the box (AmigaOS 3.1, probe intuition/strprop) */
WORD lxa_string_cursor(struct RastPort *rp, const struct StringInfo *si, WORD *width)
{
    STRPTR buf = (STRPTR)si->Buffer;
    WORD pos = si->BufferPos - si->DispPos;

    *width = si->BufferPos < si->NumChars ? TextLength(rp, buf + si->BufferPos, 1)
                                          : _string_end_cell(rp);
    return pos >= 0 ? TextLength(rp, buf + si->DispPos, (UWORD)pos)
                    : -TextLength(rp, buf + si->BufferPos, (UWORD)-pos);
}

/* a string gadget becomes the active one: Amiga-Q brings back what it holds now
 * (AmigaOS 3.1, probe intuition/keymapkeys) */
static VOID _string_gadget_begin(struct Gadget *gad)
{
    struct StringInfo *si = (struct StringInfo *)gad->SpecialInfo;
    WORD i;

    if (!si || !si->Buffer || !si->UndoBuffer)
        return;
    for (i = 0; i < si->MaxChars - 1 && si->Buffer[i]; i++)
        si->UndoBuffer[i] = si->Buffer[i];
    si->UndoBuffer[i] = '\0';
    si->UndoPos = si->BufferPos;
}

/* the active string gadget loses the input focus (a click elsewhere) */
static VOID _string_gadget_leave(struct Window *window, struct Requester *req, struct Gadget *gad)
{
    if (!gad || (gad->GadgetType & GTYP_GTYPEMASK) != GTYP_STRGADGET)
        return;
    gad->Flags &= ~GFLG_SELECTED;
    _string_update_longint(gad);
    /* the cursor goes; its image is not drawn again (AmigaOS 3.1, probe
     * intuition/imagestate) */
    _render_gadget_ex(window, req, gad, GTYP_STRGADGET, GADGET_NO_IMAGE);
}

static struct StringExtend *_string_extend(const struct Gadget *gad)
{
    if (!(gad->Activation & GACT_STRINGEXTEND || gad->Flags & GFLG_STRINGEXTEND))
        return NULL;
    return ((struct StringInfo *)gad->SpecialInfo)->Extension;
}

/* the buffer position under the gadget-relative x, measured as the gadget is
 * drawn, whatever the program's RastPort has.  Behind the text it is the end of
 * it, or the last character shown when there are more (AmigaOS 3.1, probe
 * intuition/strclick) */
static WORD _string_pos_at(struct Window *window, struct Gadget *gad, WORD x)
{
    struct StringInfo *si = (struct StringInfo *)gad->SpecialInfo;
    struct StringExtend *ext = _string_extend(gad);
    struct RastPort rp;
    WORD len = (WORD)strlen((char *)si->Buffer), i;

    _own_rastport(&rp, window->RPort, ext && ext->Font ? ext->Font : window->IFont);
    x -= si->CLeft;
    for (i = si->DispPos; i < len; i++)
        if (TextLength(&rp, si->Buffer + si->DispPos, (WORD)(i - si->DispPos + 1)) > x)
            break;
    if (si->DispCount > 0 && si->DispPos + si->DispCount < len && i >= si->DispPos + si->DispCount)
        i = si->DispPos + si->DispCount - 1;
    return i;
}

/* the gadget's own edit hook (StringExtend.EditHook), which needs a WorkBuffer */
static struct Hook *_string_edit_hook(const struct Gadget *gad)
{
    struct StringExtend *ext = _string_extend(gad);

    return ext && ext->WorkBuffer ? ext->EditHook : NULL;
}

/* A string gadget's edit hook decides about what Intuition planned for a key or
 * a click (SGWork, sghooks.h); the result goes into the gadget.  Returns the
 * SGA_* actions (probe intuition/edithook). */
static ULONG _string_edit_commit(struct Gadget *gad, struct Window *window, struct Requester *req,
                                 struct SGWork *sg, ULONG cmd, struct Hook *hook)
{
    struct StringInfo *si = (struct StringInfo *)gad->SpecialInfo;
    WORD i;

    if (hook)
    {
        struct GadgetInfo gi;

        _cg_ginfo(window, req, gad, &gi);
        sg->GadgetInfo = &gi;
        CallHookPkt(hook, sg, &cmd);
        _cg_ginfo_free(&gi);
    }
    if (sg->Actions & SGA_USE)
    {
        if (sg->WorkBuffer != si->Buffer)
        {
            for (i = 0; i < si->MaxChars - 1 && i < sg->NumChars && sg->WorkBuffer[i]; i++)
                si->Buffer[i] = sg->WorkBuffer[i];
            si->Buffer[i] = '\0';
        }
        /* the program's hook may have set anything */
        si->NumChars = sg->NumChars < si->MaxChars ? sg->NumChars : si->MaxChars - 1;
        if (si->NumChars < 0)
            si->NumChars = 0;
        si->BufferPos = sg->BufferPos < si->NumChars ? sg->BufferPos : si->NumChars;
        if (si->BufferPos < 0)
            si->BufferPos = 0;
        si->LongInt = sg->LongInt;
    }
    if (sg->Actions & SGA_BEEP)
        _intuition_DisplayBeep(IntuitionBase, window->WScreen);
    return sg->Actions;
}

/* start the plan from what the gadget holds; with a hook in its WorkBuffer */
static VOID _string_edit_begin(struct Gadget *gad, struct SGWork *sg, struct InputEvent *event, struct Hook *hook)
{
    struct StringInfo *si = (struct StringInfo *)gad->SpecialInfo;
    WORD i = 0;

    memset(sg, 0, sizeof(*sg));
    sg->Gadget = gad;
    sg->StringInfo = si;
    sg->PrevBuffer = (STRPTR)si->Buffer;
    sg->WorkBuffer = hook ? si->Extension->WorkBuffer : (STRPTR)si->Buffer;
    if (hook)
    {
        while (i < si->MaxChars - 1 && si->Buffer[i])
        {
            sg->WorkBuffer[i] = si->Buffer[i];
            i++;
        }
        sg->WorkBuffer[i] = '\0';
    }
    if (_string_extend(gad))
        sg->Modes = si->Extension->InitialModes;
    sg->IEvent = event;
    sg->NumChars = si->NumChars;
    sg->BufferPos = si->BufferPos;
    sg->LongInt = si->LongInt;
    sg->EditOp = EO_NOOP;
    sg->Actions = SGA_USE | SGA_REDISPLAY;
}

/* A key for a string gadget: changes what it holds.  Returns the SGA_* actions
 * that are left to the caller (SGA_REDISPLAY, SGA_END and what goes with it),
 * and the Code of the gadget's end. */
static ULONG _string_gadget_edit(struct Gadget *gad, struct Window *window, struct Requester *req,
                                 struct InputEvent *event, UWORD *code)
{
    struct StringInfo *si = (struct StringInfo *)gad->SpecialInfo;
    struct Hook *hook = _string_edit_hook(gad);
    struct SGWork sg;
    UWORD key = event->ie_Code;
    UWORD qualifier = event->ie_Qualifier;
    BOOL shift = (qualifier & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) != 0;
    UBYTE ch = _intuition_map_key(event);
    STRPTR buf, before = NULL;
    WORD i, chars, pos;

    _string_edit_begin(gad, &sg, event, hook);
    buf = sg.WorkBuffer;
    sg.Code = ch;
    /* what it is now: an integer gadget goes back to it (none, if there is no memory) */
    if ((gad->Activation & GACT_LONGINT) && (before = AllocVec(sg.NumChars + 1, MEMF_PUBLIC)))
        CopyMem(buf, before, sg.NumChars + 1);
    chars = sg.NumChars;
    pos = sg.BufferPos;

    /* Right-Amiga editing commands: Amiga-X clears the buffer, Amiga-Q restores
     * the undo buffer; other characters are typed as without Amiga.  The keymap
     * says where X and Q are (AmigaOS 3.1, probe intuition/keymapkeys;
     * scenario dopus-select). */
    if ((qualifier & IEQUALIFIER_RCOMMAND) && (ch | 0x20) == 'x')
    {
        buf[0] = '\0';
        sg.NumChars = 0;
        sg.BufferPos = 0;
        sg.EditOp = EO_CLEAR;
    }
    else if ((qualifier & IEQUALIFIER_RCOMMAND) && (ch | 0x20) == 'q')
    {
        if (si->UndoBuffer)
        {
            for (i = 0; i < si->MaxChars - 1 && si->UndoBuffer[i]; i++)
                buf[i] = si->UndoBuffer[i];
            buf[i] = '\0';
            sg.NumChars = i;
            sg.BufferPos = si->UndoPos < i ? si->UndoPos : i;
        }
        sg.EditOp = EO_RESET;
    }
    else switch (key)
    {
        case 0x43: /* Enter */
        case 0x44: /* Return */
            if (qualifier & IEQUALIFIER_REPEAT)     /* held: not again (probe intuition/keymapkeys) */
                break;
            sg.Code = 0;
            sg.EditOp = EO_ENTER;
            sg.Actions |= SGA_END;
            break;

        case 0x42: /* Tab */
            if (!(gad->Flags & GFLG_TABCYCLE) || (qualifier & (IEQUALIFIER_LALT | IEQUALIFIER_RALT)))
                break;
            sg.Code = 0x09;
            sg.EditOp = EO_ENTER;
            sg.Actions |= SGA_END | (shift ? SGA_PREVACTIVE : SGA_NEXTACTIVE);
            break;

        case 0x41: /* Backspace; with Shift: everything before the cursor */
        {
            WORD n = shift ? sg.BufferPos : 1;

            sg.EditOp = EO_DELBACKWARD;
            if (sg.BufferPos <= 0)
            {
                sg.Actions &= ~SGA_REDISPLAY;
                break;
            }
            for (i = sg.BufferPos; i <= sg.NumChars; i++)
                buf[i - n] = buf[i];
            sg.NumChars -= n;
            sg.BufferPos -= n;
            break;
        }

        case 0x46: /* Del; with Shift: everything from the cursor on */
            sg.EditOp = EO_DELFORWARD;
            if (sg.BufferPos >= sg.NumChars)
            {
                sg.Actions &= ~SGA_REDISPLAY;
                break;
            }
            if (shift)
                sg.NumChars = sg.BufferPos;
            else
            {
                for (i = sg.BufferPos; i < sg.NumChars; i++)
                    buf[i] = buf[i + 1];
                sg.NumChars--;
            }
            buf[sg.NumChars] = '\0';
            break;

        case 0x4F: /* cursor left */
            sg.EditOp = EO_MOVECURSOR;
            if (shift)
                sg.BufferPos = 0;
            else if (sg.BufferPos > 0)
                sg.BufferPos--;
            break;

        case 0x4E: /* cursor right */
            sg.EditOp = EO_MOVECURSOR;
            if (shift)
                sg.BufferPos = sg.NumChars;
            else if (sg.BufferPos < sg.NumChars)
                sg.BufferPos++;
            break;

        default:
            /* insert what the keymap gives, control characters excepted */
            if (ch < 0x20 || (ch >= 0x7f && ch < 0xa0))
                break;
            if ((sg.Modes & SGM_REPLACE) && sg.BufferPos < sg.NumChars)
            {
                buf[sg.BufferPos++] = ch;
                sg.EditOp = EO_REPLACECHAR;
                break;
            }
            if (sg.NumChars >= si->MaxChars - 1)
            {
                sg.Actions = SGA_USE | SGA_BEEP;    /* full */
                break;
            }
            for (i = sg.NumChars; i > sg.BufferPos; i--)
                buf[i] = buf[i - 1];
            buf[sg.BufferPos++] = ch;
            buf[++sg.NumChars] = '\0';
            sg.EditOp = EO_INSERTCHAR;
            break;
    }

    if (before)
    {
        /* what is no number does not come into being (AmigaOS 3.1, probe intuition/longint) */
        if (sg.EditOp != EO_MOVECURSOR && sg.EditOp != EO_NOOP &&
            (sg.Actions & (SGA_REDISPLAY | SGA_BEEP)) == SGA_REDISPLAY && !_string_number(buf, &sg.LongInt))
        {
            CopyMem(before, buf, chars + 1);
            sg.NumChars = chars;
            sg.BufferPos = pos;
            sg.EditOp = EO_BADFORMAT;
            sg.Actions |= SGA_BEEP;
        }
        FreeVec(before);
    }

    _string_edit_commit(gad, window, req, &sg, SGH_KEY, hook);
    *code = sg.Code;
    return sg.Actions;
}

/* A key for the active string gadget.  STRING_ENDS: it is no longer active;
 * STRING_ENDS_REUSE: and the key is anybody's. */
static WORD _handle_string_gadget_key(struct Gadget *gad, struct Window *window, struct Requester *req,
                                      struct InputEvent *event)
{
    struct StringInfo *si = (struct StringInfo *)gad->SpecialInfo;
    BOOL ends = req && (gad->Activation & GACT_ENDGADGET);
    ULONG actions;
    UWORD code;

    if (!si || !si->Buffer || (event->ie_Code & IECODE_UP_PREFIX))
        return STRING_STAYS;

    actions = _string_gadget_edit(gad, window, req, event, &code);
    if (!(actions & SGA_END))
    {
        if (actions & SGA_REDISPLAY)
            _intuition_RefreshGList(IntuitionBase, gad, window, req, 1);
        return STRING_STAYS;
    }

    if (g_active_gadget == gad)
        _set_active_gadget(NULL, NULL, NULL);
    _string_gadget_leave(window, req, gad);     /* takes the cursor away */
    if (gad->Activation & GACT_RELVERIFY)
        _post_idcmp_message(window, IDCMP_GADGETUP, code, event->ie_Qualifier, gad,
                            window->MouseX, window->MouseY);
    if (ends)
        _end_request(req, window);
    else if (actions & (SGA_NEXTACTIVE | SGA_PREVACTIVE))
        _cg_tab_cycle(window, req, gad, (actions & SGA_PREVACTIVE) != 0);
    return actions & SGA_REUSE ? STRING_ENDS_REUSE : STRING_ENDS;
}

/*
 * Compute mouse coordinates for IDCMP messages, respecting IDCMP_DELTAMOVE.
 * When IDCMP_DELTAMOVE is set on the window, MOUSEMOVE and MOUSEBUTTONS
 * messages carry relative dx/dy instead of absolute window-relative coords.
 * Per RKRM: "IDCMP_DELTAMOVE is not a message type" -- it modifies how
 * MOUSEMOVE/MOUSEBUTTONS report coordinates.
 */
static void _compute_idcmp_mouse_coords(struct Window *window, ULONG class,
                                         WORD absX, WORD absY,
                                         WORD *outX, WORD *outY)
{
    if ((class == IDCMP_MOUSEMOVE || class == IDCMP_MOUSEBUTTONS) &&
        (window->IDCMPFlags & IDCMP_DELTAMOVE))
    {
        /* Delta mode: report change from previous absolute position, in
         * Intuition's internal (hires interlace) resolution - AmigaOS 3.1
         * reports 20/10 for a 10/5 pixel move on a lores screen
         * (tests/scenarios/interactive/IDCMPDeltaMove.yaml) */
        UWORD modes = window->WScreen ? window->WScreen->ViewPort.Modes : HIRES;
        *outX = (WORD)((absX - g_prev_abs_mouse_x) * ((modes & (HIRES | SUPERHIRES)) ? 1 : 2));
        *outY = (WORD)((absY - g_prev_abs_mouse_y) * ((modes & LACE) ? 1 : 2));
    }
    else
    {
        /* Normal mode: window-relative coordinates */
        *outX = absX - window->LeftEdge;
        *outY = absY - window->TopEdge;
    }
}

static void _render_window_frame_ex(struct Window *window, UBYTE what);

/*
 * Send IDCMP_REFRESHWINDOW to a window: its program has something to redraw.
 */
static void _notify_window_refresh(struct Window *window)
{
    /* Do not send for SuperBitMap or NoCareRefresh windows */
    if (window->Flags & (WFLG_SUPER_BITMAP | WFLG_NOCAREREFRESH))
        return;

    /* to the program, or to a console.device unit on the window (it repairs
     * CON: windows, which are simple refresh) */
    _post_idcmp_message(window, IDCMP_REFRESHWINDOW, 0, 0, NULL,
                        window->MouseX, window->MouseY);
}

/* the frame and all gadgets, only where the window is damaged; the program
 * still has to refresh what it drew there itself */
static void _render_window_damage(struct Window *window)
{
    struct Layer *inner = window->WLayer;
    struct Layer *border = window->BorderRPort ? window->BorderRPort->Layer : NULL;

    if (border == inner)
        border = NULL;
    if (inner->Flags & LAYERUPDATING)
    {
        _render_window_frame_ex(window, LXA_GADGETS_ALL);   /* that refresh clips it */
        return;
    }
    /* without the memory for it all of the layer is drawn */
    BeginUpdate(inner);
    if (border)
        BeginUpdate(border);
    _render_window_frame_ex(window, LXA_GADGETS_ALL);
    if (border)
    {
        EndUpdate(border, TRUE);
        border->Flags &= ~LAYERREFRESH;
    }
    EndUpdate(inner, FALSE);
}

/*
 * lxa_repair_window - a layer of the window has new damage.  Intuition redraws
 * the damaged part of a simple refresh window's border and gadgets itself, then
 * it tells the program; a GimmeZeroZero window's border is none of the
 * program's business (AmigaOS 3.1, probe intuition/uncover).
 * RepairDamage() has locked Layer_Info.
 */
BOOL lxa_repair_window(struct Layer *layer, struct LxaAsk *ask)
{
    struct Window *window = (struct Window *)layer->Window;
    struct Layer *inner = window->WLayer;
    struct Layer *border = window->BorderRPort ? window->BorderRPort->Layer : NULL;
    struct Requester *req;
    struct LXAWindowState *state;
    struct LxaUse use;
    BOOL notify = layer == inner, updating, ok;

    /* OpenWindow() is not that far yet: it draws all of it */
    state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, window);
    if (!inner || !state)
        return TRUE;
    if (state->sizing)
        return TRUE;    /* _post_window_sized() tells the program */
    if (layer != inner && layer != border)
        return TRUE;    /* a requester: _fit_requester() draws it */

    memset(ask, 0, sizeof(*ask));
    ask->set[0] = &window->WScreen->LayerInfo.Lock;
    _ask_layer(ask, inner);
    if (border == inner)
        border = NULL;
    _ask_layer(ask, border);
    for (req = window->FirstRequest; req && !ask->set[LXA_LOCKS - 2]; req = req->OlderRequest)
        if (req->ReqLayer != inner)
            _ask_layer(ask, req->ReqLayer);

    /* gadgets in all of them are drawn, some lock the layer they are in */
    Forbid();
    ok = lxa_lock_all(ask, FALSE);
    if (ok)
        _use_begin(&use, NULL, window);
    Permit();
    if (!ok)
        return FALSE;
    /* our own task, in the middle of a refresh? */
    updating = ((inner->Flags | (border ? border->Flags : 0)) & LAYERUPDATING) != 0;
    if (!updating)
    {
        if (LXA_LAYER_GREW(inner))
            notify = TRUE;
        LXA_LAYER_GREW(inner) = FALSE;
        if (border)
            LXA_LAYER_GREW(border) = FALSE;
        _render_window_damage(window);
    }
    /* the program hears of it with its layers free, but Layer_Info locked */
    ObtainSemaphore(ask->set[0]);
    lxa_unlock_all(ask);
    if (notify)
        _notify_window_refresh(window);
    _use_end(&use);
    ReleaseSemaphore(ask->set[0]);
    return TRUE;
}

/*
 * lxa_repair_screen_bar - repaint the damaged part of a screen's title bar
 * (probe intuition/barrepair); called from lxa_layers.c for a damaged layer
 * without a window.  While menus are shown the bar is redrawn at their end.
 */
BOOL lxa_repair_screen_bar(struct Layer *layer, struct LxaAsk *ask)
{
    struct Screen *screen;

    if (!IntuitionBase || g_menu_mode)
        return TRUE;
    Forbid();
    for (screen = IntuitionBase->FirstScreen; screen; screen = screen->NextScreen)
        if (screen->BarLayer == layer)
            break;
    Permit();
    if (!screen)
        return TRUE;
    memset(ask, 0, sizeof(*ask));
    ask->set[0] = &screen->LayerInfo.Lock;
    ask->set[1] = &layer->Lock;
    if (!lxa_lock_all(ask, FALSE))
        return FALSE;
    if (BeginUpdate(layer))
    {
        _render_screen_title_bar(screen);
        EndUpdate(layer, TRUE);
        layer->Flags &= ~LAYERREFRESH;
    }
    else
        EndUpdate(layer, FALSE);
    lxa_unlock_all(ask);
    return TRUE;
}

/*
 * lxa_force_full_redraw_all - Send IDCMP_REFRESHWINDOW to every open window.
 *
 * Called from the host side via EMU_CALL_INT_FORCE_FULL_REDRAW to trigger
 * deferred-paint apps that wait for an IDCMP_REFRESHWINDOW before doing their
 * initial render.  Iterates all screens and all windows on each screen.
 * Returns the number of windows notified.
 */
LONG lxa_force_full_redraw_all(void)
{
    struct Screen *screen;
    struct Window *window;
    LONG count = 0;

    if (!IntuitionBase)
        return 0;

    Forbid();
    for (screen = IntuitionBase->FirstScreen; screen; screen = screen->NextScreen)
    {
        for (window = screen->FirstWindow; window; window = window->NextWindow)
        {
            _notify_window_refresh(window);
            count++;
        }
    }
    Permit();

    DPRINTF(LOG_DEBUG, "_intuition: lxa_force_full_redraw_all() notified %ld windows\n", count);
    return count;
}

/*
 * Is the window still open with this console port attached?  A program may
 * close its window before the console unit.  Also called in the VBlank interrupt,
 * so the lists change with interrupts off.
 */
BOOL _intuition_has_console_port(struct Window *window, struct MsgPort *port)
{
    struct LXAWindowState *state;
    struct Node *node;
    BOOL found = FALSE;

    if (!port)
        return FALSE;
    Disable();
    state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, window);
    if (state)
    {
        for (node = state->console_units.lh_Head; node->ln_Succ && !found; node = node->ln_Succ)
            found = node == &port->mp_Node;
    }
    Enable();
    return found;
}

/*
 * console.device (lxa_dev_console.c) registers the port of each unit on a
 * window.  The input events the window's own IDCMP does not take go to the
 * unit opened last; when that is closed no other unit takes its place, except
 * for the repair of damage (AmigaOS 3.1, probe console/twounits).
 * Unreplied messages stay valid: the reply port is Intuition's and lives until
 * the window closes.
 */
VOID _intuition_set_console_port(struct Window *window, struct MsgPort *port, BOOL attach)
{
    struct LXAWindowState *state;

    if (attach)
    {
        state = _intuition_ensure_window_state((struct LXAIntuitionBase *)IntuitionBase, window);
        if (!state)
            return;
        Disable();
        AddTail(&state->console_units, &port->mp_Node);
        state->console_port = port;
        Enable();
        return;
    }

    Disable();
    if (_intuition_has_console_port(window, port))
    {
        state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, window);
        Remove(&port->mp_Node);
        if (state->console_port == port)
            state->console_port = NULL;
    }
    Enable();
}

/*
 * Internal function to post an IDCMP message to a window
 * Returns TRUE if message was posted, FALSE if window not interested
 */
/* keys and buttons are none of the window's while it has a requester, but with
 * NOISYREQ (AmigaOS 3.1, probe intuition/menureq) */
static NOINLINE BOOL _input_goes_to_requester(struct Window *window)
{
    BOOL to_req;

    Forbid();
    to_req = window->FirstRequest && !(window->FirstRequest->Flags & NOISYREQ);
    Permit();
    return to_req;
}

static BOOL _post_idcmp_message(struct Window *window, ULONG class, UWORD code,
                                 UWORD qualifier, APTR iaddress, WORD mouseX, WORD mouseY)
{
    struct LXAWindowState *state;
    struct LXAIntuiMessage *rawkey_msg;
    struct IntuiMessage *imsg;
    struct MsgPort *target, *reply;
    ULONG msg_size;
    
    if (!window) {
        return FALSE;
    }

    state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, window);
    if (!state)
    {
        DPRINTF(LOG_DEBUG,
                "_intuition: skipping IDCMP 0x%08lx for unregistered window 0x%08lx\n",
                class, (ULONG)window);
        return FALSE;
    }

    if ((class & (IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY | IDCMP_VANILLAKEY)) && !g_verify_tells &&
        _input_goes_to_requester(window))
        return FALSE;

    if (window->IDCMPFlags & class)
    {
        if (!window->UserPort || !window->WindowPort)
            return FALSE;
        target = window->UserPort;
        reply = window->WindowPort;
        _reap_window_idcmp_replies(window);
    }
    else
    {
        /* An input event the window's IDCMP does not take goes on to the
         * console.device unit attached to the window, if any - with
         * IDCMP_RAWKEY/VANILLAKEY/MOUSEBUTTONS set, the console sees none
         * of those events (AmigaOS 3.1, tests/console/idcmp_console). */
        target = state->console_port;
        if (class == IDCMP_REFRESHWINDOW)
        {
            /* damage is for the last one of the units still open */
            Disable();
            target = IsListEmpty(&state->console_units) ? NULL
                                                        : (struct MsgPort *)state->console_units.lh_TailPred;
            Enable();
        }
        if (!target || !(class & LXA_CONSOLE_INPUT_CLASSES))
            return FALSE;
        if (!state->console_reply_port)
        {
            state->console_reply_port = (struct MsgPort *)AllocMem(sizeof(struct MsgPort), MEMF_PUBLIC | MEMF_CLEAR);
            if (!state->console_reply_port)
                return FALSE;
            state->console_reply_port->mp_Node.ln_Type = NT_MSGPORT;
            state->console_reply_port->mp_Flags = PA_IGNORE;
            NewList(&state->console_reply_port->mp_MsgList);
        }
        _flush_idcmp_port(state->console_reply_port);
        reply = state->console_reply_port;
    }

    if (class == IDCMP_MOUSEMOVE)
    {
        if (state->pending_mousemoves >= state->mouse_queue)
            return FALSE;
    }
    if (class == IDCMP_IDCMPUPDATE && (qualifier & IEQUALIFIER_REPEAT) &&
        state->pending_updates >= state->rpt_queue)
        return FALSE;

    msg_size = sizeof(struct IntuiMessage);
    if (class == IDCMP_RAWKEY)
        msg_size = sizeof(struct LXAIntuiMessage);

    /* Allocate IntuiMessage */
    imsg = (struct IntuiMessage *)AllocMem(msg_size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!imsg)
    {
        LPRINTF(LOG_ERROR, "_intuition: _post_idcmp_message() out of memory\n");
        return FALSE;
    }
    
    /* Fill in the message */
    imsg->ExecMessage.mn_Node.ln_Type = NT_MESSAGE;
    imsg->ExecMessage.mn_Length = msg_size;
    imsg->ExecMessage.mn_ReplyPort = reply;
    
    imsg->Class = class;
    imsg->Code = code;
    imsg->Qualifier = qualifier;
    if (class == IDCMP_RAWKEY)
    {
        rawkey_msg = (struct LXAIntuiMessage *)imsg;
        rawkey_msg->rawkey_prev_code_quals = (APTR)g_rawkey_prev;
        imsg->IAddress = &rawkey_msg->rawkey_prev_code_quals;
    }
    else
    {
        imsg->IAddress = iaddress;
    }
    if (class & (IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW | IDCMP_NEWSIZE | IDCMP_CHANGEWINDOW |
                 IDCMP_REFRESHWINDOW))
    {
        /* where the pointer is, no move of it (probe intuition/msgmouse) */
        BOOL delta = (window->IDCMPFlags & IDCMP_DELTAMOVE) != 0;

        mouseX = delta ? 0 : window->MouseX;
        mouseY = delta ? 0 : window->MouseY;
    }
    imsg->MouseX = mouseX;
    imsg->MouseY = mouseY;
    imsg->IDCMPWindow = window;
    
    /* Get current time via emucall */
    struct timeval tv;
    emucall1(EMU_CALL_GETSYSTIME, (ULONG)&tv);
    if (class == IDCMP_INTUITICKS)              /* the timer event's (probe intuition/tickrate) */
    {
        tv = *(struct timeval *)iaddress;
        imsg->IAddress = window;
    }
    else if (class == IDCMP_IDCMPUPDATE && g_cg_time)   /* the same (probe intuition/btnheld) */
        tv = *g_cg_time;
    imsg->Seconds = tv.tv_secs;
    imsg->Micros = tv.tv_micro;
    
    /* Post the message to the window's UserPort (or the console's port) */
    PutMsg(target, (struct Message *)imsg);
    /* console.device's interrupt looks at this rather than at every message */
    if (class == IDCMP_REFRESHWINDOW && target != window->UserPort)
        target->mp_Node.ln_Pri = 1;

    if (class == IDCMP_MOUSEMOVE && state)
        state->pending_mousemoves++;
    if (class == IDCMP_IDCMPUPDATE && (qualifier & IEQUALIFIER_REPEAT))
        state->pending_updates++;
    
    DPRINTF(LOG_DEBUG, "_intuition: Posted IDCMP 0x%08lx to window 0x%08lx\n",
            class, (ULONG)window);
    
    return TRUE;
}

/*
 * Internal function: Process pending input events from the host
 * This should be called periodically (e.g., from WaitTOF or the scheduler)
 * 
 * The function polls for SDL events via emucalls and posts appropriate
 * IDCMP messages to windows that have requested them.
 */
/* Prevent re-entry to event processing (e.g., VBlank firing during WaitTOF) */

/*
 * BOOPSI custom gadget input (Phase 252), as Intuition V39 drives it
 * (scenario interactive/custgad_input, AmigaOS 3.1):
 *  - the gadget under a SELECTDOWN is found with GM_HITTEST (mouse relative
 *    to the gadget box), then gets GM_GOACTIVE with that event; a
 *    GACT_IMMEDIATE gadget posts IDCMP_GADGETDOWN;
 *  - while it is active every mouse, key and timer event goes to it as
 *    GM_HANDLEINPUT; the window sees none of them;
 *  - GMR_NOREUSE/GMR_REUSE/GMR_NEXTACTIVE/GMR_PREVACTIVE end it with
 *    GM_GOINACTIVE (gpgi_Abort 0); GMR_VERIFY posts IDCMP_GADGETUP with the
 *    termination code for a GACT_RELVERIFY gadget; GMR_REUSE hands the
 *    event on as if no gadget had been active; GMR_NEXTACTIVE and
 *    GMR_PREVACTIVE activate the next/previous GFLG_TABCYCLE gadget;
 *  - Intuition sends no GM_RENDER around activation;
 *  - the termination code lives on between sessions: classes that do not
 *    set it leave the code of an earlier gadget in GADGETUP.
 */
static struct Requester *g_cg_req;
static ULONG g_cg_term;

static BOOL _cg_wants_input(struct Gadget *gad)
{
    struct Hook *h;

    if (!gad || (gad->GadgetType & GTYP_GTYPEMASK) != GTYP_CUSTOMGADGET)
        return FALSE;
    /* the window and screen chrome is lxa's own (sysiclass images) */
    if (gad->GadgetType & GTYP_SYSGADGET)
        return FALSE;
    if (_gadtools_IsGadTools(gad))
        return FALSE;
    h = (struct Hook *)gad->MutualExclude;
    if (h)
        return h->h_Entry != NULL;
    return OCLASS((Object *)gad) != NULL;
}

static void _cg_ginfo(struct Window *window, struct Requester *req, struct Gadget *gad, struct GadgetInfo *gi)
{
    memset(gi, 0, sizeof(*gi));
    gi->gi_Screen = window->WScreen;
    gi->gi_Window = window;
    gi->gi_Requester = req;
    gi->gi_RastPort = _gadget_rport(window, req, gad);
    gi->gi_Layer = gi->gi_RastPort ? gi->gi_RastPort->Layer : NULL;
    _intuition_gadget_domain(window, req, &gi->gi_Domain);
    gi->gi_Pens.DetailPen = window->DetailPen;
    gi->gi_Pens.BlockPen = window->BlockPen;
    gi->gi_DrInfo = _intuition_GetScreenDrawInfo(IntuitionBase, window->WScreen);
}

static void _cg_ginfo_free(struct GadgetInfo *gi)
{
    if (gi->gi_DrInfo)
        _intuition_FreeScreenDrawInfo(IntuitionBase, gi->gi_Screen, gi->gi_DrInfo);
}

/* the pointer relative to the gadget's box */
static void _cg_mouse(struct Window *window, struct Requester *req, struct Gadget *gad,
                      WORD mouseX, WORD mouseY, WORD *x, WORD *y)
{
    LONG l, t, w, h;

    _gadget_hit_box(window, req, gad, &l, &t, &w, &h);
    *x = (WORD)(mouseX - window->LeftEdge - l);
    *y = (WORD)(mouseY - window->TopEdge - t);
}

/* GM_HITTEST for a custom gadget whose box contains the pointer
 * (window-relative coordinates); TRUE for gadgets that are not custom */
static BOOL _cg_hit(struct Window *window, struct Requester *req, struct Gadget *gad, WORD relX, WORD relY)
{
    struct GadgetInfo gi;
    struct gpHitTest ht;
    ULONG r = GMR_GADGETHIT;
    WORD x, y;

    if (!_cg_wants_input(gad))
        return TRUE;
    _cg_ginfo(window, req, gad, &gi);
    _cg_mouse(window, req, gad, relX + window->LeftEdge, relY + window->TopEdge, &x, &y);
    ht.MethodID = GM_HITTEST;
    ht.gpht_GInfo = &gi;
    ht.gpht_Mouse.X = x;
    ht.gpht_Mouse.Y = y;
    _custom_gadget_call(gad, (Msg)&ht, &r);
    _cg_ginfo_free(&gi);
    return r == GMR_GADGETHIT;
}

/* GM_GOINACTIVE: the active BOOPSI gadget ends, if there is one */
static VOID _cg_end(BOOL abort)
{
    struct Gadget *gad;
    struct Window *window;
    struct Requester *req;
    struct GadgetInfo gi;
    struct gpGoInactive gpgi;
    struct LxaUse use;
    BOOL open;

    if (!g_cg_gad)
        return;
    _turn_begin();
    Forbid();
    gad = g_cg_gad;
    if (!gad)
    {
        Permit();
        _turn_end();
        return;
    }
    window = g_cg_win;
    req = g_cg_req;
    g_cg_gad = NULL;
    g_cg_win = NULL;
    g_cg_req = NULL;
    gad->Activation &= ~GACT_ACTIVEGADGET;
    open = _use_begin(&use, NULL, window);
    Permit();
    if (open)
    {
        _cg_ginfo(window, req, gad, &gi);
        gpgi.MethodID = GM_GOINACTIVE;
        gpgi.gpgi_GInfo = &gi;
        gpgi.gpgi_Abort = abort ? 1 : 0;
        _custom_gadget_call(gad, (Msg)&gpgi, NULL);
        _cg_ginfo_free(&gi);
        if (g_held_gadget == gad)
            g_held_gadget = NULL;
        _use_end(&use);
    }
    _turn_end();
}

LONG _intuition_ActivateGadget(register struct IntuitionBase *IntuitionBase __asm("a6"),
                               register struct Gadget *gadget __asm("a0"),
                               register struct Window *window __asm("a1"),
                               register struct Requester *requester __asm("a2"));

/* GMR_NEXTACTIVE/GMR_PREVACTIVE: the next (previous) GFLG_TABCYCLE gadget
 * of the window or requester, wrapping around */
static void _cg_tab_cycle(struct Window *window, struct Requester *req, struct Gadget *from, BOOL prev)
{
    struct Gadget *g, *first = NULL, *last = NULL, *before = NULL, *after = NULL;
    BOOL seen = FALSE;

    for (g = req ? req->ReqGadget : window->FirstGadget; g; g = g->NextGadget)
    {
        if (g == from)
        {
            seen = TRUE;
            continue;
        }
        if (!(g->Flags & GFLG_TABCYCLE) || (g->Flags & GFLG_DISABLED))
            continue;
        if (!first)
            first = g;
        last = g;
        if (!seen)
            before = g;
        else if (!after)
            after = g;
    }
    g = prev ? (before ? before : last) : (after ? after : first);
    if (g)
        _intuition_ActivateGadget(IntuitionBase, g, window, req);
}

/* a GM_GOACTIVE/GM_HANDLEINPUT result: TRUE when the event is used up.  The
 * caller has the window in use. */
static BOOL _cg_result(struct Window *window, struct Requester *req, struct Gadget *gad, ULONG r, UWORD qualifier)
{
    BOOL ends = req && (r & GMR_VERIFY) && (gad->Activation & GACT_ENDGADGET);

    if (!(r & (GMR_NOREUSE | GMR_REUSE | GMR_NEXTACTIVE | GMR_PREVACTIVE)))
        return TRUE;
    if (g_cg_gad != gad)        /* another task has ended it meanwhile */
        return (r & GMR_REUSE) ? FALSE : TRUE;
    /* GADGETUP comes before GM_GOINACTIVE: a class's final notification
     * from GM_GOINACTIVE follows it (gradientslider, interactive-gadclass_input) */
    if ((r & GMR_VERIFY) && (gad->Activation & GACT_RELVERIFY))
        _post_idcmp_message(window, IDCMP_GADGETUP, (UWORD)g_cg_term, qualifier, gad,
                            window->MouseX, window->MouseY);
    _cg_end(FALSE);
    if (ends && _window_is_open(window))
        _end_request(req, window);
    else if ((r & (GMR_NEXTACTIVE | GMR_PREVACTIVE)) && _window_is_open(window))
        _cg_tab_cycle(window, req, gad, (r & GMR_PREVACTIVE) != 0);
    return (r & GMR_REUSE) ? FALSE : TRUE;
}

/* SELECTDOWN on gadget gad (found by _find_gadget_at_pos, so GM_HITTEST
 * said yes) or ActivateGadget() (ie NULL): GM_GOACTIVE.  FALSE when gad is
 * not a custom gadget lxa should drive this way.  The caller has the window in
 * use. */
static BOOL _cg_goactive(struct Window *window, struct Requester *req, struct Gadget *gad,
                         struct InputEvent *ie, WORD mouseX, WORD mouseY)
{
    struct GadgetInfo gi;
    struct gpInput gpi;
    ULONG r = GMR_NOREUSE;
    BOOL there;

    if (!window || !_cg_wants_input(gad))
        return FALSE;
    there = !ie && _gadget_there(window, req, gad);
    _turn_begin();
    _cg_end(TRUE);
    Forbid();
    if (!_window_is_open(window) || (ie && !_click_goes_on(window, req, gad)) ||
        (there && !_gadget_there(window, req, gad)))
    {
        Permit();
        _turn_end();
        return TRUE;
    }
    g_cg_gad = gad;
    gad->Activation |= GACT_ACTIVEGADGET;
    g_cg_win = window;
    g_cg_req = req;
    Permit();
    /* GADGETDOWN comes before GM_GOACTIVE's notifications (colorwheel) */
    if (gad->Activation & GACT_IMMEDIATE)
        _post_idcmp_message(window, IDCMP_GADGETDOWN, 0, ie ? ie->ie_Qualifier : 0, gad,
                            mouseX - window->LeftEdge, mouseY - window->TopEdge);
    _cg_ginfo(window, req, gad, &gi);
    gpi.MethodID = GM_GOACTIVE;
    gpi.gpi_GInfo = &gi;
    gpi.gpi_IEvent = ie;
    gpi.gpi_Termination = (LONG *)&g_cg_term;
    _cg_mouse(window, req, gad, mouseX, mouseY, &gpi.gpi_Mouse.X, &gpi.gpi_Mouse.Y);
    gpi.gpi_TabletData = NULL;
    _custom_gadget_call(gad, (Msg)&gpi, &r);
    _cg_ginfo_free(&gi);
    _cg_result(window, req, gad, r, ie ? ie->ie_Qualifier : 0);
    _turn_end();
    return TRUE;
}

/* an input event while a custom gadget is active: GM_HANDLEINPUT.  TRUE
 * when the gadget used the event up (nothing else may see it). */
static BOOL _cg_handleinput(struct InputEvent *ie, WORD mouseX, WORD mouseY)
{
    struct GadgetInfo gi;
    struct gpInput gpi;
    struct Gadget *gad;
    struct Window *window;
    struct Requester *req;
    struct LxaUse use;
    ULONG r = GMR_NOREUSE;
    BOOL used;

    _turn_begin();
    Forbid();
    gad = g_cg_gad;
    window = g_cg_win;
    req = g_cg_req;
    used = gad && _use_begin(&use, NULL, window);
    Permit();
    if (!used)
    {
        _turn_end();
        return FALSE;
    }
    _cg_ginfo(window, req, gad, &gi);
    gpi.MethodID = GM_HANDLEINPUT;
    gpi.gpi_GInfo = &gi;
    gpi.gpi_IEvent = ie;
    gpi.gpi_Termination = (LONG *)&g_cg_term;
    _cg_mouse(window, req, gad, mouseX, mouseY, &gpi.gpi_Mouse.X, &gpi.gpi_Mouse.Y);
    gpi.gpi_TabletData = NULL;
    _custom_gadget_call(gad, (Msg)&gpi, &r);
    _cg_ginfo_free(&gi);
    used = _cg_result(window, req, gad, r, ie->ie_Qualifier);
    _use_end(&use);
    _turn_end();
    return used;
}

/* a timer event for the active custom gadget */
static void _cg_timer(struct InputEvent *ie)
{
    WORD x = 0, y = 0;

    Forbid();
    if (g_cg_win)
    {
        x = g_cg_win->WScreen->MouseX;
        y = g_cg_win->WScreen->MouseY;
    }
    Permit();
    if (!g_cg_gad || !IntuitionBase || g_menu_mode)
        return;
    g_cg_time = &ie->ie_TimeStamp;
    _cg_handleinput(ie, x, y);
    g_cg_time = NULL;
}

/*
 * An IECLASS_TIMER event that the other input handlers let through: input.device
 * sends one every 6 frames (lxa_dev_input.c), programs may write some.  The
 * active window gets an IDCMP_INTUITICKS message with its time and qualifier, also
 * while a button is held or a menu is open, and then the active custom gadget the
 * event (AmigaOS 3.1, probes intuition/tickrate, btnheld).  Only the active window gets
 * ticks, and never a second one while WFLG_WINDOWTICKED is set; the flag is
 * cleared when Intuition reaps the tick's reply, which it does for the active
 * window on every timer event and for any window when it posts another message
 * to it (probe intuition/ticks).
 */
/*
 * Gadget help (AmigaOS 3.1, probe intuition/gadgethelp): while the active window
 * has it on (HelpControl()), IDCMP_GADGETHELP tells what the pointer is on, once
 * for each change: a gadget with GMORE_GADGETHELP, else the window, and NULL to the
 * active window when it is on none of its help group.  Intuition looks with the
 * timer events, and only after a movement or HelpControl() (probe
 * intuition/helpgroup).
 */
static WORD g_help_x, g_help_y; /* where the pointer was when it looked last */
static BOOL g_help_look;        /* HelpControl(): look anyway */

static ULONG _help_group(const struct Window *window)
{
    struct LXAWindowState *state;
    ULONG group;

    Forbid();       /* another task may close the window */
    state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, window);
    group = state ? state->help_group : 0;
    Permit();
    return group;
}

static BOOL _help_group_on(ULONG group)
{
    struct Node *node;
    BOOL on = FALSE;

    Forbid();
    for (node = ((struct LXAIntuitionBase *)IntuitionBase)->WindowStateList.lh_Head; node->ln_Succ && !on;
         node = node->ln_Succ)
    {
        struct LXAWindowState *state = (struct LXAWindowState *)node;

        on = state->help_group == group && (state->window->MoreFlags & LXA_WMF_GADGETHELP);
    }
    Permit();
    return on;
}

static struct Gadget *_help_gadget(struct Window *window, WORD relX, WORD relY, UWORD *code)
{
    struct Requester *req;
    struct Gadget *gad;

    /* the gadgets of the requester that is seen there, or else the window's (probe
     * intuition/reqhelp) */
    for (req = window->FirstRequest; req && !_in_requester(window, req, relX, relY); req = req->OlderRequest)
        ;
    for (gad = req ? req->ReqGadget : window->FirstGadget; gad; gad = gad->NextGadget)
    {
        struct ExtGadget *eg = (struct ExtGadget *)gad, box;
        struct GadgetInfo gi;
        struct gpHitTest ht;
        LONG l, t, w, h;
        ULONG r = GMR_HELPHIT;

        if (!(gad->Flags & GFLG_EXTENDED) || !(eg->MoreFlags & GMORE_GADGETHELP))
            continue;
        box = *eg;
        if (eg->MoreFlags & GMORE_BOUNDS)
        {
            box.LeftEdge = eg->BoundsLeftEdge;
            box.TopEdge = eg->BoundsTopEdge;
            box.Width = eg->BoundsWidth;
            box.Height = eg->BoundsHeight;
        }
        _gadget_hit_box(window, req, (struct Gadget *)&box, &l, &t, &w, &h);
        if (relX < l || relX >= l + w || relY < t || relY >= t + h)
            continue;
        if ((gad->GadgetType & GTYP_GTYPEMASK) == GTYP_CUSTOMGADGET)
        {
            _cg_ginfo(window, req, gad, &gi);
            ht.MethodID = GM_HELPTEST;
            ht.gpht_GInfo = &gi;
            ht.gpht_Mouse.X = (WORD)(relX - l);
            ht.gpht_Mouse.Y = (WORD)(relY - t);
            _custom_gadget_call(gad, (Msg)&ht, &r);
            _cg_ginfo_free(&gi);
            if (r == GMR_NOHELPHIT)
                continue;
        }
        *code = (UWORD)r;       /* (GMR_HELPHIT is ~0) */
        return gad;
    }
    return NULL;
}

static VOID _help_tick(struct InputEvent *event)
{
    struct Window *active = IntuitionBase->ActiveWindow, *window, *to;
    WORD x = IntuitionBase->MouseX, y = IntuitionBase->MouseY;
    struct Screen *screen;
    struct LxaUse use;
    APTR object = NULL;
    UWORD code = (UWORD)~0;
    ULONG group;

    if (!g_help_look && x == g_help_x && y == g_help_y)
        return;
    /* later, if a BOOPSI gadget, a window or the menu button is held */
    if (g_cg_gad || g_dragging_window || g_sizing_window || _menu_button_held())
        return;
    g_help_look = FALSE;
    g_help_x = x;
    g_help_y = y;
    if (!active || !_use_begin(&use, NULL, active))
        return;
    group = _help_group(active);
    screen = _intuition_resolve_input_screen(IntuitionBase, event, x, y);
    window = screen ? _find_window_at_pos(screen, x - screen->LeftEdge, y - screen->TopEdge) : NULL;
    if (window && window != active && (!group || _help_group(window) != group))
        window = NULL;
    to = window ? window : active;
    if ((active->MoreFlags & LXA_WMF_GADGETHELP) && (to->MoreFlags & LXA_WMF_GADGETHELP))
    {
        if (to != active)
        {
            _use_end(&use);
            if (!_use_begin(&use, NULL, to))
                return;
        }
        x -= to->WScreen->LeftEdge + to->LeftEdge;
        y -= to->WScreen->TopEdge + to->TopEdge;
        if (window)
        {
            object = _help_gadget(window, x, y, &code);
            if (!object)
                object = window;
        }
        /* a window without gadgets is told nothing (probe intuition/helpjoin) */
        if (to->FirstGadget && object != g_help_object)
        {
            g_help_object = object;
            _post_idcmp_message(to, IDCMP_GADGETHELP, code, event->ie_Qualifier, object, x, y);
        }
    }
    _use_end(&use);
}

/*
 * While a program has LockIBase(), or a call changes a window, input.device's timer
 * event gets no further than to Intuition, and the six frames to the next one count
 * from the end of that.  So no IntuiTick comes while a window closes, nor in the 0.1 s
 * after (AmigaOS 3.1, probe intuition/ticklock; AmiBlitz3 depends on it).  Why it is
 * so there is not seen from outside: CloseWindow() has a lock that input.device's task
 * waits for, probably that of LockIBase(), and what MoveWindow() and its relatives do
 * is done by that task itself.  Here only the event waits, and keys and buttons go on:
 * there they wait, too, so a program that waits for the button with the layers locked
 * would never get it once another closes a window.
 *
 * The event waits for the calls and holders of LockIBase() that were there when it
 * came, not for later ones, or those that always overlap would stop the clock: they are
 * counted by turns.  It waits for none while the menus or a window's frame are shown,
 * which keep those calls waiting for the layers themselves, nor during a question,
 * which ends with a timer event (_menu_verify_late()).  And it waits no longer than
 * CALL_LIMIT: a task may have crashed or been removed in the call, or ended with the
 * lock.  From then on those do not count (test intuition/latetick).
 */
#define CALL_UNCOUNTED 2                /* in input.device's task itself */
#define CALL_LIMIT (31 * 6)             /* frames: as long as a question may last */
static UWORD g_calls[3];                /* under way, by turn */
static UWORD g_calls_lost[3];           /* so many of them are waited for no more */
static UWORD g_calls_turn;              /* that of the calls that begin now */
static UWORD g_late_turn;               /* g_late_tick waits for these */
static LONG g_late_since;               /* frame */
static struct InputEvent g_late_tick;
static BOOL g_tick_is_late, g_tick_may_wait;

static NOINLINE UWORD _call_begin(VOID)
{
    UWORD turn = CALL_UNCOUNTED;

    Forbid();
    if (!_input_device_is_task(FindTask(NULL)))
        turn = g_calls_turn;
    g_calls[turn]++;
    Permit();
    return turn;
}

static NOINLINE VOID _call_end(UWORD turn)
{
    Forbid();
    g_calls[turn]--;
    if (g_calls_lost[turn] > g_calls[turn])
        g_calls_lost[turn] = g_calls[turn];
    if (g_tick_is_late && turn == g_late_turn && g_calls[turn] == g_calls_lost[turn])
        _input_device_wake();
    Permit();
}

static BOOL _calls_under_way(UWORD turn)
{
    return g_calls[turn] > g_calls_lost[turn] && !g_menu_layers && g_verify_stage == VERIFY_NONE && !g_frame_asked;
}

/* The tasks that have LockIBase(), each with the turn of its first one.  There is no
 * entry for more of them than there is room, nor for input.device's task: they hold
 * nothing up.  UnlockIBase() looks for the caller's entry only: when another task
 * unlocks, the entry of the one that locked stays until CALL_LIMIT is over, and until
 * then there is no tick (what 3.1 does was not measured). */
#define IBASE_HOLDERS 8
static struct
{
    struct Task *task;
    UWORD nest, turn;
} g_ibase[IBASE_HOLDERS];

static NOINLINE VOID _ibase_lock(WORD by)
{
    struct Task *me = FindTask(NULL);
    WORD i, at = -1;

    Forbid();
    for (i = 0; i < IBASE_HOLDERS; i++)
        if (g_ibase[i].nest && g_ibase[i].task == me)
            break;
        else if (!g_ibase[i].nest)
            at = i;
    if (i == IBASE_HOLDERS && by > 0 && at >= 0 && !_input_device_is_task(me))
    {
        i = at;
        g_ibase[i].task = me;
        g_ibase[i].turn = _call_begin();
    }
    if (i < IBASE_HOLDERS)
    {
        g_ibase[i].nest += by;
        if (!g_ibase[i].nest)
            _call_end(g_ibase[i].turn);
    }
    Permit();
}

/* CALL_LIMIT is over.  A holder's entry goes, so that his UnlockIBase(), should it
 * still come, changes nothing. */
static NOINLINE VOID _calls_give_up(UWORD turn)
{
    WORD i;

    Forbid();
    for (i = 0; i < IBASE_HOLDERS; i++)
        if (g_ibase[i].nest && g_ibase[i].turn == turn)
        {
            g_ibase[i].nest = 0;
            g_calls[turn]--;
        }
    g_calls_lost[turn] = g_calls[turn];
    Permit();
}

static VOID _timer_input(struct InputEvent *event)
{
    struct Window *win;

    if (g_tick_may_wait && !g_tick_is_late && _calls_under_way(g_calls_turn))
    {
        g_late_turn = g_calls_turn;
        g_calls_turn ^= 1;
        g_late_since = emucall0(EMU_CALL_TIMER_FRAMES);
        g_late_tick = *event;
        g_tick_is_late = TRUE;
        return;
    }
    g_verify_ticks++;
    emucall1(EMU_CALL_INT_POINTER, LXA_POINTER_TICK);
    Forbid();
    win = IntuitionBase->ActiveWindow;
    if (win && _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, win))
    {
        _reap_window_idcmp_replies(win);
        if ((win->IDCMPFlags & IDCMP_INTUITICKS) && !(win->Flags & WFLG_WINDOWTICKED) &&
            _post_idcmp_message(win, IDCMP_INTUITICKS, 0, event->ie_Qualifier, &event->ie_TimeStamp,
                                win->MouseX, win->MouseY))
            win->Flags |= WFLG_WINDOWTICKED;
    }
    Permit();
    _help_tick(event);
    _cg_timer(event);
}

VOID _intuition_ProcessInputEvents(struct Screen *hint_screen)
{
    ULONG event_type;
    ULONG mouse_pos;
    ULONG button_code;
    ULONG key_data;
    WORD mouseX, mouseY;
    struct Window *window;
    DPRINTF(LOG_DEBUG, "_intuition: ProcessInputEvents called hint_screen=0x%08lx\n", (ULONG)hint_screen);
    struct InputEvent input_event;
    struct Screen *screen;
    
    /* Prevent re-entry - if already processing events, skip */
    if (g_processing_events)
    {
        DPRINTF(LOG_DEBUG, "_intuition: ProcessInputEvents SKIPPED (re-entry guard)\n");
        return;
    }
    g_processing_events = TRUE;
    
    /*
     * Use the global IntuitionBase (defined in exec.c) instead of calling
     * OpenLibrary(). This function can be called from VBlank interrupt
     * context, where calling OpenLibrary/CloseLibrary causes reentrancy
     * issues and crashes.
     */
    
    /* Poll for input events */
    while (1)
    {
        event_type = emucall0(EMU_CALL_INT_POLL_INPUT);
        if (event_type == 0)
        {
            DPRINTF(LOG_DEBUG, "_intuition: ProcessInputEvents: no more events, breaking\n");
            break;  /* No more events */
        }
        
        /* Get mouse position for all events */
        mouse_pos = emucall0(EMU_CALL_INT_GET_MOUSE_POS);
        mouseX = (WORD)(mouse_pos >> 16);
        mouseY = (WORD)(mouse_pos & 0xFFFF);

        /* an alert is up (DisplayAlert): mouse buttons answer it and
         * nothing reaches the screens, but what the user holds since before
         * is let go: CloseWindow() may be waiting for that */
        if (g_alert_waiting && event_type == 1)
        {
            UWORD code = (UWORD)(emucall0(EMU_CALL_INT_GET_MOUSE_BTN) & 0xFF);
            if (code == SELECTDOWN || code == MENUDOWN)
                g_alert_button = code;
            if (!(code & IECODE_UP_PREFIX) || !_user_holds())
                continue;
        }

        DPRINTF(LOG_DEBUG, "_intuition: ProcessInputEvents: event_type=%ld mouse=(%d,%d)\n",
                event_type, (int)mouseX, (int)mouseY);
        
        /*
         * Resolve the correct screen for this event based on mouse
         * coordinates.  The event queue is global, so we must route
         * each event to the screen that actually contains the pointer
         * position — otherwise the first screen in the chain would
         * consume events intended for other screens.  In rootless mode
         * the host window says which screen it is.
         */
        g_event_screen = IntuitionBase ? _intuition_event_screen(IntuitionBase) : NULL;
        /* (the handlers ahead of Intuition see where the mouse wants it) */
        input_event.ie_X = mouseX;
        input_event.ie_Y = mouseY;
        screen = _window_drag_pointer(&mouseX, &mouseY);
        if (!screen)
            screen = g_event_screen;
        if (!screen && IntuitionBase)
        {
            struct Screen *s;
            for (s = IntuitionBase->FirstScreen; s; s = s->NextScreen)
            {
                if (mouseX >= s->LeftEdge &&
                    mouseX < s->LeftEdge + s->Width &&
                    mouseY >= s->TopEdge &&
                    mouseY < s->TopEdge + s->Height)
                {
                    screen = s;
                    break;
                }
            }
        }
        /* Fallback to the caller-supplied hint or ActiveScreen */
        if (!screen)
            screen = hint_screen;
        if (!screen && IntuitionBase)
            screen = IntuitionBase->ActiveScreen;
        if (!screen && IntuitionBase)
            screen = IntuitionBase->FirstScreen;
        if (!screen)
        {
            /* No screen at all — discard event */
            continue;
        }
        
        DPRINTF(LOG_DEBUG, "_intuition: ProcessInputEvents: got event type=%ld screen=0x%08lx\n",
                event_type, (ULONG)screen);
        
        /* Update IntuitionBase and every screen's MouseX/MouseY with the
         * current mouse position, and the timestamp (Cluster2 polls
         * Screen->MouseX/Y to find the toolbar button it is released on) */
        _intuition_update_input_snapshot(IntuitionBase, mouseX, mouseY);
        
        input_event.ie_NextEvent = NULL;
        input_event.ie_SubClass = 0;
        input_event.ie_Code = 0;
        input_event.ie_Qualifier = 0;

        /* from here on: the position on the screen (3.1, probe
         * intuition/screendrag) */
        mouseX -= screen->LeftEdge;
        mouseY -= screen->TopEdge;

        switch (event_type)
        {
            case 1:  /* Mouse button */
            {
                window = _find_window_at_pos(screen, mouseX, mouseY);
                button_code = emucall0(EMU_CALL_INT_GET_MOUSE_BTN);
                UWORD code = (UWORD)(button_code & 0xFF);
                UWORD qualifier = (UWORD)((button_code >> 8) & 0xFFFF);
                g_current_qualifier = qualifier;

                DPRINTF(LOG_DEBUG, "_intuition: PIE MouseButton raw=0x%08lx code=0x%02x qual=0x%04x at (%d,%d) window=0x%08lx\n",
                        button_code, (int)code, (int)qualifier, (int)mouseX, (int)mouseY, (ULONG)window);

                input_event.ie_Class = IECLASS_RAWMOUSE;
                input_event.ie_Code = code;
                input_event.ie_Qualifier = qualifier;
                if (qualifier & IEQUALIFIER_RELATIVEMOUSE)      /* ie_X/ie_Y are deltas: none */
                    input_event.ie_X = input_event.ie_Y = 0;
                {
                    struct InputEvent *kept = _input_device_dispatch_event(&input_event);

                    /* a handler swallowed the button or replaced it: as
                     * for keys, Intuition sees only what the chain left */
                    if (kept != &input_event || input_event.ie_NextEvent)
                    {
                        if (kept)
                            _intuition_input_device_events(kept);
                        break;
                    }
                }
                
                _intuition_handle_mouse_button_event(IntuitionBase, screen, window, mouseX, mouseY,
                                                     code, qualifier, FALSE);
                break;
            }

            case 2:  /* Mouse move */
            {
                key_data = emucall0(EMU_CALL_INT_GET_KEY);  /* Get qualifier */
                UWORD qualifier = (UWORD)(key_data >> 16);
                g_current_qualifier = qualifier;

                DPRINTF(LOG_DEBUG, "_intuition: PIE case2 mouse_move at (%d,%d) g_menu_mode=%d\n",
                        mouseX, mouseY, g_menu_mode);

                input_event.ie_Class = IECLASS_POINTERPOS;
                input_event.ie_Qualifier = qualifier;
                {
                    struct InputEvent *kept = _input_device_dispatch_event(&input_event);

                    if (kept != &input_event || input_event.ie_NextEvent)
                    {
                        if (kept)
                            _intuition_input_device_events(kept);
                        break;
                    }
                }
                
                _intuition_handle_pointerpos_event(IntuitionBase, screen, mouseX, mouseY, qualifier, FALSE);
                break;
            }

            case 3:  /* Key */
            {
                key_data = emucall0(EMU_CALL_INT_GET_KEY);
                UWORD rawkey = (UWORD)(key_data & 0xFFFF);
                UWORD qualifier = (UWORD)(key_data >> 16);
                g_current_qualifier = qualifier;

                input_event.ie_Class = IECLASS_RAWKEY;
                input_event.ie_Code = rawkey;
                input_event.ie_Qualifier = qualifier;
                input_event.ie_EventAddress = (APTR)_intuition_note_rawkey(rawkey, qualifier);
                {
                    struct InputEvent *kept = _input_device_dispatch_event(&input_event);

                    _keyboard_device_record_event(rawkey, qualifier);

                    /* an input handler (e.g. a commodity's hotkey) swallowed
                     * the key or put other events in its place: those go
                     * through Intuition like written events */
                    if (kept != &input_event || input_event.ie_NextEvent)
                    {
                        if (kept)
                            _intuition_input_device_events(kept);
                        break;
                    }
                }

                _intuition_handle_rawkey_event(IntuitionBase, mouseX, mouseY, &input_event, FALSE);
                break;
            }

            case 4:  /* Close window request (from host window manager) */
            {
                window = (struct Window *)emucall0(EMU_CALL_INT_GET_EVENT_WIN);
                input_event.ie_Class = IECLASS_EVENT;
                input_event.ie_Code = IECODE_NEWACTIVE;
                _input_device_dispatch_event(&input_event);

                Forbid();
                if (_window_is_open(window))
                {
                    WORD relX = mouseX - window->LeftEdge;
                    WORD relY = mouseY - window->TopEdge;
                    _post_idcmp_message(window, IDCMP_CLOSEWINDOW, 0, 
                                       0, window, relX, relY);
                }
                Permit();
                break;
            }
            
            case 5:  /* Quit */
            {
                /* System quit requested - post close to all windows on ALL screens */
                struct Screen *qs;
                Forbid();
                if (IntuitionBase)
                {
                    for (qs = IntuitionBase->FirstScreen; qs; qs = qs->NextScreen)
                    {
                        struct Window *qw;
                        for (qw = qs->FirstWindow; qw; qw = qw->NextWindow)
                        {
                            _post_idcmp_message(qw, IDCMP_CLOSEWINDOW, 0, 0, qw, 0, 0);
                        }
                    }
                }
                Permit();
                break;
            }
        }
    }
    
    g_event_screen = NULL;
    /* Release re-entry guard */
    g_processing_events = FALSE;
}

/*
 * Intuition's input processing: runs in the input.device task, which the
 * VBlank interrupt wakes when input is waiting or the timer event is due
 * (lxa_dev_input.c, Phase 251) - on AmigaOS Intuition is an input handler
 * at priority 50.  Events still pass the handler chain first
 * (_input_device_dispatch_event()), at the point each one is processed.
 */

VOID _intuition_InputTaskWork(void)
{
    /* Use global IntuitionBase - no OpenLibrary calls here */
    if (!IntuitionBase)
    {
        LPRINTF(LOG_WARNING, "_intuition: InputTaskWork: IntuitionBase is NULL!\n");
        return;
    }
    
    /* PIE also runs without a screen: DisplayAlert() takes its mouse
     * button from there (the events are discarded otherwise) */
    DPRINTF(LOG_DEBUG, "_intuition: InputTaskWork calling PIE, g_processing_events=%d g_menu_mode=%d\n",
            g_processing_events, g_menu_mode);
    
    /* Reset re-entry guard here rather than relying on ProcessInputEvents
     * to clear it: if a previous pass was cut short, the flag would remain
     * set and block all future input processing. */
    g_processing_events = FALSE;

    _menu_verify_step(IntuitionBase);

    /*
     * Process all pending input events.  The function resolves the
     * correct target screen for each event internally using mouse
     * coordinates, so we only need a single call.  The hint_screen
     * parameter provides a fallback when the coordinates don't match
     * any screen viewport.
     */
    _intuition_ProcessInputEvents(IntuitionBase->FirstScreen);

    /* Phase 149: deferred-paint trigger.  If the host has called
     * lxa_force_full_redraw(), send IDCMP_REFRESHWINDOW to all open windows
     * so deferred-paint apps finally render.  The EMU_CALL clears the host
     * flag atomically. */
    if (emucall0(EMU_CALL_INT_FORCE_FULL_REDRAW))
    {
        lxa_force_full_redraw_all();
    }
}

/* the look stays the gadget's own, whatever flags say (AmigaOS 3.1, probe
 * intuition/modifyprop; SysInfo's scroll bar) */
static BOOL _is_propgclass(struct Gadget *gadget)
{
    struct IClass *cl = (gadget->GadgetType & GTYP_GTYPEMASK) == GTYP_CUSTOMGADGET ? OCLASS(gadget) : NULL;

    while (cl && cl != ((struct LXAIntuitionBase *)IntuitionBase)->PropGClass)
        cl = cl->cl_Super;
    return cl != NULL;
}

static BOOL _set_prop(struct Gadget *gadget, UWORD flags, UWORD horizPot, UWORD vertPot, UWORD horizBody,
                      UWORD vertBody)
{
    struct PropInfo *pi;

    if (!gadget || !gadget->SpecialInfo ||
        ((gadget->GadgetType & GTYP_GTYPEMASK) != GTYP_PROPGADGET && !_is_propgclass(gadget)))
        return FALSE;
    pi = (struct PropInfo *)gadget->SpecialInfo;
    pi->Flags = (flags & ~PROPNEWLOOK) | (pi->Flags & PROPNEWLOOK);
    pi->HorizPot = horizPot;
    pi->VertPot = vertPot;
    pi->HorizBody = horizBody;
    pi->VertBody = vertBody;
    return TRUE;
}

/* it redraws the gadget and all that follow it in the list (AmigaOS 3.1, probe
 * intuition/modifyprop) */
VOID _intuition_ModifyProp ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Gadget * gadget __asm("a0"),
                                                        register struct Window * window __asm("a1"),
                                                        register struct Requester * requester __asm("a2"),
                                                        register UWORD flags __asm("d0"),
                                                        register UWORD horizPot __asm("d1"),
                                                        register UWORD vertPot __asm("d2"),
                                                        register UWORD horizBody __asm("d3"),
                                                        register UWORD vertBody __asm("d4"))
{
    DPRINTF (LOG_DEBUG, "_intuition: ModifyProp() called, gadget=0x%08lx window=0x%08lx\n",
             (ULONG)gadget, (ULONG)window);

    if (_set_prop(gadget, flags, horizPot, vertPot, horizBody, vertBody))
        _intuition_RefreshGList(IntuitionBase, gadget, window, requester, -1);
}

/* A screen moves down to line 7000 and up to line 0, or to where it is when it
 * was opened above that (AmigaOS 3.1, probe intuition/screenhide). */
static void _move_screen_to(struct IntuitionBase *IntuitionBase, struct Screen *screen, LONG y, BOOL relative)
{
    WORD highest, top;

    _frame_over();
    highest = screen->TopEdge < 0 ? screen->TopEdge : 0;
    top = relative ? screen->TopEdge + y : y;

    screen->TopEdge = top < highest ? highest : top > 7000 ? 7000 : top;
    _intuition_update_hidden(IntuitionBase);
}

VOID _intuition_MoveScreen ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Screen * screen __asm("a0"),
                                                        register WORD dx __asm("d0"),
                                                        register WORD dy __asm("d1"))
{
    LXA_UNIMPLEMENTED("intuition", "MoveScreen", "partial: screen position changes, display does not (Phase 256)");

    DPRINTF (LOG_DEBUG, "_intuition: MoveScreen() screen=0x%08lx dx=%d dy=%d\n", (ULONG)screen, dx, dy);
    
    if (!screen) return;
    
    /* AmigaOS 3.1 reference: screens move vertically; a horizontal delta
     * leaves LeftEdge unchanged (no autoscroll/overscan model yet). */
    (void)dx;
    _move_screen_to(IntuitionBase, screen, dy, TRUE);
    
    /* TODO: Update display hardware/host window if applicable */
}

/* move a window as far as its screen lets it; the caller posts the messages */
static VOID _move_window_impl(struct IntuitionBase *IntuitionBase, struct Window *window, LONG dx, LONG dy)
{
    LONG new_x, new_y;
    BOOL rootless_mode;
    UWORD turn = _call_begin();

    /* Update internal coordinates */
    new_x = _window_edge_pos(window->LeftEdge + dx, window->Width, window->WScreen->Width);
    new_y = _window_edge_pos(window->TopEdge + dy, window->Height, window->WScreen->Height);
    dx = new_x - window->LeftEdge;
    dy = new_y - window->TopEdge;
    
    /* Update Window structure */
    window->LeftEdge = new_x;
    window->TopEdge = new_y;
    _window_track_pointer(IntuitionBase, window);

    /* Update Layer if present */
    if (window->WLayer && LayersBase)
    {
        _move_window_layers(window, dx, dy);
    }
    
    /* Check for rootless mode */
    rootless_mode = emucall0(EMU_CALL_INT_GET_ROOTLESS);
    
    if (rootless_mode)
    {
        ULONG window_handle = _intuition_get_host_window_handle((struct LXAIntuitionBase *)IntuitionBase, window);

        if (window_handle)
        {
            /* Update host window - emucall expects absolute coordinates */
            emucall3(EMU_CALL_INT_MOVE_WINDOW, window_handle, (ULONG)new_x, (ULONG)new_y);
        }
    }
    _call_end(turn);
}

VOID _intuition_MoveWindow ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register WORD dx __asm("d0"),
                                                        register WORD dy __asm("d1"))
{
    DPRINTF(LOG_DEBUG, "_intuition: MoveWindow() window=0x%08lx dx=%d dy=%d\n", (ULONG)window, dx, dy);

    if (!window) return;
    _frame_over_late("MoveWindow");

    _move_window_impl(IntuitionBase, window, dx, dy);
    _post_idcmp_message(window, IDCMP_CHANGEWINDOW, CWCODE_MOVESIZE, 0,
                        window, window->MouseX, window->MouseY);
}

VOID _intuition_OffGadget ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Gadget * gadget __asm("a0"),
                                                        register struct Window * window __asm("a1"),
                                                        register struct Requester * requester __asm("a2"))
{
    DPRINTF (LOG_DEBUG, "_intuition: OffGadget() gad=0x%08lx\n", (ULONG)gadget);
    
    if (gadget)
    {
        gadget->Flags |= GFLG_DISABLED;
        _intuition_RefreshGList(IntuitionBase, gadget, window, requester, 1);
    }
}

VOID _intuition_OffMenu ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register UWORD menuNumber __asm("d0"))
{
    struct Menu *menu;
    struct MenuItem *item;
    WORD index;

    DPRINTF (LOG_DEBUG, "_intuition: OffMenu() window=0x%08lx menuNumber=0x%04x\n",
             (ULONG)window, (unsigned)menuNumber);

    if (!window || !window->MenuStrip || MENUNUM(menuNumber) == NOMENU)
        return;

    _menu_change_begin();
    Permit();
    menu = window->MenuStrip;
    for (index = 0; menu && index < MENUNUM(menuNumber); index++)
        menu = menu->NextMenu;

    if (!menu)
        return;

    if (ITEMNUM(menuNumber) == NOITEM)
    {
        menu->Flags &= ~MENUENABLED;
        return;
    }

    item = menu->FirstItem;
    for (index = 0; item && index < ITEMNUM(menuNumber); index++)
        item = item->NextItem;

    if (!item)
        return;

    if (SUBNUM(menuNumber) != NOSUB && item->SubItem)
    {
        item = item->SubItem;
        for (index = 0; item && index < SUBNUM(menuNumber); index++)
            item = item->NextItem;
    }

    if (item)
        item->Flags &= ~ITEMENABLED;
}

VOID _intuition_OnGadget ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Gadget * gadget __asm("a0"),
                                                        register struct Window * window __asm("a1"),
                                                        register struct Requester * requester __asm("a2"))
{
    DPRINTF (LOG_DEBUG, "_intuition: OnGadget() gad=0x%08lx\n", (ULONG)gadget);
    
    if (gadget)
    {
        gadget->Flags &= ~GFLG_DISABLED;
        _intuition_RefreshGList(IntuitionBase, gadget, window, requester, 1);
    }
}

VOID _intuition_OnMenu ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register UWORD menuNumber __asm("d0"))
{
    struct Menu *menu;
    struct MenuItem *item;
    WORD index;

    DPRINTF (LOG_DEBUG, "_intuition: OnMenu() window=0x%08lx menuNumber=0x%04x\n",
             (ULONG)window, (unsigned)menuNumber);

    if (!window || !window->MenuStrip || MENUNUM(menuNumber) == NOMENU)
        return;

    _menu_change_begin();
    Permit();
    menu = window->MenuStrip;
    for (index = 0; menu && index < MENUNUM(menuNumber); index++)
        menu = menu->NextMenu;

    if (!menu)
        return;

    if (ITEMNUM(menuNumber) == NOITEM)
    {
        menu->Flags |= MENUENABLED;
        return;
    }

    item = menu->FirstItem;
    for (index = 0; item && index < ITEMNUM(menuNumber); index++)
        item = item->NextItem;

    if (!item)
        return;

    if (SUBNUM(menuNumber) != NOSUB && item->SubItem)
    {
        item = item->SubItem;
        for (index = 0; item && index < SUBNUM(menuNumber); index++)
            item = item->NextItem;
    }

    if (item)
        item->Flags |= ITEMENABLED;
}

/*
 * Phase 147a — Set TRUE while OpenWorkBench() is calling
 * _intuition_OpenScreen() to create the Workbench screen, so the
 * EMU_CALL_INT_OPEN_SCREEN site below can tell the host this is the
 * Workbench screen (and therefore must NOT receive its own SDL host
 * window in rootless mode — its windows become native host windows
 * individually instead).
 */
static BOOL g_opening_workbench_screen = FALSE;

/*
 * The screen's PaletteExtra (AmigaOS 3.1, tests/probes/intuition/screenpens):
 * Intuition attaches one to every screen, obtains the pens its DrawInfo
 * uses as shared pens (in pen order), and - unless the screen is PENSHARED
 * (SA_SharePens) - every other pen of the screen exclusively, so that
 * ObtainBestPenA() only shares the DrawInfo pens.  The Workbench has the last
 * four pens shared too, a screen like it that shares its pens the last two
 * (probes intuition/sharedpens, rtg/sharedpens).  Called once the screen's
 * pens are final.
 */
static void _intuition_setup_palextra(struct Screen *screen, ULONG last)
{
    struct ColorMap *cm = screen->ViewPort.ColorMap;
    const UWORD *pens = _intuition_screen_pens(screen);
    UBYTE used[256];
    ULONG ncol, p;
    int i;

    if (!cm || cm->PalExtra || AttachPalExtra(cm, &screen->ViewPort) || !cm->PalExtra)
        return;
    ncol = 1UL << (screen->BitMap.Depth > 8 ? 8 : screen->BitMap.Depth);
    if (ncol > (ULONG)cm->Count)
        ncol = (ULONG)cm->Count;
    memset(used, 0, sizeof(used));
    for (i = 0; i < NUMDRIPENS; i++)
        if (pens[i] < ncol)
            used[pens[i]] = 1;
    /* with 32 colours or more the pointer colours 17-19 are shared too
     * (AmigaOS 3.1, probe graphics/rgb32) */
    if (ncol >= 32)
        used[17] = used[18] = used[19] = 1;
    for (p = ncol; p > 0 && p + last > ncol; p--)
        used[p - 1] = 1;
    for (p = 0; p < ncol; p++)
        if (used[p])
            ObtainPen(cm, p, 0, 0, 0, PENF_NO_SETCOLOR);
    /* the other pens are taken by count: 3.1 leaves them linked in the
     * (then empty, pe_NFree 0) free list - pe_FirstFree keeps its value */
    if (!(screen->Flags & PENSHARED))
    {
        struct PaletteExtra *pe = cm->PalExtra;

        ObtainSemaphore(&pe->pe_Semaphore);
        for (p = 0; p < ncol; p++)
            if (!used[p])
                ((UWORD *)pe->pe_RefCnt)[p]++;
        pe->pe_NFree = 0;
        ReleaseSemaphore(&pe->pe_Semaphore);
    }
}

/* The menu check mark and Amiga key in the size of the screen's font, which
 * every DrawInfo has (probe intuition/menuimages); disposed of with the
 * screen's entry.  They keep the DrawInfo they are created with and draw with
 * its pens when DrawImage() gives none: the entry's own, which lives as long
 * as they do, not one of GetScreenDrawInfo()'s copies. */
static void _intuition_create_menu_images(struct Screen *screen)
{
    struct LXAPubScreenNode *entry = (struct LXAPubScreenNode *)
        _intuition_find_pubscreen_by_screen((struct LXAIntuitionBase *)IntuitionBase, screen);
    struct TagItem tags[] = {
        { SYSIA_Which, MENUCHECK },
        { SYSIA_DrawInfo, 0 },
        { TAG_DONE, 0 }
    };

    if (!entry)
        return;
    tags[1].ti_Data = (ULONG)&entry->drawInfo;
    entry->drawInfo.dri_CheckMark = _intuition_NewObjectA(IntuitionBase, NULL, (CONST_STRPTR)SYSICLASS, tags);
    tags[0].ti_Data = AMIGAKEY;
    entry->drawInfo.dri_AmigaKey = _intuition_NewObjectA(IntuitionBase, NULL, (CONST_STRPTR)SYSICLASS, tags);
}

/* once the screen has its pens, flags and font */
static void _intuition_screen_ready(struct Screen *screen, ULONG last)
{
    _intuition_setup_palextra(screen, last);
    _intuition_create_menu_images(screen);
}

struct Screen * _intuition_OpenScreen ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register const struct NewScreen * newScreen __asm("a0"))
{
    LXA_UNIMPLEMENTED("intuition", "OpenScreen", "partial: fixed bar/border sizes, screen font height ignored (Phase 256)");

    struct Screen *screen;
    ULONG display_handle;
    WORD requested_width, requested_height;
    UWORD width, height;
    UBYTE depth;
    UBYTE i;
    ULONG rtg_fmt;
    const struct BitMap *own;           /* the program's own bitmap */

    DPRINTF (LOG_DEBUG, "_intuition: OpenScreen() newScreen=0x%08lx\n", (ULONG)newScreen);

    if (!newScreen)
    {
        LPRINTF (LOG_ERROR, "_intuition: OpenScreen() called with NULL newScreen\n");
        return NULL;
    }
    _screen_wait(VERIFY_NONE);

    struct Screen * _intuition_OpenScreenTagList ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                   register const struct NewScreen * newScreen __asm("a0"),
                                                   register const struct TagItem * tagList __asm("a1"));

    /* ExtNewScreen: the extension tags are processed like
     * OpenScreenTagList(newScreen, Extension) */
    if ((newScreen->Type & NS_EXTENDED) &&
        ((const struct ExtNewScreen *)newScreen)->Extension)
    {
        return _intuition_OpenScreenTagList(IntuitionBase, newScreen,
                                            ((const struct ExtNewScreen *)newScreen)->Extension);
    }

    /* Type WBENCHSCREEN from a program: AmigaOS 3.1 opens a 640x200 hires
     * screen of the program's own with the Workbench type in Flags
     * (probe intuition/wbtype; 1.x programs such as Fish Jed do this). */
    if ((newScreen->Type & SCREENTYPE) == WBENCHSCREEN)
    {
        struct NewScreen ns = *newScreen;
        struct Screen *ws;
        int i;

        ns.Width = 640;
        ns.Height = 200;
        ns.ViewModes |= HIRES;
        ns.Type = (ns.Type & ~SCREENTYPE) | CUSTOMSCREEN;
        ws = _intuition_OpenScreen(IntuitionBase, &ns);
        if (ws)
        {
            for (i = 0; i < LXA_MAX_WBTYPE_SCREENS; i++)
                if (!g_wbtype_screens[i])
                {
                    g_wbtype_screens[i] = ws;
                    break;
                }
            ws->Flags = (ws->Flags & ~SCREENTYPE) | WBENCHSCREEN;
        }
        return ws;
    }

    /* Get screen dimensions */
    requested_width = newScreen->Width;
    requested_height = newScreen->Height;
    depth = (UBYTE)newScreen->Depth;

    /*
     * Width/height are WORDs in NewScreen. Keep them signed until after
     * validation so sentinel values such as STDSCREENHEIGHT (-1) and other
     * negative compatibility values do not wrap to huge unsigned sizes.
     */
    /* AmigaOS 3.1 refuses a zero width or height
     * (tests/probes/intuition/screens) */
    if (requested_width == 0 || requested_height == 0 ||
        (requested_width < 0 && requested_width != STDSCREENWIDTH) ||
        (requested_height < 0 && requested_height != STDSCREENHEIGHT))
    {
        DPRINTF (LOG_DEBUG, "_intuition: OpenScreen() zero size %dx%d\n",
                 (int)requested_width, (int)requested_height);
        return NULL;
    }

    /* STDSCREENWIDTH/HEIGHT: the text overscan of the display mode
     * (AmigaOS 3.1: lores 320, hires 640, interlace doubles the height;
     * the overscan preferences change it - Phase 236) */
    {
        struct DimensionInfo dims;
        ULONG mode_id = g_screen_display_id ? g_screen_display_id - 1
                      : (ULONG)(newScreen->ViewModes & (HIRES | LACE));
        BOOL have_dims = (requested_width <= 0 || requested_height <= 0) &&
                         GetDisplayInfoData(NULL, (UBYTE *)&dims, sizeof(dims), DTAG_DIMS, mode_id);

        if (requested_width > 0)
            width = (UWORD)requested_width;
        else if (have_dims)
            width = (UWORD)(dims.TxtOScan.MaxX - dims.TxtOScan.MinX + 1);
        else
            width = (g_screen_display_id && (newScreen->ViewModes & SUPERHIRES)) ? 1280
                  : (newScreen->ViewModes & HIRES) ? 640 : 320;

        if (requested_height > 0)
            height = (UWORD)requested_height;
        else if (have_dims)
            height = (UWORD)(dims.TxtOScan.MaxY - dims.TxtOScan.MinY + 1);
        else
            height = (newScreen->ViewModes & LACE) ? 512 : 256;
    }

    if (depth == 0)
        depth = 2;

    /* RTG (Picasso96, reference `rtg` profile): a board mode gives a chunky
     * screen bitmap in the mode's format; SA_Depth only matters for CLUT
     * modes, the bitmap of a truecolor screen has Depth 8 and 256 pens */
    {
        ULONG id = g_screen_display_id ? g_screen_display_id - 1 : INVALID_ID;
        ULONG mon = id & MONITOR_ID_MASK;

        rtg_fmt = 0;
        if (g_screen_display_id && mon != DEFAULT_MONITOR_ID && mon != PAL_MONITOR_ID &&
            mon != NTSC_MONITOR_ID)
            rtg_fmt = graphics_rtg_call(RTG_OP_MODE_ATTR, id, 5 /* P96IDA_RGBFORMAT */, 0, 0);
        if (rtg_fmt && (rtg_fmt != 1 || depth > 8))
            depth = 8;
    }

    /* the program's own bitmap: the screen is as deep as that, and what is in
     * it stays (AmigaOS 3.1, probe intuition/custbitmap), whatever its size and
     * kind (probes intuition/ownsmall, rtg/ownother) */
    own = (newScreen->Type & CUSTOMBITMAP) ? newScreen->CustomBitMap : NULL;
    if (own)
    {
        depth = own->Depth;
        if (depth == 0 || depth > 8)
            return NULL;
    }
    
    /* Small heights are kept as requested (AmigaOS 3.1 reference: a 40 line
     * screen opens 40 lines high; no expansion to the display height). */

    DPRINTF (LOG_DEBUG, "_intuition: OpenScreen() tags=%d req=%d,%d %dx%dx%d ViewModes=0x%04x\n",
             (int)g_screen_from_tags, (int)requested_width, (int)requested_height, (int)width, (int)height, (int)depth, (UWORD)newScreen->ViewModes);

    /* Allocate Screen structure */
    screen = (struct Screen *)AllocMem(LXA_SCREEN_ALLOC_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    if (!screen)
    {
        LPRINTF (LOG_ERROR, "_intuition: OpenScreen() out of memory for Screen\n");
        return NULL;
    }

    /* Open host display via emucall */
    /* Pack width/height into d1, depth into d2, title into d3,
     * flags into d4 (Phase 147a: bit 0 = is_workbench_screen). */
    {
        ULONG screen_flags = g_opening_workbench_screen ? 1UL : 0UL;
        display_handle = emucall4(EMU_CALL_INT_OPEN_SCREEN,
                                  ((ULONG)width << 16) | (ULONG)height,
                                  (ULONG)depth,
                                  (ULONG)newScreen->DefaultTitle,
                                  screen_flags);
    }

    if (display_handle == 0)
    {
        LPRINTF (LOG_ERROR, "_intuition: OpenScreen() host display_open failed\n");
        FreeMem(screen, LXA_SCREEN_ALLOC_SIZE);
        return NULL;
    }

    /* Store display handle in ExtData (we'll use this to identify the screen) */
    screen->ExtData = (UBYTE *)display_handle;

    /* Initialize screen fields */
    screen->LeftEdge = newScreen->LeftEdge;
    screen->TopEdge = newScreen->TopEdge;
    screen->Width = width;
    screen->Height = height;
    /* NS_EXTENDED only describes the NewScreen structure (AmigaOS 3.1
     * reference: dopus-startup) */
    screen->Flags = newScreen->Type & ~NS_EXTENDED;
    /* OpenScreen() always shows the title bar (AmigaOS 3.1); only
     * SA_ShowTitle FALSE hides it */
    if (!g_screen_from_tags)
        screen->Flags |= SHOWTITLE;
    screen->Title = newScreen->DefaultTitle;
    screen->DefaultTitle = newScreen->DefaultTitle;
    screen->DetailPen = newScreen->DetailPen;
    screen->BlockPen = newScreen->BlockPen;

    /* Initialize the embedded BitMap */
    InitBitMap(&screen->BitMap, depth, width, height);

    if (own)
    {
        screen->BitMap = *own;
        LXA_SCREEN_PRIV(screen)->own_bitmap = TRUE;
    }
    else if (rtg_fmt)
    {
        struct BitMap *rbm = lxa_rtg_alloc_bitmap(width, height, depth, rtg_fmt,
                                                  LXA_RTGF_ONBOARD | LXA_RTGF_SCREEN);
        if (!rbm)
        {
            LPRINTF (LOG_ERROR, "_intuition: OpenScreen() out of memory for the RTG bitmap\n");
            emucall1(EMU_CALL_INT_CLOSE_SCREEN, display_handle);
            FreeMem(screen, LXA_SCREEN_ALLOC_SIZE);
            return NULL;
        }
        /* the screen's BitMap is a copy of the header; the pixels and
         * lxa's descriptor stay where they are */
        screen->BitMap = *rbm;
    }
    else
    /* Allocate the bitplanes in one chip-RAM block.  The Workbench and
     * screens opened with SA_Interleaved or SA_LikeWorkbench are
     * interleaved, all others have one plane after the other (AmigaOS 3.1,
     * probe graphics/bmattr); graphics marks interleaved bitmaps with
     * 0x805c in BitMap.pad. */
    {
        ULONG rowbytes = screen->BitMap.BytesPerRow;
        BOOL interleaved = depth > 1 && (g_opening_workbench_screen || g_screen_interleaved);
        ULONG size = rowbytes * height * depth;
        PLANEPTR block = (PLANEPTR)AllocMem(size, MEMF_CHIP | MEMF_CLEAR);

        if (!block)
        {
            LPRINTF (LOG_ERROR, "_intuition: OpenScreen() out of memory for %lu bytes of planes\n", size);
            emucall1(EMU_CALL_INT_CLOSE_SCREEN, display_handle);
            FreeMem(screen, LXA_SCREEN_ALLOC_SIZE);
            return NULL;
        }
        LXA_SCREEN_PRIV(screen)->planes = block;
        LXA_SCREEN_PRIV(screen)->planes_size = size;
        if (interleaved)
        {
            screen->BitMap.BytesPerRow = (UWORD)(rowbytes * depth);
            screen->BitMap.pad = 0x805c;
        }
        for (i = 0; i < depth; i++)
            screen->BitMap.Planes[i] = block + i * (interleaved ? rowbytes : rowbytes * height);
    }

    /* Initialize the embedded RastPort */
    InitRastPort(&screen->RastPort);
    screen->RastPort.BitMap = &screen->BitMap;

    /* Tell the host where the screen's bitmap lives so it can auto-refresh
     * from planar RAM at VBlank time.
     * Pack bpr and depth into single parameter: (bpr << 16) | depth
     */
    ULONG bpr_depth = ((ULONG)screen->BitMap.BytesPerRow << 16) | (ULONG)depth;
    emucall3(EMU_CALL_INT_SET_SCREEN_BITMAP, display_handle,
             (ULONG)&screen->BitMap.Planes[0], bpr_depth);

    /* Initialize ViewPort (minimal) */
    screen->ViewPort.DWidth = width;
    screen->ViewPort.DHeight = height;
    {
        /* On real Amiga, a 640-wide screen requires HIRES (ViewModes & HIRES).
         * Some apps (e.g. PPaint) open a 640-wide screen with ViewModes=0x0000
         * and then read screen->ViewPort.Modes to determine the display class.
         * Apply the same auto-correction that real Intuition performs: if the
         * physical width is >= 640, set the HIRES bit. */
        /* AmigaOS 3.1 keeps the requested mode: a 640 pixel wide screen
         * with ViewModes 0 is a (wide) lores screen
         * (tests/probes/intuition/screens) */
        UWORD adjModes = newScreen->ViewModes;
        /* a plain NewScreen cannot ask for SUPERHIRES: 3.1 drops the bit
         * (HIRES|SUPERHIRES is a hires screen, SysInfo opens one;
         * tests/probes/intuition/screens) */
        if (!g_screen_display_id)
            adjModes &= ~SUPERHIRES;
        /* AmigaOS 3.1 screens always have SPRITES set */
        screen->ViewPort.Modes = adjModes | SPRITES;
    }
    
    /* Allocate and initialize RasInfo for the ViewPort.
     * This is required for double-buffering and other ViewPort operations.
     * Without a valid RasInfo, code like screen->ViewPort.RasInfo->BitMap = xxx
     * would write to address 4 (NULL + 4) and corrupt SysBase!
     */
    struct RasInfo *rasinfo = (struct RasInfo *)AllocMem(sizeof(struct RasInfo), MEMF_PUBLIC | MEMF_CLEAR);
    if (rasinfo)
    {
        rasinfo->Next = NULL;
        rasinfo->BitMap = &screen->BitMap;
        rasinfo->RxOffset = 0;
        rasinfo->RyOffset = 0;
    }
    screen->ViewPort.RasInfo = rasinfo;

    /* Allocate and initialize ColorMap for the ViewPort.
     * This is required for GetRGB4(), SetRGB4(), and other color operations.
     * The number of entries is 2^depth (e.g., 4 for 2-bit depth, 32 for 5-bit depth).
     */
    /* AmigaOS 3.1: at least 32 entries (the sprite colours 16-31 included),
     * whatever the depth (tests/probes/intuition/screenpens) */
    ULONG num_colors = 1UL << depth;
    if (num_colors < 32)
        num_colors = 32;
    screen->ViewPort.ColorMap = GetColorMap(num_colors);
    if (screen->ViewPort.ColorMap)
    {
        /* attached to the screen ViewPort, as by VTAG_ATTACH_CM_SET:
         * VideoControl() changes then happen immediately (reference) */
        screen->ViewPort.ColorMap->cm_vp = &screen->ViewPort;
        /* RTG: pens of the screen bitmap (and its friends) use these colours */
        if (lxa_rtg_is(&screen->BitMap))
        {
            if (own && LXA_RTG_EXTL(&screen->BitMap, LXA_RTG_EXT_OWNCM))
                lxa_rtg_keep_colors(&screen->BitMap, NULL);
            LXA_RTG_EXTL(&screen->BitMap, LXA_RTG_EXT_CMAP) = (ULONG)screen->ViewPort.ColorMap;
            graphics_rtg_call(RTG_OP_SET_SCREEN_CM, (ULONG)screen->ViewPort.ColorMap, 0, 0, 0);
        }
    }
    if (screen->ViewPort.ColorMap)
    {
        /* AmigaOS 3.1 reference: GetVPModeID() of a screen is the mode the
         * application asked for, without a monitor ID unless it asked for one
         * (Workbench and a ViewModes HIRES screen: 0x8000; SA_DisplayID
         * overrides this in OpenScreenTagList()). */
        {
            ULONG modeKey = screen->ViewPort.Modes &
                            (HIRES | SUPERHIRES | LACE | HAM | EXTRA_HALFBRITE);
            screen->ViewPort.ColorMap->VPModeID = modeKey;
        }
        /* The palette: the ColorMap's defaults with the preferences colours
         * (AmigaOS 3.1 reference: gallery-prefs-*).  The screen is not
         * linked into IntuitionBase yet, so the host palette is set
         * directly. */
        {
            ULONG c, rgb[3];

            _intuition_apply_pref_colors(screen, g_opening_workbench_screen || g_screen_full_palette);
            for (c = 0; c < num_colors && c < 256; c++)
            {
                GetRGB32(screen->ViewPort.ColorMap, c, 1, rgb);
                emucall3(EMU_CALL_GFX_SET_COLOR, display_handle, c,
                         ((rgb[0] >> 8) & 0xff0000) | ((rgb[1] >> 16) & 0xff00) | (rgb[2] >> 24));
            }
        }
        _intuition_update_display_clip(screen);
    }

    /* The screen font: NewScreen.Font / SA_Font, else the Workbench and
     * SA_SysFont 1 screens get the screen font of the preferences and all
     * others the system default font GfxBase->DefaultFont (AmigaOS 3.1
     * reference: gallery-prefs-fontpal). */
    {
        struct TextAttr *ta = NULL;
        struct TextFont *deffont = NULL;

        if (newScreen->Font)
        {
            ta = newScreen->Font;
        }
        else
        {
            struct LXAIntuitionBase *ibase = (struct LXAIntuitionBase *)IntuitionBase;

            if (g_opening_workbench_screen || g_screen_sysfont == 1)
                deffont = ibase->ScreenFont;
            else
                deffont = GfxBase->DefaultFont;
            ta = &LXA_SCREEN_PRIV(screen)->font;
            if (deffont)
            {
                ta->ta_Name = (STRPTR)deffont->tf_Message.mn_Node.ln_Name;
                ta->ta_YSize = deffont->tf_YSize;
                ta->ta_Style = deffont->tf_Style;
                ta->ta_Flags = deffont->tf_Flags;
            }
            else
            {
                ta->ta_Name = (STRPTR)"topaz.font";
                ta->ta_YSize = 8;
            }
        }
        screen->Font = ta;
    }

    /* Bar height: font height + 2 (AmigaOS 3.1 reference: 10 for topaz 8,
     * 13 for topaz 11) */
    screen->BarHeight = ((screen->Font && screen->Font->ta_YSize > 0)
                         ? screen->Font->ta_YSize : 8) + 2;
    screen->BarVBorder = 1;
    /* AmigaOS 3.1 reference: 5 on hires screens, 2 on lores screens */
    screen->BarHBorder = (screen->ViewPort.Modes & (HIRES | SUPERHIRES)) ? 5 : 2;
    /* AmigaOS 3.1 reference: WBorTop is the border above the window title
     * (the title bar height is WBorTop + font height + 1), MenuHBorder 4 and
     * MenuVBorder 2 on hires, 4 on lores screens. */
    screen->WBorTop = 2;
    screen->MenuHBorder = 4;
    screen->MenuVBorder = (screen->BarHBorder == 5) ? 2 : 4;
    if (screen->BarHBorder == 5)
        screen->Flags |= SCREENHIRES;
    /* a Picasso96 screen: ViewPort.Modes is the low word of the mode ID
     * with SPRITES (reference: probe rtg/p96screen) */
    if (rtg_fmt)
        screen->ViewPort.Modes = (UWORD)((g_screen_display_id - 1) & 0xffff) | SPRITES;
    screen->WBorLeft = 4;
    screen->WBorRight = 4;
    screen->WBorBottom = 2;


    /* Clear the screen to color 0 */
    if (!own)
        SetRast(&screen->RastPort, 0);

    /* Open the screen font and set it on the screen's RastPort.
     * On real Amiga, OpenScreen always sets screen->RastPort.Font to an
     * opened TextFont. Apps like PPaint check RastPort.Font != NULL as a
     * screen validity check and exit if it is NULL. */
    {
        struct TextFont *screenFont = NULL;
        if (screen->Font)
        {
            screenFont = OpenFont(screen->Font);
        }
        if (!screenFont)
        {
            /* Fall back to topaz.font if no font specified or open failed */
            struct TextAttr ta;
            ta.ta_Name  = (STRPTR)"topaz.font";
            ta.ta_YSize = 8;
            ta.ta_Style = 0;
            ta.ta_Flags = 0;
            screenFont = OpenFont(&ta);
        }
        if (screenFont)
        {
            SetFont(&screen->RastPort, screenFont);
        }
        LXA_SCREEN_PRIV(screen)->opened[0] = screenFont;
    }


    /* Initialize Layer_Info for this screen */
    InitLayers(&screen->LayerInfo);
    screen->LayerInfo.top_layer = NULL;

    /*
     * Create the BarLayer — a LAYERSIMPLE|LAYERBACKDROP layer that spans
     * the full screen width and covers the title bar area (0..BarHeight).
     * Real AmigaOS always creates this; applications (e.g. PPaint) read
     * screen->BarLayer->rp to obtain a RastPort for the screen bar area.
     * Without it, BarLayer is NULL and dereferencing ->rp reads garbage
     * from the exception vector table at address 0x0C.
     */
    if (LayersBase)
    {
        screen->BarLayer = CreateUpfrontHookLayer(
            &screen->LayerInfo,
            &screen->BitMap,
            0,                            /* x0 */
            0,                            /* y0 */
            screen->Width - 1,            /* x1 */
            screen->BarHeight,            /* y1 (inclusive) */
            LAYERSIMPLE | LAYERBACKDROP,  /* flags */
            LAYERS_NOBACKFILL,            /* backfill hook */
            NULL);                        /* shape hook */

        if (screen->BarLayer)
        {
            /* Set the screen's font on the BarLayer RastPort so that
             * apps reading BarLayer->rp->Font get the correct font. */
            if (screen->Font)
            {
                struct TextFont *tf = OpenFont(screen->Font);
                if (tf)
                {
                    SetFont(screen->BarLayer->rp, tf);
                }
                LXA_SCREEN_PRIV(screen)->opened[1] = tf;
            }
        }
    }

    /* Link screen into IntuitionBase screen list: at the front, or behind
     * all others (probe intuition/screendrag) */
    {
        struct Screen **link = &IntuitionBase->FirstScreen;

        Forbid();
        if (newScreen->Type & SCREENBEHIND)
            while (*link)
                link = &(*link)->NextScreen;
        screen->NextScreen = *link;
        *link = screen;
        Permit();
    }
    if (newScreen->Type & SCREENBEHIND)
        screen->ViewPort.DHeight = 0;       /* until it is first shown */
    _intuition_update_hidden(IntuitionBase);
    /* ... and its ViewPort into Intuition's View (ViewAddress()): newest
     * screen first, the order does not follow depth arrangement (AmigaOS
     * 3.1, probe intuition/viewaddress; Fish EOMS reads ViewPort->ColorMap) */
    Forbid();
    screen->ViewPort.Next = IntuitionBase->ViewLord.ViewPort;
    IntuitionBase->ViewLord.ViewPort = &screen->ViewPort;
    Permit();
    _intuition_register_pubscreen(IntuitionBase, screen);
    {
        struct PubScreenNode *pub = _intuition_find_pubscreen_by_screen(
            (struct LXAIntuitionBase *)IntuitionBase, screen);
        if (pub)
            ((struct LXAPubScreenNode *)pub)->default_font = newScreen->Font ? FALSE : TRUE;
    }

    _create_screen_sys_gadgets(screen);

    /* OpenScreenTagList() and OpenWorkBench() do this once the screen has
     * its pens and flags */
    if (!g_screen_from_tags && !g_opening_workbench_screen)
        _intuition_screen_ready(screen, 0);

    if ((screen->Flags & SHOWTITLE) && !(screen->Flags & SCREENQUIET))
        _render_screen_title_bar(screen);

    DPRINTF(LOG_DEBUG, "[ROM] OpenScreen: IntuitionBase=0x%08lx, FirstScreen set to 0x%08lx\n",
            (ULONG)IntuitionBase, (ULONG)screen);
    
    /* If this is the first screen, make it the active screen */
    if (!IntuitionBase->ActiveScreen)
    {
        IntuitionBase->ActiveScreen = screen;
    }

    DPRINTF (LOG_DEBUG, "_intuition: OpenScreen() -> 0x%08lx, display_handle=0x%08lx\n",
             (ULONG)screen, display_handle);

    return screen;
}

APTR _intuition_NewObjectA ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                             register struct IClass * classPtr __asm("a0"),
                             register CONST_STRPTR classID __asm("a1"),
                             register const struct TagItem * tagList __asm("a2"));
VOID _intuition_DisposeObject ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                register APTR object __asm("a0"));
static void _render_window_user_gadgets(struct Window *window);

/*
 * Window chrome (Phase 223).
 *
 * Geometry, gadget structures and pixels follow real AmigaOS 3.1
 * (tests/scenarios/gallery-chrome.yaml):
 *  - the title bar is WBorTop + font height + 1 high;
 *  - system gadgets are sysiclass images in GTYP_SYSGADGET|GTYP_CUSTOMGADGET
 *    gadgets that come first in the gadget list, in the order depth, zoom,
 *    sizing, close, drag bar;
 *  - a sizeable window with a depth gadget always gets a zoom gadget;
 *  - the sizing gadget widens the right border unless WFLG_SIZEBBOTTOM is set
 *    alone;
 *  - the active window fills its border with FILLPEN, the title in
 *    FILLTEXTPEN; inactive windows use BACKGROUNDPEN/TEXTPEN.
 */

static const UWORD *_intuition_screen_pens(struct Screen *screen)
{
    struct PubScreenNode *pub = _intuition_find_pubscreen_by_screen(
        (struct LXAIntuitionBase *)IntuitionBase, screen);

    if (pub)
        return ((struct LXAPubScreenNode *)pub)->pens;
    return lxa_default_pens();
}

/* dri_Resolution.X of a screen, noted when it was opened: programs overwrite
 * Screen.Flags, SCREENHIRES with them (probe intuition/scrflags) */
static UWORD _screen_resolution_x(const struct Screen *screen, const struct PubScreenNode *pub)
{
    if (pub)
        return ((const struct LXAPubScreenNode *)pub)->drawInfo.dri_Resolution.X;
    return (screen->Flags & SCREENHIRES) ? 22 : 44;
}

/* the system imagery of a screen: SYSISIZE_* by resolution, plus
 * LXA_SYSI_TWOCOL with two colours or LXA_SYSI_OLDLOOK on an old-look screen
 * (a DrawInfo without DRIF_NEWLOOK, e.g. a custom screen opened without
 * SA_Pens) */
static UWORD _screen_sysi_size(struct Screen *screen)
{
    struct PubScreenNode *pub = screen ? _intuition_find_pubscreen_by_screen(
        (struct LXAIntuitionBase *)IntuitionBase, screen) : NULL;
    UWORD size = (screen && _screen_resolution_x(screen, pub) > 22) ? SYSISIZE_LOWRES : SYSISIZE_MEDRES;

    if (screen && screen->BitMap.Depth == 1)
        size |= LXA_SYSI_TWOCOL;
    else if (pub && !(((struct LXAPubScreenNode *)pub)->drawInfo.dri_Flags & DRIF_NEWLOOK))
        size |= LXA_SYSI_OLDLOOK;
    return size;
}

/* the same for the places of the gadgets in a window and its border.  AmigaOS 3.1
 * does look at the flag there, so that the images of a program that has cleared it
 * hang over the edge (Asm-Pro's window for commands; probe intuition/scrflags) */
static UWORD _screen_place_size(struct Screen *screen)
{
    UWORD size = _screen_sysi_size(screen) & LXA_SYSI_LOOK;

    return size | ((screen && !(screen->Flags & SCREENHIRES)) ? SYSISIZE_LOWRES : SYSISIZE_MEDRES);
}

static WORD _screen_font_height(struct Screen *screen)
{
    return (screen && screen->Font && screen->Font->ta_YSize > 0) ? screen->Font->ta_YSize : 8;
}

static BOOL _window_has_title_bar(ULONG flags, const UBYTE *title)
{
    return title != NULL ||
           (flags & (WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_HASZOOM)) != 0;
}

/* AmigaOS 3.1: a sizeable window with a depth gadget always gets a zoom gadget; a
 * backdrop window has no system gadgets but the close gadget, whatever was asked for,
 * and no title bar for them (probes intuition/barwindow, barbackdrop) */
static ULONG _window_effective_flags(ULONG flags)
{
    if (flags & WFLG_BACKDROP)
        flags &= ~(WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_SIZEGADGET | WFLG_HASZOOM);
    if ((flags & WFLG_SIZEGADGET) && (flags & WFLG_DEPTHGADGET))
        flags |= WFLG_HASZOOM;
    return flags;
}

static void _window_compute_borders(struct Screen *screen, ULONG flags, const UBYTE *title,
                                    WORD *left, WORD *top, WORD *right, WORD *bottom)
{
    WORD l, t, r, b;
    BOOL titlebar = _window_has_title_bar(flags, title);

    if (flags & WFLG_BORDERLESS)
    {
        l = r = b = 0;
        t = titlebar ? _screen_font_height(screen) + 1 : 0;
    }
    else
    {
        l = screen->WBorLeft;
        r = screen->WBorRight;
        b = screen->WBorBottom;
        t = screen->WBorTop + (titlebar ? _screen_font_height(screen) + 1 : 0);
    }

    /* the sizing gadget widens the border, borderless or not (AmigaOS
     * 3.1, probe dos/conwindow: a borderless CON: window has 0/9/18/0) */
    {
        if (flags & WFLG_SIZEGADGET)
        {
            UWORD sw = 18, sh = 10;

            lxa_sysi_dims(SIZEIMAGE, _screen_place_size(screen), &sw, &sh);
            if (flags & WFLG_SIZEBBOTTOM)
            {
                if (b < (WORD)sh)
                    b = sh;
            }
            if ((flags & WFLG_SIZEBRIGHT) || !(flags & WFLG_SIZEBBOTTOM))
            {
                if (r < (WORD)sw)
                    r = sw;
            }
        }
    }
    *left = l;
    *top = t;
    *right = r;
    *bottom = b;
}

/* sysgadgets carry a BOOPSI header with o_Class == NULL, so OCLASS() is
 * valid but never dispatched; the image is a real sysiclass object */
static struct Hook g_sysgadget_hook;

static struct Gadget *_create_sys_gadget(struct Window *window, UWORD systype,
                                         WORD left, WORD top, WORD width, WORD height,
                                         UWORD flags, UWORD activation, LONG which)
{
    UBYTE *mem;
    struct Gadget *gad;

    mem = (UBYTE *)AllocMem(sizeof(struct _Object) + sizeof(struct ExtGadget), MEMF_PUBLIC | MEMF_CLEAR);
    if (!mem)
        return NULL;
    gad = (struct Gadget *)(mem + sizeof(struct _Object));
    /* AmigaOS 3.1: system gadgets are gadget-help capable custom gadgets
     * whose MutualExclude holds their dispatcher hook */
    ((struct ExtGadget *)gad)->MoreFlags = GMORE_GADGETHELP;
    gad->MutualExclude = (ULONG)&g_sysgadget_hook;

    gad->LeftEdge = left;
    gad->TopEdge = top;
    gad->Width = width;
    gad->Height = height;
    gad->Flags = flags;
    gad->Activation = activation;
    gad->GadgetType = GTYP_SYSGADGET | systype | GTYP_CUSTOMGADGET;
    if (window->Flags & WFLG_GIMMEZEROZERO)
        gad->GadgetType |= GTYP_GZZGADGET;
    gad->UserData = (APTR)window;

    if (which >= 0)
    {
        struct TagItem tags[] = {
            { SYSIA_Which, (ULONG)which },
            { SYSIA_Size, _screen_sysi_size(window->WScreen) },
            /* the images follow the title bar's height (probe sysiheight) */
            { IA_Height, (ULONG)height },
            { TAG_DONE, 0 }
        };
        gad->GadgetRender = _intuition_NewObjectA(IntuitionBase, NULL, (CONST_STRPTR)SYSICLASS, tags);
    }
    return gad;
}

static void _free_sys_gadget(struct Gadget *gad)
{
    if (!gad)
        return;
    if (gad->GadgetRender)
        _intuition_DisposeObject(IntuitionBase, gad->GadgetRender);
    FreeMem((UBYTE *)gad - sizeof(struct _Object), sizeof(struct _Object) + sizeof(struct ExtGadget));
}

/* one that _create_sys_gadget() made, also when the program has cleared its type
 * to use it for itself (probe intuition/ownsysgad) */
static NOINLINE BOOL _is_sys_gadget(const struct Gadget *gad)
{
    return gad && (gad->GadgetType & GTYP_GTYPEMASK) == GTYP_CUSTOMGADGET &&
           gad->MutualExclude == (ULONG)&g_sysgadget_hook;
}

/*
 * Create the system gadgets and put them in front of the window's gadget
 * list (AmigaOS 3.1 order: depth, zoom, sizing, close, drag bar).
 */
static void _create_window_sys_gadgets(struct Window *window)
{
    struct Gadget *list[5];
    WORD n = 0, i;
    UWORD size = _screen_sysi_size(window->WScreen), place = _screen_place_size(window->WScreen);
    UWORD dw = 24, zw = 24, sw = 18, sh = 10, cw = 20, h, gh;
    UWORD pdw = 24, pzw = 24, psw = 18, psh = 10;       /* what their places reckon with */
    WORD right_left;
    BOOL borderless = (window->Flags & WFLG_BORDERLESS) != 0;

    lxa_sysi_dims(DEPTHIMAGE, size, &dw, NULL);
    lxa_sysi_dims(ZOOMIMAGE, size, &zw, NULL);
    lxa_sysi_dims(SIZEIMAGE, size, &sw, &sh);
    lxa_sysi_dims(CLOSEIMAGE, size, &cw, NULL);
    lxa_sysi_dims(DEPTHIMAGE, place, &pdw, NULL);
    lxa_sysi_dims(ZOOMIMAGE, place, &pzw, NULL);
    lxa_sysi_dims(SIZEIMAGE, place, &psw, &psh);
    h = window->BorderTop;
    /* a borderless window keeps its system gadgets; depth, zoom and close
     * are as high as on a bordered window, the drag bar spans the
     * (thinner) title bar (AmigaOS 3.1, probe dos/conwindow).  A top
     * border widened around a GACT_TOPBORDER gadget only stretches the
     * drag bar (probe intuition/bordersniff). */
    if (borderless)
        gh = window->WScreen->WBorTop + _screen_font_height(window->WScreen) + 1;
    else
    {
        WORD sbl, sbt, sbr, sbb;

        _window_compute_borders(window->WScreen, window->Flags, window->Title, &sbl, &sbt, &sbr, &sbb);
        gh = (sbt < h) ? sbt : h;
    }

    if (window->Flags & WFLG_DEPTHGADGET)
    {
        list[n] = _create_sys_gadget(window, GTYP_WDEPTH, -(WORD)(pdw - 2), 0, dw, gh,
                                     GFLG_EXTENDED | GFLG_RELRIGHT | GFLG_GADGIMAGE,
                                     GACT_BORDERSNIFF | GACT_RELVERIFY, DEPTHIMAGE);
        if (list[n]) n++;
    }
    if (window->Flags & WFLG_HASZOOM)
    {
        /* beside the depth gadget's place, also without one (AmigaOS 3.1, probe
         * intuition/barwindow) */
        right_left = -(WORD)(pdw - 2) - (WORD)(pzw - 1);
        list[n] = _create_sys_gadget(window, GTYP_WZOOM, right_left, 0, zw, gh,
                                     GFLG_EXTENDED | GFLG_RELRIGHT | GFLG_GADGIMAGE,
                                     GACT_BORDERSNIFF | GACT_RELVERIFY, ZOOMIMAGE);
        if (list[n]) n++;
    }
    if (window->Flags & WFLG_SIZEGADGET)
    {
        list[n] = _create_sys_gadget(window, GTYP_SIZING, -(WORD)(psw - 1), -(WORD)(psh - 1), sw, sh,
                                     GFLG_EXTENDED | GFLG_RELRIGHT | GFLG_RELBOTTOM | GFLG_GADGIMAGE,
                                     GACT_BORDERSNIFF | GACT_RELVERIFY, SIZEIMAGE);
        if (list[n]) n++;
    }
    if (window->Flags & WFLG_CLOSEGADGET)
    {
        list[n] = _create_sys_gadget(window, GTYP_CLOSE, 0, 0, cw, gh,
                                     GFLG_EXTENDED | GFLG_GADGIMAGE,
                                     GACT_BORDERSNIFF | GACT_RELVERIFY, CLOSEIMAGE);
        if (list[n]) n++;
    }
    if (_window_has_title_bar(window->Flags, window->Title) || (window->Flags & WFLG_DRAGBAR))
    {
        if (window->Flags & WFLG_DRAGBAR)
        {
            list[n] = _create_sys_gadget(window, GTYP_WDRAGGING, 0, 0, 0, h - 1,
                                         GFLG_EXTENDED | GFLG_RELWIDTH | GFLG_GADGIMAGE,
                                         GACT_BORDERSNIFF, -1);
            if (list[n]) n++;
        }
    }

    for (i = n - 1; i >= 0; i--)
    {
        list[i]->NextGadget = window->FirstGadget;
        window->FirstGadget = list[i];
    }
}

/* The screen's depth and drag gadgets (AmigaOS 3.1: Screen->FirstGadget) */
static void _create_screen_sys_gadgets(struct Screen *screen)
{
    UBYTE *mem;
    struct Gadget *depth, *drag;
    UWORD dw = 24, size = _screen_sysi_size(screen);
    WORD h = screen->BarHeight + 1;

    lxa_sysi_dims(DEPTHIMAGE, size, &dw, NULL);
    mem = (UBYTE *)AllocMem(2 * (sizeof(struct _Object) + sizeof(struct ExtGadget)), MEMF_PUBLIC | MEMF_CLEAR);
    if (!mem)
        return;
    depth = (struct Gadget *)(mem + sizeof(struct _Object));
    drag = (struct Gadget *)(mem + 2 * sizeof(struct _Object) + sizeof(struct ExtGadget));

    depth->LeftEdge = -(WORD)(dw - 2);
    depth->Width = dw - 1;
    depth->Height = h;
    depth->Flags = GFLG_EXTENDED | GFLG_RELRIGHT | GFLG_GADGIMAGE;
    depth->Activation = GACT_RELVERIFY;
    depth->GadgetType = GTYP_SYSGADGET | GTYP_SCRGADGET | GTYP_SDEPTH | GTYP_CUSTOMGADGET;
    if (!(screen->Flags & SCREENQUIET))
    {
        struct TagItem tags[] = {
            { SYSIA_Which, DEPTHIMAGE },
            { SYSIA_Size, size },
            { IA_Height, (ULONG)h },
            { TAG_DONE, 0 }
        };
        depth->GadgetRender = _intuition_NewObjectA(IntuitionBase, NULL, (CONST_STRPTR)SYSICLASS, tags);
    }
    drag->Height = h;
    drag->Flags = GFLG_EXTENDED | GFLG_RELWIDTH | GFLG_GADGIMAGE;
    drag->GadgetType = GTYP_SYSGADGET | GTYP_SCRGADGET | GTYP_SDRAGGING | GTYP_CUSTOMGADGET;
    ((struct ExtGadget *)depth)->MoreFlags = GMORE_GADGETHELP;
    ((struct ExtGadget *)drag)->MoreFlags = GMORE_GADGETHELP;
    depth->MutualExclude = (ULONG)&g_sysgadget_hook;
    drag->MutualExclude = (ULONG)&g_sysgadget_hook;
    depth->UserData = (APTR)screen;
    drag->UserData = (APTR)screen;
    depth->NextGadget = drag;
    drag->NextGadget = screen->FirstGadget;
    screen->FirstGadget = depth;
}

static void _free_screen_sys_gadgets(struct Screen *screen)
{
    struct Gadget *depth = screen->FirstGadget;

    if (!depth || !(depth->GadgetType & GTYP_SCRGADGET) ||
        (depth->GadgetType & GTYP_SYSTYPEMASK) != GTYP_SDEPTH || depth->UserData != (APTR)screen)
        return;
    screen->FirstGadget = depth->NextGadget ? depth->NextGadget->NextGadget : NULL;
    if (depth->GadgetRender)
        _intuition_DisposeObject(IntuitionBase, depth->GadgetRender);
    FreeMem((UBYTE *)depth - sizeof(struct _Object), 2 * (sizeof(struct _Object) + sizeof(struct ExtGadget)));
}

/* free the system gadgets (they are always the first gadgets of the list) */
static void _free_window_sys_gadgets(struct Window *window)
{
    struct Gadget **pp = &window->FirstGadget;

    while (*pp)
    {
        struct Gadget *gad = *pp;
        if (_is_sys_gadget(gad))
        {
            *pp = gad->NextGadget;
            _free_sys_gadget(gad);
        }
        else
            pp = &gad->NextGadget;
    }
}

static ULONG _window_image_state(struct Window *window, struct Gadget *gad)
{
    BOOL active = (window->Flags & WFLG_WINDOWACTIVE) != 0;

    if (gad && (gad->Flags & GFLG_SELECTED))
        return active ? IDS_SELECTED : IDS_INACTIVESELECTED;
    return active ? IDS_NORMAL : IDS_INACTIVENORMAL;
}

/*
 * Intuition draws frames and gadgets with a RastPort of its own, in the screen's
 * font: whatever draw mode, pattern, mask, pens or font the program left in the
 * window's RastPorts neither shows nor changes (AmigaOS 3.1, probes
 * intuition/drawattrs and gadgetrport).
 */
static void _own_rastport(struct RastPort *own, const struct RastPort *rp, struct TextFont *font)
{
    InitRastPort(own);
    own->Layer = rp->Layer;
    own->BitMap = rp->BitMap;
    if (font)
        SetFont(own, font);
    SetAPen(own, 1);
    SetDrMd(own, JAM1);
}

static void _render_sys_gadget(struct Window *window, struct Gadget *gad)
{
    struct RastPort *rp, own;
    LONG x, y, w, h;
    struct Image *im;

    if (!window || !gad || !gad->GadgetRender)
        return;
    rp = window->BorderRPort ? window->BorderRPort : window->RPort;
    if (!rp)
        return;
    _own_rastport(&own, rp, window->IFont);
    rp = &own;
    im = (struct Image *)gad->GadgetRender;
    _calculate_gadget_box(window, NULL, gad, &x, &y, &w, &h);
    {
        /* the screen's pens (preferences pens on the Workbench, Phase 236) */
        struct DrawInfo dri;

        memset(&dri, 0, sizeof(dri));
        dri.dri_Version = 2;
        dri.dri_NumPens = NUMDRIPENS;
        dri.dri_Pens = (UWORD *)_intuition_screen_pens(window->WScreen);
        dri.dri_Font = window->WScreen ? _screen_font(window->WScreen) : NULL;
        dri.dri_Depth = window->WScreen ? window->WScreen->BitMap.Depth : 2;
        {
            /* old-look screens: the old-look images (LXA_SYSI_OLDLOOK, see
             * _screen_sysi_size()) in the screen's pre-V36 pens */
            dri.dri_Flags = (_screen_sysi_size(window->WScreen) & LXA_SYSI_LOOK) ? 0 : DRIF_NEWLOOK;
            _intuition_DrawImageState(IntuitionBase, rp, im, (WORD)x, (WORD)y,
                                      _window_image_state(window, gad), &dri);
        }
    }
}

/* The layer in which the frame and the program's gadgets are, drawn without the
 * program's clip region (AmigaOS 3.1, probe intuition/drawattrs); NULL for a
 * GimmeZeroZero window, whose gadgets are in two (one lock at a time, see
 * lxa_locks.c): there each gadget does it for itself. */
static struct Layer *_plain_layer(struct Window *window)
{
    return window->BorderRPort || !window->RPort ? NULL : window->RPort->Layer;
}

static void _render_window_user_gadgets_ex(struct Window *window, UBYTE which);
static void _render_gadget_range_reverse(struct Window *window, struct Requester *req, struct Gadget *first,
                                         WORD n, UBYTE which, BOOL sys_too);

static void _render_window_frame(struct Window *window)
{
    _render_window_frame_ex(window, LXA_GADGETS_ALL);
}

/* the columns of the title bar between the gadgets, where the title is */
static void _title_bar_space(struct Window *window, WORD *left, WORD *right)
{
    struct Gadget *gad;
    WORD title_left = 1, title_right = window->Width - 2;

    /* between the close gadget and the leftmost gadget on the right */
    for (gad = window->FirstGadget; gad; gad = gad->NextGadget)
    {
        LONG gx, gy, gw, gh;
        UWORD st;

        if (!_is_sys_gadget(gad))
            continue;
        st = gad->GadgetType & GTYP_SYSTYPEMASK;
        _calculate_gadget_box(window, NULL, gad, &gx, &gy, &gw, &gh);
        if (st == GTYP_CLOSE)
            title_left = gx + gw;
        else if (st == GTYP_WDEPTH || st == GTYP_WZOOM)
        {
            if (gx - 2 < title_right)
                title_right = gx - 2;
        }
    }
    *left = title_left;
    *right = title_right;
}

/*
 * Draw the title with rp, a RastPort of Intuition's.  again: a new one over the
 * old one, whose place is cleared as wide as it was drawn (AmigaOS 3.1, probe
 * intuition/gadredraw; the old string may be gone).
 */
static void _draw_window_title(struct Window *window, struct RastPort *rp, WORD title_left, WORD title_right,
                               BOOL again)
{
    struct LXAWindowState *state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, window);
    const UWORD *pens = _intuition_screen_pens(window->WScreen);
    BOOL active = (window->Flags & WFLG_WINDOWACTIVE) != 0;
    /* 3.1 reference: the title starts 10 px right of the close
     * gadget (1 px on lores screens; probe intuition/wintitle) and
     * keeps 2 px clear of the separator (gallery-chrome) */
    WORD gap = ((_screen_sysi_size(window->WScreen) & ~LXA_SYSI_LOOK) == SYSISIZE_LOWRES) ? 1 : 10;
    WORD tx = (title_left > 1) ? title_left + gap : 4;
    WORD avail = title_right - tx - 1;
    WORD fit = 0, pixels = 0;

    if (window->BorderTop <= 0)
        return;
    if (window->Title && avail > 0)
        fit = lxa_text_fit(rp, (STRPTR)window->Title, strlen((const char *)window->Title), avail);
    if (fit > 0)
        pixels = TextLength(rp, (STRPTR)window->Title, fit);
    if (again)
    {
        WORD clear = state ? state->title_width : avail;

        if (clear < pixels)
            clear = pixels;
        if (clear > avail)
            clear = avail;
        if (clear > 0 && window->BorderTop > 2)
        {
            SetAPen(rp, active ? pens[FILLPEN] : pens[BACKGROUNDPEN]);
            SetDrMd(rp, JAM2);
            RectFill(rp, tx, 1, tx + clear - 1,
                     rp->TxHeight < window->BorderTop - 2 ? rp->TxHeight : window->BorderTop - 2);
        }
    }
    if (state)
        state->title_width = pixels;
    if (fit > 0)
    {
        SetAPen(rp, active ? pens[FILLTEXTPEN] : pens[TEXTPEN]);
        SetDrMd(rp, JAM1);
        Move(rp, tx, 1 + rp->TxBaseline);
        Text(rp, (STRPTR)window->Title, fit);
    }
}

/* the title only, and the gadgets in the title bar */
static void _render_window_title(struct Window *window)
{
    struct RastPort *rp = window->BorderRPort ? window->BorderRPort : window->RPort;
    struct Layer *layer = _plain_layer(window);
    struct LxaUnclip clip;
    WORD left, right;

    if (!rp)
        return;
    lxa_clip_off(layer, &clip);
    {
        struct RastPort own;

        _own_rastport(&own, rp, window->IFont);
        _title_bar_space(window, &left, &right);
        _draw_window_title(window, &own, left, right, TRUE);
    }
    _render_window_user_gadgets_ex(window, LXA_GADGETS_TOP);
    lxa_clip_on(layer, &clip);
}

static void _render_window_frame_ex(struct Window *window, UBYTE what)
{
    struct RastPort *rp, own;
    const UWORD *pens;
    BOOL active;
    WORD W, H, bl, bt, br, bb;
    WORD title_left, title_right;
    UWORD fill;
    struct LxaGtDraw pass;
    struct Layer *layer;
    struct LxaUnclip clip;

    if (!window || (!window->RPort && !window->BorderRPort))
        return;
    layer = _plain_layer(window);
    lxa_clip_off(layer, &clip);
    _own_rastport(&own, window->BorderRPort ? window->BorderRPort : window->RPort, window->IFont);
    rp = &own;
    pens = _intuition_screen_pens(window->WScreen);
    active = (window->Flags & WFLG_WINDOWACTIVE) != 0;
    fill = active ? pens[FILLPEN] : pens[BACKGROUNDPEN];
    W = window->Width;
    H = window->Height;
    bl = window->BorderLeft;
    bt = window->BorderTop;
    br = window->BorderRight;
    bb = window->BorderBottom;

    _title_bar_space(window, &title_left, &title_right);

    if (!(window->Flags & WFLG_BORDERLESS))
    {
        /* border fill */
        SetAPen(rp, fill);
        if (bt > 2)
            RectFill(rp, title_left, 1, W - 2, bt - 2);     /* (a place without a gadget, too) */
        if (bl > 2)
            RectFill(rp, 1, 1, bl - 2, H - 2);
        if (br > 2)
            RectFill(rp, W - br + 1, bt > 0 ? bt - 1 : 1, W - 2, H - 2);
        if (bb > 2)
            RectFill(rp, 1, H - bb + 1, W - 2, H - 2);

        /* inner edge around the contents: shadow top/left, shine right/bottom */
        if (bt > 0 && bl > 0)
        {
            SetAPen(rp, pens[SHADOWPEN]);
            RectFill(rp, bl - 1, bt - 1, W - br, bt - 1);
            RectFill(rp, bl - 1, bt - 1, bl - 1, H - bb);
        }

        /* separator left of the right title bar gadgets */
        if (title_right < W - 2 && bt > 2)
        {
            SetAPen(rp, pens[SHADOWPEN]);
            RectFill(rp, title_right + 1, 1, title_right + 1, bt - 2);
        }
    }

    _draw_window_title(window, rp, title_left, title_right, FALSE);

    /* the first gadget ends up on top, so the program's lie below the system
     * gadgets they overlap (AmigaOS 3.1, probe intuition/gadgetorder) */
    _gadtools_PassBegin(&pass);
    _render_gadget_range_reverse(window, NULL, window->FirstGadget, -1, what, TRUE);
    _gadtools_DrawEnd(&pass);

    /* the outer edge lies above the gadgets, too (AmigaOS 3.1, probe
     * intuition/edgegad): shine top/left, shadow right/bottom */
    if (!(window->Flags & WFLG_BORDERLESS))
    {
        SetAPen(rp, pens[SHINEPEN]);
        RectFill(rp, 0, 0, W - 1, 0);
        RectFill(rp, 0, 0, 0, H - 1);
        SetAPen(rp, pens[SHADOWPEN]);
        RectFill(rp, W - 1, 1, W - 1, H - 1);
        RectFill(rp, 1, H - 1, W - 1, H - 1);
    }

    /* the shine at the right and below the contents lies above the gadgets: it
     * covers the edges of the size gadget (AmigaOS 3.1, probe intuition/sizecorner) */
    if (!(window->Flags & WFLG_BORDERLESS) && bt > 0 && bl > 0)
    {
        SetAPen(rp, pens[SHINEPEN]);
        RectFill(rp, W - br, bt, W - br, H - bb);
        RectFill(rp, bl, H - bb, W - br, H - bb);
    }
    lxa_clip_on(layer, &clip);
}

/*
 * Render n gadgets starting at first (0 or -1: all), last one first: AmigaOS
 * 3.1 draws a gadget list back to front, so the first gadget ends up on top
 * (tests/probes/intuition/gadinfo).  which: LXA_GADGETS_...; sys_too:
 * all system gadgets are drawn as well.
 */
static BOOL _gadget_is_one_of(const struct Gadget *gad, UBYTE which)
{
    if (which == LXA_GADGETS_ALL)
        return TRUE;
    return ((which & LXA_GADGETS_BORDER) && (gad->GadgetType & GTYP_GZZGADGET)) ||
           ((which & LXA_GADGETS_BORDER) && _gadget_in_border(gad)) ||
           ((which & LXA_GADGETS_TOP) && (gad->Activation & GACT_TOPBORDER));
}

static void _render_gadget_range_reverse(struct Window *window, struct Requester *req,
                                         struct Gadget *first, WORD n,
                                         UBYTE which, BOOL sys_too)
{
    WORD count = 0, i, k;
    struct Gadget *gad;

    for (gad = first; gad && (n <= 0 || count < n); gad = gad->NextGadget)
        count++;
    for (i = count - 1; i >= 0; i--)
    {
        gad = first;
        for (k = 0; k < i; k++)
            gad = gad->NextGadget;
        if ((gad->GadgetType & GTYP_SYSGADGET) || _is_sys_gadget(gad) ? !sys_too : !_gadget_is_one_of(gad, which))
            continue;
        _render_gadget(window, req, gad);
    }
}

static void _render_window_user_gadgets_ex(struct Window *window, UBYTE which)
{
    struct LxaGtDraw pass;

    if (!window)
        return;

    _gadtools_PassBegin(&pass);
    _render_gadget_range_reverse(window, NULL, window->FirstGadget, -1, which, FALSE);
    _gadtools_DrawEnd(&pass);
}

static void _render_window_user_gadgets(struct Window *window)
{
    _render_window_user_gadgets_ex(window, LXA_GADGETS_ALL);
}

/* Phase 147a: Decide whether a window should get its own native host SDL
 * window, or render into its screen's bitmap.
 *
 *  - rootless mode + window opens on Workbench screen: native host (no host
 *    window for the WB screen itself, each window is its own X11 window).
 *  - rootless mode + window opens on a custom screen: NO native host (the
 *    custom screen owns one host window; the child window renders inside).
 *  - non-rootless mode: NO native host (everything renders into the screen
 *    host window).
 */
static BOOL _window_uses_native_host(struct Screen *screen, BOOL rootless_mode)
{
    if (!rootless_mode || !screen)
        return FALSE;
    return _intuition_screen_is_wb(screen);
}

/* WA_AutoAdjust: move the window into the screen and cut it to its size (probe
 * intuition/winfit) */
static void _fit_window(struct NewWindow *nw, const struct Screen *screen)
{
    /* a size of 0 or less crashes AmigaOS 3.1 */
    if (nw->Width <= 0)
        nw->Width = screen->Width - nw->LeftEdge;
    if (nw->Height <= 0)
        nw->Height = screen->Height - nw->TopEdge;
    if (nw->Width <= 0 || nw->Width > screen->Width)
        nw->Width = screen->Width;
    if (nw->Height <= 0 || nw->Height > screen->Height)
        nw->Height = screen->Height;
    if (nw->LeftEdge > screen->Width - nw->Width)
        nw->LeftEdge = screen->Width - nw->Width;
    if (nw->TopEdge > screen->Height - nw->Height)
        nw->TopEdge = screen->Height - nw->Height;
    if (nw->LeftEdge < 0)
        nw->LeftEdge = 0;
    if (nw->TopEdge < 0)
        nw->TopEdge = 0;
}

struct Window * _intuition_OpenWindow ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register const struct NewWindow * newWindow __asm("a0"))
{
    LXA_UNIMPLEMENTED("intuition", "OpenWindow", "partial: title bar height ignores screen font height (Phase 256)");

    struct Window *window;
    struct Screen *screen;
    struct Layer *border_layer = NULL;
    struct Layer *content_layer = NULL;
    WORD width, height;
    ULONG rootless_mode;
    UWORD turn;

    DPRINTF (LOG_DEBUG, "_intuition: OpenWindow() newWindow=0x%08lx\n", (ULONG)newWindow);

    if (!newWindow)
    {
        LPRINTF (LOG_ERROR, "_intuition: OpenWindow() called with NULL newWindow\n");
        return NULL;
    }
    if (g_verify_stage == VERIFY_DM_UP)     /* (probe intuition/menuheld) */
        _frame_over();
    else
        _request_wait(NULL);

    if ((newWindow->Flags & WFLG_NW_EXTENDED) != 0)
    {
        const struct ExtNewWindow *ext_new_window = (const struct ExtNewWindow *)newWindow;
        const struct TagItem *extension = ext_new_window->Extension;

        if (extension != NULL && (((ULONG)extension & 1) == 0) && TypeOfMem((APTR)extension) != 0)
            return _intuition_OpenWindowTagList(IntuitionBase,
                                                newWindow,
                                                extension);

        if (extension != NULL)
        {
            LPRINTF(LOG_WARNING,
                    "_intuition: OpenWindow() ignoring invalid NW_EXTENDED taglist 0x%08lx\n",
                    (ULONG)extension);
        }
    }

    /* Debug dump of NewWindow structure for KP2 investigation */
    DPRINTF (LOG_DEBUG, "_intuition: OpenWindow() NewWindow dump:\n");
    U_hexdump(LOG_DEBUG, (void *)newWindow, 48);
    DPRINTF (LOG_DEBUG, "  LeftEdge=%d TopEdge=%d Width=%d Height=%d\n",
             (int)newWindow->LeftEdge, (int)newWindow->TopEdge,
             (int)newWindow->Width, (int)newWindow->Height);
    DPRINTF (LOG_DEBUG, "  DetailPen=%d BlockPen=%d\n",
             (int)newWindow->DetailPen, (int)newWindow->BlockPen);
    DPRINTF (LOG_DEBUG, "  IDCMPFlags=0x%08lx Flags=0x%08lx\n",
             (ULONG)newWindow->IDCMPFlags, (ULONG)newWindow->Flags);
    DPRINTF (LOG_DEBUG, "  FirstGadget=0x%08lx CheckMark=0x%08lx\n",
             (ULONG)newWindow->FirstGadget, (ULONG)newWindow->CheckMark);
    DPRINTF (LOG_DEBUG, "  Title=0x%08lx Screen=0x%08lx BitMap=0x%08lx\n",
             (ULONG)newWindow->Title, (ULONG)newWindow->Screen, (ULONG)newWindow->BitMap);
    DPRINTF (LOG_DEBUG, "  MinWidth=%d MinHeight=%d MaxWidth=%u MaxHeight=%u Type=%u\n",
             (int)newWindow->MinWidth, (int)newWindow->MinHeight,
             (unsigned)newWindow->MaxWidth, (unsigned)newWindow->MaxHeight,
             (unsigned)newWindow->Type);
    if (newWindow->Title)
    {
        DPRINTF (LOG_DEBUG, "  Title string: '%s'\n", (char *)newWindow->Title);
    }

    /* Get the target screen.  With Type WBENCHSCREEN the Screen field is
     * not looked at (AmigaOS 3.1, probe intuition/nwscreen: GFA-BASIC
     * programs leave their GetScreenData() buffer there). */
    screen = ((newWindow->Type & SCREENTYPE) == WBENCHSCREEN) ? NULL : newWindow->Screen;
    if (!screen)
    {
        /* No screen specified - use the Workbench screen (open it if needed) */
        DPRINTF (LOG_DEBUG, "_intuition: OpenWindow() no screen specified, using Workbench\n");
        
        /* Try to find existing Workbench screen */
        screen = IntuitionBase->FirstScreen;
        while (screen)
        {
            if (_intuition_screen_is_wb(screen))
                break;
            screen = screen->NextScreen;
        }
        
        /* If no Workbench screen, open one */
        if (!screen)
        {
            DPRINTF (LOG_DEBUG, "_intuition: OpenWindow() opening Workbench screen (called from OpenWindow)\n");
            if (!_intuition_OpenWorkBench(IntuitionBase))
            {
                LPRINTF (LOG_ERROR, "_intuition: OpenWindow() failed to open Workbench screen\n");
                return NULL;
            }
            /* Find the newly created Workbench screen */
            screen = IntuitionBase->FirstScreen;
            while (screen)
            {
                if (_intuition_screen_is_wb(screen))
                    break;
                screen = screen->NextScreen;
            }
        }
        
        if (!screen)
        {
            LPRINTF (LOG_ERROR, "_intuition: OpenWindow() Workbench screen not found after creation\n");
            return NULL;
        }
    }

    /* Calculate window dimensions */
    width = newWindow->Width;
    height = newWindow->Height;

    /* A size of 0 crashes AmigaOS 3.1: the window gets the rest of the screen.
     * A window that does not fit its screen does not open; only WA_AutoAdjust
     * makes it fit (AmigaOS 3.1, probe intuition/winfit; Final Writer opens
     * its dialogs in topaz when they are refused in its own font) */
    if (width == 0)
        width = screen->Width - newWindow->LeftEdge;
    if (height == 0)
        height = screen->Height - newWindow->TopEdge;
    if (newWindow->LeftEdge < 0 || newWindow->TopEdge < 0 || width <= 0 || height <= 0 ||
        (LONG)newWindow->LeftEdge + width > screen->Width ||
        (LONG)newWindow->TopEdge + height > screen->Height)
    {
        DPRINTF (LOG_DEBUG, "_intuition: OpenWindow() %dx%d at (%d,%d) does not fit the screen\n",
                 (int)width, (int)height, (int)newWindow->LeftEdge, (int)newWindow->TopEdge);
        return NULL;
    }

    DPRINTF (LOG_DEBUG, "_intuition: OpenWindow() %dx%d at (%d,%d) flags=0x%08lx\n",
             (int)width, (int)height, (int)newWindow->LeftEdge, (int)newWindow->TopEdge,
             (ULONG)newWindow->Flags);

    /* Allocate Window structure */
    window = (struct Window *)AllocMem(sizeof(struct Window), MEMF_PUBLIC | MEMF_CLEAR);
    if (!window)
    {
        LPRINTF (LOG_ERROR, "_intuition: OpenWindow() out of memory for Window\n");
        return NULL;
    }

    /* The message ports first: the task may have no signal left for one, and then
     * nothing else of the window may stay (probe intuition/nosignal) */
    if (newWindow->IDCMPFlags && !_ensure_window_idcmp_ports(window))
    {
        LPRINTF (LOG_ERROR, "_intuition: OpenWindow() failed to create IDCMP port\n");
        FreeMem(window, sizeof(struct Window));
        return NULL;
    }

    window->LeftEdge = newWindow->LeftEdge;
    window->TopEdge = newWindow->TopEdge;
    window->Width = width;
    window->Height = height;
    window->MinWidth = newWindow->MinWidth ? newWindow->MinWidth : width;
    window->MinHeight = newWindow->MinHeight ? newWindow->MinHeight : height;
    /* AmigaOS 3.1 reference: 0 means "the window's initial size" */
    window->MaxWidth = newWindow->MaxWidth ? newWindow->MaxWidth : width;
    window->MaxHeight = newWindow->MaxHeight ? newWindow->MaxHeight : height;
    /* the limits always include the initial size (AmigaOS 3.1) */
    if (window->MinWidth > width) window->MinWidth = width;
    if (window->MinHeight > height) window->MinHeight = height;
    if ((UWORD)window->MaxWidth < (UWORD)width) window->MaxWidth = width;
    if ((UWORD)window->MaxHeight < (UWORD)height) window->MaxHeight = height;
    window->Flags = newWindow->Flags;
    window->IDCMPFlags = newWindow->IDCMPFlags;
    window->Title = newWindow->Title;
    window->WScreen = screen;
    
    /* Handle DetailPen and BlockPen: 0xFF (~0) means use screen defaults (per RKRM) */
    window->DetailPen = (newWindow->DetailPen == 0xFF) ? screen->DetailPen : newWindow->DetailPen;
    window->BlockPen = (newWindow->BlockPen == 0xFF) ? screen->BlockPen : newWindow->BlockPen;
    
    window->FirstGadget = newWindow->FirstGadget;
    window->CheckMark = newWindow->CheckMark;

    /* Set up border dimensions based on flags (AmigaOS 3.1 rules) */
    window->Flags = _window_effective_flags(window->Flags);
    /* a window that is put on its screen as on a public one (WBENCHSCREEN or
     * PUBLICSCREEN type, WA_PubScreen[Name]) is a visitor, also when that has no public
     * name; a CUSTOMSCREEN window is not (AmigaOS 3.1, probe intuition/winscreen) */
    if (!newWindow->Screen || (newWindow->Type & SCREENTYPE) != CUSTOMSCREEN)
        window->Flags |= WFLG_VISITOR;
    {
        WORD bl, bt, br, bb;

        _window_compute_borders(screen, window->Flags, window->Title, &bl, &bt, &br, &bb);
        _sniff_window_borders(window, &bl, &bt, &br, &bb);
        window->BorderLeft = bl;
        window->BorderTop = bt;
        window->BorderRight = br;
        window->BorderBottom = bb;
    }

    /* AmigaOS 3.1 sets the inner size for every window, GZZ or not */
    window->GZZWidth = window->Width - window->BorderLeft - window->BorderRight;
    window->GZZHeight = window->Height - window->BorderTop - window->BorderBottom;
    /* without WA_ScreenTitle a window shows the screen's default title */
    if (!window->ScreenTitle)
        window->ScreenTitle = screen->DefaultTitle;

    /* Create the window layer(s). */
    {
        LONG layer_flags;
        LONG x0 = window->LeftEdge;
        LONG y0 = window->TopEdge;
        LONG x1 = window->LeftEdge + width - 1;
        LONG y1 = window->TopEdge + height - 1;

        if (window->Flags & WFLG_SIMPLE_REFRESH)
            layer_flags = LAYERSIMPLE;
        else if ((window->Flags & WFLG_SUPER_BITMAP) && newWindow->BitMap)
            layer_flags = LAYERSUPER;
        else
            layer_flags = LAYERSMART;

        if (window->Flags & WFLG_BACKDROP)
            layer_flags |= LAYERBACKDROP;

        if (window->Flags & WFLG_GIMMEZEROZERO)
        {
            struct TagItem content_tags[] = {
                { LA_BackfillHook, (ULONG)LAYERS_BACKFILL },
                { (layer_flags & LAYERSUPER) ? LA_SuperBitMap : TAG_IGNORE, (ULONG)newWindow->BitMap },
                { LA_WindowPtr, (ULONG)window },
                { TAG_DONE, 0 }
            };
            struct TagItem border_tags[] = {
                { LA_WindowPtr, (ULONG)window },
                { TAG_DONE, 0 }
            };
            LONG inner_x0 = x0 + window->BorderLeft;
            LONG inner_y0 = y0 + window->BorderTop;
            LONG inner_x1 = inner_x0 + window->GZZWidth - 1;
            LONG inner_y1 = inner_y0 + window->GZZHeight - 1;

            border_layer = CreateLayerTagList(&screen->LayerInfo, &screen->BitMap,
                                              x0, y0, x1, y1,
                                              LAYERSIMPLE | (layer_flags & LAYERBACKDROP),
                                              border_tags);
            if (border_layer)
            {
                content_layer = CreateLayerTagList(&screen->LayerInfo, &screen->BitMap,
                                                   inner_x0, inner_y0, inner_x1, inner_y1,
                                                   layer_flags,
                                                   content_tags);
                if (!content_layer)
                {
                    DeleteLayer(0, border_layer);
                    border_layer = NULL;
                }
            }
        }
        else
        {
            struct TagItem content_tags[] = {
                { LA_BackfillHook, (ULONG)LAYERS_BACKFILL },
                { (layer_flags & LAYERSUPER) ? LA_SuperBitMap : TAG_IGNORE, (ULONG)newWindow->BitMap },
                { LA_WindowPtr, (ULONG)window },
                { TAG_DONE, 0 }
            };

            content_layer = CreateLayerTagList(&screen->LayerInfo, &screen->BitMap,
                                               x0, y0, x1, y1,
                                               layer_flags,
                                               content_tags);
        }

        if (content_layer)
        {
            window->WLayer = content_layer;
            window->RPort = content_layer->rp;
            /* windows render in the screen font when the screen was
             * opened with one, else in the system default font - also on
             * the Workbench and SA_SysFont 1 screens, whose font is the
             * screen font of the preferences (AmigaOS 3.1 reference:
             * gallery-menus-topaz11, gallery-prefs-fontpal) */
            if (_screen_font(screen))
            {
                struct PubScreenNode *pub = _intuition_find_pubscreen_by_screen(
                    (struct LXAIntuitionBase *)IntuitionBase, screen);
                struct TextFont *wfont = _screen_font(screen);

                if (pub && ((struct LXAPubScreenNode *)pub)->default_font && GfxBase->DefaultFont)
                    wfont = GfxBase->DefaultFont;
                SetFont(window->RPort, wfont);
                if (border_layer)
                    SetFont(border_layer->rp, _screen_font(screen));
                window->IFont = _screen_font(screen);
            }
            /* only GZZ windows have a separate border RastPort (3.1) */
            window->BorderRPort = border_layer ? border_layer->rp : NULL;
            /* AmigaOS 3.1: while the screen shows its title the bar layer
             * stays in front of every backdrop window - a backdrop window
             * at the top of the screen does not cover the bar, and drawing
             * through Screen.BarLayer->rp still reaches it (Personal Paint
             * draws its own title there; probe intuition/showtitle) */
            if ((window->Flags & WFLG_BACKDROP) && screen->BarLayer && (screen->Flags & SHOWTITLE))
            {
                _call_UpfrontLayer(LayersBase, screen->BarLayer);
                _render_screen_title_bar(screen);
            }
            DPRINTF(LOG_DEBUG,
                    "_intuition: OpenWindow() created border_layer=0x%08lx content_layer=0x%08lx rp=0x%08lx bounds=[%ld,%ld]-[%ld,%ld]\n",
                    (ULONG)border_layer,
                    (ULONG)content_layer,
                    (ULONG)content_layer->rp,
                    x0,
                    y0,
                    x1,
                    y1);
        }
        else
        {
            /* Fallback to screen's RastPort if layer creation fails */
            DPRINTF(LOG_WARNING, "_intuition: OpenWindow() layer creation failed, using screen RastPort\n");
            window->RPort = &screen->RastPort;
            window->BorderRPort = &screen->RastPort;
            window->WLayer = NULL;
        }
    }

    /* Check if rootless mode is enabled */
    rootless_mode = emucall0(EMU_CALL_INT_GET_ROOTLESS);

    {
        /* Always register window with host for tracking (window count, info queries).
         * In rootless mode this also creates a separate host window with pixel buffer.
         * In non-rootless mode the slot is used for tracking only. */
        ULONG window_handle;
        ULONG screen_handle = (ULONG)screen->ExtData;
        ULONG window_flags = _window_uses_native_host(screen, rootless_mode) ? 1UL : 0UL;

        window_handle = emucall5(EMU_CALL_INT_OPEN_WINDOW,
                                 screen_handle,
                                 ((ULONG)(WORD)window->LeftEdge << 16) | ((ULONG)(WORD)window->TopEdge & 0xFFFF),
                                 ((ULONG)width << 16) | ((ULONG)height & 0xFFFF),
                                 (ULONG)newWindow->Title,
                                 window_flags);

        if (window_handle == 0)
        {
            LPRINTF (LOG_WARNING, "_intuition: OpenWindow() window registration failed, continuing without\n");
        }

        struct LXAWindowState *state = _intuition_ensure_window_state((struct LXAIntuitionBase *)IntuitionBase,
                                                                      window);

        if (!state)
        {
            if (window_handle)
                emucall1(EMU_CALL_INT_CLOSE_WINDOW, window_handle);
            if (content_layer)
                DeleteLayer(0, content_layer);
            if (border_layer)
                DeleteLayer(0, border_layer);
            _dispose_window_idcmp_ports(window);
            FreeMem(window, sizeof(struct Window));
            return NULL;
        }

        Forbid();
        state->font = window->IFont;
        if (state->font)
            state->font->tf_Accessors++;
        Permit();
        state->host_window_handle = window_handle;
        state->open_left = window->LeftEdge;
        state->open_top = window->TopEdge;

        if (window_handle)
            emucall2(EMU_CALL_INT_ATTACH_WINDOW, window_handle, (ULONG)window);

        DPRINTF (LOG_DEBUG, "_intuition: OpenWindow() window_handle=0x%08lx rootless=%d\n",
                 window_handle, (int)rootless_mode);
    }

    _window_track_pointer(IntuitionBase, window);

    /* 3.1 prepares a window for about 50 ms before timer events wait for it, longer
     * than lxa needs until here.  The one that comes meanwhile is the last tick of the
     * window that was active, and a program with a dialog leaves it unanswered (golden
     * FinalWriter_D/finalwriter-laced). */
    turn = _call_begin();

    /* the windows are a chain: a new one comes right behind the active one,
     * on whatever screen and activated or not (AmigaOS 3.1, probe
     * intuition/parentwin) */
    Forbid();
    window->Parent = IntuitionBase->ActiveWindow;
    if (window->Parent)
    {
        window->Descendant = window->Parent->Descendant;
        window->Parent->Descendant = window;
        if (window->Descendant)
            window->Descendant->Parent = window;
    }

    /* Link window into screen's window list */
    window->NextWindow = screen->FirstWindow;
    screen->FirstWindow = window;
    Permit();

    /* Activate window if requested */
    if ((newWindow->Flags & WFLG_ACTIVATE) && !_activation_waits(window))
    {
        struct Window *prevActive;

        _active_gadget_end();
        prevActive = _active_window_change(IntuitionBase, window);
        _draw_deactivated(prevActive, window->WScreen);
        _screen_title_changed(window->WScreen, window->ScreenTitle);

        if (window->IDCMPFlags & IDCMP_ACTIVEWINDOW)
        {
            _post_idcmp_message(window, IDCMP_ACTIVEWINDOW, 0, 0,
                                window, 0, 0);
        }
    }

    window->FirstGadget = _intuition_public_gadget_list(window->FirstGadget);

    /* Create system gadgets based on window flags (in front of the list) */
    _create_window_sys_gadgets(window);

    /* Clear the window interior to pen 0 before rendering gadgets/chrome.
     * Real AmigaOS Intuition always clears a new window's background — this
     * prevents ghost pixels from previously-rendered content at the same
     * screen coordinates from showing through (Phase 150 backfill fix).
     * We use RectFill on the full window area (including borders) at pen 0
     * so even the border region starts clean; _render_window_frame will
     * overdraw it correctly afterwards.  It comes before GM_LAYOUT: a
     * BOOPSI gadget may draw while it lays itself out (BGUI's groups do). */
    if (window->RPort)
    {
        UBYTE save_fg = window->RPort->FgPen;

        SetAPen(window->RPort, 0);
        RectFill(window->RPort, window->LeftEdge, window->TopEdge,
                 window->LeftEdge + window->Width - 1,
                 window->TopEdge  + window->Height - 1);
        SetAPen(window->RPort, save_fg);
    }

    /* Initialize string gadget NumChars for user gadgets (per RKRM, Intuition does this) */
    {
        struct Gadget *gad = window->FirstGadget;
        while (gad)
        {
            _init_string_gadget_info(gad);
            _sniff_border_gadget(window, NULL, gad);
            _gadget_ask_image(NULL, gad);
            _layout_custom_gadget(window, NULL, gad, TRUE);
            gad = gad->NextGadget;
        }
    }
    
    /* Render initial visuals.
     * Windows that use a native host SDL window let the host render the
     * outer frame; we still draw user gadgets into the backing bitmap.
     * All other windows (custom screens, non-rootless) need the full
     * Amiga chrome rendered into the screen bitmap. */
    if (!_window_uses_native_host(screen, rootless_mode))
    {
        _render_window_frame(window);
    }
    else
    {
        _render_window_user_gadgets(window);
    }

    /* No initial IDCMP_REFRESHWINDOW and no LAYERREFRESH: a new window has
     * no damage on AmigaOS 3.1, smart or simple refresh
     * (tests/probes/intuition/openrefresh) */

    if (window->Flags & WFLG_VISITOR)
        _pubscreen_visit(_intuition_find_pubscreen_by_screen((struct LXAIntuitionBase *)IntuitionBase, screen));

    _call_end(turn);

    DPRINTF (LOG_DEBUG, "_intuition: OpenWindow() -> 0x%08lx\n", (ULONG)window);

    return window;
}

ULONG _intuition_OpenWorkBench ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    struct Screen *wbscreen;
    struct NewScreen ns;
    
    DPRINTF (LOG_DEBUG, "_intuition: OpenWorkBench() called, FirstScreen=0x%08lx\n", 
             (ULONG)IntuitionBase->FirstScreen);
    
    /* Check if Workbench screen already exists */
    wbscreen = IntuitionBase->FirstScreen;
    while (wbscreen)
    {
        if (_intuition_screen_is_wb(wbscreen))
        {
            DPRINTF (LOG_DEBUG, "_intuition: OpenWorkBench() - Workbench already open at 0x%08lx\n", (ULONG)wbscreen);
            return (ULONG)wbscreen;
        }
        wbscreen = wbscreen->NextScreen;
    }
    emucall0(EMU_CALL_WORKBENCH_OPENS);

    /* Create a new Workbench screen.
     * Note: We use CUSTOMSCREEN here as the internal type because
     * OpenScreen() rejects WBENCHSCREEN from public callers.
     * We set Flags to WBENCHSCREEN after creation so the screen
     * is properly identified as the Workbench screen. */
    /* The screen mode preferences choose mode, size (~0: the mode's text
     * overscan) and depth; without them the Workbench is a 4 colour hires
     * screen of the text overscan size (AmigaOS 3.1 reference:
     * gallery-prefs-sys). */
    struct LXAIntuitionBase *ibase = (struct LXAIntuitionBase *)IntuitionBase;
    memset(&ns, 0, sizeof(ns));
    ns.LeftEdge = 0;
    ns.TopEdge = 0;
    ns.Width = STDSCREENWIDTH;
    ns.Height = STDSCREENHEIGHT;
    ns.Depth = 2;
    ns.DetailPen = 0;
    ns.BlockPen = 1;
    ns.Type = CUSTOMSCREEN;
    ns.ViewModes = HIRES;           /* the Workbench is a hires screen */
    ns.DefaultTitle = (UBYTE *)"Workbench Screen";
    if (ibase->HasScreenModePrefs)
    {
        const struct LxaIScreenModePrefs *sm = &ibase->ScreenModePrefs;

        ns.ViewModes = (UWORD)(sm->smp_DisplayID & 0xffff);
        /* an RTG mode ID carries no ViewModes bits: a board mode of 640
         * pixels or more is a hires screen (AmigaOS 3.1 `rtg` reference:
         * SCREENHIRES, BarHBorder 5 on the 800x600 Workbench) */
        if (graphics_rtg_call(RTG_OP_MODE_ATTR, sm->smp_DisplayID, 6 /* P96IDA_ISP96 */, 0, 0))
            ns.ViewModes = (graphics_rtg_call(RTG_OP_MODE_ATTR, sm->smp_DisplayID, 0, 0, 0) >= 640) ? HIRES : 0;
        if (sm->smp_Width != (UWORD)~0 && sm->smp_Width)
            ns.Width = (WORD)sm->smp_Width;
        if (sm->smp_Height != (UWORD)~0 && sm->smp_Height)
            ns.Height = (WORD)sm->smp_Height;
        if (sm->smp_Depth)
            ns.Depth = sm->smp_Depth;
        if (sm->smp_Control & 1)        /* SMF_AUTOSCROLL */
            ns.Type |= AUTOSCROLL;
        g_screen_display_id = sm->smp_DisplayID + 1;
    }

    /* Phase 147a: tell the EMU_CALL_INT_OPEN_SCREEN site that this is
     * the Workbench screen so the host can suppress the screen's own
     * SDL window in rootless mode. */
    g_opening_workbench_screen = TRUE;
    wbscreen = _intuition_OpenScreen(IntuitionBase, &ns);
    g_opening_workbench_screen = FALSE;
    g_screen_display_id = 0;
    if (wbscreen && ibase->HasScreenModePrefs && wbscreen->ViewPort.ColorMap)
    {
        wbscreen->ViewPort.ColorMap->VPModeID = ibase->ScreenModePrefs.smp_DisplayID;
        /* the DisplayClip follows the prefs mode (rtg/wbscreen: 0,0-799,599
         * on the 800x600 RTG Workbench; Final Writer's swshell.library
         * centres its dialogs in it) */
        _intuition_update_display_clip(wbscreen);
    }
    /* a Workbench on the RTG board: the View has no offsets and GfxBase's
     * display limits are the board's (AmigaOS 3.1 `rtg` reference, probe
     * rtg/wbscreen: MaxDisplayRow 599, MaxDisplayColumn 0 on 800x600) */
    if (wbscreen && ibase->HasScreenModePrefs &&
        graphics_rtg_call(RTG_OP_MODE_ATTR, ibase->ScreenModePrefs.smp_DisplayID, 6 /* P96IDA_ISP96 */, 0, 0))
    {
        IntuitionBase->ViewLord.DxOffset = 0;
        IntuitionBase->ViewLord.DyOffset = 0;
        GfxBase->MaxDisplayRow = (UWORD)(wbscreen->Height - 1);
        GfxBase->MaxDisplayColumn = 0;
    }
    
    if (wbscreen)
    {
        struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
        struct PubScreenNode *stale_pub;

        /* Mark as Workbench screen (reference flags: WBENCHSCREEN |
         * SHOWTITLE | SCREENHIRES | PENSHARED) */
        wbscreen->Flags = (wbscreen->Flags & ~SCREENTYPE) | WBENCHSCREEN | SHOWTITLE | PENSHARED;

        /* OpenScreen registered the pubscreen entry while the screen was
         * still flagged CUSTOMSCREEN, so the entry was named after the
         * DefaultTitle ("Workbench Screen") instead of the canonical
         * "Workbench" required by LockPubScreen("Workbench"). Drop the
         * stale entry and re-register so the WBENCHSCREEN flag drives
         * the name. */
        stale_pub = _intuition_find_pubscreen_by_screen(base, wbscreen);
        if (stale_pub)
            _intuition_unregister_pubscreen(IntuitionBase, wbscreen);
        _intuition_register_pubscreen(IntuitionBase, wbscreen);
        stale_pub = _intuition_find_pubscreen_by_screen(base, wbscreen);
        if (stale_pub)
            ((struct LXAPubScreenNode *)stale_pub)->default_font = TRUE;
        _intuition_screen_ready(wbscreen, 4);
        _render_screen_title_bar(wbscreen);

        DPRINTF (LOG_DEBUG, "_intuition: OpenWorkBench() - opened at 0x%08lx, Width=%d Height=%d\n", 
                 (ULONG)wbscreen, (int)wbscreen->Width, (int)wbscreen->Height);

        return (ULONG)wbscreen;
    }
    
    LPRINTF (LOG_ERROR, "_intuition: OpenWorkBench() failed to create screen\n");
    return 0;
}

VOID _intuition_PrintIText ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"),
                                                        register const struct IntuiText * iText __asm("a1"),
                                                        register WORD left __asm("d0"),
                                                        register WORD top __asm("d1"))
{
    DPRINTF (LOG_DEBUG, "_intuition: PrintIText() rp=0x%08lx iText=0x%08lx at %d,%d\n",
             (ULONG)rp, (ULONG)iText, (int)left, (int)top);
    
    if (!rp || !iText)
        return;
    
    /* Walk the IntuiText chain and render each text */
    while (iText)
    {
        if (iText->IText)
        {
            BYTE oldAPen = rp->FgPen;
            BYTE oldBPen = rp->BgPen;
            BYTE oldDrMd = rp->DrawMode;
            BYTE oldStyle = rp->AlgoStyle;
            /* the text's own font for this text only, in the style it asks
             * for (AmigaOS 3.1, probe intuition/itextfont: the RastPort keeps
             * its font) */
            struct TextFont *oldFont = rp->Font;
            struct TextFont *itFont = iText->ITextFont ? OpenFont(iText->ITextFont) : NULL;

            if (itFont)
            {
                SetFont(rp, itFont);
                SetSoftStyle(rp, iText->ITextFont->ta_Style, 0xff);
            }
            
            /* Set colors and drawmode from IntuiText */
            SetAPen(rp, iText->FrontPen);
            SetBPen(rp, iText->BackPen);
            SetDrMd(rp, iText->DrawMode);
            
            /* Calculate position */
            WORD x = left + iText->LeftEdge;
            WORD y = top + iText->TopEdge;
            
            DPRINTF (LOG_DEBUG, "_intuition: PrintIText() text='%s' leftEdge=%d topEdge=%d -> x=%d y=%d\n",
                     (const char *)iText->IText, (int)iText->LeftEdge, (int)iText->TopEdge, (int)x, (int)y);
            
            
            /* Move to position and render text.
             * TopEdge is the top of the character cell (per RKRM),
             * but Text() renders at the baseline.  Add tf_Baseline
             * to convert cell-top to baseline coordinate. */
            {
                WORD baseline = rp->Font ? rp->Font->tf_Baseline : 6;
                Move(rp, x, y + baseline);
            }
            
            /* Calculate text length and render */
            STRPTR txt = iText->IText;
            UWORD len = 0;
            while (txt[len]) len++;
            
            if (len > 0)
            {
                Text(rp, txt, len);
            }
            
            /* Restore original colors/mode */
            SetAPen(rp, oldAPen);
            SetBPen(rp, oldBPen);
            SetDrMd(rp, oldDrMd);
            if (itFont)
            {
                if (oldFont)
                    SetFont(rp, oldFont);
                rp->AlgoStyle = oldStyle;
                CloseFont(itFont);
            }
        }
        
        iText = iText->NextText;
    }
}

VOID _intuition_RefreshGadgets ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Gadget * gadgets __asm("a0"),
                                                        register struct Window * window __asm("a1"),
                                                        register struct Requester * requester __asm("a2"))
{
    /* RefreshGadgets() refreshes all gadgets from 'gadgets' to the end of the list.
     * Per RKRM: "This routine refreshes (redraws) the imagery of every gadget in
     * the gadget list starting from and including the specified gadget."
     * Implemented by calling RefreshGList with numGad=-1 (all gadgets).
     */
    DPRINTF (LOG_DEBUG, "_intuition: RefreshGadgets(gadgets=%p, window=%p, req=%p)\n",
             gadgets, window, requester);
    
    _intuition_RefreshGList(IntuitionBase, gadgets, window, requester, -1);
}

UWORD _intuition_RemoveGadget ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register struct Gadget * gadget __asm("a1"))
{
    /* intuition.doc RemoveGadget(): RemoveGList() of one gadget; returns
     * the gadget's ordinal position or 0xFFFF if it is not in the list.
     */
    DPRINTF (LOG_DEBUG, "_intuition: RemoveGadget(window=%p, gadget=%p)\n", window, gadget);
    
    if (!window || !gadget)
        return 0xFFFF;
    
    /* Find the gadget's position first */
    struct Gadget *curr = window->FirstGadget;
    UWORD pos = 0;
    
    while (curr && curr != gadget)
    {
        pos++;
        curr = curr->NextGadget;
    }
    
    if (!curr)
        return 0xFFFF;  /* Gadget not found */
    
    /* Remove it using RemoveGList */
    _intuition_RemoveGList(IntuitionBase, window, gadget, 1);
    
    return pos;
}

VOID _intuition_ReportMouse ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register BOOL flag __asm("d0"),
                                                        register struct Window * window __asm("a0"))
{
    /* Enable or disable REPORTMOUSE flag for a window.
     * When enabled, window receives mouse movement IDCMP events.
     * Note: the arguments are swapped (flag in D0, window in A0; see
     * intuition.doc ReportMouse()).
     */
    DPRINTF (LOG_DEBUG, "_intuition: ReportMouse(flag=%d, window=%p)\n", (int)flag, window);
    
    if (!window)
        return;
    
    if (flag)
        window->Flags |= WFLG_REPORTMOUSE;
    else
        window->Flags &= ~WFLG_REPORTMOUSE;
}

/* Helper to render a requester, with a RastPort of Intuition's own like the
 * gadgets (AmigaOS 3.1, probe intuition/reqattrs) */
static void _render_requester(struct Window *window, struct Requester *req)
{
    struct RastPort *rp, own;
    WORD w = req->Width, h = req->Height;

    if (!req->ReqLayer)
        return;
    rp = &own;
    _own_rastport(rp, req->ReqLayer->rp, window->IFont);

    /* the program's picture of it is all there is to see (probe intuition/reqplace) */
    if (req->Flags & PREDRAWN)
    {
        if (req->ImageBMap)
            BltBitMapRastPort(req->ImageBMap, 0, 0, rp, 0, 0, w, h, 0xc0);
        return;
    }

    /* Draw background */
    if (!(req->Flags & NOREQBACKFILL))
    {
        SetAPen(rp, req->BackFill);
        RectFill(rp, 0, 0, w - 1, h - 1);
    }

    if (req->ReqBorder)
        _intuition_DrawBorder(IntuitionBase, rp, req->ReqBorder, 0, 0);
    if (req->ReqText)
        _intuition_PrintIText(IntuitionBase, rp, req->ReqText, 0, 0);
    if ((req->Flags & USEREQIMAGE) && req->ReqImage)
        _intuition_DrawImage(IntuitionBase, rp, req->ReqImage, 0, 0);
    if (req->ReqGadget)
        _intuition_RefreshGList(IntuitionBase, req->ReqGadget, window, req, -1);
}

/*
 * What of a requester fits into the window's right and bottom border is its layer; at
 * the other two edges it hangs out.  When the window is sized its layer
 * changes with it, and when nothing is left it has none (AmigaOS 3.1, probes
 * intuition/reqplace, reqsize).  FALSE: no memory.
 *
 * asked: for Request(), which puts it into the window's list and has the window in
 * use from then on.  All in one step, with the layers locked: nobody finds the layer
 * without the requester, or the window elsewhere than its layers, and who asks for
 * the locks has none (lxa_locks.c); so nothing is drawn in that step.
 */
static BOOL _fit_requester(struct Window *window, struct Requester *req, struct LxaUse *asked)
{
    struct Layer_Info *li = &window->WScreen->LayerInfo;
    struct Layer *layer = NULL, *gone = NULL;
    LONG l, t, w, h, more, dw, dh;
    BOOL empty = req->Width <= 0 || req->Height <= 0, fresh = FALSE, draw = FALSE;

    /* an empty one, with which programs block their window, has no layer and waits
     * for none (probe intuition/menureq) */
    if (!empty)
    {
        lxa_lock_layers(li);
        _calculate_requester_box(window, req, &l, &t, &w, &h);
        more = window->Width - window->BorderRight - l;
        if (w > more)
            w = more;
        more = window->Height - window->BorderBottom - t;
        if (h > more)
            h = more;
        layer = req->ReqLayer;
        if (w <= 0 || h <= 0)
        {
            gone = layer;
            layer = NULL;
        }
        else if (layer)
        {
            dw = w - 1 - (layer->bounds.MaxX - layer->bounds.MinX);
            dh = h - 1 - (layer->bounds.MaxY - layer->bounds.MinY);
            if (dw || dh)
                SizeLayer(0, layer, dw, dh);
            draw = dw > 0 || dh > 0;
        }
        else
        {
            l += window->LeftEdge;
            t += window->TopEdge;
            layer = CreateBehindLayer(li, &window->WScreen->BitMap, l, t, l + w - 1, t + h - 1, LAYERSMART, NULL);
            if (!layer)
            {
                UnlockLayers(li);
                return FALSE;
            }
            layer->Window = window;
            req->ReqLayer = layer;
            _call_MoveLayerInFrontOf(LayersBase, layer, _window_layer_behind(window, asked ? NULL : layer));
            fresh = draw = TRUE;
            LockLayerRom(layer);        /* UnlockLayers() gives that back */
        }
        req->ReqLayer = layer;
        if (draw)
            LockLayerRom(layer);
    }
    if (asked)
    {
        /* (LIFO) */
        Forbid();
        req->OlderRequest = window->FirstRequest;
        window->FirstRequest = req;
        window->ReqCount++;
        window->Flags |= WFLG_INREQUEST;
        Permit();
        _use_begin(asked, NULL, window);
    }
    if (!empty)
        UnlockLayers(li);
    if (gone)
        DeleteLayer(0, gone);
    if (!draw)
        return TRUE;
    if (fresh || BeginUpdate(layer))
        _render_requester(window, req);
    if (!fresh)
    {
        EndUpdate(layer, TRUE);
        layer->Flags &= ~LAYERREFRESH;
    }
    UnlockLayerRom(layer);
    return TRUE;
}

LONG _intuition_Request ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Requester * requester __asm("a0"),
                                                        register struct Window * window __asm("a1"))
{
    struct LxaUse use;
    LONG l, t;

    DPRINTF (LOG_DEBUG, "_intuition: Request() req=0x%08lx win=0x%08lx\n", (ULONG)requester, (ULONG)window);

    if (!requester || !window) return FALSE;
    _request_wait(window);

    _calculate_requester_box(window, requester, &l, &t, NULL, NULL);
    requester->RWindow = window;
    requester->ReqLayer = NULL;
    requester->Flags |= REQACTIVE;
    if (requester->Flags & POINTREL)        /* (probe intuition/dmrequest) */
    {
        BOOL gzz = (window->Flags & WFLG_GIMMEZEROZERO) != 0;

        requester->LeftEdge = l - (gzz ? window->BorderLeft : 0);
        requester->TopEdge = t - (gzz ? window->BorderTop : 0);
    }

    /* While somebody else holds the window's layer the window has no requester yet
     * (probe intuition/menureq).  From when it has, the user can end it with a
     * gadget: not before it is drawn, and REQSET comes before REQCLEAR */
    if (!_fit_requester(window, requester, &use))
    {
        requester->Flags &= ~REQACTIVE;
        return FALSE;
    }

    /* Post IDCMP_REQSET to notify the window that a requester was opened.
     * Per RKRM: one REQSET is sent for each requester opened in the window. */
    _post_idcmp_message(window, IDCMP_REQSET, 1, 0, window,
                        window->MouseX, window->MouseY);
    _use_end(&use);

    return TRUE;
}

/* Which screens are hidden (ViewPort VP_HIDE), after every change of their order
 * or position (AmigaOS 3.1, probes intuition/screenhide, rtg/screenorder,
 * rtg/nativescreen):
 *
 * - A screen in front takes the display from its top line to the bottom, however
 *   low it is.  One behind it is shown when more than three lines are left above;
 *   its ViewPort's DHeight says how many, without these three.
 * - An RTG board shows only its front screen.  Picasso96 hides all others, and
 *   native screens too while an RTG screen is in front, and marks what it hides
 *   with the private Screen.Flags bit 0x2000.
 *
 * A hidden screen keeps its DHeight, 0 if it was opened behind the others. */
static void _intuition_update_hidden(struct IntuitionBase *IntuitionBase)
{
    struct Screen *front, *s;
    LONG covered = 0x40000;             /* from here on, at first below any screen; in half lines,
                                         * for interlaced screens */

    Forbid();
    front = IntuitionBase->FirstScreen;
    for (s = front; s; s = s->NextScreen)
    {
        BOOL rtg = lxa_rtg_is(&s->BitMap);
        BOOL board = s != front && (rtg || lxa_rtg_is(&front->BitMap));
        LONG unit = (s->ViewPort.Modes & LACE) ? 1 : 2;
        LONG left = covered - 6 - s->TopEdge * unit;

        s->Flags &= ~LXA_SCREEN_RTG_HIDDEN;
        s->ViewPort.Modes &= ~VP_HIDE;
        if (board)
            s->Flags |= LXA_SCREEN_RTG_HIDDEN;
        if (board || left <= 0)
            s->ViewPort.Modes |= VP_HIDE;
        else
            s->ViewPort.DHeight = left / unit < s->Height ? left / unit : s->Height;
        if (!rtg && s->TopEdge * unit < covered)
            covered = s->TopEdge * unit;
    }
    Permit();
}

VOID _intuition_ScreenToBack ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Screen * screen __asm("a0"))
{
    LXA_UNIMPLEMENTED("intuition", "ScreenToBack", "partial: reorders screen list, display not updated (Phase 256)");

    struct Screen *curr, *prev = NULL;
    
    DPRINTF (LOG_DEBUG, "_intuition: ScreenToBack() screen=0x%08lx\n", (ULONG)screen);
    
    if (!screen || !IntuitionBase->FirstScreen) return;
    /* not while the user holds the menu button (probe intuition/screendepth) */
    if (_menu_button_held()) return;
    _frame_over();
    
    /* Find screen in list */
    Forbid();
    curr = IntuitionBase->FirstScreen;
    while (curr && curr != screen)
    {
        prev = curr;
        curr = curr->NextScreen;
    }
    
    if (!curr || !screen->NextScreen)   /* not found, or at the back already */
    {
        Permit();
        return;
    }
    
    /* Unlink */
    if (prev)
    {
        prev->NextScreen = screen->NextScreen;
    }
    else
    {
        /* Was first */
        IntuitionBase->FirstScreen = screen->NextScreen;
    }
    
    /* Find tail */
    curr = IntuitionBase->FirstScreen;
    while (curr->NextScreen)
    {
        curr = curr->NextScreen;
    }
    
    /* Link at tail */
    curr->NextScreen = screen;
    screen->NextScreen = NULL;
    Permit();
    _intuition_update_hidden(IntuitionBase);
}

VOID _intuition_ScreenToFront ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Screen * screen __asm("a0"))
{
    LXA_UNIMPLEMENTED("intuition", "ScreenToFront", "partial: reorders screen list, display not updated (Phase 256)");

    struct Screen *curr, *prev = NULL;

    DPRINTF (LOG_DEBUG, "_intuition: ScreenToFront() screen=0x%08lx\n", (ULONG)screen);
    
    if (!screen || !IntuitionBase->FirstScreen) return;
    /* not while the user holds the menu button (probe intuition/screendepth) */
    if (_menu_button_held()) return;
    _frame_over();

    if (screen == IntuitionBase->FirstScreen)  /* Already at front */
        return;

    /* Find screen in list */
    Forbid();
    curr = IntuitionBase->FirstScreen;
    while (curr && curr != screen)
    {
        prev = curr;
        curr = curr->NextScreen;
    }
    
    if (!curr)      /* not found */
    {
        Permit();
        return;
    }
    
    /* Unlink */
    if (prev)
    {
        prev->NextScreen = screen->NextScreen;
    }
    
    /* Link at front */
    screen->NextScreen = IntuitionBase->FirstScreen;
    IntuitionBase->FirstScreen = screen;
    Permit();
    _intuition_update_hidden(IntuitionBase);
}

LONG _intuition_SetDMRequest ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register struct Requester * requester __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_intuition: SetDMRequest() window=0x%08lx requester=0x%08lx\n",
             (ULONG)window, (ULONG)requester);

    if (!window)
        return FALSE;

    return _dm_set(window, requester);
}

LONG _intuition_SetMenuStrip ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register struct Menu * menu __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_intuition: SetMenuStrip() window=0x%08lx menu=0x%08lx\n",
             (ULONG)window, (ULONG)menu);

    if (!window)
    {
        LPRINTF (LOG_ERROR, "_intuition: SetMenuStrip() called with NULL window\n");
        return FALSE;
    }

    _menu_change_begin();
    window->MenuStrip = menu;

    /* Intuition computes each menu's drop-down box (JazzX/JazzY - BeatX/
     * BeatY, relative to the items' coordinate origin): the items' bounding
     * box extended by 4 pixels left/up and 3 pixels right/down (AmigaOS 3.1
     * reference). */
    for (; menu; menu = menu->NextMenu)
    {
        struct MenuItem *item = menu->FirstItem;
        WORD minx, miny, maxx, maxy;

        if (!item)
            continue;

        minx = item->LeftEdge;
        miny = item->TopEdge;
        maxx = item->LeftEdge + item->Width;
        maxy = item->TopEdge + item->Height;
        for (item = item->NextItem; item; item = item->NextItem)
        {
            if (item->LeftEdge < minx) minx = item->LeftEdge;
            if (item->TopEdge < miny) miny = item->TopEdge;
            if (item->LeftEdge + item->Width > maxx) maxx = item->LeftEdge + item->Width;
            if (item->TopEdge + item->Height > maxy) maxy = item->TopEdge + item->Height;
        }
        menu->JazzX = minx - 4;
        menu->JazzY = miny - 4;
        menu->BeatX = maxx + 3;
        menu->BeatY = maxy + 3;
    }
    Permit();

    return TRUE;
}

VOID _intuition_SetPointer ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register UWORD * pointer __asm("a1"),
                                                        register WORD height __asm("d0"),
                                                        register WORD width __asm("d1"),
                                                        register WORD xOffset __asm("d2"),
                                                        register WORD yOffset __asm("d3"))
{
    DPRINTF (LOG_DEBUG, "_intuition: SetPointer() window=0x%08lx pointer=0x%08lx %dx%d offset=(%d,%d)\n",
             (ULONG)window, (ULONG)pointer, width, height, xOffset, yOffset);

    if (!window)
        return;

    Forbid();
    window->Pointer = pointer;
    window->PtrHeight = height;
    window->PtrWidth = width;
    window->XOffset = xOffset;
    window->YOffset = yOffset;
    _pointer_set(window, pointer ? LXA_POINTERKIND_WINDOW : LXA_POINTERKIND_DEFAULT, NULL, FALSE);
    Permit();
}

VOID _intuition_SetWindowTitles ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register CONST_STRPTR windowTitle __asm("a1"),
                                                        register CONST_STRPTR screenTitle __asm("a2"))
{
    /*
     * SetWindowTitles() changes the window and/or screen title.
     * A value of (UBYTE *)-1 means "don't change this title".
     */
    DPRINTF (LOG_DEBUG, "_intuition: SetWindowTitles() window=0x%08lx\n", (ULONG)window);

    if (!window)
        return;

    /* Update window title if requested */
    if (windowTitle != (CONST_STRPTR)-1) {
        ULONG handle = _intuition_get_host_window_handle((struct LXAIntuitionBase *)IntuitionBase, window);
        window->Title = (UBYTE *)windowTitle;
        _render_window_title(window);
        /* the host (rootless window, liblxa's tracked title) follows */
        if (handle)
            emucall2(EMU_CALL_INT_SET_TITLE, handle, (ULONG)windowTitle);
    }

    /* Update screen title if requested */
    if (screenTitle != (CONST_STRPTR)-1) {
        window->ScreenTitle = (UBYTE *)screenTitle;
        if (window->WScreen && (window->Flags & WFLG_WINDOWACTIVE))
            _screen_title_set(window->WScreen, window->ScreenTitle);
    }
}

VOID _intuition_ShowTitle ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Screen * screen __asm("a0"),
                                                        register BOOL showIt __asm("d0"))
{
    DPRINTF (LOG_DEBUG, "_intuition: ShowTitle() screen=0x%08lx showIt=%d\n", screen, showIt);

    if (!screen)
        return;

    if (showIt)
        screen->Flags |= SHOWTITLE;
    else
        screen->Flags &= ~SHOWTITLE;

    /* others wait for the layers; what a handler draws otherwise stays
     * inverted where the frame was, as on 3.1 (probe intuition/dragdraws) */
    if (g_frame && _intuition_menus_shown(screen) && _input_device_is_task(FindTask(NULL)))
    {
        g_bar_later = TRUE;
        return;
    }

    /* AmigaOS 3.1 (probe intuition/showtitle): the bar is a layer that
     * ShowTitle() moves in front of the backdrop windows (and repaints, also
     * when it was shown already) or behind them (no repaint: without
     * backdrop windows the bar stays visible) */
    if (screen->BarLayer)
    {
        if (showIt)
        {
            _call_UpfrontLayer(LayersBase, screen->BarLayer);
            _render_screen_title_bar(screen);
        }
        else
            _call_BehindLayer(LayersBase, screen->BarLayer);
    }
    else if (showIt)
        _render_screen_title_bar(screen);
}

static VOID _size_window_impl(struct IntuitionBase *IntuitionBase, struct Window *window,
                              WORD mx, WORD my, WORD dx, WORD dy);

/* SizeWindow() and ChangeWindowBox() send both, also when the window stays as it
 * is: programs wait for them after the call (AmigaOS 3.1, probe
 * intuition/moveedges).  A window of another size has to be refreshed when its
 * layer has any damage, new or not, a smart refresh window too: this message is
 * the last one (probe intuition/sizemsgs). */
static VOID _post_window_sized(struct Window *window, BOOL sized)
{
    _post_idcmp_message(window, IDCMP_NEWSIZE, 0, 0,
                        window, window->MouseX, window->MouseY);
    _post_idcmp_message(window, IDCMP_CHANGEWINDOW, CWCODE_MOVESIZE, 0,
                        window, window->MouseX, window->MouseY);
    if (sized && window->WLayer && window->WLayer->DamageList &&
        window->WLayer->DamageList->RegionRectangle)
        _notify_window_refresh(window);
}

VOID _intuition_SizeWindow ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register WORD dx __asm("d0"),
                                                        register WORD dy __asm("d1"))
{
    LONG new_w, new_h;

    DPRINTF(LOG_DEBUG, "_intuition: SizeWindow() window=0x%08lx dx=%d dy=%d\n", (ULONG)window, dx, dy);

    if (!window) return;
    _frame_over_late("SizeWindow");

    /* Enforce limits (AmigaOS 3.1 reference: tests/intuition/window_manipulation) */
    new_w = _window_edge_size((LONG)window->Width + dx, window->MinWidth, window->MaxWidth,
                              window->LeftEdge, window->WScreen->Width);
    new_h = _window_edge_size((LONG)window->Height + dy, window->MinHeight, window->MaxHeight,
                              window->TopEdge, window->WScreen->Height);

    /* Recalculate deltas in case limits were hit */
    dx = new_w - window->Width;
    dy = new_h - window->Height;

    if (dx || dy)
        _size_window_impl(IntuitionBase, window, 0, 0, dx, dy);
    _post_window_sized(window, dx || dy);
}

/* move and size a window in one operation, whatever its limits are; the caller
 * posts the messages */
static VOID _size_window_impl(struct IntuitionBase *IntuitionBase, struct Window *window,
                              WORD mx, WORD my, WORD dx, WORD dy)
{
    WORD old_width = window->Width, old_height = window->Height;
    struct LXAWindowState *state;
    struct LxaUse use;
    UWORD turn = _call_begin();

    _console_WindowSizing(window, TRUE);

    /* Update Window structure */
    window->LeftEdge += mx;
    window->TopEdge += my;
    window->Width += dx;
    window->Height += dy;

    window->GZZWidth = window->Width - window->BorderLeft - window->BorderRight;
    window->GZZHeight = window->Height - window->BorderTop - window->BorderBottom;
    _window_track_pointer(IntuitionBase, window);

    /* the gadgets are laid out before they are drawn */
    state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, window);
    if (state)
        state->sizing = TRUE;

    /* Update Layer if present */
    if (window->WLayer && LayersBase)
    {
        /* the requesters keep their size and go first: what they cover on the
         * way is lost to a simple refresh window (AmigaOS 3.1, probe
         * intuition/sizecoveredsimple) */
        if (mx || my)
        {
            struct Layer *l = NULL;

            while ((l = _window_layer_behind(window, l)) && l != window->WLayer)
                _call_MoveLayer(LayersBase, l, mx, my);
        }
        /* a GimmeZeroZero window has a layer of its own for the borders */
        if (window->BorderRPort && window->BorderRPort->Layer &&
            window->BorderRPort->Layer != window->WLayer)
            MoveSizeLayer(window->BorderRPort->Layer, mx, my, dx, dy);
        MoveSizeLayer(window->WLayer, mx, my, dx, dy);
        if (window->FirstRequest && _use_begin(&use, NULL, window))
        {
            struct Requester *req;

            for (req = window->FirstRequest; req; req = req->OlderRequest)
                _fit_requester(window, req, NULL);
            _use_end(&use);
        }
    }
    if (state)
        state->sizing = FALSE;

    /* Always notify the host so tracked window dimensions stay up to date.
     * In rootless mode this also resizes the host-side SDL2 window;
     * in non-rootless mode it only updates the tracked width/height. */
    {
        ULONG window_handle = _intuition_get_host_window_handle((struct LXAIntuitionBase *)IntuitionBase, window);

        if (window_handle)
        {
            if ((mx || my) && emucall0(EMU_CALL_INT_GET_ROOTLESS))
                emucall3(EMU_CALL_INT_MOVE_WINDOW, window_handle, (ULONG)(LONG)window->LeftEdge,
                         (ULONG)(LONG)window->TopEdge);
            emucall3(EMU_CALL_INT_SIZE_WINDOW, window_handle, (ULONG)(LONG)window->Width,
                     (ULONG)(LONG)window->Height);
        }
    }

    /* GM_LAYOUT (gpl_Initial FALSE) to the window's GREL_ gadgets before
     * the window is redrawn (AmigaOS 3.1, tests/probes/intuition/gadinfo) */
    {
        struct Gadget *gad;

        for (gad = window->FirstGadget; gad; gad = gad->NextGadget)
            _layout_custom_gadget(window, NULL, gad, FALSE);
    }

    _clear_resized_window_exposed_areas(window, old_width, old_height);
    _damage_sized_window(window, dx, dy);
    _render_window_damage(window);

    _console_WindowSizing(window, FALSE);
    _call_end(turn);
}

struct View * _intuition_ViewAddress ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    /* Return a pointer to the Intuition View structure.
     * This is the master View for all screens.
     */
    DPRINTF (LOG_DEBUG, "_intuition: ViewAddress() returning &IntuitionBase->ViewLord=%p\n",
             &IntuitionBase->ViewLord);
    
    return &IntuitionBase->ViewLord;
}

struct ViewPort * _intuition_ViewPortAddress ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register const struct Window * window __asm("a0"))
{
    /*
     * ViewPortAddress() returns a pointer to the ViewPort associated with
     * the window's screen. This is used for graphics functions that need
     * to work with the screen's color map and display settings.
     */
    DPRINTF (LOG_DEBUG, "_intuition: ViewPortAddress() window=0x%08lx\n", (ULONG)window);
    
    if (!window || !window->WScreen) {
        DPRINTF (LOG_WARNING, "_intuition: ViewPortAddress() - invalid window or no screen\n");
        return NULL;
    }
    
    /* Return the ViewPort from the window's screen */
    return &window->WScreen->ViewPort;
}

VOID _intuition_WindowToBack ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"))
{
    BOOL rootless_mode;
    UWORD turn;

    DPRINTF (LOG_DEBUG, "_intuition: WindowToBack() window=0x%08lx\n", (ULONG)window);
    
    if (!window) return;
    _frame_over_late("WindowToBack");
    turn = _call_begin();

    /* Update internal structures */
    if (window->WLayer && LayersBase)
    {
        struct Layer *l = NULL;

        /* the front one first: each next one goes behind it */
        while ((l = _window_layer_behind(window, l)))
            _call_BehindLayer(LayersBase, l);
    }

    /* Check for rootless mode */
    rootless_mode = emucall0(EMU_CALL_INT_GET_ROOTLESS);
    
    if (rootless_mode)
    {
        ULONG window_handle = _intuition_get_host_window_handle((struct LXAIntuitionBase *)IntuitionBase, window);

        if (window_handle)
            emucall1(EMU_CALL_INT_WINDOW_TOBACK, window_handle);
    }
    _call_end(turn);

    /* AmigaOS 3.1 reference: no IDCMP_CHANGEWINDOW for programmatic depth
     * changes (the depth gadget handler posts CWCODE_DEPTH itself) */
}

VOID _intuition_WindowToFront ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"))
{
    BOOL rootless_mode;
    UWORD turn;

    DPRINTF (LOG_DEBUG, "_intuition: WindowToFront() window=0x%08lx\n", (ULONG)window);
    
    if (!window) return;
    _frame_over_late("WindowToFront");
    turn = _call_begin();

    /* Update internal structures */
    if (window->WLayer && LayersBase)
    {
        _call_UpfrontLayer(LayersBase, _window_layer_behind(window, NULL));
        _gather_window_layers(window);
    }

    /* Check for rootless mode */
    rootless_mode = emucall0(EMU_CALL_INT_GET_ROOTLESS);
    
    if (rootless_mode)
    {
        ULONG window_handle = _intuition_get_host_window_handle((struct LXAIntuitionBase *)IntuitionBase, window);

        if (window_handle)
            emucall1(EMU_CALL_INT_WINDOW_TOFRONT, window_handle);
    }
    _call_end(turn);

    /* AmigaOS 3.1 reference: no IDCMP_CHANGEWINDOW for programmatic depth
     * changes (the depth gadget handler posts CWCODE_DEPTH itself) */
}

LONG _intuition_WindowLimits ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register LONG widthMin __asm("d0"),
                                                        register LONG heightMin __asm("d1"),
                                                        register ULONG widthMax __asm("d2"),
                                                        register ULONG heightMax __asm("d3"))
{
    LONG ok = TRUE;

    /* GCC m68k move.w fix: sign-extend LONG params, zero-extend ULONG params */
    widthMin  = (LONG)(WORD)widthMin;
    heightMin = (LONG)(WORD)heightMin;
    widthMax  = (ULONG)(UWORD)widthMax;
    heightMax = (ULONG)(UWORD)heightMax;

    DPRINTF(LOG_DEBUG, "_intuition: WindowLimits() window=0x%08lx min=%ldx%ld max=%ldx%ld\n", 
            (ULONG)window, widthMin, heightMin, widthMax, heightMax);
            
    if (!window) return FALSE;

    /* the window keeps its size: a limit that the size does not meet is
     * ignored, the others are set, 0 leaves one as it is (AmigaOS 3.1, probe
     * intuition/moveedges) */
    if (widthMin > window->Width)
        ok = FALSE;
    else if (widthMin)
        window->MinWidth = widthMin;
    if (heightMin > window->Height)
        ok = FALSE;
    else if (heightMin)
        window->MinHeight = heightMin;
    if (widthMax && widthMax < (ULONG)window->Width)
        ok = FALSE;
    else if (widthMax)
        window->MaxWidth = widthMax;
    if (heightMax && heightMax < (ULONG)window->Height)
        ok = FALSE;
    else if (heightMax)
        window->MaxHeight = heightMax;

    return ok;
}

struct Preferences  * _intuition_SetPrefs ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register const struct Preferences * preferences __asm("a0"),
                                                        register LONG size __asm("d0"),
                                                        register BOOL inform __asm("d1"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    struct Screen *screen;

    /* GCC m68k move.w fix: sign-extend d-register LONG param */
    size = (LONG)(WORD)size;

    DPRINTF (LOG_DEBUG, "_intuition: SetPrefs() preferences=0x%08lx size=%ld inform=%d\n",
             (ULONG)preferences, size, (int)inform);

    if (!preferences || size <= 0)
        return (struct Preferences *)preferences;

    CopyMem((APTR)preferences,
            &base->ActivePrefs,
            (ULONG)size > sizeof(struct Preferences) ? sizeof(struct Preferences) : (ULONG)size);

    /* the colors are the Workbench's and those of new screens, but the pointer stays as
     * it is (AmigaOS 3.1, probe intuition/pointerprefs) */
    if (!base->HasPalettePrefs && size >= (LONG)__builtin_offsetof(struct Preferences, ViewXOffset))
        _prefs_colors(&base->ActivePrefs);

    if (inform)
    {
        for (screen = IntuitionBase->FirstScreen; screen; screen = screen->NextScreen)
        {
            struct Window *window;

            for (window = screen->FirstWindow; window; window = window->NextWindow)
            {
                if (window->IDCMPFlags & IDCMP_NEWPREFS)
                    _post_idcmp_message(window, IDCMP_NEWPREFS, 0, 0, NULL, window->MouseX, window->MouseY);
            }
        }
    }

    return (struct Preferences *)preferences;
}

LONG _intuition_IntuiTextLength ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register const struct IntuiText * iText __asm("a0"))
{
    /*
     * The width of the text in its own font (ITextFont, opened from the
     * fonts in memory, best match by size), else in the default font
     * (AmigaOS 3.1, probe intuition/itextfont; FinalWriter's buttons).
     */
    struct RastPort rp;
    struct TextFont *f = NULL;
    LONG width;
    UWORD len = 0;

    DPRINTF (LOG_DEBUG, "_intuition: IntuiTextLength() iText=0x%08lx\n", (ULONG)iText);

    if (!iText || !iText->IText)
        return 0;
    while (iText->IText[len])
        len++;
    InitRastPort(&rp);
    if (iText->ITextFont)
        f = OpenFont(iText->ITextFont);
    if (f)
        SetFont(&rp, f);
    width = TextLength(&rp, iText->IText, len);
    if (f)
        CloseFont(f);
    return width;
}

LONG _intuition_WBenchToBack ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    struct Screen *wbscreen;

    DPRINTF (LOG_DEBUG, "_intuition: WBenchToBack() called.\n");

    wbscreen = _intuition_find_workbench_screen(IntuitionBase);
    if (!wbscreen)
        return FALSE;

    _intuition_ScreenToBack(IntuitionBase, wbscreen);
    return TRUE;
}

LONG _intuition_WBenchToFront ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    struct Screen *wbscreen;
    
    DPRINTF (LOG_DEBUG, "_intuition: WBenchToFront() called.\n");
    
    wbscreen = _intuition_find_workbench_screen(IntuitionBase);
    if (!wbscreen)
    {
        /* Lazily open the Workbench screen.  Apps such as KickPascal 2
         * call WBenchToFront() (or just expect WB to exist) before
         * directly dereferencing IntuitionBase->ActiveScreen->Width/
         * Height to size their own windows.  On real Amiga, WB is
         * always open by the time apps run; in lxa it is opened
         * lazily, so do it here when first requested. */
        DPRINTF (LOG_DEBUG, "_intuition: WBenchToFront() lazy-opening Workbench screen.\n");
        (void)_intuition_OpenWorkBench(IntuitionBase);
        wbscreen = _intuition_find_workbench_screen(IntuitionBase);
        if (!wbscreen)
            return FALSE;
    }

    _intuition_ScreenToFront(IntuitionBase, wbscreen);
    return TRUE;
}

struct Window * _intuition_BuildSysRequest ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register struct IntuiText * bodyText __asm("a1"),
                                                        register struct IntuiText * posText __asm("a2"),
                                                        register struct IntuiText * negText __asm("a3"),
                                                        register ULONG flags __asm("d0"),
                                                        register UWORD width __asm("d1"),
                                                        register UWORD height __asm("d2"));

LONG _intuition_AutoRequest ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register const struct IntuiText * body __asm("a1"),
                                                        register const struct IntuiText * posText __asm("a2"),
                                                        register const struct IntuiText * negText __asm("a3"),
                                                        register ULONG pFlag __asm("d0"),
                                                        register ULONG nFlag __asm("d1"),
                                                        register UWORD width __asm("d2"),
                                                        register UWORD height __asm("d3"))
{
    /*
     * AutoRequest() is BuildSysRequest(), SysReqHandler() until the user
     * answers and FreeSysRequest() (RKRM; on AmigaOS 3.1 its window is the
     * system requester: title "System Request" without a reference window,
     * probe dos/volreq).  TRUE for the positive gadget or a pFlag event,
     * FALSE for the negative one or an nFlag event.
     */
    struct Window *w;
    LONG result = FALSE;

    DPRINTF (LOG_DEBUG, "_intuition: AutoRequest() window=0x%08lx pFlag=0x%08lx nFlag=0x%08lx %dx%d\n",
             (ULONG)window, pFlag, nFlag, (int)width, (int)height);

    w = _intuition_BuildSysRequest(IntuitionBase, window, (struct IntuiText *)body,
                                   (struct IntuiText *)posText, (struct IntuiText *)negText,
                                   pFlag | nFlag, width, height);
    if (!w || w == (struct Window *)1)
        return w ? TRUE : FALSE;
    for (;;)
    {
        ULONG idcmp = 0;
        LONG r;

        WaitPort(w->UserPort);
        r = _intuition_SysReqHandler(IntuitionBase, w, &idcmp, FALSE);
        if (r >= 0)
        {
            result = r != 0;
            break;
        }
        if (idcmp & pFlag)
        {
            result = TRUE;
            break;
        }
        if (idcmp & nFlag)
            break;
    }
    _intuition_FreeSysRequest(IntuitionBase, w);
    DPRINTF(LOG_DEBUG, "_intuition: AutoRequest() -> %s\n", result ? "TRUE" : "FALSE");
    return result;
}

/* the second layer of a GIMMEZEROZERO window, which is locked along */
static struct Layer *_refresh_border_layer(struct Window *window)
{
    struct Layer *border = window->BorderRPort ? window->BorderRPort->Layer : NULL;

    return border != window->WLayer ? border : NULL;
}

/*
 * BeginRefresh - Begin refresh cycle for a WFLG_SIMPLE_REFRESH window
 *
 * This is called in response to an IDCMP_REFRESHWINDOW message.
 * It sets up the layer for optimized refresh drawing (only damaged areas).
 *
 * The window's layers stay locked until EndRefresh(), in every case: also
 * without damage, or when none of it is left inside the window.  LayerInfo is
 * only locked while the layers are being locked (AmigaOS 3.1, probe
 * intuition/refreshlocks).
 */
VOID _intuition_BeginRefresh ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                               register struct Window * window __asm("a0"))
{
    struct Layer *layer;

    DPRINTF(LOG_DEBUG, "_intuition: BeginRefresh() window=0x%08lx\n", (ULONG)window);

    if (!window)
        return;

    layer = window->WLayer;
    if (!layer)
    {
        DPRINTF(LOG_DEBUG, "_intuition: BeginRefresh() window has no layer\n");
        return;
    }

    LockLayerInfo(&window->WScreen->LayerInfo);
    LockLayer(0, layer);
    if (_refresh_border_layer(window))
        LockLayer(0, _refresh_border_layer(window));
    UnlockLayerInfo(&window->WScreen->LayerInfo);

    /* without the memory for the damage's ClipRects the program draws in all
     * of the window: more than necessary, but EndRefresh() has its pair */
    BeginUpdate(layer);

    window->Flags |= WFLG_WINDOWREFRESH;

    /* Optionally: Clear the damaged areas to the background color
     * For WFLG_SIMPLE_REFRESH windows, the app is responsible for redrawing */
}

struct Window * _intuition_BuildSysRequest ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register struct IntuiText * bodyText __asm("a1"),
                                                        register struct IntuiText * posText __asm("a2"),
                                                        register struct IntuiText * negText __asm("a3"),
                                                        register ULONG flags __asm("d0"),
                                                        register UWORD width __asm("d1"),
                                                        register UWORD height __asm("d2"))
{
    struct EasyStruct easy;
    struct Window *reqWindow;
    char *body_buf;
    char *gad_buf;
    LONG body_len;
    LONG pos_len;
    LONG neg_len;
    const struct IntuiText *it;
    char *dst;
    
    DPRINTF (LOG_DEBUG, "_intuition: BuildSysRequest() body=%s\n", 
             (bodyText && bodyText->IText) ? (char *)bodyText->IText : "NULL");

    body_len = 0;
    for (it = bodyText; it; it = it->NextText)
    {
        if (it->IText)
            body_len += strlen((char *)it->IText);
        if (it->NextText)
            body_len++;
    }

    body_buf = (char *)AllocMem(body_len + 1, MEMF_PUBLIC | MEMF_CLEAR);
    if (!body_buf)
        return NULL;

    dst = body_buf;
    for (it = bodyText; it; it = it->NextText)
    {
        if (it->IText)
        {
            strcpy(dst, (char *)it->IText);
            dst += strlen(dst);
        }
        if (it->NextText)
            *dst++ = '\n';
    }
    *dst = '\0';

    pos_len = (posText && posText->IText) ? strlen((char *)posText->IText) : 0;
    neg_len = (negText && negText->IText) ? strlen((char *)negText->IText) : strlen("Cancel");
    gad_buf = (char *)AllocMem(pos_len + neg_len + 2, MEMF_PUBLIC | MEMF_CLEAR);
    if (!gad_buf)
    {
        FreeMem(body_buf, body_len + 1);
        return NULL;
    }

    /* without a positive text only the negative button (AmigaOS 3.1) */
    dst = gad_buf;
    if (posText && posText->IText)
    {
        strcpy(dst, (char *)posText->IText);
        dst += pos_len;
        *dst++ = '|';
    }
    if (negText && negText->IText)
        strcpy(dst, (char *)negText->IText);
    else
        strcpy(dst, "Cancel");

    /* the body's extent: the texts' right and bottom edges plus their
     * smallest LeftEdge/TopEdge (AmigaOS 3.1 reference) */
    {
        struct Screen *scr = (window && window->WScreen) ? window->WScreen
                                                         : _intuition_find_workbench_screen(IntuitionBase);
        struct RastPort *srp;

        /* the requester opens the Workbench when it is not open yet (ACE's
         * AIDE alert is its first window): measure on it, not on nothing */
        if (!scr && _intuition_OpenWorkBench(IntuitionBase))
            scr = _intuition_find_workbench_screen(IntuitionBase);
        srp = scr ? &scr->RastPort : NULL;
        WORD ew = 0, eh = 0, ml = 0x7fff, mt = 0x7fff;

        /* the texts' box, each in its ITextFont (else the screen
         * RastPort's font), with the same margin on both sides */
        for (it = bodyText; it; it = it->NextText)
        {
            WORD tw, fh;
            _sysreq_itext_size(srp, it, &tw, &fh);
            if (it->LeftEdge + tw > ew)
                ew = it->LeftEdge + tw;
            if (it->TopEdge + fh > eh)
                eh = it->TopEdge + fh;
            if (it->LeftEdge < ml)
                ml = it->LeftEdge;
            if (it->TopEdge < mt)
                mt = it->TopEdge;
        }
        if (bodyText)
        {
            ew += ml;
            eh += mt;
        }
        g_sysreq_w = ew;
        g_sysreq_h = eh;
    }

    easy.es_StructSize = sizeof(easy);
    easy.es_Flags = 0;
    /* NULL: the reference window's title, else "System Request" */
    easy.es_Title = NULL;
    easy.es_TextFormat = (UBYTE *)body_buf;
    easy.es_GadgetFormat = (UBYTE *)gad_buf;

    /* AmigaOS 3.1 sizes the requester from its texts: width and height
     * are ignored */
    (void)width;
    (void)height;
    g_sysreq_layout = TRUE;
    g_sysreq_body = bodyText;
    g_sysreq_pos = (posText && posText->IText) ? posText : NULL;
    g_sysreq_neg = (negText && negText->IText) ? negText : NULL;
    reqWindow = _intuition_BuildEasyRequestArgs(IntuitionBase, window, &easy, flags, NULL);
    g_sysreq_layout = FALSE;
    g_sysreq_body = g_sysreq_pos = g_sysreq_neg = NULL;

    FreeMem(gad_buf, pos_len + neg_len + 2);
    FreeMem(body_buf, body_len + 1);

    return reqWindow;
}

/*
 * EndRefresh - End refresh cycle for a WFLG_SIMPLE_REFRESH window
 *
 * This is called after the application has redrawn damaged areas.
 * If 'complete' is TRUE, the damage list is cleared. Otherwise,
 * more IDCMP_REFRESHWINDOW messages may follow.
 */
VOID _intuition_EndRefresh ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                             register struct Window * window __asm("a0"),
                             register LONG complete __asm("d0"))
{
    struct Layer *layer;

    /* GCC m68k move.w fix: sign-extend d-register LONG param (boolean) */
    complete = (LONG)(WORD)complete;

    DPRINTF(LOG_DEBUG, "_intuition: EndRefresh() window=0x%08lx complete=%ld\n",
            (ULONG)window, complete);

    if (!window)
        return;

    layer = window->WLayer;
    if (!layer)
    {
        DPRINTF(LOG_DEBUG, "_intuition: EndRefresh() window has no layer\n");
        return;
    }

    if (window->Flags & WFLG_WINDOWREFRESH)
    {
        EndUpdate(layer, complete ? TRUE : FALSE);
    }

    window->Flags &= ~WFLG_WINDOWREFRESH;

    if (complete)
    {
        layer->Flags &= ~LAYERREFRESH;
    }

    if (_refresh_border_layer(window))
        UnlockLayer(_refresh_border_layer(window));
    UnlockLayer(layer);
}

VOID _intuition_FreeSysRequest ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_intuition: FreeSysRequest() window=0x%08lx\n", (ULONG)window);
    
    if (window)
    {
        /* Free EasyReqData allocations if present */
        struct EasyReqData *erd = (struct EasyReqData *)window->UserData;
        if (erd)
        {
            /* Clear UserData before freeing to avoid double-free */
            window->UserData = NULL;
            /* unlink the requester's buttons, keep the system gadgets for
             * CloseWindow() */
            if (erd->first)
            {
                struct Gadget *g = erd->first, *next;
                WORD n;

                _intuition_RemoveGList(IntuitionBase, window, erd->first, erd->num_gadgets + 1);
                for (n = 0; n < erd->num_gadgets && g; n++)
                {
                    next = g->NextGadget;
                    _intuition_DisposeObject(IntuitionBase, (APTR)g);
                    g = next;
                }
            }
            if (erd->frame)
                _intuition_DisposeObject(IntuitionBase, erd->frame);
            if (erd->body)
                _intuition_DisposeObject(IntuitionBase, erd->body);
            if (erd->text_mem)
                FreeMem(erd->text_mem, erd->text_mem_size);
            if (erd->gadget_text_mem)
                FreeMem(erd->gadget_text_mem, erd->gadget_text_mem_size);
            if (erd->itext_mem)
                FreeMem(erd->itext_mem, erd->itext_mem_size);
            FreeMem(erd, sizeof(struct EasyReqData));
        }

        _intuition_CloseWindow(IntuitionBase, window);
    }
}

LONG _intuition_MakeScreen ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Screen * screen __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_intuition: MakeScreen() screen=0x%08lx\n", (ULONG)screen);
    
    /*
     * MakeScreen() builds the Copper list for a screen's ViewPort.
     * In lxa, we don't have real Copper hardware. The bitmap pointer
     * changes made by the caller (e.g., for double buffering) will
     * be picked up on the next VBlank display refresh.
     *
     * We just return success here - the actual update happens via
     * the subsequent RethinkDisplay() or WaitTOF() call.
     */
    
    graphics_screen_sync_viewport_bitmap(screen);

    return 0;  /* Success */
}

LONG _intuition_RemakeDisplay ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    DPRINTF (LOG_DEBUG, "_intuition: RemakeDisplay() called\n");
    
    /*
     * RemakeDisplay() rebuilds the entire display from all screens.
     * In lxa, we just wait for the next VBlank which will refresh
     * the display with current screen/viewport bitmaps.
     */
    WaitTOF();
    
    return 0;  /* Success */
}

LONG _intuition_RethinkDisplay ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    struct Screen *screen;

    DPRINTF (LOG_DEBUG, "_intuition: RethinkDisplay() called\n");
    
    /*
     * RethinkDisplay() is the Intuition-compatible way to merge
     * all screen Copper lists and load the View. In lxa this is
     * equivalent to waiting for VBlank which refreshes the SDL
     * display with the current bitmap contents.
     *
     * Per RKRM: "This call also does a WaitTOF()"
     */
    for (screen = IntuitionBase->FirstScreen; screen; screen = screen->NextScreen)
        graphics_screen_sync_viewport_bitmap(screen);

    WaitTOF();
    
    return 0;  /* Success */
}

APTR _intuition_AllocRemember ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Remember ** rememberKey __asm("a0"),
                                                        register ULONG size __asm("d0"),
                                                        register ULONG flags __asm("d1"))
{
    struct Remember *rem;
    APTR mem;
    
    DPRINTF (LOG_DEBUG, "_intuition: AllocRemember() rememberKey=0x%08lx, size=%ld, flags=0x%08lx\n",
             (ULONG)rememberKey, size, flags);

    /* a NULL key is not refused: AmigaOS 3.1 links the node at address 0
     * (probe intuition/remnull; Fred Fish show and LifeCycles rely on it) */

    /* Allocate the memory */
    mem = AllocMem(size, flags);
    if (!mem)
        return NULL;
    
    /* Allocate a Remember node to track this allocation */
    rem = AllocMem(sizeof(struct Remember), MEMF_CLEAR | MEMF_PUBLIC);
    if (!rem) {
        FreeMem(mem, size);
        return NULL;
    }
    
    /* Set up the Remember node */
    rem->Memory = mem;
    rem->RememberSize = size;
    
    /* Link it into the list */
    rem->NextRemember = *rememberKey;
    *rememberKey = rem;
    
    DPRINTF (LOG_DEBUG, "_intuition: AllocRemember() -> mem=0x%08lx\n", (ULONG)mem);
    
    return mem;
}

VOID _intuition_private0 ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_intuition", "private0");
}

VOID _intuition_FreeRemember ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Remember ** rememberKey __asm("a0"),
                                                        register BOOL reallyForget __asm("d0"))
{
    struct Remember *rem, *next;
    
    DPRINTF (LOG_DEBUG, "_intuition: FreeRemember() rememberKey=0x%08lx, reallyForget=%d\n",
             (ULONG)rememberKey, reallyForget);
    
    if (!rememberKey)
        return;
    
    rem = *rememberKey;
    
    while (rem) {
        next = rem->NextRemember;
        
        if (reallyForget && rem->Memory) {
            /* Free the allocated memory */
            FreeMem(rem->Memory, rem->RememberSize);
        }
        
        /* Free the Remember node itself */
        FreeMem(rem, sizeof(struct Remember));
        
        rem = next;
    }
    
    *rememberKey = NULL;
}

ULONG _intuition_LockIBase ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register ULONG dontknow __asm("d0"))
{
    /*
     * LockIBase() locks access to IntuitionBase for safe reading.
     * Per RKRM: The return value is a ULONG lock token that must be
     * passed to UnlockIBase().  On real AmigaOS 2.0+, this value is
     * used internally but the convention is that 0 is returned when
     * there is no contention.  Many applications (e.g. PPaint) check
     * the return value with tst.w/bne and treat non-zero as an error.
     * We therefore return 0 to stay compatible.
     */
    DPRINTF (LOG_DEBUG, "_intuition: LockIBase() dontknow=0x%08lx\n", dontknow);
    if (!IntuitionBase->ActiveScreen)
    {
        DPRINTF (LOG_DEBUG, "_intuition: LockIBase() opening Workbench (ActiveScreen was NULL)\n");
        (void)_intuition_OpenWorkBench(IntuitionBase);
    }
    _ibase_lock(1);
    return 0;  /* Return 0 — apps treat non-zero as failure */
}

VOID _intuition_UnlockIBase ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register ULONG ibLock __asm("a0"))
{
    /*
     * UnlockIBase() releases the lock obtained from LockIBase(), which keeps
     * nobody but the timer event waiting here (_timer_input()).
     */
    DPRINTF (LOG_DEBUG, "_intuition: UnlockIBase() ibLock=0x%08lx\n", ibLock);
    _ibase_lock(-1);
}

LONG _intuition_GetScreenData ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register APTR buffer __asm("a0"),
                                                        register UWORD size __asm("d0"),
                                                        register UWORD type __asm("d1"),
                                                        register const struct Screen * screen __asm("a1"))
{
    /*
     * GetScreenData() copies data from a screen into a buffer.
     * If 'screen' is NULL, it uses the default screen based on 'type'.
     * type: WBENCHSCREEN (1) = Workbench screen, CUSTOMSCREEN (15) = specific screen.
     * Returns TRUE on success, FALSE on failure.
     */
    DPRINTF (LOG_DEBUG, "_intuition: GetScreenData() buffer=0x%08lx size=%u type=%u screen=0x%08lx\n",
             (ULONG)buffer, (unsigned)size, (unsigned)type, (ULONG)screen);
    
    if (!buffer || size == 0) {
        return FALSE;
    }
    
    /* the screen argument counts for CUSTOMSCREEN only: GFA-BASIC passes
     * garbage with WBENCHSCREEN (probe intuition/screenzero) */
    const struct Screen *src = ((type & SCREENTYPE) == WBENCHSCREEN) ? NULL : screen;
    
    /* If screen is NULL, get screen based on type */
    if (!src) {
        if ((type & SCREENTYPE) == WBENCHSCREEN) {
            /* the Workbench screen; AmigaOS 3.1 always has it open (an
             * application sizing its screen from it - BlitzBasic2 - needs
             * real data) */
            src = _intuition_find_workbench_screen(IntuitionBase);
            if (!src && _intuition_OpenWorkBench(IntuitionBase))
                src = _intuition_find_workbench_screen(IntuitionBase);
            if (!src)
                src = IntuitionBase->FirstScreen;
        }
    }
    
    if (!src) {
        DPRINTF (LOG_WARNING, "_intuition: GetScreenData() - no screen available\n");
        return FALSE;
    }
    
    /* Copy screen data to buffer (limited by size) */
    UWORD copy_size = size < sizeof(struct Screen) ? size : sizeof(struct Screen);
    const char *sp = (const char *)src;
    char *dp = (char *)buffer;
    for (UWORD i = 0; i < copy_size; i++) {
        dp[i] = sp[i];
    }
    
    return TRUE;
}

/* The highlight of a selected gadget over what is there: its box or a frame
 * around it complemented.  Twice is none, on AmigaOS 3.1 too: a gadget whose
 * imagery does not cover its box loses it with every second refresh (probe
 * intuition/gadhigh).  GFLG_GADGHIMAGE is imagery, see _render_gadget(). */
static void _draw_highlight(const struct RastPort *window_rp, const struct Gadget *gad,
                            LONG left, LONG top, LONG width, LONG height)
{
    struct RastPort own, *rp = &own;
    LONG right = left + width - 1, bottom = top + height - 1;
    UWORD how = gad->Flags & GFLG_GADGHIGHBITS;

    if (width <= 0 || height <= 0)
        return;
    _own_rastport(rp, window_rp, NULL);
    SetDrMd(rp, COMPLEMENT);
    SetAPen(rp, 0xFF);  /* all planes */
    if (how == GFLG_GADGHCOMP)
    {
        RectFill(rp, left, top, right, bottom);
    }
    else if (how == GFLG_GADGHBOX)
    {
        RectFill(rp, left - 4, top - 2, right + 4, top - 1);
        RectFill(rp, left - 4, bottom + 1, right + 4, bottom + 2);
        RectFill(rp, left - 4, top, left - 1, bottom);
        RectFill(rp, right + 1, top, right + 4, bottom);
    }
}

/* a gadget's highlight goes on or off */
static void _complement_gadget_area(struct Window *window, struct Requester *req, struct Gadget *gad)
{
    struct RastPort *rp;
    LONG left, top, width, height;
    
    if (!window || !gad || !window->RPort) return;

    /* system gadgets show their IDS_SELECTED image instead */
    if (_is_sys_gadget(gad))
    {
        _render_sys_gadget(window, gad);
        return;
    }

    /* a BOOPSI gadget draws its own selected state */
    if ((gad->GadgetType & GTYP_GTYPEMASK) == GTYP_CUSTOMGADGET)
        return;

    rp = _gadget_rport(window, req, gad);
    if (!rp)
        return;
    _calculate_gadget_box(window, req, gad, &left, &top, &width, &height);
    
    DPRINTF(LOG_DEBUG, "_intuition: _complement_gadget_area() gad=0x%08lx at (%ld,%ld) %ldx%ld flags=0x%04x\n",
            (ULONG)gad, left, top, width, height, (unsigned)gad->Flags);
    
    _draw_highlight(rp, gad, left, top, width, height);
}

static void _render_gadget(struct Window *window, struct Requester *req, struct Gadget *gad)
{
    if (gad)
        _render_gadget_as(window, req, gad, gad->GadgetType & GTYP_GTYPEMASK);
}

/* kind: how it is drawn, a gadget object's class may use the code for GTYP_PROPGADGET
 * or GTYP_STRGADGET */
static void _render_gadget_as(struct Window *window, struct Requester *req, struct Gadget *gad, UWORD kind)
{
    /* a string gadget that is active keeps its image as it is (AmigaOS 3.1,
     * probe intuition/imagestate) */
    _render_gadget_ex(window, req, gad, kind, (gad->Flags & GFLG_SELECTED) && kind == GTYP_STRGADGET ?
                                              GADGET_NO_IMAGE : GADGET_ALL);
}

/* Render a single gadget; what: GADGET_...  Its layer is locked, also for
 * GM_RENDER, and it is not removed meanwhile (AmigaOS 3.1, probes
 * intuition/gadlocks, gadbusy). */
static void _render_gadget_ex(struct Window *window, struct Requester *req, struct Gadget *gad, UWORD kind, UBYTE what)
{
    struct RastPort *rp;
    struct Layer *layer;
    struct LxaUnclip clip;
    struct LxaUse use;

    if (!window || !gad)
        return;
    rp = _gadget_rport(window, req, gad);
    if (!rp)
        return;
    layer = rp->Layer;
    if (layer)
        LockLayerRom(layer);
    lxa_clip_off(layer, &clip);
    _use_add(&use, window);
    _render_gadget_locked(window, req, gad, kind, what);
    _use_end(&use);
    lxa_clip_on(layer, &clip);
    if (layer)
        UnlockLayerRom(layer);
}

static void _render_gadget_locked(struct Window *window, struct Requester *req, struct Gadget *gad, UWORD kind,
                                  UBYTE what)
{
    struct RastPort *rp, own;
    LONG left, top, width, height;
    
    if (_is_sys_gadget(gad))
    {
        _render_sys_gadget(window, gad);
        return;
    }

    DPRINTF(LOG_DEBUG, "_intuition: _render_gadget() gad=0x%08lx type=0x%04x flags=0x%04x GadgetRender=0x%08lx\n",
            (ULONG)gad, (unsigned)gad->GadgetType, (unsigned)gad->Flags, (ULONG)gad->GadgetRender);

    /* BOOPSI custom gadget: dispatch GM_RENDER on its class.
     * The gadget object was created by NewObjectA() with a proper _Object
     * header preceding it, so OCLASS() is valid.
     */
    if (kind == GTYP_CUSTOMGADGET)
    {
        struct Hook *ch = (struct Hook *)gad->MutualExclude;
        if (ch ? ch->h_Entry != NULL : OCLASS((Object *)gad) != NULL)
        {
            struct GadgetInfo gi;
            struct gpRender gpr;

            _cg_ginfo(window, req, gad, &gi);
            gpr.MethodID = GM_RENDER;
            gpr.gpr_GInfo = &gi;
            _own_rastport(&own, gi.gi_RastPort, window->IFont);
            gpr.gpr_RPort = &own;
            gpr.gpr_Redraw = GREDRAW_REDRAW;

            _custom_gadget_call(gad, (Msg)&gpr, NULL);
            _cg_ginfo_free(&gi);
        }
        return;
    }
    
    _calculate_gadget_box(window, req, gad, &left, &top, &width, &height);
    _own_rastport(&own, _gadget_rport(window, req, gad), window->IFont);
    rp = &own;

    /* GadTools draws its own gadgets (frames, labels, images) */
    if (_gadtools_IsGadTools(gad) && _gadtools_RenderGadget(window, gad, rp, left, top))
        return;
    
    /* Draw gadget imagery.
     * Per RKRM: GadgetRender determines the gadget's visual appearance.
     * - If GFLG_GADGIMAGE is set, GadgetRender points to an Image.
     * - If GFLG_GADGIMAGE is NOT set, GadgetRender points to a Border.
     * A selected GFLG_GADGHIMAGE gadget shows SelectRender instead, nothing
     * when there is none (AmigaOS 3.1, probe intuition/gadhigh).
     */
    APTR render = (gad->Flags & GFLG_SELECTED) && (gad->Flags & GFLG_GADGHIGHBITS) == GFLG_GADGHIMAGE &&
                  kind == GTYP_BOOLGADGET ? gad->SelectRender : gad->GadgetRender;

    if (kind == GTYP_PROPGADGET && gad->SpecialInfo)
    {
        /* GadgetRender is the knob: drawn with the container below */
    }
    else if (gad->Flags & GFLG_GADGIMAGE)
    {
        if (render && what == GADGET_ALL)
        {
            struct DrawInfo *dri = _intuition_GetScreenDrawInfo(IntuitionBase, window->WScreen);

            _intuition_DrawImageState(IntuitionBase, rp, (struct Image *)render, left, top,
                                      _gadget_image_state(window, req, gad), dri);
            _intuition_FreeScreenDrawInfo(IntuitionBase, window->WScreen, dri);
        }
    }
    else if (render)
    {
        _intuition_DrawBorder(IntuitionBase, rp, (struct Border *)render, left, top);
    }

    /* in the texts' own fonts (probe intuition/imagestate) */
    if (gad->GadgetText && what != GADGET_KNOB)
        _intuition_PrintIText(IntuitionBase, rp, gad->GadgetText, left, top);

    /* Proportional gadget: container and knob as AmigaOS 3.1 draws them
     * (tests/probes/intuition/propgad.ref.out).  The layout is in
     * _prop_layout(); Intuition stores the container size and knob inset in
     * the PropInfo and the knob box in the AUTOKNOB Image.
     *
     *  - old look: a frame (1 pixel top/bottom, 2 pixels left/right) and a
     *    solid knob in the window's BlockPen, the container in its DetailPen;
     *    PROPBORDERLESS drops the frame;
     *  - PROPNEWLOOK: a 1 pixel SHADOWPEN frame around a SHADOWPEN and
     *    BACKGROUNDPEN dither (shadow where x + y is odd), a SHINEPEN knob
     *    with shadow ends along each free axis; PROPBORDERLESS drops the
     *    frame and the knob gets a shadow right column and bottom row
     *    instead.  In a window border the border's own pen takes the place of
     *    background and shine, and the PROPBORDERLESS knob gets a shine left
     *    column and top row as well.  The border of an active window has the
     *    shadow's pen on a screen without the new look (no SA_Pens): there the
     *    dither keeps the background and the frame is drawn in it, on a
     *    new-look screen with such pens it is all one colour (probe
     *    intuition/propborder).
     */
    if (kind == GTYP_PROPGADGET && gad->SpecialInfo &&
        width > 0 && height > 0)
    {
        struct PropInfo *pi = (struct PropInfo *)gad->SpecialInfo;
        struct PropLayout pl;
        WORD x0 = (WORD)left, y0 = (WORD)top;
        WORD x1 = (WORD)(left + width - 1), y1 = (WORD)(top + height - 1);
        BOOL newlook = (pi->Flags & PROPNEWLOOK) != 0;
        BOOL borderless = (pi->Flags & PROPBORDERLESS) != 0;
        BOOL in_border = !req && window && _gadget_in_border(gad);
        const UWORD *pens = window ? _intuition_screen_pens(window->WScreen) : lxa_default_pens();
        UWORD shadow = pens[SHADOWPEN], ground = pens[BACKGROUNDPEN], knob_pen = pens[SHINEPEN];
        UWORD frame = shadow, block = window ? window->BlockPen : 1, detail = window ? window->DetailPen : 0;
        struct Image *own;

        if (in_border)
        {
            BOOL active = (window->Flags & WFLG_WINDOWACTIVE) != 0;

            /* held: in the shine's pen (probe intuition/propgheld) */
            if (!(pi->Flags & KNOBHIT))
                knob_pen = pens[active ? FILLPEN : BACKGROUNDPEN];
            if (!(_screen_sysi_size(window->WScreen) & LXA_SYSI_LOOK))
                ground = pens[active ? FILLPEN : BACKGROUNDPEN];
            else if (active)
                frame = ground;
        }

        _prop_layout(pi, (WORD)width, (WORD)height, &pl);
        pi->CWidth = (UWORD)width;
        pi->CHeight = (UWORD)height;
        pi->LeftBorder = (UWORD)pl.lb;
        pi->TopBorder = (UWORD)pl.tb;

        SetDrMd(rp, JAM2);
        if (what == GADGET_KNOB)
        {
            /* the container where the knob was; its Image still says where */
            const struct Image *old = (const struct Image *)gad->GadgetRender;

            x0 += pl.lb + old->LeftEdge;
            y0 += pl.tb + old->TopEdge;
            x1 = x0 + old->Width - 1;
            y1 = y0 + old->Height - 1;
        }
        else if (!borderless)
        {
            SetAPen(rp, newlook ? frame : block);
            RectFill(rp, x0, y0, x1, y1);
            x0 += newlook ? 1 : 2;
            x1 -= newlook ? 1 : 2;
            y0++;
            y1--;
        }
        if (x0 <= x1 && y0 <= y1)
        {
            if (newlook)
            {
                static const UWORD dither[2] = { 0x5555, 0xAAAA };
                SetAfPt(rp, (UWORD *)dither, 1);
                SetAPen(rp, shadow);
                SetBPen(rp, ground);
                RectFill(rp, x0, y0, x1, y1);
                SetAfPt(rp, NULL, 0);
            }
            else
            {
                SetAPen(rp, detail);
                RectFill(rp, x0, y0, x1, y1);
            }
        }

        if (pi->Flags & AUTOKNOB)
        {
            struct Image *knob = (struct Image *)gad->GadgetRender;
            WORD kx0 = (WORD)(left + pl.lb + pl.kx), ky0 = (WORD)(top + pl.tb + pl.ky);
            WORD kx1 = kx0 + pl.kw - 1, ky1 = ky0 + pl.kh - 1;

            if (knob)
            {
                knob->LeftEdge = pl.kx;
                knob->TopEdge = pl.ky;
                knob->Width = pl.kw;
                knob->Height = pl.kh;
            }
            if (pl.kw > 0 && pl.kh > 0)
            {
                if (!newlook)
                {
                    SetAPen(rp, block);
                    if ((gad->Flags & GFLG_SELECTED) && (pi->Flags & KNOBHIT))
                    {
                        /* held: inverted (probe intuition/propdrag) */
                        RectFill(rp, kx0, ky0, kx1, ky1);
                        SetDrMd(rp, COMPLEMENT);
                    }
                    RectFill(rp, kx0, ky0, kx1, ky1);
                    SetDrMd(rp, JAM2);
                }
                else
                {
                    SetAPen(rp, knob_pen);
                    RectFill(rp, kx0, ky0, kx1, ky1);
                    if (borderless && in_border)
                    {
                        SetAPen(rp, pens[SHINEPEN]);
                        RectFill(rp, kx0, ky0, kx1, ky0);
                        RectFill(rp, kx0, ky0, kx0, ky1);
                    }
                    SetAPen(rp, shadow);
                    if (borderless)
                    {
                        RectFill(rp, kx1, ky0, kx1, ky1);
                        RectFill(rp, kx0, ky1, kx1, ky1);
                    }
                    else
                    {
                        if (pi->Flags & FREEVERT)
                        {
                            RectFill(rp, kx0, ky0, kx1, ky0);
                            RectFill(rp, kx0, ky1, kx1, ky1);
                        }
                        if (pi->Flags & FREEHORIZ)
                        {
                            RectFill(rp, kx0, ky0, kx0, ky1);
                            RectFill(rp, kx1, ky0, kx1, ky1);
                        }
                    }
                }
            }
        }
        else if ((own = _prop_own_knob(gad, &pl)))
        {
            /* the image says where it is, as AUTOKNOB's does */
            own->LeftEdge = pl.kx;
            own->TopEdge = pl.ky;
            _intuition_DrawImage(IntuitionBase, rp, own, (WORD)(left + pl.lb), (WORD)(top + pl.tb));
            if ((gad->Flags & GFLG_SELECTED) && (pi->Flags & KNOBHIT) && pl.kw > 0 && pl.kh > 0)
            {
                WORD kx0 = (WORD)(left + pl.lb + pl.kx), ky0 = (WORD)(top + pl.tb + pl.ky);

                /* held: inverted, with the new look too (probe intuition/propdrag) */
                SetDrMd(rp, COMPLEMENT);
                RectFill(rp, kx0, ky0, kx0 + pl.kw - 1, ky0 + pl.kh - 1);
                SetDrMd(rp, JAM2);
            }
        }
    }

    /* Render string gadget buffer contents.
     * Per RKRM, Intuition renders the string contents inside the gadget area.
     * The border/image (GadgetRender) provides the visual frame, and Intuition
     * draws the actual editable text buffer on top.
     */
    if (kind == GTYP_STRGADGET)
    {
        struct StringInfo *si = (struct StringInfo *)gad->SpecialInfo;
        if (si && si->Buffer)
        {
            /* AmigaOS 3.1 (tests/probes/intuition/strgad): rendering takes
             * the buffer as it is now - NumChars is recomputed, a DispPos
             * that is not needed to show the cursor is reset - and draws
             * the text from the gadget's top left corner (baseline at top
             * + font baseline), justified per GACT_STRINGCENTER/RIGHT, with
             * a full-height block cursor (COMPLEMENT) when the gadget is
             * selected. */
            struct StringExtend *ext = _string_extend(gad);
            struct TextFont *old_font = rp->Font;
            UBYTE text_pen = 1, back_pen = 0;
            WORD fit, disp, textX, textY = top, box;

            /* a StringExtend (strgclass too) brings a font and pens, clears
             * the whole gadget and centres the text in its height (probe
             * intuition/gadgetpens) */
            if (ext)
            {
                const UBYTE *pens = gad->Flags & GFLG_SELECTED ? ext->ActivePens : ext->Pens;

                text_pen = pens[0];
                back_pen = pens[1];
                if (ext->Font)
                    SetFont(rp, ext->Font);
                if (rp->TxHeight < height)
                    textY += (height - rp->TxHeight) / 2;
            }
            box = lxa_string_box(rp, (WORD)width);
            fit = lxa_string_layout(rp, gad, box);
            disp = si->DispPos;
            textX = left + si->CLeft;

            /* 3.1 clears the cells only, not the rest of the gadget (probe
             * intuition/strwidth) */
            SetDrMd(rp, JAM2);
            SetAPen(rp, back_pen);
            if (ext)
                RectFill(rp, left, top, left + width - 1, top + height - 1);
            else if (box > 0)
            {
                RectFill(rp, left, top, left + box - 1,
                         top + (rp->TxHeight && rp->TxHeight < height ? rp->TxHeight : height) - 1);
            }

            SetAPen(rp, text_pen);
            SetBPen(rp, back_pen);
            Move(rp, textX, textY + rp->TxBaseline);
            if (fit > 0)
                Text(rp, si->Buffer + disp, fit);

            /* Draw cursor if gadget is active (selected) */
            if ((gad->Flags & GFLG_SELECTED) && box > 0)
            {
                WORD cw, cx = textX + lxa_string_cursor(rp, si, &cw);
                WORD ch = rp->TxHeight ? rp->TxHeight : 8;

                if (ch > height)
                    ch = height;
                SetAPen(rp, 1);
                SetDrMd(rp, COMPLEMENT);
                RectFill(rp, cx, textY, cx + cw - 1, textY + ch - 1);
                SetDrMd(rp, JAM2);
            }
            if (rp->Font != old_font)
                SetFont(rp, old_font);
        }
    }

    /* (a knob alone is drawn as if it were enabled: probe intuition/propgborder) */
    if ((gad->Flags & (GFLG_DISABLED | GFLG_IMAGEDISABLE)) == GFLG_DISABLED && what != GADGET_KNOB)
    {
        /* in the window's BlockPen (probe intuition/gadgetpens) */
        lxa_ghost_rect_pen(rp, left, top, left + width - 1, top + height - 1, window->BlockPen, 1);
    }

    /* over the ghosting too (same probe) */
    if ((gad->Flags & GFLG_SELECTED) && kind == GTYP_BOOLGADGET)
        _draw_highlight(rp, gad, left, top, width, height);
}

VOID _intuition_RefreshGList ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Gadget * gadgets __asm("a0"),
                                                        register struct Window * window __asm("a1"),
                                                        register struct Requester * requester __asm("a2"),
                                                        register WORD numGad __asm("d0"))
{
    struct Gadget *gad = gadgets;
    struct Requester *req;
    struct LxaGtDraw pass;

    DPRINTF (LOG_DEBUG, "_intuition: RefreshGList() gadgets=0x%08lx win=0x%08lx req=0x%08lx num=%d\n",
             (ULONG)gadgets, (ULONG)window, (ULONG)requester, numGad);
             
    if (!window || !gadgets) return;

    req = requester;
    if (!_draws_in_requester(window, &req, gad))
        return;

    _gadtools_PassBegin(&pass);
    _render_gadget_range_reverse(window, req, gad, numGad, LXA_GADGETS_ALL, TRUE);
    _gadtools_DrawEnd(&pass);
}

/* What the handlers left of input.device's own timer event; NULL: is the one before
 * done now?  FALSE: it waits (_timer_input()). */
BOOL _intuition_timer_events(struct InputEvent *iEvent)
{
    if (g_tick_is_late)
    {
        if (_calls_under_way(g_late_turn))
        {
            if ((LONG)(emucall0(EMU_CALL_TIMER_FRAMES) - g_late_since) < CALL_LIMIT)
                return FALSE;
            _calls_give_up(g_late_turn);
        }
        g_tick_is_late = FALSE;
        _timer_input(&g_late_tick);
        return TRUE;
    }
    g_tick_may_wait = TRUE;
    _intuition_process_input_events(IntuitionBase, iEvent, FALSE);
    g_tick_may_wait = FALSE;
    return !g_tick_is_late;
}

BOOL _intuition_tick_is_late(VOID)
{
    return g_tick_is_late;
}

UWORD _intuition_AddGList ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register struct Gadget * gadget __asm("a1"),
                                                        register UWORD position __asm("d0"),
                                                        register WORD numGad __asm("d1"),
                                                        register struct Requester * requester __asm("a2"))
{
    struct Gadget **insert_link;
    struct Gadget *scan;
    struct Gadget *last;
    WORD remaining;
    UWORD actual_position;

    DPRINTF (LOG_DEBUG, "_intuition: AddGList() window=0x%08lx gadget=0x%08lx pos=%d numGad=%d req=0x%08lx\n",
             (ULONG)window, (ULONG)gadget, position, numGad, (ULONG)requester);

    if (!window || !gadget || numGad == 0)
        return (UWORD)-1;

    last = gadget;
    remaining = numGad;
    while (last->NextGadget && remaining != 1)
    {
        last = last->NextGadget;
        if (remaining > 0)
            remaining--;
    }

    Forbid();
    insert_link = &window->FirstGadget;
    actual_position = 0;

    if (position == (UWORD)-1)
    {
        while (*insert_link)
        {
            insert_link = &(*insert_link)->NextGadget;
            actual_position++;
        }
    }
    else
    {
        while (*insert_link && actual_position < position)
        {
            insert_link = &(*insert_link)->NextGadget;
            actual_position++;
        }
    }

    scan = *insert_link;
    *insert_link = gadget;
    last->NextGadget = scan;
    Permit();

    {
        struct Gadget *init = gadget;
        WORD init_remaining = numGad;

        while (init && (init_remaining == -1 || init_remaining > 0))
        {
            _init_string_gadget_info(init);
            _sniff_border_gadget(window, requester, init);
            _gadget_ask_image(requester, init);
            _layout_custom_gadget(window, requester, init, TRUE);
            init = init->NextGadget;
            if (init_remaining > 0)
                init_remaining--;
        }
    }

    /* AmigaOS 3.1 does not draw added gadgets: the application calls
     * RefreshGList() (tests/probes/intuition/strgad: NumChars stays 0) */

    return actual_position;
}

UWORD _intuition_RemoveGList ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * remPtr __asm("a0"),
                                                        register struct Gadget * gadget __asm("a1"),
                                                        register WORD numGad __asm("d0"))
{
    struct Gadget **link;
    struct Gadget *last, *string;
    WORD remaining, ended = 0;
    UWORD position;

    DPRINTF (LOG_DEBUG, "_intuition: RemoveGList() window=0x%08lx gadget=0x%08lx numGad=%d\n",
             (ULONG)remPtr, (ULONG)gadget, numGad);

    if (!remPtr || !gadget || numGad == 0)
        return (UWORD)-1;

    Forbid();
    for (;;)
    {
        link = &remPtr->FirstGadget;
        position = 0;
        while (*link && *link != gadget)
        {
            link = &(*link)->NextGadget;
            position++;
        }

        if (!*link)
        {
            Permit();
            return (UWORD)-1;
        }

        last = gadget;
        remaining = numGad;
        while (last->NextGadget && remaining != 1)
        {
            last = last->NextGadget;
            if (remaining > 0)
                remaining--;
        }

        /* the user is let finish with a gadget he holds (AmigaOS 3.1, probe
         * intuition/gadheld) */
        if (_gadget_in_list(g_held_gadget, gadget, last) && !_input_device_is_task(FindTask(NULL)))
            _wait_lending();
        else if (!_gadgets_busy(remPtr, gadget, last, &string, &ended))
            break;
    }

    *link = last->NextGadget;
    Permit();
    if (string)
        _string_gadget_leave(remPtr, NULL, string);

    return position;
}

VOID _intuition_ActivateWindow ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_intuition: ActivateWindow() window=0x%08lx\n", (ULONG)window);

    struct Window *prevActive;
    struct LxaUse use;
    BOOL done;

    /* AmigaOS 3.1 reference (probe intuition/activate): activating the
     * already active window still sends it IDCMP_ACTIVEWINDOW (AmigaOberon's
     * OEd sets its IDCMP after OpenWindow and waits for that message) */
    Forbid();
    done = !_window_is_open(window);    /* also NULL: nothing happens (probe intuition/activatenone) */
    if (!done && IntuitionBase->ActiveWindow == window)
    {
        _post_idcmp_message(window, IDCMP_ACTIVEWINDOW, 0, 0, window, 0, 0);
        done = TRUE;
    }
    Permit();
    if (done || _activation_waits(window))
        return;
    _active_gadget_end();

    /* Of the application's gadgets 3.1 redraws only border gadgets
     * (tests/probes/intuition/gadinfo) */
    prevActive = _active_window_change(IntuitionBase, window);
    if (prevActive == window)
        return;
    _draw_deactivated(prevActive, IntuitionBase->ActiveScreen);

    /* it may be another task's (CloseWindow() of the active one) */
    if (_hold_begin(&use, NULL, window))
    {
        /* the state the last menu session left in the strip goes (probe
         * intuition/menuflags) */
        if (!g_menu_mode)
            _menu_clear_session_flags(window->MenuStrip);
        _post_idcmp_message(window, IDCMP_ACTIVEWINDOW, 0, 0,
                            window, 0, 0);
        /* Re-render frame to show active title bar colors */
        _render_window_frame_ex(window, LXA_GADGETS_BORDER);
        _screen_title_changed(window->WScreen, window->ScreenTitle);
        _hold_end(&use);
    }
}

VOID _intuition_RefreshWindowFrame ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_intuition: RefreshWindowFrame() window=0x%08lx\n", (ULONG)window);
    
    if (window)
    {
        _render_window_frame(window);
    }
}

/* the caller has the window in use */
static LONG _activate_gadget(struct Gadget *gadget, struct Window *window, struct Requester *requester)
{
    UWORD gadget_type;
    BOOL already, there, custom;

    DPRINTF (LOG_DEBUG, "_intuition: ActivateGadget() gad=0x%08lx win=0x%08lx type=0x%04x\n",
             (ULONG)gadget, (ULONG)window, gadget ? gadget->GadgetType : 0);
    
    if (!gadget || (!window && !requester))
        return FALSE;

    if (gadget->Flags & GFLG_DISABLED)
        return FALSE;

    gadget_type = gadget->GadgetType & GTYP_GTYPEMASK;
    /* AmigaOS 3.1 reference: ActivateGadget() on a boolean gadget succeeds
     * (returns TRUE) but does not select it; only string and custom gadgets
     * become the active input gadget. */
    if (gadget_type != GTYP_STRGADGET && gadget_type != GTYP_CUSTOMGADGET)
        return TRUE;

    if (gadget_type == GTYP_CUSTOMGADGET && (gadget->Activation & GACT_ACTIVEGADGET))
        return FALSE;

    /* not in a window that is not the active one, nor while the user holds
     * something (AmigaOS 3.1, probe intuition/actgadget) */
    if ((window && window != IntuitionBase->ActiveWindow) || _user_holds())
        return FALSE;

    already = g_active_gadget == gadget;
    if (window && !already)
    {
        /* one in a requester has to be named with it, and that shown; while another
         * one is active nothing happens (AmigaOS 3.1, probes intuition/reqstr,
         * reqcust) */
        struct Requester *req = _gadget_requester(window, gadget);

        if (req && !requester)
            return TRUE;
        if ((requester && req != requester) || g_active_gadget || g_cg_gad)
            return FALSE;
    }
    there = window && _gadget_there(window, requester, gadget);
    if (!already)
        _active_gadget_end();

    /* ... unless the window or the user went on meanwhile, or the gadget is gone */
    Forbid();
    if ((window && window != IntuitionBase->ActiveWindow) || _user_holds() ||
        (there && !_gadget_there(window, requester, gadget)))
    {
        Permit();
        return FALSE;
    }
    custom = window && _cg_wants_input(gadget);
    if (!custom)
    {
        /* Per RKRM, ActivateGadget() is primarily used for string gadgets.
         * It makes the gadget the active input gadget so it receives keyboard input.
         */
        _set_active_gadget(gadget, window, requester);
    }
    Permit();

    /* a BOOPSI gadget becomes the active gadget with GM_GOACTIVE (no
     * input event) */
    if (custom)
    {
        _cg_goactive(window, requester, gadget, NULL, window->WScreen->MouseX, window->WScreen->MouseY);
        return g_cg_gad == gadget;
    }

    if (!already && window && (gadget->Activation & GACT_IMMEDIATE))
        _post_idcmp_message(window, IDCMP_GADGETDOWN, 0, 0, gadget, window->MouseX, window->MouseY);
    
    /* Mark gadget as selected (active) */
    if (gadget_type == GTYP_STRGADGET)
        gadget->Flags |= GFLG_SELECTED;
    
    /* For string gadgets, recompute NumChars from current buffer contents.
     * The caller may have modified the buffer (e.g., updateStrGad pattern:
     * RemoveGList + strcpy + AddGList + ActivateGadget). We don't touch
     * BufferPos since the caller may have set it intentionally. */
    if ((gadget->GadgetType & GTYP_GTYPEMASK) == GTYP_STRGADGET)
    {
        struct StringInfo *si = (struct StringInfo *)gadget->SpecialInfo;
        if (si && si->Buffer)
        {
            WORD len = 0;
            while (si->Buffer[len] != '\0' && len < si->MaxChars)
                len++;
            si->NumChars = len;
        }
        if (!already)
            _string_gadget_begin(gadget);
        /* the active string gadget shows its cursor (AmigaOS 3.1) */
        _render_gadget(window, requester, gadget);
    }

    return TRUE;
}

LONG _intuition_ActivateGadget ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Gadget * gadget __asm("a0"),
                                                        register struct Window * window __asm("a1"),
                                                        register struct Requester * requester __asm("a2"))
{
    struct LxaUse use;
    LONG ok;

    if (window && !_use_begin(&use, NULL, window))
        return FALSE;
    ok = _activate_gadget(gadget, window, requester);
    if (window)
        _use_end(&use);
    return ok;
}

/* a single gadget that is drawn already: only its knob, where it was and where it
 * is, and nothing when it stays there (AmigaOS 3.1, probe intuition/modifyprop) */
VOID _intuition_NewModifyProp ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Gadget * gadget __asm("a0"),
                                                        register struct Window * window __asm("a1"),
                                                        register struct Requester * requester __asm("a2"),
                                                        register UWORD flags __asm("d0"),
                                                        register UWORD horizPot __asm("d1"),
                                                        register UWORD vertPot __asm("d2"),
                                                        register UWORD horizBody __asm("d3"),
                                                        register UWORD vertBody __asm("d4"),
                                                        register WORD numGad __asm("d5"))
{
    struct Requester *req;
    struct PropInfo *pi;
    UWORD old_flags;

    DPRINTF (LOG_DEBUG, "_intuition: NewModifyProp() gadget=0x%08lx window=0x%08lx req=0x%08lx numGad=%d\n",
             (ULONG)gadget, (ULONG)window, (ULONG)requester, (int)numGad);

    pi = gadget ? (struct PropInfo *)gadget->SpecialInfo : NULL;
    old_flags = pi ? pi->Flags : 0;
    if (!_set_prop(gadget, flags, horizPot, vertPot, horizBody, vertBody))
        return;
    req = requester;
    if (window && !_draws_in_requester(window, &req, gadget))
        return;
    if (numGad == 1 && window && pi->Flags == old_flags && !(gadget->Flags & GFLG_DISABLED) &&
        _prop_knob_moved(window, req, gadget, FALSE))
        return;
    _intuition_RefreshGList(IntuitionBase, gadget, window, req, numGad);
}

LONG _intuition_QueryOverscan ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register ULONG displayID __asm("a0"),
                                                        register struct Rectangle * rect __asm("a1"),
                                                        register WORD oScanType __asm("d0"))
{
    struct DimensionInfo dims;

    if (!rect)
        return FALSE;

    /* the overscan rectangles of the display database (AmigaOS 3.1
     * reference: tests/probes/graphics/colormap) */
    if (!GetDisplayInfoData(NULL, (UBYTE *)&dims, sizeof(dims), DTAG_DIMS, displayID))
        return FALSE;
    switch (oScanType) {
        case OSCAN_TEXT:     *rect = dims.TxtOScan;   break;
        case OSCAN_STANDARD: *rect = dims.StdOScan;   break;
        case OSCAN_MAX:      *rect = dims.MaxOScan;   break;
        case OSCAN_VIDEO:    *rect = dims.VideoOScan; break;
        default:             return FALSE;
    }
    return TRUE;
}

VOID _intuition_MoveWindowInFrontOf ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register struct Window * behindWindow __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_intuition: MoveWindowInFrontOf() window=0x%08lx behind=0x%08lx\n",
             (ULONG)window, (ULONG)behindWindow);

    if (!window || !window->WScreen)
        return;

    if (!behindWindow)
    {
        _intuition_WindowToFront(IntuitionBase, window);
        return;
    }

    if (window == behindWindow || behindWindow->WScreen != window->WScreen)
        return;
    _frame_over_late("MoveWindowInFrontOf");

    if (window->WLayer && behindWindow->WLayer && LayersBase)
    {
        UWORD turn = _call_begin();

        _call_MoveLayerInFrontOf(LayersBase, _window_layer_behind(window, NULL),
                                 _window_layer_behind(behindWindow, NULL));
        _gather_window_layers(window);
        _call_end(turn);
    }

    /* AmigaOS 3.1 reference: no IDCMP_CHANGEWINDOW for programmatic depth
     * changes */
}

VOID _intuition_ChangeWindowBox ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register LONG left __asm("d0"),
                                                        register LONG top __asm("d1"),
                                                        register LONG width __asm("d2"),
                                                        register LONG height __asm("d3"))
{
    /* GCC m68k move.w fix: sign-extend d-register LONG params from 16 bits */
    left   = (LONG)(WORD)left;
    top    = (LONG)(WORD)top;
    width  = (LONG)(WORD)width;
    height = (LONG)(WORD)height;

    DPRINTF(LOG_DEBUG, "_intuition: ChangeWindowBox() window=0x%08lx pos=%ld,%ld size=%ldx%ld\n", 
            (ULONG)window, left, top, width, height);

    BOOL sized;

    if (!window) return;
    _frame_over_late("ChangeWindowBox");

    /* AmigaOS 3.1 reference: ChangeWindowBox() ignores the window limits, but
     * the window becomes no larger than its screen and is moved onto it */
    width = _window_edge_size(width, 1, 0xffff, 0, window->WScreen->Width);
    height = _window_edge_size(height, 1, 0xffff, 0, window->WScreen->Height);
    left = _window_edge_pos(left, width, window->WScreen->Width);
    top = _window_edge_pos(top, height, window->WScreen->Height);

    /* AmigaOS 3.1 reference: one IDCMP_NEWSIZE + IDCMP_CHANGEWINDOW for a
     * box change (no separate CHANGEWINDOW for the move part) */
    sized = width != window->Width || height != window->Height;
    if (sized)
    {
        /* ChangeWindowBox() (and ZipWindow() through it) is not bound by the
         * window's size limits, unlike SizeWindow() (AmigaOS 3.1, Phase 220).
         * One operation: the windows behind get no damage from a state in
         * between (probe intuition/uncover) */
        _size_window_impl(IntuitionBase, window, left - window->LeftEdge, top - window->TopEdge,
                          width - window->Width, height - window->Height);
    }
    else if (left != window->LeftEdge || top != window->TopEdge)
    {
        _move_window_impl(IntuitionBase, window, left - window->LeftEdge, top - window->TopEdge);
    }
    _post_window_sized(window, sized);
}

struct Hook * _intuition_SetEditHook ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Hook * hook __asm("a0"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    struct Hook *old_hook = base->EditHook;

    DPRINTF (LOG_DEBUG, "_intuition: SetEditHook() hook=0x%08lx old=0x%08lx\n",
             (ULONG)hook, (ULONG)old_hook);

    base->EditHook = hook;
    return old_hook;
}

LONG _intuition_SetMouseQueue ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register UWORD queueLength __asm("d0"))
{
    LONG old_value;

    DPRINTF (LOG_DEBUG, "_intuition: SetMouseQueue() window=0x%08lx queueLength=%u\n",
             (ULONG)window, (unsigned)queueLength);

    old_value = _intuition_set_mouse_queue_value((struct LXAIntuitionBase *)IntuitionBase,
                                                 window, queueLength);
    return old_value;
}

VOID _intuition_ZipWindow ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"))
{
    DPRINTF (LOG_DEBUG, "_intuition: ZipWindow() window=0x%08lx\n", (ULONG)window);

    if (!window) return;
    _frame_over_late("ZipWindow");     /* (what comes back later is what the drag made of it) */

    struct ZoomData *zd = (struct ZoomData *)window->ExtData;

    /* the window is in its alternate (zoomed) box (AmigaOS 3.1: zooming
     * an asl requester sets WFLG_ZOOMED, scenario gallery-asl-screenmode) */
    window->Flags ^= WFLG_ZOOMED;

    if (zd)
    {
        /*
         * WA_Zoom was specified: toggle between normal and alternate
         * position/size. Save current pos/size into the "alternate" slot,
         * then switch to the previously stored alternate pos/size.
         */
        WORD cur_left   = window->LeftEdge;
        WORD cur_top    = window->TopEdge;
        WORD cur_width  = window->Width;
        WORD cur_height = window->Height;

        WORD alt_left   = zd->zd_Left;
        WORD alt_top    = zd->zd_Top;
        WORD alt_width  = zd->zd_Width;
        WORD alt_height = zd->zd_Height;

        /* AmigaOS 3.1 (probe intuition/zipbox): with a sizing gadget the box obeys
         * the limits the window has now; -1/-1 means where the window is, always */
        if (window->Flags & WFLG_SIZEGADGET)
        {
            alt_width = _window_edge_size(alt_width, window->MinWidth, window->MaxWidth, 0, window->WScreen->Width);
            alt_height = _window_edge_size(alt_height, window->MinHeight, window->MaxHeight, 0,
                                           window->WScreen->Height);
        }
        if (alt_left == -1 && alt_top == -1)
        {
            alt_left = cur_left;
            alt_top = cur_top;
            cur_left = cur_top = -1;
        }

        /* Store current pos/size as the new alternate */
        zd->zd_Left   = cur_left;
        zd->zd_Top    = cur_top;
        zd->zd_Width  = cur_width;
        zd->zd_Height = cur_height;
        zd->zd_IsZoomed = !zd->zd_IsZoomed;

        DPRINTF(LOG_DEBUG, "_intuition: ZipWindow() toggling from %d,%d %dx%d -> %d,%d %dx%d\n",
                (int)cur_left, (int)cur_top, (int)cur_width, (int)cur_height,
                (int)alt_left, (int)alt_top, (int)alt_width, (int)alt_height);

        _intuition_ChangeWindowBox(IntuitionBase, window,
                                    alt_left, alt_top, alt_width, alt_height);
    }
    else
    {
        /*
         * No WA_Zoom data.  AmigaOS 3.1 reference: the alternate box starts
         * as the window's open position with its current minimum size;
         * every ZipWindow() swaps the current box with the alternate one.
         */
        struct LXAWindowState *state = _intuition_ensure_window_state(
            (struct LXAIntuitionBase *)IntuitionBase, window);
        WORD alt_left, alt_top, alt_width, alt_height;

        if (!state)
            return;

        if (state->zip_valid)
        {
            alt_left   = state->zip_box[0];
            alt_top    = state->zip_box[1];
            alt_width  = state->zip_box[2];
            alt_height = state->zip_box[3];
        }
        else
        {
            alt_left   = state->open_left;
            alt_top    = state->open_top;
            alt_width  = window->MinWidth;
            alt_height = window->MinHeight;
        }

        state->zip_box[0] = window->LeftEdge;
        state->zip_box[1] = window->TopEdge;
        state->zip_box[2] = window->Width;
        state->zip_box[3] = window->Height;
        state->zip_valid = TRUE;

        _intuition_ChangeWindowBox(IntuitionBase, window,
                                    alt_left, alt_top, alt_width, alt_height);
    }
}

struct Screen * _intuition_LockPubScreen ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register CONST_STRPTR name __asm("a0"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    struct PubScreenNode *pub;
    struct Screen *screen;
    
    DPRINTF (LOG_DEBUG, "_intuition: LockPubScreen() name='%s', FirstScreen=0x%08lx\n", 
             name ? (char *)name : "(null/default)", (ULONG)IntuitionBase->FirstScreen);
    
    /* If name is NULL, return the default public screen. */
    if (!name)
    {
        pub = _intuition_default_pubscreen_node(base);
        if (pub)
        {
            _pubscreen_visit(pub);
            DPRINTF (LOG_DEBUG, "_intuition: LockPubScreen() returning default screen=0x%08lx visitors=%d\n",
                     (ULONG)pub->psn_Screen, pub->psn_VisitorCount);
            return pub->psn_Screen;
        }

        /* No screen exists - auto-open Workbench screen */
        DPRINTF (LOG_INFO, "_intuition: LockPubScreen() no screen, auto-opening Workbench\n");
        if (_intuition_OpenWorkBench(IntuitionBase))
        {
            pub = _intuition_default_pubscreen_node(base);
            if (pub)
            {
                _pubscreen_visit(pub);
                DPRINTF (LOG_DEBUG, "_intuition: LockPubScreen() returning new default screen=0x%08lx visitors=%d\n",
                         (ULONG)pub->psn_Screen, pub->psn_VisitorCount);
                return pub->psn_Screen;
            }
        }
        DPRINTF (LOG_ERROR, "_intuition: LockPubScreen() failed to auto-open Workbench\n");
        return NULL;
    }

    if (_intuition_ascii_casecmp((const char *)name, "Workbench") == 0)
    {
        pub = _intuition_find_pubscreen_by_name(base, (CONST_STRPTR)"Workbench");
        if (!pub && _intuition_OpenWorkBench(IntuitionBase))
            pub = _intuition_find_pubscreen_by_name(base, (CONST_STRPTR)"Workbench");

        if (pub && !(pub->psn_Flags & PSNF_PRIVATE))
        {
            _pubscreen_visit(pub);
            return pub->psn_Screen;
        }

        return NULL;
    }

    pub = _intuition_find_pubscreen_by_name(base, name);
    if (pub && !(pub->psn_Flags & PSNF_PRIVATE))
    {
        _pubscreen_visit(pub);
        screen = pub->psn_Screen;
        DPRINTF (LOG_DEBUG, "_intuition: LockPubScreen() returning named screen '%s' 0x%08lx visitors=%d\n",
                 (const char *)name, (ULONG)screen, pub->psn_VisitorCount);
        return screen;
    }

    DPRINTF (LOG_DEBUG, "_intuition: LockPubScreen() named screen '%s' not found\n", (char *)name);
    return NULL;
}

VOID _intuition_UnlockPubScreen ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register CONST_STRPTR name __asm("a0"),
                                                        register struct Screen * screen __asm("a1"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    struct PubScreenNode *pub = NULL;

    DPRINTF (LOG_DEBUG, "_intuition: UnlockPubScreen() name='%s', screen=0x%08lx\n",
             name ? (char *)name : "(null)", (ULONG)screen);

    if (name)
        pub = _intuition_find_pubscreen_by_name(base, name);
    if (!pub && screen)
        pub = _intuition_find_pubscreen_by_screen(base, screen);

    if (pub)
        _pubscreen_leave(pub);
}

struct List * _intuition_LockPubScreenList ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    LXA_UNIMPLEMENTED("intuition", "LockPubScreenList", "partial: list is returned without locking (Phase 256)");

    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;

    DPRINTF (LOG_DEBUG, "_intuition: LockPubScreenList() -> 0x%08lx\n", (ULONG)&base->PubScreenList);
    return &base->PubScreenList;
}

VOID _intuition_UnlockPubScreenList ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    LXA_UNIMPLEMENTED("intuition", "UnlockPubScreenList", "partial: no-op, list is never locked (Phase 256)");

    /* Unlock the public screen list after LockPubScreenList.
     * In our simplified implementation, this is a no-op.
     */
    DPRINTF (LOG_DEBUG, "_intuition: UnlockPubScreenList()\n");
    
    /* In a full implementation, this would ReleaseSemaphore on the pub screen list. */
}

STRPTR _intuition_NextPubScreen ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register const struct Screen * screen __asm("a0"),
                                                        register STRPTR namebuf __asm("a1"))
{
    LXA_UNIMPLEMENTED("intuition", "NextPubScreen", "partial: only ever reports Workbench (Phase 256)");

    /* Return the name of the next public screen.
     * If screen is NULL, returns the first public screen name.
     * Returns NULL if there are no more public screens.
     * 
     * In our simplified implementation, we only have Workbench as public.
     */
    DPRINTF (LOG_DEBUG, "_intuition: NextPubScreen(screen=%p, namebuf=%p)\n", screen, namebuf);
    
    if (!namebuf)
        return NULL;
    
    /* If screen is NULL, return "Workbench" as the first/only public screen */
    if (screen == NULL)
    {
        strcpy((char *)namebuf, "Workbench");
        return namebuf;
    }
    
    /* No more public screens after Workbench */
    return NULL;
}

VOID _intuition_SetDefaultPubScreen ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register CONST_STRPTR name __asm("a0"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    struct PubScreenNode *pub;

    DPRINTF (LOG_DEBUG, "_intuition: SetDefaultPubScreen(name='%s')\n",
             name ? (const char *)name : "(null=Workbench)");

    /* NULL: the Workbench; a name that no screen has changes nothing (probe
     * intuition/winscreen) */
    Forbid();
    pub = _intuition_find_pubscreen_by_name(base, name ? name : (CONST_STRPTR)"Workbench");
    if (pub)
        base->DefaultPubScreen = pub->psn_Screen;
    else if (!name)
        base->DefaultPubScreen = NULL;
    Permit();
}

UWORD _intuition_SetPubScreenModes ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register UWORD modes __asm("d0"))
{
    LXA_UNIMPLEMENTED("intuition", "SetPubScreenModes", "partial: modes stored but SHANGHAI/POPPUBSCREEN ignored (Phase 256)");

    /* Set the public screen modes.
     * Returns the old modes value.
     * In our simplified implementation, we store but largely ignore modes.
     */
    static UWORD currentModes = 0;
    UWORD oldModes = currentModes;
    
    DPRINTF (LOG_DEBUG, "_intuition: SetPubScreenModes(modes=0x%04x) old=0x%04x\n",
             (unsigned)modes, (unsigned)oldModes);
    
    currentModes = modes;
    return oldModes;
}

UWORD _intuition_PubScreenStatus ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Screen * screen __asm("a0"),
                                                        register UWORD statusFlags __asm("d0"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    struct PubScreenNode *pub;
    UWORD oldFlags;

    DPRINTF (LOG_DEBUG, "_intuition: PubScreenStatus() screen=0x%08lx statusFlags=0x%04x\n",
             (ULONG)screen, statusFlags);

    if (!screen)
        return 0;

    pub = _intuition_find_public_screen(base, screen);
    if (!pub)
        return 0;               /* not a public screen */

    oldFlags = pub->psn_Flags;
    (void)oldFlags;

    if ((statusFlags & PSNF_PRIVATE) && pub->psn_VisitorCount > 0)
        return 0;               /* cannot privatize a locked screen */

    pub->psn_Flags = statusFlags & PSNF_PRIVATE;

    if ((pub->psn_Flags & PSNF_PRIVATE) && base->DefaultPubScreen == screen)
        base->DefaultPubScreen = NULL;

    /* AmigaOS 3.1 reference: bit 0 of the result is set when the change
     * succeeded (both for making a screen private and public). */
    return PSNF_PRIVATE;
}

/* ObtainGIRPort() hands out a RastPort of Intuition's (see _own_rastport()):
 * whatever a gadget changes in it (font, pens, draw mode) stays out of
 * the window's own RastPort (AmigaOS 3.1: Typeface's BGUI gadgets SetFont
 * the RastPort they get, the window's RPort keeps its font).  The program's clip
 * region is out of the layer until it is released (probe intuition/cliprender).
 * Released is the layer that was locked, whatever a class has written to rp_Layer
 * since: 3.1 goes by rp_Layer and leaves the layer locked and without its region. */
#define LXA_GIRP_MAGIC 0x47495250UL     /* 'GIRP' */
struct LXAGIRPort
{
    struct RastPort rp;     /* first: the RastPort is the allocation */
    ULONG magic;
    struct RastPort *self;
    struct Layer *layer;
    struct LxaUnclip clip;
};

struct RastPort	* _intuition_ObtainGIRPort ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct GadgetInfo * gInfo __asm("a0"))
{
    struct RastPort *src = NULL;
    struct LXAGIRPort *g;

    DPRINTF (LOG_DEBUG, "_intuition: ObtainGIRPort(gInfo=%p)\n", gInfo);

    if (!gInfo)
        return NULL;
    if (gInfo->gi_RastPort || gInfo->gi_Requester)      /* (a requester may have none) */
        src = gInfo->gi_RastPort;
    else if (gInfo->gi_Window && gInfo->gi_Window->RPort)
        src = gInfo->gi_Window->RPort;
    else if (gInfo->gi_Screen)
        src = &gInfo->gi_Screen->RastPort;
    if (!src)
        return NULL;
    g = (struct LXAGIRPort *)AllocMem(sizeof(*g), MEMF_PUBLIC);
    if (!g)
        return NULL;
    g->magic = LXA_GIRP_MAGIC;
    g->self = &g->rp;
    _own_rastport(&g->rp, src, gInfo->gi_Window && gInfo->gi_Window->IFont ? gInfo->gi_Window->IFont : src->Font);
    g->layer = g->rp.Layer;
    if (g->layer)
        LockLayerRom(g->layer);
    lxa_clip_off(g->layer, &g->clip);
    return &g->rp;
}

VOID _intuition_ReleaseGIRPort ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"))
{
    struct LXAGIRPort *g;

    DPRINTF (LOG_DEBUG, "_intuition: ReleaseGIRPort(rp=%p)\n", rp);

    if (!rp)
        return;
    g = (struct LXAGIRPort *)rp;
    if (g->magic != LXA_GIRP_MAGIC || g->self != rp)
    {
        if (rp->Layer)
            UnlockLayerRom(rp->Layer);
        return;
    }
    lxa_clip_on(g->layer, &g->clip);
    if (g->layer)
        UnlockLayerRom(g->layer);
    g->magic = 0;
    FreeMem(g, sizeof(*g));
}

VOID _intuition_GadgetMouse ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Gadget * gadget __asm("a0"),
                                                        register struct GadgetInfo * gInfo __asm("a1"),
                                                        register WORD * mousePoint __asm("a2"))
{
    /* Get the current mouse position relative to the gadget.
     * Stores the x,y coordinates in the mousePoint array.
     */
    DPRINTF (LOG_DEBUG, "_intuition: GadgetMouse(gadget=%p, gInfo=%p, mousePoint=%p)\n",
             gadget, gInfo, mousePoint);
    
    if (!mousePoint)
        return;
    
    /* Get mouse position relative to gadget's domain */
    if (gInfo && gInfo->gi_Window)
    {
        /* Get window-relative mouse position and adjust for domain/gadget offset */
        mousePoint[0] = gInfo->gi_Window->MouseX - gInfo->gi_Domain.Left;
        mousePoint[1] = gInfo->gi_Window->MouseY - gInfo->gi_Domain.Top;
        
        /* Further adjust for gadget position if gadget is provided */
        if (gadget)
        {
            mousePoint[0] -= gadget->LeftEdge;
            mousePoint[1] -= gadget->TopEdge;
        }
    }
    else
    {
        /* No window context - return 0,0 */
        mousePoint[0] = 0;
        mousePoint[1] = 0;
    }
}


VOID _intuition_GetDefaultPubScreen ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register STRPTR nameBuffer __asm("a0"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    struct PubScreenNode *pub;

    /* Get the name of the default public screen.
     * Copies the name into nameBuffer (which must be at least MAXPUBSCREENNAME+1 bytes).
     */
    DPRINTF (LOG_DEBUG, "_intuition: GetDefaultPubScreen(nameBuffer=%p)\n", nameBuffer);

    if (!nameBuffer)
        return;

    pub = _intuition_default_pubscreen_node(base);
    if (pub && pub->psn_Node.ln_Name)
        strcpy((char *)nameBuffer, pub->psn_Node.ln_Name);
    else
        strcpy((char *)nameBuffer, "Workbench");
}

/* ============================================================================
 * EasyRequest implementation
 *
 * This implements the three-function pattern:
 *   BuildEasyRequestArgs() - builds the requester window
 *   SysReqHandler()        - event loop (already implemented)
 *   FreeSysRequest()       - cleanup (already implemented)
 *   EasyRequestArgs()      - blocking wrapper using the above three
 *
 * The implementation formats text using a simple % substitution engine,
 * splits gadget labels on '|', calculates layout, creates gadgets,
 * and opens a centered window on the reference window's screen.
 * ============================================================================ */

/* Simple format string processor for Amiga %s, %ld, %lu, %lx patterns.
 * Returns length of formatted output (not counting NUL).
 * If buf is NULL, just counts the length.
 */
static LONG _easy_format_string(const char *fmt, const UWORD *args, char *buf, LONG bufsize,
                                const UWORD **next_args)
{
    LONG pos = 0;
    const UWORD *ap = args;

    if (!fmt)
    {
        if (buf && bufsize > 0) buf[0] = '\0';
        if (next_args) *next_args = ap;
        return 0;
    }

    while (*fmt)
    {
        if (*fmt != '%')
        {
            if (buf && pos < bufsize - 1) buf[pos] = *fmt;
            pos++;
            fmt++;
            continue;
        }

        fmt++; /* skip '%' */

        if (*fmt == '%')
        {
            if (buf && pos < bufsize - 1) buf[pos] = '%';
            pos++;
            fmt++;
            continue;
        }

        /* Parse optional 'l' modifier */
        int is_long = 0;
        if (*fmt == 'l')
        {
            is_long = 1;
            fmt++;
        }

        if (*fmt == 's')
        {
            /* String: 32-bit pointer on stack */
            ULONG ptr_val = ((ULONG)ap[0] << 16) | ap[1];
            ap += 2;
            const char *s = (const char *)ptr_val;
            if (!s) s = "(null)";
            while (*s)
            {
                if (buf && pos < bufsize - 1) buf[pos] = *s;
                pos++;
                s++;
            }
            fmt++;
        }
        else if (*fmt == 'd' || *fmt == 'u' || *fmt == 'x' || *fmt == 'X')
        {
            char specifier = *fmt;
            fmt++;

            LONG val;
            if (is_long)
            {
                /* 32-bit value */
                val = (LONG)(((ULONG)ap[0] << 16) | ap[1]);
                ap += 2;
            }
            else
            {
                /* 16-bit value */
                val = (WORD)ap[0];
                ap += 1;
            }

            /* Convert number to string */
            char numbuf[20];
            int ni = 0;
            ULONG uval;

            if (specifier == 'x' || specifier == 'X')
            {
                uval = (ULONG)val;
                if (uval == 0)
                {
                    numbuf[ni++] = '0';
                }
                else
                {
                    char hexbuf[16];
                    int hi = 0;
                    while (uval > 0)
                    {
                        int digit = uval & 0xF;
                        hexbuf[hi++] = (digit < 10) ? ('0' + digit) : 
                                       ((specifier == 'X') ? ('A' + digit - 10) : ('a' + digit - 10));
                        uval >>= 4;
                    }
                    while (hi > 0) numbuf[ni++] = hexbuf[--hi];
                }
            }
            else if (specifier == 'u')
            {
                uval = (ULONG)val;
                if (uval == 0)
                {
                    numbuf[ni++] = '0';
                }
                else
                {
                    char revbuf[16];
                    int ri = 0;
                    while (uval > 0)
                    {
                        revbuf[ri++] = '0' + (uval % 10);
                        uval /= 10;
                    }
                    while (ri > 0) numbuf[ni++] = revbuf[--ri];
                }
            }
            else /* 'd' */
            {
                if (val < 0)
                {
                    if (buf && pos < bufsize - 1) buf[pos] = '-';
                    pos++;
                    val = -val;
                }
                uval = (ULONG)val;
                if (uval == 0)
                {
                    numbuf[ni++] = '0';
                }
                else
                {
                    char revbuf[16];
                    int ri = 0;
                    while (uval > 0)
                    {
                        revbuf[ri++] = '0' + (uval % 10);
                        uval /= 10;
                    }
                    while (ri > 0) numbuf[ni++] = revbuf[--ri];
                }
            }

            int j;
            for (j = 0; j < ni; j++)
            {
                if (buf && pos < bufsize - 1) buf[pos] = numbuf[j];
                pos++;
            }
        }
        else
        {
            /* Unknown format spec — output literal */
            if (buf && pos < bufsize - 1) buf[pos] = '%';
            pos++;
            if (is_long)
            {
                if (buf && pos < bufsize - 1) buf[pos] = 'l';
                pos++;
            }
            if (*fmt)
            {
                if (buf && pos < bufsize - 1) buf[pos] = *fmt;
                pos++;
                fmt++;
            }
        }
    }

    if (buf)
    {
        if (pos < bufsize)
            buf[pos] = '\0';
        else if (bufsize > 0)
            buf[bufsize - 1] = '\0';
    }

    if (next_args) *next_args = ap;
    return pos;
}

LONG _intuition_EasyRequestArgs ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register const struct EasyStruct * easyStruct __asm("a1"),
                                                        register ULONG * idcmpPtr __asm("a2"),
                                                        register const APTR args __asm("a3"))
{
    /* EasyRequestArgs() - blocking requester using BuildEasyRequestArgs / SysReqHandler / FreeSysRequest.
     *
     * Return values:
     *  0 = rightmost gadget (negative/cancel)
     *  1 = leftmost gadget (positive/ok)
     *  n = nth gadget from left
     * -1 = IDCMP message received (if idcmpPtr != NULL)
     */
    struct Window *req;
    LONG result;
    ULONG idcmp_user = idcmpPtr ? *idcmpPtr : 0;

    DPRINTF (LOG_DEBUG, "_intuition: EasyRequestArgs() window=0x%08lx easyStruct=0x%08lx args=0x%08lx\n",
             (ULONG)window, (ULONG)easyStruct, (ULONG)args);

    req = _intuition_BuildEasyRequestArgs(IntuitionBase, window, easyStruct, idcmp_user, args);

    /* BuildEasyRequestArgs may return special values:
     *  0 -> out of memory, treat as if rightmost gadget was selected
     *  1 -> could not open window, treat as if leftmost gadget was selected
     */
    if (req == NULL || req == (struct Window *)0)
        return 0;
    if (req == (struct Window *)1)
        return 1;

    /* Event loop: keep calling SysReqHandler until we get a result */
    do {
        result = _intuition_SysReqHandler(IntuitionBase, req, idcmpPtr, TRUE);
    } while (result == -2);

    _intuition_FreeSysRequest(IntuitionBase, req);

    return result;
}

/*
 * The system requester's body (AmigaOS 3.1, probe intuition/sysreq): the
 * image of the empty gadget that follows the buttons draws the whole inner
 * window - a SHINEPEN/BACKGROUNDPEN dither, the recessed text frame and
 * the body text (in TEXTPEN, whatever pens the caller's IntuiTexts carry).
 * The requester draws it before the buttons.
 */
static void _sysreq_draw_body(struct RastPort *rp, struct EasyReqData *erd, WORD dx, WORD dy)
{
    const UWORD *rpens = erd->pens;
    WORD y;
    UWORD row_pat;
    UWORD *old_pat = rp->AreaPtrn;
    BYTE old_sz = rp->AreaPtSz;
    WORD box_x = erd->box_x + dx, box_y = erd->box_y + dy;
    WORD box_w = erd->box_w, box_h = erd->box_h;

    /* (x + y) odd -> SHINEPEN in window coordinates */
    SetAPen(rp, rpens[SHINEPEN]);
    SetBPen(rp, rpens[BACKGROUNDPEN]);
    SetDrMd(rp, JAM2);
    for (y = erd->iy0 + dy; y <= erd->iy1 + dy; y++)
    {
        /* bit 15 of the pattern is column 0 (even) */
        BOOL shine_even = (((dx + y - dy + 1) & 1) == 0);
        row_pat = shine_even ? 0xAAAA : 0x5555;
        rp->AreaPtrn = &row_pat; rp->AreaPtSz = 0;
        RectFill(rp, erd->ix0 + dx, y, erd->ix1 + dx, y);
    }
    rp->AreaPtrn = old_pat; rp->AreaPtSz = old_sz;

    /* recessed text frame with a BACKGROUNDPEN interior */
    SetAPen(rp, rpens[BACKGROUNDPEN]);
    RectFill(rp, box_x + 1, box_y + 1, box_x + box_w - 2, box_y + box_h - 2);
    SetAPen(rp, rpens[SHADOWPEN]);
    Move(rp, box_x, box_y + box_h - 2);
    Draw(rp, box_x, box_y);
    Draw(rp, box_x + box_w - 2, box_y);
    SetAPen(rp, rpens[SHINEPEN]);
    Move(rp, box_x + box_w - 1, box_y + 1);
    Draw(rp, box_x + box_w - 1, box_y + box_h - 1);
    Draw(rp, box_x + 1, box_y + box_h - 1);

    if (erd->sys_body)
    {
        /* BuildSysRequest(): the caller's IntuiTexts at their offsets */
        struct IntuiText *it;
        for (it = erd->sys_body; it; it = it->NextText)
        {
            struct IntuiText one = *it;
            one.FrontPen = (UBYTE)rpens[TEXTPEN];
            one.DrawMode = JAM1;
            one.NextText = NULL;
            _intuition_PrintIText(IntuitionBase, rp, &one, erd->text_x + dx, erd->text_y + dy);
        }
        return;
    }

    SetAPen(rp, rpens[TEXTPEN]);
    SetDrMd(rp, JAM1);
    {
        char *p = (char *)erd->text_mem;
        WORD y = erd->text_y + dy;
        while (p && *p)
        {
            char *line_start = p;
            WORD line_len = 0;
            while (*p && *p != '\n')
            {
                line_len++;
                p++;
            }
            if (line_len > 0)
            {
                Move(rp, erd->text_x + dx, y + rp->TxBaseline);
                Text(rp, (STRPTR)line_start, line_len);
            }
            if (*p == '\n') p++;
            y += line_len > 0 ? erd->line_h : erd->blank_h;
        }
    }
}

static ULONG sysreqbody_dispatch(register struct IClass *cl __asm("a0"),
                                 register Object *obj __asm("a2"),
                                 register Msg msg __asm("a1"))
{
    switch (msg->MethodID)
    {
        case IM_DRAW:
        case IM_DRAWFRAME:
        {
            struct impDraw *imp = (struct impDraw *)msg;
            struct Image *im = (struct Image *)obj;
            struct EasyReqData *erd = *(struct EasyReqData **)INST_DATA(cl, obj);
            if (erd && imp->imp_RPort)
                _sysreq_draw_body(imp->imp_RPort, erd,
                                  (WORD)(imp->imp_Offset.X + im->LeftEdge - erd->ix0),
                                  (WORD)(imp->imp_Offset.Y + im->TopEdge - erd->iy0));
            return 0;
        }
    }
    return DSUPER(cl, obj, msg);
}

/* width and height of an IntuiText (one node) in its ITextFont, else in
 * the font of rp */
static void _sysreq_itext_size(struct RastPort *srp, const struct IntuiText *it, WORD *w, WORD *h)
{
    struct RastPort rp;
    struct TextFont *tf = it->ITextFont ? OpenFont(it->ITextFont) : NULL;

    InitRastPort(&rp);
    if (tf)
        SetFont(&rp, tf);
    else if (srp && srp->Font)
        SetFont(&rp, srp->Font);
    *w = it->IText ? (WORD)TextLength(&rp, it->IText, (UWORD)strlen((char *)it->IText)) : 0;
    *h = rp.TxHeight ? (WORD)rp.TxHeight : 8;
    if (tf)
        CloseFont(tf);
}

/* A system requester's distances are about as large on every screen, so their
 * number of pixels follows the resolution of its mode (AmigaOS 3.1, probes
 * intuition/sysreqmodes and rtg/sysreqboard).
 * mx, my: the dither at the sides, at the top and the bottom; side: between
 * the frame and the text; gap: the least between two buttons */
static void _sysreq_margins(struct Screen *scr, WORD *mx, WORD *my, WORD *side, WORD *gap)
{
    struct DisplayInfo di;
    WORD x = 22, y = 44;        /* hires */

    if (GetDisplayInfoData(NULL, (UBYTE *)&di, sizeof(di), DTAG_DISP, GetVPModeID(&scr->ViewPort)) &&
        di.Resolution.x > 0 && di.Resolution.y > 0)
    {
        x = di.Resolution.x;
        y = di.Resolution.y;
    }
    *mx = 88 / x;
    *my = 104 / y;
    *side = 440 / x;
    *gap = 264 / x;
}

struct Window * _intuition_BuildEasyRequestArgs ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register const struct EasyStruct * easyStruct __asm("a1"),
                                                        register ULONG idcmp __asm("d0"),
                                                        register const APTR args __asm("a3"))
{
    struct NewWindow nw;
    struct Window *reqWindow;
    struct EasyReqData *erd;
    const UWORD *ap = (const UWORD *)args;
    const UWORD *next_ap;
    LONG body_len, gad_len;
    char *body_buf, *gad_buf;
    WORD num_gadgets;
    WORD i;

    DPRINTF(LOG_DEBUG, "_intuition: BuildEasyRequestArgs() window=0x%08lx easyStruct=0x%08lx args=0x%08lx\n",
            (ULONG)window, (ULONG)easyStruct, (ULONG)args);

    if (!easyStruct)
        return NULL;

    /* ---- Step 1: Format body text (two-pass: measure, then fill) ---- */
    body_len = _easy_format_string((const char *)easyStruct->es_TextFormat, ap, NULL, 0, &next_ap);
    body_buf = (char *)AllocMem(body_len + 1, MEMF_PUBLIC | MEMF_CLEAR);
    if (!body_buf)
        return NULL; /* 0 = out of memory */
    _easy_format_string((const char *)easyStruct->es_TextFormat, ap, body_buf, body_len + 1, &next_ap);

    /* ---- Step 2: Format gadget text (chained from body args) ---- */
    gad_len = _easy_format_string((const char *)easyStruct->es_GadgetFormat, next_ap, NULL, 0, NULL);
    gad_buf = (char *)AllocMem(gad_len + 1, MEMF_PUBLIC | MEMF_CLEAR);
    if (!gad_buf)
    {
        FreeMem(body_buf, body_len + 1);
        return NULL;
    }
    _easy_format_string((const char *)easyStruct->es_GadgetFormat, next_ap, gad_buf, gad_len + 1, NULL);

    /* ---- Step 3: Split gadget labels on '|', count gadgets ---- */
    num_gadgets = 1;
    for (i = 0; gad_buf[i]; i++)
    {
        if (gad_buf[i] == '|')
        {
            gad_buf[i] = '\0';
            num_gadgets++;
        }
    }

    DPRINTF(LOG_DEBUG, "_intuition: BuildEasyRequestArgs() body='%s' gadgets=%d\n",
            body_buf, num_gadgets);

    /* Build array of pointers to each gadget label */
    /* Use a small local array — max 10 gadgets is safe on stack */
    char *gad_labels[10];
    {
        char *p = gad_buf;
        WORD gi = 0;
        for (gi = 0; gi < num_gadgets && gi < 10; gi++)
        {
            gad_labels[gi] = p;
            while (*p) p++;
            p++; /* skip NUL separator */
        }
    }

    /* ---- Step 4: Calculate layout ----
     * AmigaOS 3.1 reference (tests/scenarios/gallery-easyrequest.yaml):
     *   - the window is filled with a SHINEPEN/BACKGROUNDPEN dither
     *   - the body text sits in a recessed one-pixel frame 4 pixels inside
     *     the window borders and 2 below the title bar; the text block is
     *     centred, 24 pixels from the frame sides and fontY-1 above and
     *     below, lines fontY+1 apart, left aligned within the block
     *   - one row below the frame follow the buttons: raised one-pixel
     *     frames, label width + 24 wide, fontY + 6 high, label centred; the
     *     first button is left aligned with the text frame, the last one
     *     right aligned, the others spread evenly in between
     *   - 2 dither rows separate the buttons from the bottom border
     * These are the distances of a hires screen; see _sysreq_margins(). */
    struct Screen *scr = NULL;
    if (window && window->WScreen)
        scr = window->WScreen;
    if (!scr)
        scr = _intuition_find_workbench_screen(IntuitionBase);
    if (!scr && _intuition_OpenWorkBench(IntuitionBase))
        scr = _intuition_find_workbench_screen(IntuitionBase);
    if (!scr)
    {
        FreeMem(body_buf, body_len + 1);
        FreeMem(gad_buf, gad_len + 1);
        return NULL;
    }

    struct RastPort *srp = &scr->RastPort;
    WORD char_h = srp->TxHeight ? (WORD)srp->TxHeight : 8;
    WORD baseline = srp->Font ? (WORD)srp->TxBaseline : 6;
    WORD line_h = 2 * char_h - baseline - 1;
    WORD blank_h = char_h - 1;

    /* Measure body text: split on \n, find max width and line count.
     * AmigaOS 3.1 (probes intuition/reqlayout, reqblank, reqblankfonts): the
     * lines take line_h rows and the empty ones blank_h, the last of them
     * line_h - char_h less; an empty first line adds the font's baseline. */
    WORD body_pixel_w = 0;
    WORD body_pixel_h = char_h - line_h;
    {
        char *p = body_buf;
        char *ls = p;
        for (;;)
        {
            if (*p == '\n' || *p == '\0')
            {
                WORD w = (WORD)TextLength(srp, (STRPTR)ls, (UWORD)(p - ls));
                if (w > body_pixel_w) body_pixel_w = w;
                body_pixel_h += (p == ls) ? blank_h : line_h;
                if (p == ls && ls == body_buf)
                    body_pixel_h += baseline;
                if (*p == '\0')
                    break;
                ls = p + 1;
            }
            p++;
        }
    }

    /* the labels are in the screen's font, their distance to the button's edge
     * follows the RastPort's, too, as the lines do (probes intuition/reqfont,
     * reqblankfonts) */
    struct RastPort lrp;
    InitRastPort(&lrp);
    if (_screen_font(scr))
        SetFont(&lrp, _screen_font(scr));
    WORD button_h = (WORD)lrp.TxHeight + char_h - baseline + 4;
    WORD gad_height = button_h;
    WORD total_gad_width = 0;
    WORD gad_widths[10];
    WORD gad_heights[10];
    struct IntuiText *gad_itext[10];    /* BuildSysRequest(): the caller's */

    for (i = 0; i < num_gadgets && i < 10; i++)
    {
        gad_itext[i] = NULL;
        if (g_sysreq_layout)
        {
            /* the caller's pos/neg IntuiText is the label (AmigaOS 3.1,
             * probe intuition/sysreq): the button is its text, in its
             * ITextFont, plus 24 wide and plus 6 high */
            if (i == 0 && num_gadgets == 2)
                gad_itext[i] = g_sysreq_pos;
            else
                gad_itext[i] = g_sysreq_neg;
        }
        if (gad_itext[i] && gad_itext[i]->IText)
        {
            WORD tw, th;
            _sysreq_itext_size(&lrp, gad_itext[i], &tw, &th);
            gad_widths[i] = tw + 24;
            gad_heights[i] = th + char_h - baseline + 4;
        }
        else
        {
            gad_itext[i] = NULL;
            gad_widths[i] = (WORD)TextLength(&lrp, (STRPTR)gad_labels[i], (UWORD)strlen(gad_labels[i])) + 24;
            gad_heights[i] = button_h;
        }
        if (gad_heights[i] > gad_height)
            gad_height = gad_heights[i];
        total_gad_width += gad_widths[i];
    }

    WORD border_left = scr->WBorLeft;
    WORD border_right = scr->WBorRight;
    WORD border_top = scr->WBorTop + _screen_font_height(scr) + 1;
    WORD border_bottom = scr->WBorBottom;

    WORD mx, my, side, gap;
    _sysreq_margins(scr, &mx, &my, &side, &gap);

    WORD box_w = body_pixel_w + 2 * side + 10;
    WORD box_h = body_pixel_h + 2 * 8;
    /* AutoRequest(): the body texts' own extent (BuildSysRequest) */
    if (g_sysreq_layout)
    {
        box_w = g_sysreq_w + 2 * side + 4;
        box_h = g_sysreq_h + 4;
    }
    /* AmigaOS 3.1 reference: at least 12 pixels between buttons (hires) */
    if (box_w < total_gad_width + (num_gadgets - 1) * gap)
        box_w = total_gad_width + (num_gadgets - 1) * gap;
    WORD box_x = border_left + mx;
    WORD box_y = border_top + my;
    WORD gad_row_y = box_y + box_h + my - 1;

    WORD win_w = border_left + mx + box_w + mx + border_right;
    WORD win_h = gad_row_y + gad_height + my + border_bottom;

    /* ---- Step 5: Position: AmigaOS 3.1 opens requesters at the top left
     * corner of the screen, wherever the pointer is
     * (tests/probes/intuition/requesters) ---- */
    WORD win_x = 0;
    WORD win_y = 0;

    /* ---- Step 6: Resolve title ---- */
    const char *title = (const char *)easyStruct->es_Title;
    if (!title)
    {
        if (window && window->Title)
            title = (const char *)window->Title;
        else
            title = "System Request";
    }
    /* the title (plus the bar's gadgets) fits into the window, but does not make
     * it wider than the screen (probe intuition/reqtitle) */
    {
        WORD tw = (WORD)TextLength(srp, (STRPTR)title, (UWORD)strlen(title)) + 40;
        if (tw > scr->Width)
            tw = scr->Width;
        if (win_w < tw)
        {
            box_w += tw - win_w;
            win_w = tw;
        }
    }

    /* the body text's origin: the block centred in the frame (for
     * BuildSysRequest the texts' extent includes their offsets) */
    WORD text_x = box_x + (box_w - body_pixel_w) / 2;
    WORD text_y = box_y + 8;
    if (g_sysreq_layout)
    {
        text_x = box_x + (box_w - g_sysreq_w) / 2;
        text_y = box_y + (box_h - g_sysreq_h) / 2;
    }

    /* ---- Step 7: the buttons ----
     * AmigaOS 3.1 (goldens gallery-easyrequest, gallery-autorequest): the
     * buttons are frbuttonclass gadgets (GTYP_CUSTOMGADGET, GFLG_EXTENDED |
     * GFLG_GADGIMAGE, GACT_RELVERIFY) with a one-pixel frame image and an
     * IntuiText label, followed by an empty gadget (type 0, flags 7). */
    LONG itext_alloc = num_gadgets * sizeof(struct IntuiText);
    struct IntuiText *itexts = (struct IntuiText *)AllocMem(itext_alloc, MEMF_PUBLIC | MEMF_CLEAR);

    erd = (struct EasyReqData *)AllocMem(sizeof(struct EasyReqData), MEMF_PUBLIC | MEMF_CLEAR);
    if (erd)
    {
        struct TagItem ftags[] = {
            { IA_FrameType, FRAME_DEFAULT },
            { TAG_DONE, 0 }
        };
        erd->frame = (Object *)_intuition_NewObjectA(IntuitionBase, NULL, (CONST_STRPTR)FRAMEICLASS, ftags);
    }
    if (!itexts || !erd || !erd->frame)
    {
        if (itexts) FreeMem(itexts, itext_alloc);
        if (erd)
        {
            if (erd->frame)
                _intuition_DisposeObject(IntuitionBase, erd->frame);
            FreeMem(erd, sizeof(struct EasyReqData));
        }
        FreeMem(body_buf, body_len + 1);
        FreeMem(gad_buf, gad_len + 1);
        return NULL;
    }
    erd->text_mem = body_buf;
    erd->text_mem_size = body_len + 1;
    erd->gadget_text_mem = gad_buf;
    erd->gadget_text_mem_size = gad_len + 1;
    erd->itext_mem = itexts;
    erd->itext_mem_size = itext_alloc;
    erd->dummy.Flags = GFLG_GADGHNONE | GFLG_GADGIMAGE;

    const UWORD *rpens = _intuition_screen_pens(scr);

    /* the body image of the trailing gadget (probe intuition/sysreq: a
     * BOOPSI image over the window's inner box) */
    erd->pens = rpens;
    erd->ix0 = border_left;
    erd->iy0 = border_top;
    erd->ix1 = win_w - border_right - 1;
    erd->iy1 = win_h - border_bottom - 1;
    erd->box_x = box_x;
    erd->box_y = box_y;
    erd->box_w = box_w;
    erd->box_h = box_h;
    erd->text_x = text_x;
    erd->text_y = text_y;
    erd->line_h = line_h;
    erd->blank_h = blank_h;
    erd->sys_body = g_sysreq_layout ? g_sysreq_body : NULL;
    if (((struct LXAIntuitionBase *)IntuitionBase)->SysReqBodyClass)
    {
        struct TagItem itags[] = {
            { IA_Left, (ULONG)erd->ix0 },
            { IA_Top, (ULONG)erd->iy0 },
            { IA_Width, (ULONG)(erd->ix1 - erd->ix0 + 1) },
            { IA_Height, (ULONG)(erd->iy1 - erd->iy0 + 1) },
            { TAG_DONE, 0 }
        };
        erd->body = (Object *)_intuition_NewObjectA(IntuitionBase,
                                                    ((struct LXAIntuitionBase *)IntuitionBase)->SysReqBodyClass,
                                                    NULL, itags);
        if (erd->body)
        {
            *(struct EasyReqData **)INST_DATA(((struct LXAIntuitionBase *)IntuitionBase)->SysReqBodyClass,
                                              erd->body) = erd;
            erd->dummy.GadgetRender = (APTR)erd->body;
        }
    }

    /* ---- Step 8: Set up gadgets ---- */
    {
        WORD free_w = box_w - total_gad_width;
        WORD used = 0;
        struct Gadget *prev = NULL;

        for (i = 0; i < num_gadgets; i++)
        {
            struct IntuiText *it = &itexts[i];
            struct Gadget *g;
            WORD bw = gad_widths[i];
            WORD gx;
            struct TagItem btags[] = {
                { GA_ID, (i == num_gadgets - 1) ? 0 : i + 1 },  /* last = 0 */
                { GA_RelVerify, TRUE },
                { GA_Image, (ULONG)erd->frame },
                { GA_IntuiText, (ULONG)it },
                { TAG_DONE, 0 }
            };

            if (num_gadgets == 1)
                gx = box_x + free_w / 2;
            else
                gx = box_x + used + (WORD)(((LONG)free_w * i) / (num_gadgets - 1));
            used += bw;

            /* AmigaOS 3.1 (probe intuition/sysreq): pens 0/1 and JAM2 in
             * all but the last label, whose fields stay 0; frbuttonclass
             * draws the label in TEXTPEN anyway */
            if (i < num_gadgets - 1)
            {
                it->BackPen = 1;
                it->DrawMode = JAM2;
            }
            it->IText = (UBYTE *)gad_labels[i];
            if (gad_itext[i])
                btags[3].ti_Data = (ULONG)gad_itext[i];

            g = (struct Gadget *)_intuition_NewObjectA(IntuitionBase, NULL, (CONST_STRPTR)"frbuttonclass", btags);
            if (!g)
                break;
            /* the box as laid out (frbuttonclass sizes itself to its label) */
            g->LeftEdge = gx;
            g->TopEdge = gad_row_y;
            g->Width = bw;
            g->Height = gad_heights[i];
            if (prev)
                prev->NextGadget = g;
            else
                erd->first = g;
            prev = g;
            erd->num_gadgets++;
        }
        if (prev)
            prev->NextGadget = &erd->dummy;
    }
    if (erd->num_gadgets != num_gadgets)
    {
        struct Gadget *g = erd->first, *next;
        while (g && g != &erd->dummy)
        {
            next = g->NextGadget;
            _intuition_DisposeObject(IntuitionBase, (APTR)g);
            g = next;
        }
        _intuition_DisposeObject(IntuitionBase, erd->frame);
        if (erd->body)
            _intuition_DisposeObject(IntuitionBase, erd->body);
        FreeMem(erd, sizeof(struct EasyReqData));
        FreeMem(itexts, itext_alloc);
        FreeMem(body_buf, body_len + 1);
        FreeMem(gad_buf, gad_len + 1);
        return NULL;
    }

    /* ---- Step 10: Open the requester window ---- */
    memset(&nw, 0, sizeof(nw));
    nw.LeftEdge = win_x;
    nw.TopEdge = win_y;
    nw.Width = win_w;
    nw.Height = win_h;
    nw.DetailPen = 0;
    nw.BlockPen = 1;
    nw.Title = (UBYTE *)title;
    nw.Flags = WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_RMBTRAP |
               WFLG_SIMPLE_REFRESH | WFLG_NOCAREREFRESH;
    /* VANILLAKEY for the keyboard shortcuts (AmigaOS 3.1) */
    nw.IDCMPFlags = IDCMP_GADGETUP | IDCMP_VANILLAKEY | idcmp;
    nw.FirstGadget = NULL;
    nw.Type = CUSTOMSCREEN;
    nw.Screen = scr;

    /* (probe intuition/reqtoobig) */
    _fit_window(&nw, scr);
    reqWindow = _intuition_OpenWindow(IntuitionBase, &nw);
    if (!reqWindow)
    {
        struct Gadget *g = erd->first, *next;
        while (g && g != &erd->dummy)
        {
            next = g->NextGadget;
            _intuition_DisposeObject(IntuitionBase, (APTR)g);
            g = next;
        }
        _intuition_DisposeObject(IntuitionBase, erd->frame);
        if (erd->body)
            _intuition_DisposeObject(IntuitionBase, erd->body);
        FreeMem(erd, sizeof(struct EasyReqData));
        FreeMem(itexts, itext_alloc);
        FreeMem(body_buf, body_len + 1);
        FreeMem(gad_buf, gad_len + 1);
        return (struct Window *)1; /* 1 = could not open window */
    }
    /* without a reference window the requester visits the Workbench
     * (AmigaOS 3.1, probe intuition/reqfont; ACE's AIDE alert) */
    if (!window && (scr->Flags & SCREENTYPE) == WBENCHSCREEN)
    {
        reqWindow->Flags |= WFLG_VISITOR;
        _pubscreen_visit(_intuition_find_pubscreen_by_screen((struct LXAIntuitionBase *)IntuitionBase, scr));
    }

    /* Store cleanup data in UserData */
    reqWindow->UserData = (BYTE *)erd;

    /* ---- Step 11: Add the gadgets; the body image first, then the
     * buttons over it ---- */
    erd->win = reqWindow;
    _intuition_AddGList(IntuitionBase, reqWindow, erd->first, (UWORD)~0, num_gadgets + 1, NULL);
    if (erd->body)
        _intuition_RefreshGList(IntuitionBase, &erd->dummy, reqWindow, NULL, 1);
    else
        _sysreq_draw_body(reqWindow->RPort, erd, 0, 0);
    _intuition_RefreshGList(IntuitionBase, erd->first, reqWindow, NULL, num_gadgets);

    DPRINTF(LOG_DEBUG, "_intuition: BuildEasyRequestArgs() created window 0x%08lx (%dx%d) with %d gadgets\n",
            (ULONG)reqWindow, win_w, win_h, num_gadgets);

    return reqWindow;
}

LONG _intuition_SysReqHandler ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register ULONG * idcmpFlags __asm("a1"),
                                                        register LONG waitInput __asm("d0"))
{
    struct IntuiMessage *msg;
    LONG result = -2; /* No result yet */

    /* GCC m68k move.w fix: sign-extend d-register LONG param (boolean) */
    waitInput = (LONG)(WORD)waitInput;
    
    DPRINTF (LOG_DEBUG, "_intuition: SysReqHandler() window=0x%08lx wait=%ld\n", (ULONG)window, waitInput);

    if (window == NULL || window == (struct Window *)1)
        return (LONG)window;
    
    if (!window || !window->UserPort) return -1;
    
    /* Consume messages */
    while (1)
    {
        /* If waitInput is TRUE, wait for a message */
        if (waitInput && IsMsgPortEmpty(window->UserPort))
        {
            WaitPort(window->UserPort);
        }
        
        while ((msg = (struct IntuiMessage *)GetMsg(window->UserPort)))
        {
            ULONG class = msg->Class;
            /* UWORD code = msg->Code; */
            APTR iaddress = msg->IAddress;
            
            ReplyMsg((struct Message *)msg);
            
            /* AmigaOS 3.1: the class is stored only for an event the caller
             * has to handle - a gadget that ends the requester leaves it
             * untouched (reference: RequesterBasic) */
            if (idcmpFlags && class != IDCMP_GADGETUP) *idcmpFlags = class;
            
            if (class == IDCMP_GADGETUP)
            {
                struct Gadget *gad = (struct Gadget *)iaddress;
                /* Assuming GadgetID is set to 1 for Pos, 0 for Neg (or similar) */
                result = gad->GadgetID;
                return result;
            }
            else if (class == IDCMP_CLOSEWINDOW)
            {
                return 0;
            }
            else if (class == IDCMP_DISKINSERTED)
            {
                return -1;
            }
            /* any other message leaves the requester open (-2) */
        }
        
        if (!waitInput) break;
    }
    
    return result;
}

struct Window * _intuition_OpenWindowTagList ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register const struct NewWindow * newWindow __asm("a0"),
                                                        register const struct TagItem * tagList __asm("a1"))
{
    LXA_UNIMPLEMENTED("intuition", "OpenWindowTagList", "partial: ignores WA_BackFill, WA_RptQueue for keys, WA_Checkmark (Phase 256)");

    BOOL auto_adjust = newWindow == NULL;   /* (probe intuition/winfit) */
    BOOL pubname_missing = FALSE;   /* WA_PubScreenName not found / private */
    BOOL pubname_fallback = FALSE;  /* WA_PubScreenFallBack */
    /* a custom screen counts before a public one's name and that before its
     * pointer, whatever their order, also a custom screen of the NewWindow
     * (AmigaOS 3.1, probe intuition/winscreen) */
    enum { FROM_NOTHING, FROM_PUBSCREEN, FROM_PUBNAME, FROM_CUSTOM } screen_from =
        newWindow && (newWindow->Type & SCREENTYPE) == CUSTOMSCREEN ? FROM_CUSTOM : FROM_NOTHING;
    BOOL top_specified = FALSE;
    UWORD mouse_queue = DEFAULT_MOUSEQUEUE;
    UWORD rpt_queue = DEFAULT_RPTQUEUE;
    ULONG help_group = 0;
    struct NewWindow nw;
    struct TagItem *tstate;
    struct TagItem *tag;
    LONG inner_width = -1;
    LONG inner_height = -1;
    UBYTE *screen_title = NULL;
    WORD *zoom_coords = NULL;  /* WA_Zoom: pointer to WORD[4] {left,top,w,h} */
    
    DPRINTF(LOG_DEBUG, "_intuition: OpenWindowTagList() called, newWindow=0x%08lx, tagList=0x%08lx\n",
            (ULONG)newWindow, (ULONG)tagList);
    
    /* Start with defaults from NewWindow if provided, else use sensible defaults */
    if (newWindow)
    {
        /* Copy the NewWindow structure */
        nw = *newWindow;
    }
    else
    {
        /* Initialize with the AmigaOS defaults:
         * When newWindow is NULL, Flags start at 0.
         * Only the WA_* tags should set flags.
         * Width/Height default to ~0 (sentinel meaning "use screen dimensions").
         * DetailPen/BlockPen default to 0xFF: the window takes the
         * screen's pens (AmigaOS 3.1, probe intuition/scrpens; ReSource).
         */
        memset(&nw, 0, sizeof(nw));
        nw.Width = (WORD)~0;
        nw.Height = (WORD)~0;
        nw.DetailPen = 0xFF;
        nw.BlockPen = 0xFF;
        nw.Flags = 0;  /* Tags will set the flags */
        nw.Type = WBENCHSCREEN;  /* Default to opening on Workbench */
    }
    
    /* Process tags to override NewWindow fields */
    if (tagList)
    {
        /* the first one adds to the flags, and the tags for single flags change
         * the sum, wherever they are (AmigaOS 3.1, probe intuition/waflags) */
        nw.Flags |= GetTagData(WA_Flags, 0, tagList);
        tstate = (struct TagItem *)tagList;
        while ((tag = NextTagItem(&tstate)))
        {
            switch (tag->ti_Tag)
            {
                case WA_Left:
                    nw.LeftEdge = (WORD)tag->ti_Data;
                    break;
                case WA_Top:
                    nw.TopEdge = (WORD)tag->ti_Data;
                    top_specified = TRUE;
                    break;
                case WA_Width:
                    nw.Width = (WORD)tag->ti_Data;
                    break;
                case WA_Height:
                    nw.Height = (WORD)tag->ti_Data;
                    break;
                case WA_DetailPen:
                    nw.DetailPen = (UBYTE)tag->ti_Data;
                    break;
                case WA_BlockPen:
                    nw.BlockPen = (UBYTE)tag->ti_Data;
                    break;
                case WA_IDCMP:
                    nw.IDCMPFlags = (ULONG)tag->ti_Data;
                    break;
                case WA_Gadgets:
                    nw.FirstGadget = (struct Gadget *)tag->ti_Data;
                    break;
                case WA_Title:
                    nw.Title = (UBYTE *)tag->ti_Data;
                    break;
                case WA_CustomScreen:
                    nw.Screen = (struct Screen *)tag->ti_Data;
                    nw.Type = CUSTOMSCREEN;
                    screen_from = FROM_CUSTOM;
                    break;
                case WA_SuperBitMap:
                    nw.BitMap = (struct BitMap *)tag->ti_Data;
                    if (tag->ti_Data)
                        nw.Flags |= WFLG_SUPER_BITMAP;
                    else
                        nw.Flags &= ~WFLG_SUPER_BITMAP;
                    break;
                case WA_MinWidth:
                    nw.MinWidth = (WORD)tag->ti_Data;
                    break;
                case WA_MinHeight:
                    nw.MinHeight = (WORD)tag->ti_Data;
                    break;
                case WA_MaxWidth:
                    nw.MaxWidth = (UWORD)tag->ti_Data;
                    break;
                case WA_MaxHeight:
                    nw.MaxHeight = (UWORD)tag->ti_Data;
                    break;
                /* Boolean flags - set or clear flags based on ti_Data */
                case WA_SizeGadget:
                    if (tag->ti_Data)
                        nw.Flags |= WFLG_SIZEGADGET;
                    else
                        nw.Flags &= ~WFLG_SIZEGADGET;
                    break;
                case WA_SizeBRight:
                    if (tag->ti_Data)
                        nw.Flags |= WFLG_SIZEBRIGHT;
                    else
                        nw.Flags &= ~WFLG_SIZEBRIGHT;
                    break;
                case WA_SizeBBottom:
                    if (tag->ti_Data)
                        nw.Flags |= WFLG_SIZEBBOTTOM;
                    else
                        nw.Flags &= ~WFLG_SIZEBBOTTOM;
                    break;
                case WA_DragBar:
                    if (tag->ti_Data)
                        nw.Flags |= WFLG_DRAGBAR;
                    else
                        nw.Flags &= ~WFLG_DRAGBAR;
                    break;
                case WA_DepthGadget:
                    if (tag->ti_Data)
                        nw.Flags |= WFLG_DEPTHGADGET;
                    else
                        nw.Flags &= ~WFLG_DEPTHGADGET;
                    break;
                case WA_CloseGadget:
                    if (tag->ti_Data)
                        nw.Flags |= WFLG_CLOSEGADGET;
                    else
                        nw.Flags &= ~WFLG_CLOSEGADGET;
                    break;
                case WA_Backdrop:
                    if (tag->ti_Data)
                        nw.Flags |= WFLG_BACKDROP;
                    else
                        nw.Flags &= ~WFLG_BACKDROP;
                    break;
                case WA_ReportMouse:
                    if (tag->ti_Data)
                        nw.Flags |= WFLG_REPORTMOUSE;
                    else
                        nw.Flags &= ~WFLG_REPORTMOUSE;
                    break;
                case WA_NoCareRefresh:
                    if (tag->ti_Data)
                        nw.Flags |= WFLG_NOCAREREFRESH;
                    else
                        nw.Flags &= ~WFLG_NOCAREREFRESH;
                    break;
                case WA_Borderless:
                    if (tag->ti_Data)
                        nw.Flags |= WFLG_BORDERLESS;
                    else
                        nw.Flags &= ~WFLG_BORDERLESS;
                    break;
                case WA_Activate:
                    if (tag->ti_Data)
                        nw.Flags |= WFLG_ACTIVATE;
                    else
                        nw.Flags &= ~WFLG_ACTIVATE;
                    break;
                case WA_RMBTrap:
                    if (tag->ti_Data)
                        nw.Flags |= WFLG_RMBTRAP;
                    else
                        nw.Flags &= ~WFLG_RMBTRAP;
                    break;
                case WA_SimpleRefresh:
                    if (tag->ti_Data)
                    {
                        nw.Flags &= ~(WFLG_SMART_REFRESH | WFLG_SUPER_BITMAP);
                        nw.Flags |= WFLG_SIMPLE_REFRESH;
                    }
                    break;
                case WA_SmartRefresh:
                    if (tag->ti_Data)
                    {
                        nw.Flags &= ~(WFLG_SIMPLE_REFRESH | WFLG_SUPER_BITMAP);
                        nw.Flags |= WFLG_SMART_REFRESH;
                    }
                    break;
                case WA_GimmeZeroZero:
                    if (tag->ti_Data)
                        nw.Flags |= WFLG_GIMMEZEROZERO;
                    else
                        nw.Flags &= ~WFLG_GIMMEZEROZERO;
                    break;
                case WA_InnerWidth:
                    inner_width = (LONG)tag->ti_Data;
                    break;
                case WA_InnerHeight:
                    inner_height = (LONG)tag->ti_Data;
                    break;
                case WA_Zoom:
                    zoom_coords = (WORD *)tag->ti_Data;
                    nw.Flags |= WFLG_HASZOOM;
                    break;
                case WA_MouseQueue:
                    mouse_queue = (UWORD)tag->ti_Data;
                    break;
                case WA_PubScreenName:
                {
                    /* Look up the named public screen and open on it.
                     * Per RKRM: WA_PubScreenName provides the name of a
                     * public screen to open the window on.  We use
                     * LockPubScreen() to find it; if not found the window
                     * falls back to the default public screen.
                     */
                    const char *pub_name = (const char *)tag->ti_Data;
                    struct Screen *pub_screen = NULL;

                    if (screen_from > FROM_PUBNAME)
                        break;
                    screen_from = FROM_PUBNAME;

                    DPRINTF(LOG_DEBUG, "_intuition: OpenWindowTagList() WA_PubScreenName='%s'\n",
                            pub_name ? pub_name : "(null)");

                    /* a NULL name is the default public screen (AmigaOS
                     * 3.1, probe intuition/pubnull; Fred Fish JEd) */
                    {
                        pub_screen = _intuition_LockPubScreen(IntuitionBase, (CONST_STRPTR)pub_name);
                        if (pub_screen)
                        {
                            nw.Screen = pub_screen;
                            nw.Type = PUBLICSCREEN;
                            _intuition_UnlockPubScreen(IntuitionBase, NULL, pub_screen);
                        }
                    }

                    if (!pub_screen)
                    {
                        /* Only with WA_PubScreenFallBack (checked after
                         * the tag loop) the default public screen is used */
                        pubname_missing = TRUE;
                        pub_screen = _intuition_LockPubScreen(IntuitionBase, NULL);
                        if (pub_screen)
                        {
                            nw.Screen = pub_screen;
                            nw.Type = PUBLICSCREEN;
                            _intuition_UnlockPubScreen(IntuitionBase, NULL, pub_screen);
                        }
                    }
                    break;
                }
                case WA_PubScreen:
                    /* WA_PubScreen provides a direct pointer to a
                     * Screen obtained from LockPubScreen().  Per RKRM
                     * this directs the window to open on that screen.
                     */
                    DPRINTF(LOG_DEBUG, "_intuition: OpenWindowTagList() WA_PubScreen=0x%08lx\n",
                            (ULONG)tag->ti_Data);
                    if (screen_from > FROM_PUBSCREEN)
                        break;
                    screen_from = FROM_PUBSCREEN;
                    if (tag->ti_Data)
                    {
                        nw.Screen = (struct Screen *)tag->ti_Data;
                        nw.Type = PUBLICSCREEN;
                    }
                    else
                    {
                        /* NULL WA_PubScreen means default public screen */
                        struct Screen *def_screen = _intuition_LockPubScreen(IntuitionBase, NULL);
                        if (def_screen)
                        {
                            nw.Screen = def_screen;
                            nw.Type = PUBLICSCREEN;
                            _intuition_UnlockPubScreen(IntuitionBase, NULL, def_screen);
                        }
                    }
                    break;
                case WA_PubScreenFallBack:
                    /* Fall back to the default public screen if the
                     * WA_PubScreenName screen cannot be locked. */
                    DPRINTF(LOG_DEBUG, "_intuition: OpenWindowTagList() WA_PubScreenFallBack=%ld\n",
                            (LONG)tag->ti_Data);
                    pubname_fallback = (tag->ti_Data != 0);
                    break;
                case WA_RptQueue:
                    rpt_queue = (UWORD)tag->ti_Data;
                    break;
                case WA_HelpGroup:
                    help_group = tag->ti_Data;
                    break;
                case WA_HelpGroupWindow:
                    if (tag->ti_Data)
                        help_group = _help_group((struct Window *)tag->ti_Data);
                    break;
                /* Tags we recognize but don't fully implement yet */
                case WA_BackFill:
                    DPRINTF(LOG_DEBUG, "_intuition: OpenWindowTagList() ignoring tag 0x%08lx (not yet implemented)\n",
                            tag->ti_Tag);
                    break;
                case WA_AutoAdjust:
                    auto_adjust = (tag->ti_Data != 0);
                    break;
                case WA_NewLookMenus:
                    if (tag->ti_Data)
                        nw.Flags |= WFLG_NEWLOOKMENUS;
                    else
                        nw.Flags &= ~WFLG_NEWLOOKMENUS;
                    break;
                case WA_ScreenTitle:
                    screen_title = (UBYTE *)tag->ti_Data;
                    break;
                case WA_MenuHelp:
                    if (tag->ti_Data)
                        LXA_UNIMPLEMENTED("intuition", "OpenWindowTagList", "partial: WA_MenuHelp is ignored, IDCMP_MENUHELP never sent (Phase 256)");
                    break;
                case WA_Checkmark:
                case WA_NotifyDepth:
                case WA_TabletMessages:
                    DPRINTF(LOG_DEBUG, "_intuition: OpenWindowTagList() ignoring tag 0x%08lx (not yet implemented)\n",
                            tag->ti_Tag);
                    break;
                default:
                    DPRINTF(LOG_DEBUG, "_intuition: OpenWindowTagList() unknown tag 0x%08lx\n",
                            tag->ti_Tag);
                    break;
            }
        }
    }
    
    /* Handle WA_InnerWidth / WA_InnerHeight:
     * Convert inner dimensions to outer dimensions by adding border sizes.
     * We pre-compute borders using the same logic as _intuition_OpenWindow().
     */
    if (inner_width >= 0 || inner_height >= 0)
    {
        struct Screen *screen;
        WORD border_left, border_right, border_top, border_bottom;

        /* Find the screen to get WBor* values */
        screen = nw.Screen;
        if (!screen)
        {
            /* Default to Workbench screen */
            screen = IntuitionBase->FirstScreen;
            while (screen)
            {
                if (_intuition_screen_is_wb(screen))
                    break;
                screen = screen->NextScreen;
            }

            if (!screen && _intuition_OpenWorkBench(IntuitionBase))
            {
                screen = IntuitionBase->FirstScreen;
                while (screen)
                {
                    if (_intuition_screen_is_wb(screen))
                        break;
                    screen = screen->NextScreen;
                }
            }
        }

        if (screen)
        {
            _window_compute_borders(screen, _window_effective_flags(nw.Flags), nw.Title,
                                    &border_left, &border_top, &border_right, &border_bottom);

            if (inner_width >= 0)
            {
                nw.Width = (WORD)(inner_width + border_left + border_right);
                DPRINTF(LOG_DEBUG, "_intuition: OpenWindowTagList() WA_InnerWidth=%ld -> Width=%d (borders: %d+%d)\n",
                        inner_width, (int)nw.Width, (int)border_left, (int)border_right);
            }
            if (inner_height >= 0)
            {
                nw.Height = (WORD)(inner_height + border_top + border_bottom);
                DPRINTF(LOG_DEBUG, "_intuition: OpenWindowTagList() WA_InnerHeight=%ld -> Height=%d (borders: %d+%d)\n",
                        inner_height, (int)nw.Height, (int)border_top, (int)border_bottom);
            }
        }
        else
        {
            LPRINTF(LOG_WARNING, "_intuition: OpenWindowTagList() WA_InnerWidth/Height ignored - no screen found\n");
        }
    }

    if (screen_from == FROM_CUSTOM && !nw.Screen)
        return NULL;
    if (screen_from == FROM_PUBNAME && pubname_missing && !pubname_fallback)
    {
        /* AmigaOS 3.1 reference: a missing or private WA_PubScreenName
         * screen makes OpenWindowTagList() fail */
        DPRINTF(LOG_DEBUG, "_intuition: OpenWindowTagList() WA_PubScreenName screen not available\n");
        return NULL;
    }

    /* AmigaOS 3.1 reference (simplegad, gadtoolsgadgets, simplegtgadget
     * goldens): without a NewWindow and WA_Top the window opens just below
     * the screen title bar */
    if (!newWindow && !top_specified)
    {
        struct Screen *def_screen = nw.Screen;

        if (!def_screen)
            def_screen = _intuition_find_workbench_screen(IntuitionBase);
        if (!def_screen && _intuition_OpenWorkBench(IntuitionBase))
            def_screen = _intuition_find_workbench_screen(IntuitionBase);
        if (def_screen && nw.Height > 0 &&
            def_screen->BarHeight + 1 + nw.Height <= def_screen->Height)
            nw.TopEdge = def_screen->BarHeight + 1;
    }

    if (!newWindow || auto_adjust)
    {
        struct Screen *fit_screen = (nw.Type & SCREENTYPE) == WBENCHSCREEN ? NULL : nw.Screen;

        if (!fit_screen)
            fit_screen = _intuition_find_workbench_screen(IntuitionBase);
        if (!fit_screen && _intuition_OpenWorkBench(IntuitionBase))
            fit_screen = _intuition_find_workbench_screen(IntuitionBase);
        if (fit_screen)
        {
            /* a size that no tag gives is the screen's, wherever the window lies */
            if (!newWindow && nw.Width == (WORD)~0)
                nw.Width = fit_screen->Width;
            if (!newWindow && nw.Height == (WORD)~0)
                nw.Height = fit_screen->Height;
            if (auto_adjust)
                _fit_window(&nw, fit_screen);
        }
    }

    nw.Flags &= ~WFLG_NW_EXTENDED;



    /* Call our existing OpenWindow with the assembled NewWindow */
    struct Window *win = _intuition_OpenWindow(IntuitionBase, &nw);
    if (win && screen_title)
        _intuition_SetWindowTitles(IntuitionBase, win, (CONST_STRPTR)-1, (CONST_STRPTR)screen_title);

    /* AmigaOS 3.1 reference (dopus-startup): an ExtNewWindow keeps
     * WFLG_NW_EXTENDED in Window->Flags */
    if (win && newWindow && (newWindow->Flags & WFLG_NW_EXTENDED))
        win->Flags |= WFLG_NW_EXTENDED;

    if (win)
    {
        struct LXAWindowState *state = _intuition_find_window_state((struct LXAIntuitionBase *)IntuitionBase, win);

        if (tagList)
            _pointer_tags(win, tagList, TRUE);
        _intuition_set_mouse_queue_value((struct LXAIntuitionBase *)IntuitionBase, win, mouse_queue);
        if (state)
        {
            state->rpt_queue = rpt_queue;
            /* help is on in it if it is in its group (probe intuition/helpjoin);
             * HelpControl() of another task must see the window in the group or not at all */
            Forbid();
            if (help_group && _help_group_on(help_group))
                win->MoreFlags |= LXA_WMF_GADGETHELP;
            state->help_group = help_group;
            Permit();
        }
    }

    /* If WA_Zoom was specified, allocate and attach ZoomData */
    if (win && zoom_coords)
    {
        struct ZoomData *zd = (struct ZoomData *)AllocMem(sizeof(struct ZoomData),
                                                          MEMF_PUBLIC | MEMF_CLEAR);
        if (zd)
        {
            zd->zd_Left   = zoom_coords[0];
            zd->zd_Top    = zoom_coords[1];
            zd->zd_Width  = zoom_coords[2];
            zd->zd_Height = zoom_coords[3];
            zd->zd_IsZoomed = FALSE;
            win->ExtData = (UBYTE *)zd;
            DPRINTF(LOG_DEBUG, "_intuition: OpenWindowTagList() WA_Zoom set: alt pos=%d,%d size=%dx%d\n",
                    (int)zd->zd_Left, (int)zd->zd_Top, (int)zd->zd_Width, (int)zd->zd_Height);
        }
    }

    return win;
}

/* what a tag says that counts once: in the tag list, else in the Extension */
static ULONG _screen_tag(const struct TagItem *const lists[2], Tag tag)
{
    ULONG v = GetTagData(tag, 0, (struct TagItem *)lists[1]);

    return v ? v : GetTagData(tag, 0, (struct TagItem *)lists[0]);
}

struct Screen * _intuition_OpenScreenTagList ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register const struct NewScreen * newScreen __asm("a0"),
                                                        register const struct TagItem * tagList __asm("a1"))
{
    LXA_UNIMPLEMENTED("intuition", "OpenScreenTagList", "partial: ignores SA_DClip, SA_Overscan; SA_ErrorCode only for mode errors (Phase 256)");

    struct NewScreen ns;
    struct TagItem *tstate;
    struct TagItem *tag;
    ULONG sa_display_id = (ULONG)INVALID_ID;  /* Track SA_DisplayID for VPModeID override */
    ULONG *sa_error = NULL;
    
    DPRINTF(LOG_DEBUG, "_intuition: OpenScreenTagList() called, newScreen=0x%08lx, tagList=0x%08lx\n",
            (ULONG)newScreen, (ULONG)tagList);
    
    const struct TagItem *tag_lists[2];
    int tl;
    BOOL share_pens = FALSE;
    BOOL pub_name = FALSE;
    BYTE sys_font = -1;
    BOOL full_palette = FALSE;
    BYTE interleaved = -1;
    BOOL like_wb = FALSE;
    static const UWORD no_pens[1] = { (UWORD)~0 };
    UBYTE given = 0;    /* tags given: 1 width, 2 height, 4 depth, 8 display ID, 16 autoscroll */

    tag_lists[0] = NULL;
    tag_lists[1] = tagList;

    /* Start with defaults from NewScreen if provided, else use sensible defaults */
    if (newScreen)
    {
        /* Copy the NewScreen structure; when OpenScreen() hands over an
         * ExtNewScreen with its Extension as the tag list, the structure
         * itself has been consumed */
        ns = *newScreen;
        ns.Type &= ~NS_EXTENDED;
        ns.Type |= SHOWTITLE;               /* SA_ShowTitle defaults to TRUE */
        if ((newScreen->Type & NS_EXTENDED) &&
            ((const struct ExtNewScreen *)newScreen)->Extension &&
            ((const struct ExtNewScreen *)newScreen)->Extension != tagList)
            tag_lists[0] = ((const struct ExtNewScreen *)newScreen)->Extension;
    }
    else
    {
        /* Initialize with defaults */
        memset(&ns, 0, sizeof(ns));
        ns.Width = STDSCREENWIDTH;          /* the display mode's size */
        ns.Height = STDSCREENHEIGHT;
        ns.Depth = 1;
        ns.Type = CUSTOMSCREEN | SHOWTITLE;   /* SA_ShowTitle defaults to TRUE */
        ns.DetailPen = 0;
        ns.BlockPen = 1;
    }
    
    /* Process tags to override NewScreen fields */
    for (tl = 0; tl < 2; tl++)
    {
        if (!tag_lists[tl])
            continue;
        tstate = (struct TagItem *)tag_lists[tl];
        while ((tag = NextTagItem(&tstate)))
        {
            switch (tag->ti_Tag)
            {
                case SA_Left:
                    ns.LeftEdge = (WORD)tag->ti_Data;
                    break;
                case SA_Top:
                    ns.TopEdge = (WORD)tag->ti_Data;
                    break;
                case SA_Width:
                    ns.Width = (WORD)tag->ti_Data;
                    given |= 1;
                    break;
                case SA_Height:
                    ns.Height = (WORD)tag->ti_Data;
                    given |= 2;
                    break;
                case SA_Depth:
                    ns.Depth = (WORD)tag->ti_Data;
                    given |= 4;
                    break;
                case SA_DetailPen:
                    ns.DetailPen = (UBYTE)tag->ti_Data;
                    break;
                case SA_BlockPen:
                    ns.BlockPen = (UBYTE)tag->ti_Data;
                    break;
                case SA_Title:
                    ns.DefaultTitle = (UBYTE *)tag->ti_Data;
                    break;
                case SA_Type:
                    ns.Type &= ~SCREENTYPE;
                    ns.Type |= ((UWORD)tag->ti_Data & SCREENTYPE);
                    break;
                case SA_Behind:
                    if (tag->ti_Data)
                        ns.Type |= SCREENBEHIND;
                    else
                        ns.Type &= ~SCREENBEHIND;
                    break;
                case SA_Quiet:
                    if (tag->ti_Data)
                        ns.Type |= SCREENQUIET;
                    else
                        ns.Type &= ~SCREENQUIET;
                    break;
                case SA_ShowTitle:
                    if (tag->ti_Data)
                        ns.Type |= SHOWTITLE;
                    else
                        ns.Type &= ~SHOWTITLE;
                    break;
                case SA_AutoScroll:
                    given |= 16;
                    if (tag->ti_Data)
                        ns.Type |= AUTOSCROLL;
                    else
                        ns.Type &= ~AUTOSCROLL;
                    break;
                case SA_BitMap:
                    ns.CustomBitMap = (struct BitMap *)tag->ti_Data;
                    if (tag->ti_Data)
                        ns.Type |= CUSTOMBITMAP;
                    else
                        ns.Type &= ~CUSTOMBITMAP;
                    break;
                case SA_Font:
                    ns.Font = (struct TextAttr *)tag->ti_Data;
                    break;
                case SA_DisplayID:
                    /* Store the display ID; use it to set ViewPort.Modes
                     * after screen creation.  For now we extract the
                     * HIRES and LACE bits which affect resolution/height.
                     * We also preserve the full ID for VPModeID so that
                     * apps like PPaint that read VPModeID directly get
                     * back exactly what they requested.
                     */
                    sa_display_id = (ULONG)tag->ti_Data;
                    ns.ViewModes = (UWORD)(tag->ti_Data & 0xFFFF);
                    given |= 8;
                    break;
                case SA_Pens:
                    /* SA_Pens handled in second pass after screen is open */
                    DPRINTF(LOG_DEBUG, "_intuition: OpenScreenTagList() SA_Pens=0x%08lx\n",
                            (ULONG)tag->ti_Data);
                    break;
                case SA_SharePens:
                    share_pens = tag->ti_Data ? TRUE : FALSE;
                    break;
                case SA_LikeWorkbench:
                    /* AmigaOS 3.1 reference (gallery-menus): a screen like
                     * the Workbench shares its pens and has its mode; its
                     * bitmap is interleaved (probe graphics/bmattr) */
                    if (tag->ti_Data)
                    {
                        like_wb = TRUE;
                        share_pens = TRUE;
                        if (interleaved < 0)
                            interleaved = 1;
                    }
                    break;
                case SA_Interleaved:
                    interleaved = tag->ti_Data ? 1 : 0;
                    break;
                case SA_PubName:
                    pub_name = tag->ti_Data ? TRUE : FALSE;
                    /* SA_PubName handled after screen registration */
                    DPRINTF(LOG_DEBUG, "_intuition: OpenScreenTagList() SA_PubName='%s'\n",
                            tag->ti_Data ? (const char *)tag->ti_Data : "(null)");
                    break;
                case SA_PubSig:
                case SA_PubTask:
                    DPRINTF(LOG_DEBUG, "_intuition: OpenScreenTagList() storing pub signal tag 0x%08lx\n",
                            tag->ti_Tag);
                    break;
                case SA_Colors:
                case SA_Colors32:
                    /* handled after screen is open */
                    break;
                case SA_SysFont:
                    sys_font = (BYTE)tag->ti_Data;
                    break;
                case SA_FullPalette:
                    full_palette = tag->ti_Data ? TRUE : FALSE;
                    given |= 32;
                    break;
                /* Tags we recognize but don't fully implement yet */
                case SA_ErrorCode:
                    sa_error = (ULONG *)tag->ti_Data;
                    break;
                case SA_DClip:
                case SA_Overscan:
                    DPRINTF(LOG_DEBUG, "_intuition: OpenScreenTagList() ignoring tag 0x%08lx (not yet implemented)\n",
                            tag->ti_Tag);
                    break;
                default:
                    DPRINTF(LOG_DEBUG, "_intuition: OpenScreenTagList() unknown tag 0x%08lx\n",
                            tag->ti_Tag);
                    break;
            }
        }
    }
    
    /* SA_LikeWorkbench: the Workbench's mode, size, depth and autoscroll
     * from the screen mode preferences, unless given by tags (AmigaOS 3.1
     * `rtg` reference: gallery-rtg-menus opens 800x600 in the uaegfx mode) */
    if (like_wb)
    {
        struct LXAIntuitionBase *ibase = (struct LXAIntuitionBase *)IntuitionBase;

        /* a mode that is given is taken, whichever tag comes first (probe
         * intuition/likewb) */
        if (!(given & 8))
            ns.ViewModes |= HIRES;
        if (!(given & 4) && !newScreen)
            ns.Depth = 2;
        /* ... and the Workbench's full palette (probe rtg/colormap) */
        if (!(given & 32))
            full_palette = TRUE;
        if (ibase->HasScreenModePrefs)
        {
            const struct LxaIScreenModePrefs *sm = &ibase->ScreenModePrefs;
            if (!(given & 8))
            {
                sa_display_id = sm->smp_DisplayID;
                ns.ViewModes = (UWORD)(sm->smp_DisplayID & 0xffff);
            }
            if (!(given & 1) && sm->smp_Width != (UWORD)~0 && sm->smp_Width)
                ns.Width = (WORD)sm->smp_Width;
            if (!(given & 2) && sm->smp_Height != (UWORD)~0 && sm->smp_Height)
                ns.Height = (WORD)sm->smp_Height;
            if (!(given & 4) && sm->smp_Depth)
                ns.Depth = sm->smp_Depth;
            if (!(given & 16) && (sm->smp_Control & 1))     /* SMF_AUTOSCROLL */
                ns.Type |= AUTOSCROLL;
        }
    }

    /* AmigaOS 3.1 reference (tests/probes/intuition/screenmodes): a
     * display ID the machine does not have fails the open - IDs of an
     * unknown monitor (RTG, DblPAL without DEVS:Monitors) with
     * OSERR_UNKNOWNMODE, NTSC modes without ntsc.monitor with
     * OSERR_NOMONITOR.  (ASM-One asks for a screen mode only when its
     * default RTG screen fails to open.) */
    if (sa_display_id != (ULONG)INVALID_ID)
    {
        ULONG na = (ULONG)ModeNotAvailable(sa_display_id);
        if (na)
        {
            if (sa_error)
                *sa_error = (na == 0xffffffffUL) ? OSERR_UNKNOWNMODE :
                            (na & DI_AVAIL_NOMONITOR) ? OSERR_NOMONITOR : OSERR_NOCHIPS;
            return NULL;
        }
        /* an RTG mode ID carries no ViewModes bits */
        if (graphics_rtg_call(RTG_OP_MODE_ATTR, sa_display_id, 6 /* P96IDA_ISP96 */, 0, 0))
            ns.ViewModes = (graphics_rtg_call(RTG_OP_MODE_ATTR, sa_display_id, 0, 0, 0) >= 640) ? HIRES : 0;
    }

    /* Call our existing OpenScreen with the assembled NewScreen */
    g_screen_from_tags = TRUE;
    g_screen_display_id = (sa_display_id != (ULONG)INVALID_ID) ? sa_display_id + 1 : 0;
    g_screen_sysfont = sys_font;
    g_screen_full_palette = full_palette;
    g_screen_interleaved = interleaved > 0;
    struct Screen *screen = _intuition_OpenScreen(IntuitionBase, &ns);
    g_screen_from_tags = FALSE;
    g_screen_display_id = 0;
    g_screen_sysfont = -1;
    g_screen_full_palette = FALSE;
    g_screen_interleaved = FALSE;
    if (!screen)
    {
        if (sa_error)
            *sa_error = OSERR_NOMEM;
        return NULL;
    }

    /* AmigaOS 3.1 reference (dopus-startup, gallery-menus): a screen opened
     * with SA_PubName is a PUBLICSCREEN, SA_SharePens sets PENSHARED */
    if (pub_name)
        screen->Flags = (screen->Flags & ~SCREENTYPE) | PUBLICSCREEN;
    if (share_pens)
        screen->Flags |= PENSHARED;

    /* If SA_DisplayID was provided, override VPModeID in the ColorMap with the
     * exact requested display ID.  Apps like PPaint's CloantoScreenManager read
     * VPModeID back after OpenScreen and compare it to what they requested.
     * OpenScreen sets VPModeID from width (PAL_MONITOR_ID|key), but apps may
     * have requested just the raw key (e.g. 0x8000 for HIRES) without a monitor
     * prefix.  Storing back the requested ID preserves that expectation.
     */
    if (sa_display_id != (ULONG)INVALID_ID && screen->ViewPort.ColorMap)
    {
        DPRINTF(LOG_DEBUG, "_intuition: OpenScreenTagList() overriding VPModeID 0x%08lx -> 0x%08lx\n",
                (ULONG)screen->ViewPort.ColorMap->VPModeID, sa_display_id);
        screen->ViewPort.ColorMap->VPModeID = sa_display_id;
        _intuition_update_display_clip(screen);
    }

    /* Second pass: apply tags that require a live screen */
    if (tag_lists[0] || tag_lists[1])
    {
        struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
        struct LXAPubScreenNode *lxa_pub = NULL;
        struct PubScreenNode *pub_node;
        const UWORD *sa_pens = NULL;
        const char *sa_pub_name = NULL;
        APTR sa_pub_task = NULL;
        BYTE sa_pub_sig = -1;

        pub_node = _intuition_find_pubscreen_by_screen(base, screen);
        if (pub_node)
            lxa_pub = (struct LXAPubScreenNode *)pub_node;

        for (tl = 0; tl < 2; tl++)
        {
        if (!tag_lists[tl])
            continue;
        tstate = (struct TagItem *)tag_lists[tl];
        while ((tag = NextTagItem(&tstate)))
        {
            switch (tag->ti_Tag)
            {
                case SA_Pens:
                    sa_pens = (const UWORD *)tag->ti_Data;
                    break;
                case SA_PubName:
                    sa_pub_name = (const char *)tag->ti_Data;
                    break;
                case SA_PubTask:
                    sa_pub_task = (APTR)tag->ti_Data;
                    break;
                case SA_PubSig:
                    sa_pub_sig = (BYTE)tag->ti_Data;
                    break;
                default:
                    break;
            }
        }
        }

        /* the Workbench's pens too, unless given (probe intuition/likewbpens) */
        if (like_wb && !sa_pens)
            sa_pens = no_pens;

        /* Apply SA_Pens: merge caller's pens with defaults.
         * Per RKRM: providing SA_Pens (even with just a ~0 terminator)
         * enables NewLook (DRIF_NEWLOOK).  Each pen in the caller's
         * array overrides the corresponding default, up to the ~0
         * terminator.
         */
        if (lxa_pub && sa_pens)
        {
            UWORD i;
            const UWORD *def = lxa_default_pens();

            /* SA_Pens selects the new look: the Workbench default pens,
             * overridden by the caller's pens up to the ~0 terminator */
            lxa_pub->has_custom_pens = TRUE;
            lxa_pub->drawInfo.dri_Flags |= DRIF_NEWLOOK;
            /* ... with one plane the old look's, set before (probe
             * intuition/likewbpens) */
            if (screen->BitMap.Depth > 1)
                for (i = 0; i < NUMDRIPENS; i++)
                    lxa_pub->pens[i] = def[i];
            /* AmigaOS 3.1: DETAILPEN/BLOCKPEN default to the screen's
             * DetailPen/BlockPen (tests/probes/intuition/screens) */
            lxa_pub->pens[DETAILPEN] = screen->DetailPen;
            lxa_pub->pens[BLOCKPEN] = screen->BlockPen;
            for (i = 0; i < NUMDRIPENS; i++)
            {
                if (sa_pens[i] == (UWORD)~0)
                    break;
                lxa_pub->pens[i] = sa_pens[i];
            }

            /* a V37-style array (1 to 9 pens, no bar pens): the bar keeps
             * the screen's DetailPen/BlockPen (tests/probes/intuition/screens) */
            if (i > 0 && i <= BARDETAILPEN)
            {
                lxa_pub->pens[BARDETAILPEN] = screen->DetailPen;
                lxa_pub->pens[BARBLOCKPEN] = screen->BlockPen;
                lxa_pub->pens[BARTRIMPEN] = screen->BlockPen;
            }
            DPRINTF(LOG_DEBUG, "_intuition: OpenScreenTagList() applied %d custom pens\n", (int)i);
            if ((screen->Flags & SHOWTITLE) && !(screen->Flags & SCREENQUIET))
                _render_screen_title_bar(screen);
        }

        /* Apply SA_PubName: re-register the screen with the requested
         * public name so LockPubScreen() can find it.
         */
        if (sa_pub_name && sa_pub_name[0] != '\0' && lxa_pub)
        {
            ULONG name_len = strlen(sa_pub_name);
            char *new_name;

            /* Allocate a separate name buffer and update the node */
            new_name = (char *)AllocMem(name_len + 1, MEMF_PUBLIC);
            if (new_name)
            {
                strcpy(new_name, sa_pub_name);
                /* The old name was inline after the struct, we can't free
                 * it separately, but we can point away from it.
                 */
                lxa_pub->pub.psn_Node.ln_Name = new_name;

                DPRINTF(LOG_DEBUG, "_intuition: OpenScreenTagList() registered pub screen name='%s'\n",
                        sa_pub_name);
            }

            _intuition_publish_screen(base, lxa_pub);

            if (sa_pub_task)
                lxa_pub->pub.psn_SigTask = (struct Task *)sa_pub_task;
            if (sa_pub_sig >= 0)
                lxa_pub->pub.psn_SigBit = (UBYTE)sa_pub_sig;
        }

        /* SA_Colors first, over the default palette, then SA_Colors32,
         * whatever the order of the tags; of two tables the first counts, one
         * among the tags before one in the ExtNewScreen's Extension (probe
         * intuition/screencolors) */
        if (screen->ViewPort.ColorMap)
        {
            struct ViewPort *vp = &screen->ViewPort;
            const struct ColorSpec *cs = (const struct ColorSpec *)_screen_tag(tag_lists, SA_Colors);
            const ULONG *rgb32 = (const ULONG *)_screen_tag(tag_lists, SA_Colors32);

            for (; cs && cs->ColorIndex != -1; cs++)
                if (cs->ColorIndex >= 0 && cs->ColorIndex < (LONG)vp->ColorMap->Count)
                    /* a gun of more than 4 bits runs into its upper half */
                    SetRGB32(vp, cs->ColorIndex, (ULONG)(cs->Red | cs->Red << 4) << 24,
                             (ULONG)(cs->Green | cs->Green << 4) << 24,
                             (ULONG)(cs->Blue | cs->Blue << 4) << 24);
            if (rgb32)
                LoadRGB32(vp, rgb32);
        }
    }

    _intuition_screen_ready(screen, like_wb && share_pens ? 2 : 0);

    return screen;
}

/* Helper to check if a pointer is likely a BOOPSI object */
static BOOL _is_object(struct LXAIntuitionBase *base, APTR ptr)
{
    struct _Object *obj;
    struct Node *node;
    struct IClass *cls;
    
    if (!ptr || !base) return FALSE;
    
    /* Check alignment */
    if ((ULONG)ptr & 3) return FALSE;
    
    /* Peek at potential object header */
    obj = _OBJECT(ptr);
    
    /* Check if memory is readable (hard to do portably, but we can check basic validity) */
    /* Check if o_Class looks like a pointer */
    if ((ULONG)obj->o_Class & 1) return FALSE;
    
    cls = obj->o_Class;
    if (!cls) return FALSE;
    
    /* Verify if cls is in our known class list */
    node = base->ClassList.lh_Head;
    while (node && node->ln_Succ) {
        struct LXAClassNode *entry = (struct LXAClassNode *)node;
        if (entry->class_ptr == cls) {
            return TRUE;
        }
        node = node->ln_Succ;
    }
    
    /* Also check internal classes that might not be in list yet? 
     * They are added to list in InitLib.
     */
     
    return FALSE;
}


VOID _intuition_DrawImageState ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"),
                                                        register struct Image * image __asm("a1"),
                                                        register WORD leftOffset __asm("d0"),
                                                        register WORD topOffset __asm("d1"),
                                                        register ULONG state __asm("d2"),
                                                        register const struct DrawInfo * drawInfo __asm("a2"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    UBYTE savedAPen;
    UBYTE savedBPen;
    UBYTE savedDrMd;
    
    DPRINTF (LOG_DEBUG, "_intuition: DrawImageState() image=0x%08lx state=0x%08lx\n", (ULONG)image, state);
    
    if (!image || !rp) return;

    savedAPen = rp->FgPen;
    savedBPen = rp->BgPen;
    savedDrMd = rp->DrawMode;

    if (rp->Layer)
        LockLayerRom(rp->Layer);

    while (image)
    {
        BOOL is_boopsi = (image->Depth == CUSTOMIMAGEDEPTH) || _is_object(base, image);

        if (is_boopsi) {
            struct impDraw imp;

            imp.MethodID = IM_DRAW;
            imp.imp_RPort = rp;
            imp.imp_Offset.X = leftOffset;
            imp.imp_Offset.Y = topOffset;
            imp.imp_State = state;
            imp.imp_DrInfo = (struct DrawInfo *)drawInfo;

            _intuition_dispatch_method(_OBJECT(image)->o_Class, (Object *)image, (Msg)&imp);
        } else if (image->Width > 0 && image->Height > 0) {
            ULONG planepick = image->PlanePick;
            ULONG planeonoff = image->PlaneOnOff & ~planepick;

            if (planepick == 0) {
                SetAPen(rp, planeonoff);
                RectFill(rp,
                         leftOffset + image->LeftEdge,
                         topOffset + image->TopEdge,
                         leftOffset + image->LeftEdge + image->Width - 1,
                         topOffset + image->TopEdge + image->Height - 1);
            } else if (image->ImageData) {
                struct BitMap bitmap;
                WORD plane_size = ((image->Width + 15) >> 4) * image->Height;
                WORD depth = 1;
                WORD image_depth = image->Depth;
                WORD plane;
                WORD image_plane_index = 0;
                ULONG shift = 1;

                if (rp->BitMap && rp->BitMap->Depth > 0)
                    depth = rp->BitMap->Depth;
                if (depth > 8)
                    depth = 8;

                InitBitMap(&bitmap, depth, image->Width, image->Height);

                for (plane = 0; plane < depth; plane++)
                {
                    if ((image_depth > 0) && (planepick & shift))
                    {
                        image_depth--;
                        bitmap.Planes[plane] = (PLANEPTR)(image->ImageData + (plane_size * image_plane_index));
                        image_plane_index++;
                    }
                    else
                    {
                        bitmap.Planes[plane] = (planeonoff & shift) ? (PLANEPTR)-1 : NULL;
                    }

                    shift <<= 1;
                }

                BltBitMapRastPort(&bitmap,
                                  0,
                                  0,
                                  rp,
                                  leftOffset + image->LeftEdge,
                                  topOffset + image->TopEdge,
                                  image->Width,
                                  image->Height,
                                  0xC0);   /* AmigaOS 3.1: state is ignored for standard images */
            }
        }

        image = image->NextImage;
    }

    SetAPen(rp, savedAPen);
    SetBPen(rp, savedBPen);
    SetDrMd(rp, savedDrMd);

    if (rp->Layer)
        UnlockLayerRom(rp->Layer);
}

LONG _intuition_PointInImage ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register ULONG point __asm("d0"),
                                                        register struct Image * image __asm("a0"))
{
    LXA_UNIMPLEMENTED("intuition", "PointInImage", "stub: always TRUE (Phase 256)");

    /* point is packed Y | X<<16 ? No, Amiga Point is struct { WORD x, y }.
     * But passed in d0? D0 is 32-bit. Usually "point" args are passed as separate registers or a pointer.
     * Stub says "ULONG point".
     * Let's assume standard calling convention for PointInImage: d0 = point (y | x<<16) ?
     * RKRM: "ULONG point". "The point is relative to the image's top-left."
     */
    
    /* Stub for now */
    return TRUE; 
}

VOID _intuition_EraseImage ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct RastPort * rp __asm("a0"),
                                                        register struct Image * image __asm("a1"),
                                                        register WORD leftOffset __asm("d0"),
                                                        register WORD topOffset __asm("d1"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;

    DPRINTF (LOG_DEBUG, "_intuition: EraseImage() image=0x%08lx\n", (ULONG)image);
    
    if (!image || !rp) return;
    
    if ((image->Depth == CUSTOMIMAGEDEPTH) || _is_object(base, image)) {
        /* Dispatch IM_ERASE */
        struct impErase imp;
        imp.MethodID = IM_ERASE;
        imp.imp_RPort = rp;
        imp.imp_Offset.X = leftOffset;
        imp.imp_Offset.Y = topOffset;
        /* impErase doesn't have dimensions? It should. 
         * Checking include/intuition/imageclass.h...
         * struct impErase { ULONG MethodID; struct RastPort *imp_RPort; 
         *                   struct { WORD X; WORD Y; } imp_Offset; };
         * No dimensions. Object implies size.
         */
         
        _intuition_dispatch_method(_OBJECT(image)->o_Class, (Object *)image, (Msg)&imp);
    } else {
        /* Standard Image: erase the box of every image in the NextImage
         * chain (AmigaOS 3.1 reference) through the layer backfill,
         * without touching the RastPort's pens. */
        for (; image; image = image->NextImage)
        {
            if (image->Width <= 0 || image->Height <= 0)
                continue;
            EraseRect(rp, leftOffset + image->LeftEdge,
                          topOffset + image->TopEdge,
                          leftOffset + image->LeftEdge + image->Width - 1,
                          topOffset + image->TopEdge + image->Height - 1);
        }
    }
}

static struct IClass *_intuition_find_class(struct LXAIntuitionBase *base, CONST_STRPTR classID)
{
    struct Node *node;

    if (!base || !classID)
        return NULL;

    node = base->ClassList.lh_Head;
    while (node && node->ln_Succ) {
        struct LXAClassNode *entry = (struct LXAClassNode *)node;
        if (entry->class_ptr && entry->class_ptr->cl_ID &&
            strcmp((const char *)entry->class_ptr->cl_ID, (const char *)classID) == 0) {
            return entry->class_ptr;
        }
        node = node->ln_Succ;
    }

    return NULL;
}

/* TRUE if cl is, or is derived from, one of the ROM's gadget classes
 * that draw themselves on OM_SET on AmigaOS 3.1 (buttongclass, propgclass,
 * strgclass) */
static BOOL _class_draws_on_set(struct IClass *cl, const struct TagItem *tags, ULONG result)
{
    struct TagItem *state = (struct TagItem *)tags, *tag;

    /* gadgetclass says nothing about its own attributes (probe
     * intuition/gadsetresult), so look for them */
    while (!result && (tag = NextTagItem(&state)))
        result = tag->ti_Tag > GA_Dummy && tag->ti_Tag < GA_Dummy + 0x1000;
    if (!result)
        return FALSE;
    for (; cl; cl = cl->cl_Super)
    {
        ULONG (*entry)() = cl->cl_Dispatcher.h_Entry;
        /* a button, only for a new image (probe intuition/btnstate) */
        if (entry == (ULONG (*)())buttongclass_dispatch)
            return FindTagItem(GA_Image, tags) != NULL;
        if (entry == (ULONG (*)())strgclass_dispatch ||
            entry == (ULONG (*)())groupgclass_dispatch)
            return TRUE;
    }
    return FALSE;
}

static ULONG _intuition_dispatch_method(struct IClass *cl, Object *obj, Msg msg)
{
    if (!cl || !cl->cl_Dispatcher.h_Entry) {
        return 0;
    }

    {
        typedef ULONG (*DispatchEntry)(register struct IClass *cl __asm("a0"),
                                       register Object *obj __asm("a2"),
                                       register Msg msg __asm("a1"));
        DispatchEntry entry = (DispatchEntry)cl->cl_Dispatcher.h_Entry;
        return entry(cl, obj, msg);
    }
}

APTR _intuition_NewObjectA ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct IClass * classPtr __asm("a0"),
                                                        register CONST_STRPTR classID __asm("a1"),
                                                        register const struct TagItem * tagList __asm("a2"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    struct IClass *use_class = classPtr;
    struct opSet op;

    /*
     * NewObjectA() creates a new BOOPSI object.
     * 
     * We provide minimal support for sysiclass to allow apps that need
     * system imagery (menu checkmarks, Amiga key, etc.) to continue.
     */
    DPRINTF (LOG_DEBUG, "_intuition: NewObjectA() classPtr=0x%08lx classID='%s'\n",
             (ULONG)classPtr, classID ? (const char*)classID : "(null)");

    if (!use_class && classID)
        use_class = _intuition_find_class(base, classID);

    if (use_class) {
        /* OM_NEW goes to the class with the class itself as the object;
         * rootclass allocates (see rootclass_dispatch) */
        op.MethodID = OM_NEW;
        op.ops_AttrList = (struct TagItem *)tagList;
        op.ops_GInfo = NULL;
        return (APTR)_intuition_dispatch_method(use_class, (Object *)use_class, (Msg)&op);
    }

    /* Unknown class - return NULL */
    DPRINTF (LOG_DEBUG, "_intuition: NewObjectA() unknown class, returning NULL\n");
    return NULL;
}

VOID _intuition_DisposeObject ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register APTR object __asm("a0"))
{
    /* DisposeObject() sends OM_DISPOSE to the object's class; it travels
     * up the class chain and rootclass frees the instance. */
    DPRINTF (LOG_DEBUG, "_intuition: DisposeObject() object=0x%08lx\n", (ULONG)object);

    if (!object || !_OBJECT(object)->o_Class)
        return;

    {
        struct { ULONG MethodID; } dispose_msg;
        dispose_msg.MethodID = OM_DISPOSE;
        _intuition_dispatch_method(_OBJECT(object)->o_Class, (Object *)object, (Msg)&dispose_msg);
    }
}

ULONG _intuition_SetAttrsA ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register APTR object __asm("a0"),
                                                        register const struct TagItem * tagList __asm("a1"))
{
    struct _Object *obj_data;
    struct IClass *cl;
    struct opSet op;

    if (!object)
        return 0;

    obj_data = _OBJECT(object);
    cl = obj_data->o_Class;
    if (!cl)
        return 0;

    op.MethodID = OM_SET;
    op.ops_AttrList = (struct TagItem *)tagList;
    op.ops_GInfo = NULL;

    return _intuition_dispatch_method(cl, (Object *)object, (Msg)&op);
}

ULONG _intuition_GetAttr ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register ULONG attrID __asm("d0"),
                                                        register APTR object __asm("a0"),
                                                        register ULONG * storagePtr __asm("a1"))
{
    struct _Object *obj_data;
    struct IClass *cl;
    struct opGet op;

    if (!object || !storagePtr)
        return FALSE;

    obj_data = _OBJECT(object);
    cl = obj_data->o_Class;
    if (!cl)
        return FALSE;

    op.MethodID = OM_GET;
    op.opg_AttrID = attrID;
    op.opg_Storage = storagePtr;

    return _intuition_dispatch_method(cl, (Object *)object, (Msg)&op);
}

ULONG _intuition_SetGadgetAttrsA ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Gadget * gadget __asm("a0"),
                                                        register struct Window * window __asm("a1"),
                                                        register struct Requester * requester __asm("a2"),
                                                        register const struct TagItem * tagList __asm("a3"))
{
    /*
     * SetGadgetAttrsA() sets attributes on a BOOPSI gadget by dispatching
     * OM_SET with a GadgetInfo derived from the window/requester context.
     */
    DPRINTF (LOG_DEBUG, "_intuition: SetGadgetAttrsA() gadget=0x%08lx window=0x%08lx\n",
             (ULONG)gadget, (ULONG)window);
    
    if (!gadget || !tagList)
        return 0;
    
    /* Build a GadgetInfo from window context */
    struct GadgetInfo gi;
    memset(&gi, 0, sizeof(gi));
    
    if (window)
    {
        _cg_ginfo(window, requester, gadget, &gi);
    }
    
    /* Dispatch OM_SET to the gadget */
    struct opSet ops;
    ops.MethodID = OM_SET;
    ops.ops_AttrList = (struct TagItem *)tagList;
    ops.ops_GInfo = window ? &gi : NULL;        /* probe intuition/setnowindow */
    
    struct IClass *cl = OCLASS((Object *)gadget);
    if (!cl)
        return 0;
    
    ULONG result = _intuition_dispatch_method(cl, (Object *)gadget, (Msg)&ops);

    /* SetGadgetAttrsA() itself renders nothing on AmigaOS 3.1: a class
     * redraws itself in OM_SET when it gets a GadgetInfo
     * (tests/probes/intuition/gadinfo: a gadgetclass subclass sees no
     * GM_RENDER).  lxa's built-in classes do not, so they are re-rendered
     * here on their behalf (and then report no further refresh need). */
    if (window && _class_draws_on_set(cl, tagList, result))
    {
        if (gi.gi_RastPort)
        {
            struct gpRender gpr;
            struct RastPort own;

            _own_rastport(&own, gi.gi_RastPort, window->IFont);
            gpr.MethodID = GM_RENDER;
            gpr.gpr_GInfo = &gi;
            gpr.gpr_RPort = &own;
            gpr.gpr_Redraw = GREDRAW_UPDATE;
            _intuition_dispatch_method(cl, (Object *)gadget, (Msg)&gpr);
            result = 0;
        }
    }
    
    if (window && gi.gi_DrInfo)
        _intuition_FreeScreenDrawInfo(IntuitionBase, window->WScreen, gi.gi_DrInfo);
    
    return result;
}

APTR _intuition_NextObject ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register APTR objectPtrPtr __asm("a0"))
{
    struct _Object *nextobject;
    APTR oldobject;

    DPRINTF (LOG_DEBUG, "_intuition: NextObject() objectPtrPtr=0x%08lx\n", (ULONG)objectPtrPtr);

    IntuitionBase = IntuitionBase;

    if (!objectPtrPtr)
        return NULL;

    if (!*((struct _Object **)objectPtrPtr))
        return NULL;

    nextobject = (struct _Object *)(*((struct _Object **)objectPtrPtr))->o_Node.mln_Succ;
    if (nextobject)
    {
        oldobject = BASEOBJECT(*((struct _Object **)objectPtrPtr));
        *((struct _Object **)objectPtrPtr) = nextobject;
    }
    else
    {
        oldobject = NULL;
    }

    return oldobject;
}

VOID _intuition_private2 ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_intuition", "private2");
}

struct IClass * _intuition_MakeClass ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                       register CONST_STRPTR classID __asm("a0"),
                                       register CONST_STRPTR superClassID __asm("a1"),
                                       register struct IClass * superClassPtr __asm("a2"),
                                       register UWORD instanceSize __asm("d0"),
                                       register ULONG flags __asm("d1"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    struct IClass *superClass = superClassPtr;
    
    DPRINTF(LOG_DEBUG, "_intuition: MakeClass('%s', superId='%s', super=0x%08lx, size=%d flags=0x%08lx)\n",
            classID ? (char *)classID : "NULL",
            superClassID ? (char *)superClassID : "NULL",
            (ULONG)superClass, instanceSize, flags);

    if (!base)
        return NULL;

    /* Determine superclass. Public superclasses must resolve by name, while
     * private classes must be provided explicitly via superClassPtr.
     */
    if (superClassID)
    {
        superClass = _intuition_find_class(base, superClassID);
        if (!superClass)
            return NULL;
    }

    /* AmigaOS 3.1 reference: without any superclass MakeClass() still
     * creates a (root) class; cl_Super stays NULL. */

    if (classID && _intuition_find_class(base, classID))
        return NULL;
    
    /* Calculate allocation size */
    /* We allocate: IClass + ClassID string */
    ULONG nameLen = classID ? strlen((char *)classID) + 1 : 0;
    struct IClass *cl = AllocMem(sizeof(struct IClass) + nameLen, MEMF_PUBLIC | MEMF_CLEAR);
    if (!cl) return NULL;
    
    /* Initialize class */
    /* cl->cl_Next is NULL */
    
    if (classID) {
        UBYTE *id = (UBYTE *)(cl + 1);
        strcpy((char *)id, (char *)classID);
        cl->cl_ID = (ClassID)id;
    }
    
    cl->cl_Super = superClass;
    cl->cl_Reserved = 0;
    cl->cl_InstSize = instanceSize;
    if (superClass)
        cl->cl_InstOffset = superClass->cl_InstOffset + superClass->cl_InstSize;
    else
        cl->cl_InstOffset = 0;
    
    if (superClass)
        superClass->cl_SubclassCount++;
    
    DPRINTF(LOG_DEBUG, "_intuition: MakeClass created 0x%08lx, instance size=%d\n", (ULONG)cl, cl->cl_InstSize);
    return cl;
}


VOID _intuition_AddClass ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct IClass * classPtr __asm("a0"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;

    if (!classPtr || !classPtr->cl_ID)
        return;

    if (classPtr->cl_Flags & CLF_INLIST)
        return;

    {
        struct LXAClassNode *node = AllocMem(sizeof(struct LXAClassNode), MEMF_PUBLIC | MEMF_CLEAR);
        if (!node)
            return;

        node->class_ptr = classPtr;
        node->node.ln_Type = NT_UNKNOWN;
        node->node.ln_Name = (char *)classPtr->cl_ID;
        AddTail(&base->ClassList, &node->node);
        classPtr->cl_Flags |= CLF_INLIST;
    }
}

struct DrawInfo * _intuition_GetScreenDrawInfo ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Screen * screen __asm("a0"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    struct PubScreenNode *pub;
    struct LXAPubScreenNode *lxa_pub;
    struct DrawInfo *drawInfo;
    UWORD *pens;

    DPRINTF (LOG_DEBUG, "_intuition: GetScreenDrawInfo() screen=0x%08lx\n", (ULONG)screen);

    if (!screen)
        return NULL;

    /*
     * GetScreenDrawInfo returns information about the screen's drawing pens
     * and font.  We allocate a fresh DrawInfo and populate it from the
     * per-screen pens stored in the LXAPubScreenNode (if one exists).
     */

    drawInfo = AllocMem(sizeof(struct DrawInfo), MEMF_CLEAR | MEMF_PUBLIC);
    if (!drawInfo)
        return NULL;

    pens = AllocMem((NUMDRIPENS + 2) * sizeof(UWORD), MEMF_PUBLIC);
    if (!pens) {
        FreeMem(drawInfo, sizeof(struct DrawInfo));
        return NULL;
    }

    /* Check if this screen has a PubScreenNode with custom pens */
    pub = _intuition_find_pubscreen_by_screen(base, screen);
    if (pub)
    {
        UWORD i;
        lxa_pub = (struct LXAPubScreenNode *)pub;

        /* Copy pens from the per-screen storage */
        for (i = 0; i < NUMDRIPENS; i++)
            pens[i] = lxa_pub->pens[i];
        pens[NUMDRIPENS] = (UWORD)~0;  /* Terminator */

        drawInfo->dri_Flags = lxa_pub->drawInfo.dri_Flags;
    }
    else
    {
        /* No PubScreenNode: use defaults */
        pens[DETAILPEN]        = 0;
        pens[BLOCKPEN]         = 1;
        pens[TEXTPEN]          = 1;
        pens[SHINEPEN]         = 2;
        pens[SHADOWPEN]        = 1;
        pens[FILLPEN]          = 3;
        pens[FILLTEXTPEN]      = 1;
        pens[BACKGROUNDPEN]    = 0;
        pens[HIGHLIGHTTEXTPEN] = 2;
        pens[BARDETAILPEN]     = 1;
        pens[BARBLOCKPEN]      = 2;
        pens[BARTRIMPEN]       = 1;
        pens[BARCONTOURPEN]    = 1;
        pens[NUMDRIPENS]       = (UWORD)~0;
        drawInfo->dri_Flags = DRIF_NEWLOOK;
    }

    drawInfo->dri_Version    = 2;
    drawInfo->dri_NumPens    = 12;     /* AmigaOS 3.1 (V40) */
    drawInfo->dri_Pens       = pens;
    drawInfo->dri_Font       = _screen_font(screen);
    drawInfo->dri_Depth      = screen->RastPort.BitMap ? screen->RastPort.BitMap->Depth : 2;
    drawInfo->dri_Resolution.X = _screen_resolution_x(screen, pub);
    drawInfo->dri_Resolution.Y = (screen->ViewPort.Modes & LACE) ? 22 : 44;
    if (pub)
    {
        drawInfo->dri_CheckMark = lxa_pub->drawInfo.dri_CheckMark;
        drawInfo->dri_AmigaKey  = lxa_pub->drawInfo.dri_AmigaKey;
    }

    DPRINTF (LOG_DEBUG, "_intuition: GetScreenDrawInfo() -> drawInfo=0x%08lx, Version=%d, NumPens=%d, Font=0x%08lx, Depth=%d, Pens=0x%08lx, Flags=0x%lx\n",
             (ULONG)drawInfo, drawInfo->dri_Version, drawInfo->dri_NumPens,
             (ULONG)drawInfo->dri_Font, drawInfo->dri_Depth, (ULONG)drawInfo->dri_Pens, drawInfo->dri_Flags);
    return drawInfo;
}

VOID _intuition_FreeScreenDrawInfo ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Screen * screen __asm("a0"),
                                                        register struct DrawInfo * drawInfo __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_intuition: FreeScreenDrawInfo() screen=0x%08lx drawInfo=0x%08lx\n",
             (ULONG)screen, (ULONG)drawInfo);
    /*
     * FreeScreenDrawInfo releases a DrawInfo obtained from GetScreenDrawInfo.
     * Since we always allocate a fresh copy, we always free it here.
     */
    if (drawInfo) {
        if (drawInfo->dri_Pens)
            FreeMem(drawInfo->dri_Pens, (NUMDRIPENS + 2) * sizeof(UWORD));
        FreeMem(drawInfo, sizeof(struct DrawInfo));
    }
}

LONG _intuition_ResetMenuStrip ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * window __asm("a0"),
                                                        register struct Menu * menu __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_intuition: ResetMenuStrip() window=0x%08lx menu=0x%08lx\n",
             (ULONG)window, (ULONG)menu);

    if (!window)
    {
        LPRINTF (LOG_ERROR, "_intuition: ResetMenuStrip() called with NULL window\n");
        return TRUE;  /* Always returns TRUE per RKRM */
    }

    /* ResetMenuStrip is a "fast" SetMenuStrip - it just re-attaches the menu
     * without recalculating internal values. Use only when the menu was
     * previously attached via SetMenuStrip and only CHECKED/ITEMENABLED
     * flags have changed.
     */
    _menu_change_begin();
    window->MenuStrip = menu;
    Permit();

    return TRUE;
}

VOID _intuition_RemoveClass ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct IClass * classPtr __asm("a0"))
{
    struct LXAIntuitionBase *base = (struct LXAIntuitionBase *)IntuitionBase;
    struct Node *node;

    if (!classPtr)
        return;

    node = base->ClassList.lh_Head;
    while (node && node->ln_Succ) {
        struct LXAClassNode *entry = (struct LXAClassNode *)node;
        if (entry->class_ptr == classPtr) {
            Remove(node);
            FreeMem(entry, sizeof(struct LXAClassNode));
            classPtr->cl_Flags &= ~CLF_INLIST;
            return;
        }
        node = node->ln_Succ;
    }
}

LONG _intuition_FreeClass ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct IClass * classPtr __asm("a0"))
{
    if (!classPtr)
        return FALSE;

    if (classPtr->cl_Flags & CLF_INLIST)
        _intuition_RemoveClass(IntuitionBase, classPtr);

    if (classPtr->cl_SubclassCount != 0)
        return FALSE;

    if (classPtr->cl_ObjectCount != 0)
        return FALSE;

    if (classPtr->cl_Super && classPtr->cl_Super->cl_SubclassCount > 0)
        classPtr->cl_Super->cl_SubclassCount--;

    FreeMem(classPtr, sizeof(struct IClass) + (classPtr->cl_ID ? strlen((char *)classPtr->cl_ID) + 1 : 0));
    return TRUE;
}

VOID _intuition_private3 ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_intuition", "private3");
}

VOID _intuition_private4 ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_intuition", "private4");
}

VOID _intuition_private5 ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_intuition", "private5");
}

VOID _intuition_private6 ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_intuition", "private6");
}

VOID _intuition_private7 ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_intuition", "private7");
}

VOID _intuition_private8 ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_intuition", "private8");
}

VOID _intuition_private9 ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_intuition", "private9");
}

VOID _intuition_private10 ( register struct IntuitionBase * IntuitionBase __asm("a6"))
{
    PRIVATE_FUNCTION_ERROR("_intuition", "private10");
}

struct ScreenBuffer * _intuition_AllocScreenBuffer ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Screen * sc __asm("a0"),
                                                        register struct BitMap * bm __asm("a1"),
                                                        register ULONG flags __asm("d0"))
{
    LXA_UNIMPLEMENTED("intuition", "AllocScreenBuffer", "partial: sb_DBufInfo is NULL, no double-buffer sync messages (Phase 256)");

    struct ScreenBuffer *sb;

    DPRINTF (LOG_DEBUG, "_intuition: AllocScreenBuffer() sc=0x%08lx bm=0x%08lx flags=0x%08lx\n", 
             (ULONG)sc, (ULONG)bm, flags);
    
    if (!sc) return NULL;
    
    sb = AllocMem(sizeof(struct ScreenBuffer), MEMF_PUBLIC | MEMF_CLEAR);
    if (!sb) return NULL;
    
    if (flags & SB_SCREEN_BITMAP) {
        /* Use the screen's embedded bitmap (address of it) */
        sb->sb_BitMap = &sc->BitMap;
    } else {
        sb->sb_BitMap = bm;
    }
    
    /* Initialize DBufInfo to NULL for now */
    sb->sb_DBufInfo = NULL;
    
    return sb;
}

VOID _intuition_FreeScreenBuffer ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Screen * sc __asm("a0"),
                                                        register struct ScreenBuffer * sb __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_intuition: FreeScreenBuffer() sc=0x%08lx sb=0x%08lx\n", 
             (ULONG)sc, (ULONG)sb);
             
    if (sb) {
        /* We don't free the bitmap, as we didn't allocate it (unless we add logic for that later) */
        /* Also Free DBufInfo if present? */
        FreeMem(sb, sizeof(struct ScreenBuffer));
    }
}

ULONG _intuition_ChangeScreenBuffer ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Screen * sc __asm("a0"),
                                                        register struct ScreenBuffer * sb __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_intuition: ChangeScreenBuffer() sc=0x%08lx sb=0x%08lx\n", 
             (ULONG)sc, (ULONG)sb);
             
    if (!sc || !sb || !sb->sb_BitMap) return 0;
    
    /* Update the Screen's embedded BitMap planes to point to the new buffer.
     * AmigaOS does this to switch the display.
     */
    struct BitMap *newBm = sb->sb_BitMap;
    int i;
    
    /* Copy planes */
    for (i = 0; i < 8; i++) {
        if (i < newBm->Depth)
            sc->BitMap.Planes[i] = newBm->Planes[i];
        else
            sc->BitMap.Planes[i] = NULL;
    }
    
    /* Copy depth and layout (an interleaved buffer for a plain screen
     * or the other way round) and tell the display where the rows are */
    sc->BitMap.Depth = newBm->Depth;
    sc->BitMap.BytesPerRow = newBm->BytesPerRow;
    sc->BitMap.pad = newBm->pad;
    if (sc->ExtData)
        emucall3(EMU_CALL_INT_SET_SCREEN_BITMAP, (ULONG)sc->ExtData,
                 (ULONG)&sc->BitMap.Planes[0],
                 ((ULONG)sc->BitMap.BytesPerRow << 16) | (ULONG)sc->BitMap.Depth);
    
    /* Update Host Display? 
     * The host display loop reads sc->BitMap.Planes directly.
     * So this change should be visible on next frame.
     * We might need to ensure memory visibility/barriers if MP, but for now this is fine.
     */
     
    return 1; /* Success */
}

VOID _intuition_ScreenDepth ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Screen * screen __asm("a0"),
                                                        register ULONG flags __asm("d0"),
                                                        register APTR reserved __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_intuition: ScreenDepth() screen=0x%08lx flags=0x%08lx\n", (ULONG)screen, flags);

    if (!screen)
        return;

    if ((UWORD)flags == SDEPTH_TOBACK)
    {
        _intuition_ScreenToBack(IntuitionBase, screen);
    }
    else
    {
        _intuition_ScreenToFront(IntuitionBase, screen);
    }
}

VOID _intuition_ScreenPosition ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Screen * screen __asm("a0"),
                                                        register ULONG flags __asm("d0"),
                                                        register LONG x1 __asm("d1"),
                                                        register LONG y1 __asm("d2"),
                                                        register LONG x2 __asm("d3"),
                                                        register LONG y2 __asm("d4"))
{
    LXA_UNIMPLEMENTED("intuition", "ScreenPosition", "partial: SPOS_MAKEVISIBLE ignored, display not updated (Phase 256)");

    /* GCC m68k move.w fix: sign-extend d-register LONG coordinate params */
    x1 = (LONG)(WORD)x1;
    y1 = (LONG)(WORD)y1;
    x2 = (LONG)(WORD)x2;
    y2 = (LONG)(WORD)y2;

    DPRINTF (LOG_DEBUG, "_intuition: ScreenPosition() screen=0x%08lx flags=0x%08lx pos=(%ld,%ld)\n", 
             (ULONG)screen, flags, x1, y1);
             
    if (!screen) return;
    
    /* AmigaOS 3.1 reference: only the vertical position changes (see
     * MoveScreen()). */
    if (flags & SPOS_ABSOLUTE)
    {
        /* x1, y1 are new coordinates */
        _move_screen_to(IntuitionBase, screen, y1, FALSE);
    }
    else /* SPOS_RELATIVE (default) */
    {
        /* x1, y1 are deltas */
        _move_screen_to(IntuitionBase, screen, y1, TRUE);
    }
    
    /* TODO: SPOS_MAKEVISIBLE logic */
    /* TODO: Update display */
}

VOID _intuition_ScrollWindowRaster ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * win __asm("a1"),
                                                        register WORD dx __asm("d0"),
                                                        register WORD dy __asm("d1"),
                                                        register WORD xMin __asm("d2"),
                                                        register WORD yMin __asm("d3"),
                                                        register WORD xMax __asm("d4"),
                                                        register WORD yMax __asm("d5"))
{
    DPRINTF (LOG_DEBUG, "_intuition: ScrollWindowRaster() win=0x%08lx dx=%d dy=%d rect=(%d,%d)-(%d,%d)\n",
             (ULONG)win, dx, dy, xMin, yMin, xMax, yMax);
    
    if (!win || !win->RPort)
    {
        DPRINTF(LOG_ERROR, "_intuition: ScrollWindowRaster() NULL window or RPort\n");
        return;
    }
    
    /* damage is reported, whether it is new or not (AmigaOS 3.1, probe
     * intuition/scrollwin) */
    ScrollRasterBF(win->RPort, dx, dy, xMin, yMin, xMax, yMax);
    if (win->WLayer && (win->WLayer->Flags & LAYERREFRESH) &&
        !(win->WLayer->Flags & (LAYERSMART | LAYERSUPER)))
        _notify_window_refresh(win);
}

VOID _intuition_LendMenus ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * fromwindow __asm("a0"),
                                                        register struct Window * towindow __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_intuition: LendMenus() from=0x%08lx to=0x%08lx\n",
             (ULONG)fromwindow, (ULONG)towindow);

    struct LXAWindowState *state;

    if (!fromwindow)
        return;

    /* The lending is private window state: fromwindow->MenuStrip is not
     * touched (AmigaOS 3.1 reference). */
    state = _intuition_ensure_window_state((struct LXAIntuitionBase *)IntuitionBase, fromwindow);
    if (state)
        state->lend_menus_to = (towindow == fromwindow) ? NULL : towindow;
}

ULONG _intuition_DoGadgetMethodA ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Gadget * gad __asm("a0"),
                                                        register struct Window * win __asm("a1"),
                                                        register struct Requester * req __asm("a2"),
                                                        register Msg message __asm("a3"))
{
    /*
     * DoGadgetMethodA() dispatches an arbitrary method to a BOOPSI gadget,
     * providing it with a GadgetInfo from the window context.
     */
    DPRINTF (LOG_DEBUG, "_intuition: DoGadgetMethodA() gad=0x%08lx win=0x%08lx method=0x%08lx\n",
             (ULONG)gad, (ULONG)win, message ? message->MethodID : 0);
    
    if (!gad || !message)
        return 0;
    
    struct IClass *cl = OCLASS((Object *)gad);
    if (!cl)
        return 0;

    {
        struct GadgetInfo gi;
        ULONG result;

        memset(&gi, 0, sizeof(gi));
        if (win)
        {
            _cg_ginfo(win, req, gad, &gi);
        }

        /* The GadgetInfo goes into the message: ops_GInfo for OM_NEW/OM_SET/
         * OM_NOTIFY/OM_UPDATE, the first parameter (gpX_GInfo) for every
         * other method; without a window there is none (probe
         * intuition/setnowindow).  (So an OM_GET message loses its opg_AttrID,
         * as on AmigaOS 3.1, where DoGadgetMethodA(OM_GET) fails.) */
        switch (message->MethodID)
        {
            case OM_NEW:
            case OM_SET:
            case OM_NOTIFY:
            case OM_UPDATE:
                ((struct opSet *)message)->ops_GInfo = win ? &gi : NULL;
                break;
            default:
                ((struct gpRender *)message)->gpr_GInfo = win ? &gi : NULL;
                break;
        }

        result = _intuition_dispatch_method(cl, (Object *)gad, message);

        if (win && gi.gi_DrInfo)
            _intuition_FreeScreenDrawInfo(IntuitionBase, win->WScreen, gi.gi_DrInfo);
        return result;
    }
}

VOID _intuition_SetWindowPointerA ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * win __asm("a0"),
                                                        register const struct TagItem * taglist __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_intuition: SetWindowPointerA() win=0x%08lx taglist=0x%08lx\n",
             (ULONG)win, (ULONG)taglist);

    _pointer_tags(win, taglist, FALSE);
}

LONG _intuition_TimedDisplayAlert ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register ULONG alertNumber __asm("d0"),
                                                        register CONST_STRPTR string __asm("a0"),
                                                        register UWORD height __asm("d1"),
                                                        register ULONG time __asm("a1"))
{
    DPRINTF (LOG_DEBUG, "_intuition: TimedDisplayAlert() alert=0x%08lx height=%u time=%lu\n",
             alertNumber, (unsigned)height, time);
    (void)string;
    /* Headless lxa has no user who could click before the timeout expires:
     * like AmigaOS 3.1 without input, the alert times out and returns FALSE. */
    return FALSE;
}

VOID _intuition_HelpControl ( register struct IntuitionBase * IntuitionBase __asm("a6"),
                                                        register struct Window * win __asm("a0"),
                                                        register ULONG flags __asm("d0"))
{
    struct Node *node;
    ULONG group;

    DPRINTF (LOG_DEBUG, "_intuition: HelpControl() win=0x%08lx flags=0x%08lx\n",
             (ULONG)win, flags);

    if (!win)
        return;

    Forbid();
    /* it is so already: Intuition does not look again either (probe
     * intuition/helpgroup) */
    if (!(flags & HC_GADGETHELP) == !(win->MoreFlags & LXA_WMF_GADGETHELP))
    {
        Permit();
        return;
    }
    group = _help_group(win);
    for (node = ((struct LXAIntuitionBase *)IntuitionBase)->WindowStateList.lh_Head; node->ln_Succ;
         node = node->ln_Succ)
    {
        struct LXAWindowState *state = (struct LXAWindowState *)node;

        if (state->window != win && (!group || state->help_group != group))
            continue;
        if (state->window == IntuitionBase->ActiveWindow)
            g_help_look = TRUE;
        if (flags & HC_GADGETHELP)
            state->window->MoreFlags |= LXA_WMF_GADGETHELP;
        else
            state->window->MoreFlags &= ~LXA_WMF_GADGETHELP;
    }
    Permit();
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

extern APTR              __g_lxa_intuition_FuncTab [];
extern struct MyDataInit __g_lxa_intuition_DataTab;
extern struct InitTable  __g_lxa_intuition_InitTab;
extern APTR              __g_lxa_intuition_EndResident;

static struct Resident __aligned ROMTag =
{                                 //                               offset
    RTC_MATCHWORD,                // UWORD rt_MatchWord;                0
    &ROMTag,                      // struct Resident *rt_MatchTag;      2
    &__g_lxa_intuition_EndResident, // APTR  rt_EndSkip;                  6
    RTF_AUTOINIT,                 // UBYTE rt_Flags;                    7
    VERSION,                      // UBYTE rt_Version;                  8
    NT_LIBRARY,                   // UBYTE rt_Type;                     9
    0,                            // BYTE  rt_Pri;                     10
    &_g_intuition_ExLibName[0],     // char  *rt_Name;                   14
    &_g_intuition_ExLibID[0],       // char  *rt_IdString;               18
    &__g_lxa_intuition_InitTab      // APTR  rt_Init;                    22
};

APTR __g_lxa_intuition_EndResident;
struct Resident *__lxa_intuition_ROMTag = &ROMTag;

struct InitTable __g_lxa_intuition_InitTab =
{
    (ULONG)               sizeof(struct LXAIntuitionBase),        // LibBaseSize
    (APTR              *) &__g_lxa_intuition_FuncTab[0],  // FunctionTable
    (APTR)                &__g_lxa_intuition_DataTab,     // DataTable
    (APTR)                __g_lxa_intuition_InitLib       // InitLibFn
};

/*
 * D0 after the VOID drawing functions (Phase 237c, probe intuition/drawd0):
 * AmigaOS 3.1 returns from PrintIText() with D0 = 1 and from DrawBorder()
 * and DrawImage() with D0 = 0.  Fish BizCalc returns PrintIText()'s D0
 * from a C function without a return statement and tests it.
 */
#define INTUI_D0(fn, val)                                      \
    extern void fn##_D0(void);                                 \
    asm(".text\n\t.even\n"                                     \
        "_" #fn "_D0:\n\t"                                      \
        "jsr _" #fn "\n\t"                                      \
        "moveq #" #val ",d0\n\t"                                \
        "rts\n");
INTUI_D0(_intuition_PrintIText, 1)
INTUI_D0(_intuition_DrawBorder, 0)
INTUI_D0(_intuition_DrawImage, 0)

APTR __g_lxa_intuition_FuncTab [] =
{
    __g_lxa_intuition_OpenLib,
    __g_lxa_intuition_CloseLib,
    __g_lxa_intuition_ExpungeLib,
    __g_lxa_intuition_ExtFuncLib,
    _intuition_OpenIntuition, // offset = -30
    _intuition_Intuition, // offset = -36
    _intuition_AddGadget, // offset = -42
    _intuition_ClearDMRequest, // offset = -48
    _intuition_ClearMenuStrip, // offset = -54
    _intuition_ClearPointer, // offset = -60
    _intuition_CloseScreen, // offset = -66
    _intuition_CloseWindow, // offset = -72
    _intuition_CloseWorkBench, // offset = -78
    _intuition_CurrentTime, // offset = -84
    _intuition_DisplayAlert, // offset = -90
    _intuition_DisplayBeep, // offset = -96
    _intuition_DoubleClick, // offset = -102
    _intuition_DrawBorder_D0, // offset = -108
    _intuition_DrawImage_D0, // offset = -114
    _intuition_EndRequest, // offset = -120
    _intuition_GetDefPrefs, // offset = -126
    _intuition_GetPrefs, // offset = -132
    _intuition_InitRequester, // offset = -138
    _intuition_ItemAddress, // offset = -144
    _intuition_ModifyIDCMP, // offset = -150
    _intuition_ModifyProp, // offset = -156
    _intuition_MoveScreen, // offset = -162
    _intuition_MoveWindow, // offset = -168
    _intuition_OffGadget, // offset = -174
    _intuition_OffMenu, // offset = -180
    _intuition_OnGadget, // offset = -186
    _intuition_OnMenu, // offset = -192
    _intuition_OpenScreen_lvo, // offset = -198
    _intuition_OpenWindow, // offset = -204
    _intuition_OpenWorkBench, // offset = -210
    _intuition_PrintIText_D0, // offset = -216
    _intuition_RefreshGadgets, // offset = -222
    _intuition_RemoveGadget, // offset = -228
    _intuition_ReportMouse, // offset = -234
    _intuition_Request, // offset = -240
    _intuition_ScreenToBack, // offset = -246
    _intuition_ScreenToFront, // offset = -252
    _intuition_SetDMRequest, // offset = -258
    _intuition_SetMenuStrip, // offset = -264
    _intuition_SetPointer, // offset = -270
    _intuition_SetWindowTitles, // offset = -276
    _intuition_ShowTitle, // offset = -282
    _intuition_SizeWindow, // offset = -288
    _intuition_ViewAddress, // offset = -294
    _intuition_ViewPortAddress, // offset = -300
    _intuition_WindowToBack, // offset = -306
    _intuition_WindowToFront, // offset = -312
    _intuition_WindowLimits, // offset = -318
    _intuition_SetPrefs, // offset = -324
    _intuition_IntuiTextLength, // offset = -330
    _intuition_WBenchToBack, // offset = -336
    _intuition_WBenchToFront, // offset = -342
    _intuition_AutoRequest, // offset = -348
    _intuition_BeginRefresh, // offset = -354
    _intuition_BuildSysRequest, // offset = -360
    _intuition_EndRefresh, // offset = -366
    _intuition_FreeSysRequest, // offset = -372
    _intuition_MakeScreen, // offset = -378
    _intuition_RemakeDisplay, // offset = -384
    _intuition_RethinkDisplay, // offset = -390
    _intuition_AllocRemember, // offset = -396
    _intuition_private0, // offset = -402
    _intuition_FreeRemember, // offset = -408
    _intuition_LockIBase, // offset = -414
    _intuition_UnlockIBase, // offset = -420
    _intuition_GetScreenData, // offset = -426
    _intuition_RefreshGList, // offset = -432
    _intuition_AddGList, // offset = -438
    _intuition_RemoveGList, // offset = -444
    _intuition_ActivateWindow, // offset = -450
    _intuition_RefreshWindowFrame, // offset = -456
    _intuition_ActivateGadget, // offset = -462
    _intuition_NewModifyProp, // offset = -468
    _intuition_QueryOverscan, // offset = -474
    _intuition_MoveWindowInFrontOf, // offset = -480
    _intuition_ChangeWindowBox, // offset = -486
    _intuition_SetEditHook, // offset = -492
    _intuition_SetMouseQueue, // offset = -498
    _intuition_ZipWindow, // offset = -504
    _intuition_LockPubScreen, // offset = -510
    _intuition_UnlockPubScreen, // offset = -516
    _intuition_LockPubScreenList, // offset = -522
    _intuition_UnlockPubScreenList, // offset = -528
    _intuition_NextPubScreen, // offset = -534
    _intuition_SetDefaultPubScreen, // offset = -540
    _intuition_SetPubScreenModes, // offset = -546
    _intuition_PubScreenStatus, // offset = -552
    _intuition_ObtainGIRPort, // offset = -558
    _intuition_ReleaseGIRPort, // offset = -564
    _intuition_GadgetMouse, // offset = -570
    _intuition_SetIPrefs, // offset = -576
    _intuition_GetDefaultPubScreen, // offset = -582
    _intuition_EasyRequestArgs, // offset = -588
    _intuition_BuildEasyRequestArgs, // offset = -594
    _intuition_SysReqHandler, // offset = -600
    _intuition_OpenWindowTagList, // offset = -606
    _intuition_OpenScreenTagList, // offset = -612
    _intuition_DrawImageState, // offset = -618
    _intuition_PointInImage, // offset = -624
    _intuition_EraseImage, // offset = -630
    _intuition_NewObjectA, // offset = -636
    _intuition_DisposeObject, // offset = -642
    _intuition_SetAttrsA, // offset = -648
    _intuition_GetAttr, // offset = -654
    _intuition_SetGadgetAttrsA, // offset = -660
    _intuition_NextObject, // offset = -666
    _intuition_private2, // offset = -672
    _intuition_MakeClass, // offset = -678
    _intuition_AddClass, // offset = -684
    _intuition_GetScreenDrawInfo, // offset = -690
    _intuition_FreeScreenDrawInfo, // offset = -696
    _intuition_ResetMenuStrip, // offset = -702
    _intuition_RemoveClass, // offset = -708
    _intuition_FreeClass, // offset = -714
    _intuition_private3, // offset = -720
    _intuition_private4, // offset = -726
    _intuition_private5, // offset = -732
    _intuition_private6, // offset = -738
    _intuition_private7, // offset = -744
    _intuition_private8, // offset = -750
    _intuition_private9, // offset = -756
    _intuition_private10, // offset = -762
    _intuition_AllocScreenBuffer, // offset = -768
    _intuition_FreeScreenBuffer, // offset = -774
    _intuition_ChangeScreenBuffer, // offset = -780
    _intuition_ScreenDepth, // offset = -786
    _intuition_ScreenPosition, // offset = -792
    _intuition_ScrollWindowRaster, // offset = -798
    _intuition_LendMenus, // offset = -804
    _intuition_DoGadgetMethodA, // offset = -810
    _intuition_SetWindowPointerA, // offset = -816
    _intuition_TimedDisplayAlert, // offset = -822
    _intuition_HelpControl, // offset = -828
    (APTR) ((LONG)-1)
};

struct MyDataInit __g_lxa_intuition_DataTab =
{
    /* ln_Type      */ INITBYTE(OFFSET(Node,         ln_Type),      NT_LIBRARY),
    /* ln_Name      */ 0x80, (UBYTE) (ULONG) OFFSET(Node,    ln_Name), (ULONG) &_g_intuition_ExLibName[0],
    /* lib_Flags    */ INITBYTE(OFFSET(Library,      lib_Flags),    LIBF_SUMUSED|LIBF_CHANGED),
    /* lib_Version  */ INITWORD(OFFSET(Library,      lib_Version),  VERSION),
    /* lib_Revision */ INITWORD(OFFSET(Library,      lib_Revision), REVISION),
    /* lib_IdString */ 0x80, (UBYTE) (ULONG) OFFSET(Library, lib_IdString), (ULONG) &_g_intuition_ExLibID[0],
    (ULONG) 0
};
