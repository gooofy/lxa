/*
 * lxa_hostpace.c - keeps lxa from waiting for the compositor or the X server
 * when it shows a picture.
 *
 * SDL_RenderPresent() waits for the host although lxa asks for no vsync, and
 * no Amiga program runs meanwhile:
 *
 *  - Wayland: Mesa sends a wl_display.sync after each picture and waits for its
 *    answer before the window's next one, for as long as the compositor takes.
 *    So lxa sends one, too, right after Mesa's.  The compositor answers in
 *    order: when lxa has its answer, Mesa has the one before.
 *  - X11: Mesa's software renderer and SDL's ask the server several times for
 *    each picture (XGetGeometry(), XSync()).  So lxa first asks a question that
 *    it need not wait for.  A server that stops while a picture is on its way
 *    still holds lxa up.  One answer is good for all windows of a frame.  With
 *    a slow server lxa asks a frame ahead.  All windows get their pictures in
 *    every frame as long as these fit into it and leave the Amiga the time to
 *    keep the frame rate, whether it has much to do or not: a program that
 *    polls for the next frame looks like one that computes.  Otherwise they
 *    get half of the time, and display_refresh_all() begins with the window
 *    that was left out.
 *
 * A picture that would have to wait is left out; the next frame shows what is
 * there then.  The libraries are loaded at run time (SDL has them anyway);
 * without them, and on other systems, pictures are never left out.
 */

#include "lxa_internal.h"

#include "lxa_hostpace.h"

#ifdef SDL2_FOUND

#if defined(HAVE_WAYLAND_CLIENT) && defined(HAVE_XLIB) && defined(SDL_VIDEO_DRIVER_WAYLAND)
#define PACE_WAYLAND
#endif
#if defined(HAVE_XCB) && defined(HAVE_XLIB) && defined(SDL_VIDEO_DRIVER_X11)
#define PACE_X11
#endif

#if defined(PACE_WAYLAND) || defined(PACE_X11)
#include <SDL_syswm.h>
#include <dlfcn.h>
#include <poll.h>

static bool load(void *library, void *pointer, const char *name)
{
    *(void **)pointer = library ? dlsym(library, name) : NULL;
    return *(void **)pointer != NULL;
}
#endif

/* -- Wayland --------------------------------------------------------------------- */

#ifdef PACE_WAYLAND

/* as in lxa_hostclip_wayland.c: the headers' inline functions call these */
#define WAYLAND(x) \
    x(wl_proxy_marshal_flags) x(wl_proxy_get_version) x(wl_proxy_add_listener) x(wl_proxy_destroy) \
    x(wl_proxy_create_wrapper) x(wl_proxy_wrapper_destroy) x(wl_proxy_set_queue) \
    x(wl_display_create_queue) x(wl_event_queue_destroy) x(wl_display_get_fd) x(wl_display_flush) \
    x(wl_display_prepare_read_queue) x(wl_display_read_events) x(wl_display_cancel_read) \
    x(wl_display_dispatch_queue_pending)

#define wl_proxy_marshal_flags              (*pace_wl_proxy_marshal_flags)
#define wl_proxy_get_version                (*pace_wl_proxy_get_version)
#define wl_proxy_add_listener               (*pace_wl_proxy_add_listener)
#define wl_proxy_destroy                    (*pace_wl_proxy_destroy)
#define wl_proxy_create_wrapper             (*pace_wl_proxy_create_wrapper)
#define wl_proxy_wrapper_destroy            (*pace_wl_proxy_wrapper_destroy)
#define wl_proxy_set_queue                  (*pace_wl_proxy_set_queue)
#define wl_display_create_queue             (*pace_wl_display_create_queue)
#define wl_event_queue_destroy              (*pace_wl_event_queue_destroy)
#define wl_display_get_fd                   (*pace_wl_display_get_fd)
#define wl_display_flush                    (*pace_wl_display_flush)
#define wl_display_prepare_read_queue       (*pace_wl_display_prepare_read_queue)
#define wl_display_read_events              (*pace_wl_display_read_events)
#define wl_display_cancel_read              (*pace_wl_display_cancel_read)
#define wl_display_dispatch_queue_pending   (*pace_wl_display_dispatch_queue_pending)
#define wl_callback_interface               (*pace_wl_callback_interface)

#include <wayland-client.h>

const struct wl_interface *pace_wl_callback_interface;

static struct wl_display *s_display, *s_wrapper;
static struct wl_event_queue *s_queue;

struct question
{
    struct question *next;
    struct wl_callback *callback;
    uint32_t number;                    /* never 0 */
};

static struct question *s_open;         /* without an answer yet */
static uint32_t s_asked;

static void forget(struct question *question)
{
    struct question **q = &s_open;

    while (*q != question)
        q = &(*q)->next;
    *q = question->next;
    wl_callback_destroy(question->callback);
    free(question);
}

static void answered(void *data, struct wl_callback *callback, uint32_t time)
{
    forget(data);
}

static bool is_open(uint32_t number)
{
    const struct question *q = s_open;

    while (q && q->number != number)
        q = q->next;
    return q != NULL;
}

static const struct wl_callback_listener answer_events = {answered};

static bool wayland_connect(struct wl_display *display)
{
    static bool tried, loaded;

    if (display == s_display)
        return s_wrapper != NULL;
    if (!tried)
    {
        void *library = dlopen("libwayland-client.so.0", RTLD_NOW);

        tried = loaded = true;
#define LOAD(name) loaded = load(library, &pace_##name, #name) && loaded;
        WAYLAND(LOAD)
        LOAD(wl_callback_interface)
    }
    s_display = display;
    s_queue = loaded ? wl_display_create_queue(display) : NULL;
    if (s_queue)
        s_wrapper = wl_proxy_create_wrapper(display);
    if (s_wrapper)
        wl_proxy_set_queue((struct wl_proxy *)s_wrapper, s_queue);
    return s_wrapper != NULL;
}

static void wayland_end(void)
{
    while (s_open)
        forget(s_open);
    if (s_wrapper)
        wl_proxy_wrapper_destroy(s_wrapper);
    if (s_queue)
        wl_event_queue_destroy(s_queue);
    s_wrapper = NULL;
    s_queue = NULL;
    s_display = NULL;
}

/* false: the connection has failed */
static bool wayland_read(void)
{
    struct pollfd p = {.fd = wl_display_get_fd(s_display), .events = POLLIN};

    while (wl_display_prepare_read_queue(s_display, s_queue) != 0)
        if (wl_display_dispatch_queue_pending(s_display, s_queue) < 0)
            return false;
    if (poll(&p, 1, 0) > 0)
        wl_display_read_events(s_display);
    else
        wl_display_cancel_read(s_display);
    return wl_display_dispatch_queue_pending(s_display, s_queue) >= 0;
}

static bool wayland_ready(uint32_t last)
{
    if (!is_open(last))
        return true;
    wl_display_flush(s_display);
    return !wayland_read() || !is_open(last);
}

static uint32_t wayland_shown(struct wl_display *display)
{
    struct question *q = wayland_connect(display) ? calloc(1, sizeof(*q)) : NULL;

    if (!q)
        return 0;
    q->callback = wl_display_sync(s_wrapper);
    if (!q->callback)
    {
        free(q);
        return 0;
    }
    if (++s_asked == 0)
        s_asked = 1;
    q->number = s_asked;
    q->next = s_open;
    s_open = q;
    wl_callback_add_listener(q->callback, &answer_events, q);
    wl_display_flush(display);
    return q->number;
}
#endif

/* -- X11 --------------------------------------------------------------------------- */

#ifdef PACE_X11

#include <xcb/xcb.h>
#include <xcb/xcbext.h>

#define X11_FULL_US     19000   /* all pictures of a frame (20 ms) may take this, if the Amiga can stand it */
#define X11_GAP_US      1500    /* it needs more than this between two frames */
#define X11_GAPS        60      /* s_gaps: too many shorter ones, 30 in a row (a window that opens has some) */
#define X11_SHARE_US    10000   /* what pictures get at most at once when they have to share the time */
#define X11_COST_US     200000  /* a picture that took longer counts as this then */
#define X11_LONG_US     40000   /* and in the average as this, so a single one changes little */
#define X11_SOON_US     1000    /* an answer within this time comes at once */
#define X11_WAIT_US     10000   /* for the first one that does not */
#define X11_TRY_US      1000000 /* so often lxa looks whether they come at once again */

static xcb_connection_t *(*pace_XGetXCBConnection)(Display *);
static __typeof__(xcb_get_input_focus) *pace_xcb_get_input_focus;
static __typeof__(xcb_poll_for_reply) *pace_xcb_poll_for_reply;
static __typeof__(xcb_flush) *pace_xcb_flush;
static __typeof__(xcb_get_file_descriptor) *pace_xcb_get_file_descriptor;

static xcb_connection_t *s_x;
static unsigned s_question;             /* its number, 0: none is open */
static bool s_slow;                     /* answers do not come at once */
static uint64_t s_tried_us;             /* when lxa last looked whether they do again */

static uint64_t s_start_us;             /* of the last picture */
static int s_cost_us;                   /* of a picture, on average */
static bool s_fits = true;              /* there is time for all of them */
static int s_limit_us = X11_FULL_US;    /* up to this there is */
static int s_gap_us;                    /* what the Amiga had before this frame */
static int s_gaps;                      /* + 2 for a short one, - 1 for another */
static int64_t s_credit_us = X11_SHARE_US;      /* else: for pictures; below 0 they took too much */
static uint64_t s_frame_us;             /* when the last frame ended */

/* in this frame: */
static bool s_alive;                    /* the server has answered */
static int s_pictures;
static uint64_t s_windows;              /* bits of those that wanted one, some of them more than once */

static bool x11_load(void)
{
    static bool tried, loaded;

    if (!tried)
    {
        void *xcb = dlopen("libxcb.so.1", RTLD_NOW);

        tried = true;
        loaded = load(dlopen("libX11-xcb.so.1", RTLD_NOW), &pace_XGetXCBConnection, "XGetXCBConnection") &&
                 load(xcb, &pace_xcb_get_input_focus, "xcb_get_input_focus") &&
                 load(xcb, &pace_xcb_poll_for_reply, "xcb_poll_for_reply") &&
                 load(xcb, &pace_xcb_flush, "xcb_flush") &&
                 load(xcb, &pace_xcb_get_file_descriptor, "xcb_get_file_descriptor");
    }
    return loaded;
}

static uint64_t now_us(void)
{
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000 + now.tv_nsec / 1000;
}

static bool x11_answered(void)
{
    void *reply = NULL;
    xcb_generic_error_t *error = NULL;

    if (!s_question)
        return true;
    if (!pace_xcb_poll_for_reply(s_x, s_question, &reply, &error))
        return false;
    free(reply);
    free(error);
    s_question = 0;
    return true;
}

/* false: no answer within wait_us */
static bool x11_ask(unsigned wait_us)
{
    uint64_t start = now_us(), took = 0;
    bool answer;

    s_question = pace_xcb_get_input_focus(s_x).sequence;
    pace_xcb_flush(s_x);
    while (!(answer = x11_answered()) && took < wait_us)
    {
        struct pollfd p = {.fd = pace_xcb_get_file_descriptor(s_x), .events = POLLIN};

        poll(&p, 1, (int)((wait_us - took + 999) / 1000));
        took = now_us() - start;
    }
    s_credit_us -= took;
    s_slow = !answer || took > X11_SOON_US;
    return answer;
}

static bool x11_ready(Display *display, uint32_t window)
{
    if (!x11_load())
        return true;
    s_x = pace_XGetXCBConnection(display);
    if (!s_windows)
    {
        uint64_t gap = now_us() - s_frame_us;

        s_gap_us = gap < X11_FULL_US ? (int)gap : X11_FULL_US;
    }
    s_windows |= 1ull << (window % 64);
    if (s_fits || s_credit_us > 0)
    {
        if (!s_alive && !s_slow)
        {
            s_alive = x11_ask(X11_WAIT_US);
            s_tried_us = s_alive ? now_us() : 0;    /* after an outage lxa looks at once */
        }
        else if (!s_alive)
            s_alive = s_question ? x11_answered() : x11_ask(X11_SOON_US);
        if (s_alive && s_slow && !s_question)
            x11_ask(0);                 /* for the next frame, so nobody waits for the answer */
        s_start_us = now_us();
        if (s_alive)
            return true;
    }
    return false;
}

static void x11_shown(void)
{
    uint64_t took = now_us() - s_start_us;
    int cost = took < X11_COST_US ? (int)took : X11_COST_US;

    s_cost_us += ((cost < X11_LONG_US ? cost : X11_LONG_US) - s_cost_us) / 16;
    s_credit_us -= cost;
    s_pictures++;
}

static void x11_frame(void)
{
    uint64_t now = now_us();
    int windows = __builtin_popcountll(s_windows);
    int wanted = windows > s_pictures ? windows : s_pictures;
    int need_us = wanted * s_cost_us;

    /* an answer that nobody needs now says nothing about the server later */
    s_alive = s_question && x11_answered() && wanted;
    if (s_slow && !s_question && wanted)
    {
        bool try = now - s_tried_us > X11_TRY_US;

        if (try)
            s_tried_us = now;
        if (x11_ask(try ? X11_SOON_US : 0))
            s_alive = true;
    }
    if (s_fits && s_pictures)
    {
        s_gaps += s_gap_us < X11_GAP_US ? 2 : s_gaps > 0 ? -1 : 0;
        if (s_gaps >= X11_GAPS)
        {
            s_limit_us = need_us - need_us / 16;
            s_gaps = 0;
        }
    }
    if (s_limit_us < X11_FULL_US)
        s_limit_us += 5;                /* lxa tries again after some seconds */
    if (wanted)
        s_fits = need_us <= s_limit_us;
    s_credit_us += (int64_t)(now - s_frame_us) / 2;
    if (s_credit_us > X11_SHARE_US || s_fits)
        s_credit_us = X11_SHARE_US;
    s_frame_us = now;
    s_pictures = 0;
    s_windows = 0;
}

static void x11_end(void)
{
    s_x = NULL;
    s_question = 0;
    s_slow = s_alive = false;
    s_cost_us = s_gaps = 0;
    s_limit_us = X11_FULL_US;
    s_fits = true;
    s_credit_us = X11_SHARE_US;
}
#endif

/* ------------------------------------------------------------------------------------ */

bool hostpace_ready(struct SDL_Window *window, uint32_t last)
{
#if defined(PACE_WAYLAND) || defined(PACE_X11)
    SDL_SysWMinfo info;

    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(window, &info))
        return true;
#ifdef PACE_WAYLAND
    if (info.subsystem == SDL_SYSWM_WAYLAND)
        return wayland_ready(last);
#endif
#ifdef PACE_X11
    if (info.subsystem == SDL_SYSWM_X11)
        return x11_ready(info.info.x11.display, SDL_GetWindowID(window));
#endif
#endif
    return true;
}

uint32_t hostpace_shown(struct SDL_Window *window)
{
#if defined(PACE_WAYLAND) || defined(PACE_X11)
    SDL_SysWMinfo info;

    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(window, &info))
        return 0;
#ifdef PACE_WAYLAND
    if (info.subsystem == SDL_SYSWM_WAYLAND)
        return wayland_shown(info.info.wl.display);
#endif
#ifdef PACE_X11
    if (info.subsystem == SDL_SYSWM_X11)
        x11_shown();
#endif
#endif
    return 0;
}

void hostpace_frame(void)
{
#ifdef PACE_X11
    if (s_x)
        x11_frame();
#endif
}

void hostpace_end(void)
{
#ifdef PACE_WAYLAND
    wayland_end();
#endif
#ifdef PACE_X11
    x11_end();
#endif
}

#endif
