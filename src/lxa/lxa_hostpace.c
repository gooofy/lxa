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
 *    still holds lxa up.  With a slow server each answer is good for one
 *    picture only, of the window that has waited longest: every picture costs
 *    several times the way to the server and back.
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

#define X11_SOON_US     1000    /* an answer within this time comes at once */
#define X11_WAIT_US     10000   /* for the first one that does not */
#define X11_OLD_US      100000  /* after this time an answer says nothing about the server any more */

static xcb_connection_t *(*pace_XGetXCBConnection)(Display *);
static __typeof__(xcb_get_input_focus) *pace_xcb_get_input_focus;
static __typeof__(xcb_poll_for_reply) *pace_xcb_poll_for_reply;
static __typeof__(xcb_flush) *pace_xcb_flush;
static __typeof__(xcb_get_file_descriptor) *pace_xcb_get_file_descriptor;

static xcb_connection_t *s_x;
static unsigned s_question;             /* its number, 0: none is open */
static bool s_slow;                     /* the last answer did not come at once */
static uint64_t s_seen_us;              /* when lxa first saw it */
static uint64_t s_called_us;            /* when lxa last looked for one */
static uint32_t s_pictures;             /* number of the last one */
static bool s_waiting;                  /* some window; of these the oldest picture is: */
static uint32_t s_oldest;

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
    s_seen_us = now_us();
    return true;
}

/* false: no answer within wait_us */
static bool x11_ask(unsigned wait_us)
{
    uint64_t start = now_us(), now;

    s_question = pace_xcb_get_input_focus(s_x).sequence;
    pace_xcb_flush(s_x);
    for (now = start; !x11_answered(); now = now_us())
    {
        struct pollfd p = {.fd = pace_xcb_get_file_descriptor(s_x), .events = POLLIN};

        if (now - start >= wait_us)
        {
            s_slow = true;
            return false;
        }
        poll(&p, 1, (int)((start + wait_us - now + 999) / 1000));
    }
    s_slow = now_us() - start > X11_SOON_US;
    return true;
}

/* is picture a older than b?  0: a window without one */
static bool older(uint32_t a, uint32_t b)
{
    return b && (!a || (int32_t)(a - b) < 0);
}

static bool x11_ready(Display *display, uint32_t last)
{
    if (!x11_load())
        return true;
    s_x = pace_XGetXCBConnection(display);

    uint64_t now = now_us();
    bool looked = now - s_called_us <= X11_OLD_US;

    s_called_us = now;
    if (!s_slow)
    {
        if (x11_ask(X11_WAIT_US))
            return true;
    }
    else if (x11_answered())            /* x11_shown() has asked, and nobody waits for the answer */
    {
        if (!looked || now > s_seen_us + X11_OLD_US)
        {
            s_waiting = false;          /* the window it was for may be gone */
            if (x11_ask(X11_SOON_US))
                return true;
        }
        else if (!s_waiting || !older(s_oldest, last))
        {
            s_waiting = false;
            return true;
        }
    }
    if (!s_waiting || older(last, s_oldest))
        s_oldest = last;
    s_waiting = true;
    return false;
}

static uint32_t x11_shown(void)
{
    if (s_slow && s_x)
        x11_ask(X11_SOON_US);
    s_called_us = now_us();
    if (++s_pictures == 0)
        s_pictures = 1;
    return s_pictures;
}

static void x11_end(void)
{
    s_x = NULL;
    s_question = 0;
    s_slow = s_waiting = false;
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
        return x11_ready(info.info.x11.display, last);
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
        return x11_shown();
#endif
#endif
    return 0;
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
