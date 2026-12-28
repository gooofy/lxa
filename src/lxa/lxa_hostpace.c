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
 *    still holds lxa up.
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
    x(wl_display_create_queue) x(wl_display_get_fd) x(wl_display_flush) \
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
static uint32_t s_asked, s_answered;    /* numbers of the questions; answers come in order */

static void answered(void *data, struct wl_callback *callback, uint32_t time)
{
    s_answered = (uint32_t)(uintptr_t)data;
    wl_callback_destroy(callback);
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
    /* a new connection: what was asked on the old one, SDL has closed it, stays
     * without an answer */
    s_display = display;
    s_wrapper = NULL;
    s_answered = s_asked;
    s_queue = loaded ? wl_display_create_queue(display) : NULL;
    if (s_queue)
        s_wrapper = wl_proxy_create_wrapper(display);
    if (s_wrapper)
        wl_proxy_set_queue((struct wl_proxy *)s_wrapper, s_queue);
    return s_wrapper != NULL;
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

static bool wayland_ready(struct wl_display *display, uint32_t last)
{
    if (!wayland_connect(display) || (int32_t)(s_answered - last) >= 0)
        return true;
    wl_display_flush(display);
    return !wayland_read() || (int32_t)(s_answered - last) >= 0;
}

static uint32_t wayland_shown(struct wl_display *display)
{
    struct wl_callback *callback = wayland_connect(display) ? wl_display_sync(s_wrapper) : NULL;

    if (!callback)
        return s_answered;
    wl_callback_add_listener(callback, &answer_events, (void *)(uintptr_t)++s_asked);
    wl_display_flush(display);
    return s_asked;
}
#endif

/* -- X11 --------------------------------------------------------------------------- */

#ifdef PACE_X11

#include <xcb/xcb.h>
#include <xcb/xcbext.h>

#define X11_WAIT_MS     10      /* for the first answer that does not come at once */

static xcb_connection_t *(*pace_XGetXCBConnection)(Display *);
static __typeof__(xcb_get_input_focus) *pace_xcb_get_input_focus;
static __typeof__(xcb_poll_for_reply) *pace_xcb_poll_for_reply;
static __typeof__(xcb_flush) *pace_xcb_flush;
static __typeof__(xcb_get_file_descriptor) *pace_xcb_get_file_descriptor;

static Display *s_x_display;
static unsigned s_question;             /* its number, 0: none is open */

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

static bool x11_answered(xcb_connection_t *x)
{
    void *reply = NULL;
    xcb_generic_error_t *error = NULL;

    if (!pace_xcb_poll_for_reply(x, s_question, &reply, &error))
        return false;
    free(reply);
    free(error);
    s_question = 0;
    return true;
}

static uint64_t now_us(void)
{
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000 + now.tv_nsec / 1000;
}

static bool x11_ready(Display *display)
{
    xcb_connection_t *x;
    uint64_t end, now;

    if (!x11_load())
        return true;
    x = pace_XGetXCBConnection(display);
    if (display != s_x_display)
        s_question = 0;
    s_x_display = display;
    /* A server that has not answered at once is not waited for again.  Its late
     * answer is good enough: otherwise a busy one would never get a picture. */
    if (s_question)
        return x11_answered(x);
    s_question = pace_xcb_get_input_focus(x).sequence;
    pace_xcb_flush(x);
    for (now = now_us(), end = now + X11_WAIT_MS * 1000; !x11_answered(x); now = now_us())
    {
        struct pollfd p = {.fd = pace_xcb_get_file_descriptor(x), .events = POLLIN};

        if (now >= end)
            return false;
        poll(&p, 1, (int)((end - now + 999) / 1000));
    }
    return true;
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
        return wayland_ready(info.info.wl.display, last);
#endif
#ifdef PACE_X11
    if (info.subsystem == SDL_SYSWM_X11)
        return x11_ready(info.info.x11.display);
#endif
#endif
    return true;
}

uint32_t hostpace_shown(struct SDL_Window *window)
{
#ifdef PACE_WAYLAND
    SDL_SysWMinfo info;

    SDL_VERSION(&info.version);
    if (SDL_GetWindowWMInfo(window, &info) && info.subsystem == SDL_SYSWM_WAYLAND)
        return wayland_shown(info.info.wl.display);
#endif
    return 0;
}

void hostpace_end(void)
{
#ifdef PACE_WAYLAND
    s_display = NULL;
#endif
#ifdef PACE_X11
    s_x_display = NULL;
#endif
}

#endif
