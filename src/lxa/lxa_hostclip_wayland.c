/*
 * lxa_hostclip_wayland.c - the host's clipboard on Wayland (Phase 261), see
 * lxa_hostclip.c.  wl_data_device of the core protocol.
 *
 * The compositor offers the clipboard to the program whose window has the
 * keyboard focus, and takes a clip from no other one.  So lxa listens on SDL's
 * connection, with an event queue and a data device of its own.  The offer is
 * repeated whenever a window of lxa's gets the focus: a clip seen again is not
 * always a new copy.
 *
 * lxa's own clips are offered to lxa, too.  They must not be asked for: SDL
 * would have to answer while lxa waits.  SDL 3 marks its clips with a MIME type
 * whose text says which SDL it is; without that the list of types has to do.
 *
 * libwayland-client is loaded at run time (SDL has it anyway).
 */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE     /* pipe2() */
#endif

#include "lxa_internal.h"

#include "lxa_hostclip.h"

#ifdef SDL2_FOUND
/* Without a connection of lxa's own SDL still sets the clipboard: the Amiga's
 * clips reach the host, but not the other way round. */
static bool put_by_sdl(const char *text)
{
    return SDL_GetKeyboardFocus() && SDL_SetClipboardText(text) == 0;
}
#endif

#if defined(SDL2_FOUND) && defined(HAVE_WAYLAND_CLIENT)

#include <SDL_syswm.h>
#endif

#if defined(SDL2_FOUND) && defined(HAVE_WAYLAND_CLIENT) && defined(SDL_VIDEO_DRIVER_WAYLAND)

#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

/* The headers' inline functions call these through pointers: the headers
 * themselves declare the pointers, by way of the macros. */
#define WAYLAND(x) \
    x(wl_proxy_marshal_flags) x(wl_proxy_get_version) x(wl_proxy_add_listener) x(wl_proxy_destroy) \
    x(wl_proxy_create_wrapper) x(wl_proxy_wrapper_destroy) x(wl_proxy_set_queue) \
    x(wl_display_create_queue) x(wl_display_get_fd) x(wl_display_flush) x(wl_display_roundtrip_queue) \
    x(wl_display_prepare_read_queue) x(wl_display_read_events) x(wl_display_cancel_read) \
    x(wl_display_dispatch_queue_pending)
#define WAYLAND_DATA(x) \
    x(wl_registry_interface) x(wl_seat_interface) x(wl_data_device_manager_interface) x(wl_data_device_interface)

#define wl_proxy_marshal_flags              (*p_wl_proxy_marshal_flags)
#define wl_proxy_get_version                (*p_wl_proxy_get_version)
#define wl_proxy_add_listener               (*p_wl_proxy_add_listener)
#define wl_proxy_destroy                    (*p_wl_proxy_destroy)
#define wl_proxy_create_wrapper             (*p_wl_proxy_create_wrapper)
#define wl_proxy_wrapper_destroy            (*p_wl_proxy_wrapper_destroy)
#define wl_proxy_set_queue                  (*p_wl_proxy_set_queue)
#define wl_display_create_queue             (*p_wl_display_create_queue)
#define wl_display_get_fd                   (*p_wl_display_get_fd)
#define wl_display_flush                    (*p_wl_display_flush)
#define wl_display_roundtrip_queue          (*p_wl_display_roundtrip_queue)
#define wl_display_prepare_read_queue       (*p_wl_display_prepare_read_queue)
#define wl_display_read_events              (*p_wl_display_read_events)
#define wl_display_cancel_read              (*p_wl_display_cancel_read)
#define wl_display_dispatch_queue_pending   (*p_wl_display_dispatch_queue_pending)
#define wl_registry_interface               (*p_wl_registry_interface)
#define wl_seat_interface                   (*p_wl_seat_interface)
#define wl_data_device_manager_interface    (*p_wl_data_device_manager_interface)
#define wl_data_device_interface            (*p_wl_data_device_interface)

#include <wayland-client.h>

const struct wl_interface *p_wl_registry_interface, *p_wl_seat_interface, *p_wl_data_device_manager_interface,
                          *p_wl_data_device_interface;

#define ORIGIN          "application/x-sdl3-source-id"
#define OWN_MS          200     /* for SDL to say who it is */

/* what may be asked for, the best first */
static const char *const text_types[] = {"text/plain;charset=utf-8", "UTF8_STRING", "text/plain"};
#define TEXT_TYPES      3

struct offer
{
    struct wl_data_offer *offer;
    bool has[TEXT_TYPES];
    bool has_origin;
    char types[1000];           /* all of them */
};

static struct wl_display *s_display;
static bool s_tried;                    /* to get it */
static struct wl_event_queue *s_queue;
static struct wl_seat *s_seat;
static struct wl_data_device_manager *s_manager;

static struct offer *s_coming, *s_offer;    /* its types come first; the clipboard's */
static int  s_fd = -1;                  /* the pipe the answer comes through */
static bool s_reads_origin;
static char s_origin[100];              /* of the offer */
static char s_own_origin[100], s_own_types[1000];
static bool s_learn_own;                /* the next offer is lxa's own clip */

static void end_reading(void)
{
    if (s_fd >= 0)
        close(s_fd);        /* a late answer goes nowhere */
    s_fd = -1;
}

static void destroy_offer(struct offer **offer)
{
    if (*offer)
    {
        wl_data_offer_destroy((*offer)->offer);
        free(*offer);
    }
    *offer = NULL;
}

static void ask(const char *type)
{
    int ends[2];

    end_reading();
    if (pipe2(ends, O_CLOEXEC) != 0)
    {
        hostclip_none();
        return;
    }
    /* only lxa's end: the other program may not expect it */
    fcntl(ends[0], F_SETFL, O_NONBLOCK);
    wl_data_offer_receive(s_offer->offer, type, ends[1]);
    close(ends[1]);
    s_fd = ends[0];
    wl_display_flush(s_display);
}

static void ask_text(void)
{
    s_reads_origin = false;
    for (int i = 0; i < TEXT_TYPES; i++)
        if (s_offer->has[i])
        {
            ask(text_types[i]);
            return;
        }
    hostclip_none();
}

static void ask_origin(void)
{
    s_reads_origin = true;
    s_origin[0] = 0;
    ask(ORIGIN);
}

/* -- the compositor's events ------------------------------------------------------ */

static void offer_type(void *data, struct wl_data_offer *offer, const char *type)
{
    struct offer *o = data;
    size_t used = strlen(o->types);

    for (int i = 0; i < TEXT_TYPES; i++)
        if (strcmp(type, text_types[i]) == 0)
            o->has[i] = true;
    if (strcmp(type, ORIGIN) == 0)
        o->has_origin = true;
    snprintf(o->types + used, sizeof(o->types) - used, "%s\n", type);
}

static void offer_actions(void *data, struct wl_data_offer *offer, uint32_t actions)
{
}

static const struct wl_data_offer_listener offer_events = {offer_type, offer_actions, offer_actions};

static void device_offer(void *data, struct wl_data_device *device, struct wl_data_offer *offer)
{
    destroy_offer(&s_coming);
    s_coming = calloc(1, sizeof(*s_coming));
    if (!s_coming)
        return;
    s_coming->offer = offer;
    wl_data_offer_add_listener(offer, &offer_events, s_coming);
}

static void device_selection(void *data, struct wl_data_device *device, struct wl_data_offer *offer)
{
    end_reading();
    destroy_offer(&s_offer);
    hostclip_none();
    if (!offer || !s_coming || s_coming->offer != offer)
        return;
    s_offer = s_coming;
    s_coming = NULL;
    if (s_learn_own)
        snprintf(s_own_types, sizeof(s_own_types), "%s", s_offer->types);
    else if (s_offer->has_origin || strcmp(s_offer->types, s_own_types) != 0)
        hostclip_asked();
    s_learn_own = false;
}

/* drag and drop is not for this data device */
static void device_enter(void *data, struct wl_data_device *device, uint32_t serial, struct wl_surface *surface,
                         wl_fixed_t x, wl_fixed_t y, struct wl_data_offer *offer)
{
    destroy_offer(&s_coming);
}

static void device_leave(void *data, struct wl_data_device *device)
{
}

static void device_motion(void *data, struct wl_data_device *device, uint32_t time, wl_fixed_t x, wl_fixed_t y)
{
}

static const struct wl_data_device_listener device_events = {
    device_offer, device_enter, device_leave, device_motion, device_leave, device_selection};

static void registry_global(void *data, struct wl_registry *registry, uint32_t name, const char *interface,
                            uint32_t version)
{
    if (strcmp(interface, "wl_seat") == 0 && !s_seat)
        s_seat = wl_registry_bind(registry, name, &wl_seat_interface, 1);
    else if (strcmp(interface, "wl_data_device_manager") == 0 && !s_manager)
        s_manager = wl_registry_bind(registry, name, &wl_data_device_manager_interface, 1);
}

static void registry_remove(void *data, struct wl_registry *registry, uint32_t name)
{
}

static const struct wl_registry_listener registry_events = {registry_global, registry_remove};

/* -- the connection ----------------------------------------------------------------- */

static bool load(void *library, void *pointer, const char *name)
{
    *(void **)pointer = library ? dlsym(library, name) : NULL;
    return *(void **)pointer != NULL;
}

static void wayland_window(uint32_t id)
{
    SDL_Window *window = SDL_GetWindowFromID(id);
    SDL_SysWMinfo info;
    void *library;
    struct wl_display *wrapper;
    struct wl_registry *registry;
    struct wl_data_device *device;
    bool ok = true;

    SDL_VERSION(&info.version);
    if (s_tried || !window || !SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_WAYLAND)
        return;
    s_tried = true;
    library = dlopen("libwayland-client.so.0", RTLD_NOW);
#define LOAD(name) ok = load(library, &p_##name, #name) && ok;
    WAYLAND(LOAD)
    WAYLAND_DATA(LOAD)
    if (!ok)
        return;

    s_queue = wl_display_create_queue(info.info.wl.display);
    wrapper = wl_proxy_create_wrapper(info.info.wl.display);
    if (!s_queue || !wrapper)
        return;
    wl_proxy_set_queue((struct wl_proxy *)wrapper, s_queue);
    registry = wl_display_get_registry(wrapper);
    wl_proxy_wrapper_destroy(wrapper);
    wl_registry_add_listener(registry, &registry_events, NULL);
    wl_display_roundtrip_queue(info.info.wl.display, s_queue);
    if (!s_seat || !s_manager)
        return;
    device = wl_data_device_manager_get_data_device(s_manager, s_seat);
    wl_data_device_add_listener(device, &device_events, NULL);
    wl_display_flush(info.info.wl.display);
    s_display = info.info.wl.display;
}

/* false: the connection has failed */
static bool read_events(void)
{
    struct pollfd p = {.fd = wl_display_get_fd(s_display), .events = POLLIN};

    while (wl_display_prepare_read_queue(s_display, s_queue) != 0)
        if (wl_display_dispatch_queue_pending(s_display, s_queue) < 0)
            return false;
    wl_display_flush(s_display);
    if (poll(&p, 1, 0) > 0)
        wl_display_read_events(s_display);
    else
        wl_display_cancel_read(s_display);
    return wl_display_dispatch_queue_pending(s_display, s_queue) >= 0;
}

/* false: more is to come */
static bool read_origin(void)
{
    size_t used = strlen(s_origin);
    ssize_t n;

    while ((n = read(s_fd, s_origin + used, sizeof(s_origin) - 1 - used)) > 0)
        s_origin[used += n] = 0;
    return n == 0 || (errno != EAGAIN && errno != EINTR);
}

static void read_text(void)
{
    char data[4096];
    ssize_t n;

    while ((n = read(s_fd, data, sizeof(data))) > 0)
        if (!hostclip_add(data, n))
        {
            end_reading();
            return;
        }
    if (n == 0)
        hostclip_complete();
    else if (errno != EAGAIN && errno != EINTR)
        hostclip_none();
    if (hostclip_state() != HOSTCLIP_ASKED)
        end_reading();
}

static void wayland_look(bool fetch)
{
    if (!s_display)
        return;
    if (!read_events())
    {
        LPRINTF(LOG_WARNING, "clipboard: no connection to the compositor any more\n");
        end_reading();
        hostclip_none();
        s_display = NULL;
        return;
    }
    if (!fetch || hostclip_state() != HOSTCLIP_ASKED)
        return;
    if (s_fd < 0)
    {
        if (s_offer->has_origin && *s_own_origin)
            ask_origin();
        else
            ask_text();
    }
    if (s_fd >= 0 && s_reads_origin && read_origin())
    {
        if (strcmp(s_origin, s_own_origin) == 0)
        {
            end_reading();
            hostclip_none();
        }
        else
            ask_text();
    }
    if (s_fd >= 0 && !s_reads_origin)
        read_text();
}

static void wayland_drop(void)
{
    wayland_look(false);
    end_reading();
}

static bool wayland_listens(void)
{
    return s_display != NULL;
}

static int wayland_fd(void)
{
    return s_fd;
}

static bool wayland_put(const char *text)
{
    uint64_t end;
    bool taken;

    if (!s_display)
        return s_tried && put_by_sdl(text);
    if (!SDL_GetKeyboardFocus())
        return false;
    s_learn_own = true;
    if (SDL_SetClipboardText(text) == 0)
        wl_display_roundtrip_queue(s_display, s_queue);
    taken = !s_learn_own;       /* it has been offered */
    s_learn_own = false;
    if (!taken || !s_offer->has_origin || *s_own_origin)
        return taken;
    ask_origin();
    for (end = hostclip_ms() + OWN_MS; s_fd >= 0 && !read_origin() && hostclip_ms() < end; )
    {
        hostclip_wait(s_fd, 5);
        SDL_PumpEvents();
    }
    end_reading();
    snprintf(s_own_origin, sizeof(s_own_origin), "%s", s_origin);
    return true;
}

const struct hostclip_system hostclip_wayland = {
    wayland_look, wayland_drop, wayland_put, wayland_listens, wayland_fd, wayland_window, NULL, true};

#else

static void no_look(bool fetch)
{
}

static void no_drop(void)
{
}

static bool no_put(const char *text)
{
#ifdef SDL2_FOUND
    return put_by_sdl(text);
#else
    return false;
#endif
}

static bool no_listens(void)
{
    return false;
}

static int no_fd(void)
{
    return -1;
}

const struct hostclip_system hostclip_wayland = {no_look, no_drop, no_put, no_listens, no_fd, NULL, NULL, false};

#endif
