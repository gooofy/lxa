/*
 * lxa_hostclip_wayland.c - the host's clipboard on Wayland (Phase 261), see
 * lxa_hostclip.c.  wl_data_device of the core protocol.
 *
 * The compositor offers the clipboard to the program whose window has the
 * keyboard focus, and takes a clip from no other one.  So lxa listens on SDL's
 * connection, with an event queue, a data device, a keyboard and a pointer of its
 * own: a new clip needs the number of a recent event.  The offer is repeated
 * whenever a window of lxa's gets the focus: a clip seen again is not always a
 * new copy.
 *
 * lxa offers the Amiga's text itself.  SDL 3.4 frees its text when an event of an
 * older clip arrives after SDL_SetClipboardText(), and goes on offering it: the
 * host got what was in that memory then.
 *
 * lxa's own clips are offered to lxa, too.  A MIME type of its own tells them.
 *
 * libwayland-client is loaded at run time (SDL has it anyway).
 */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE     /* pipe2() */
#endif

#include "lxa_internal.h"

#include "lxa_clip.h"
#include "lxa_hostclip.h"

#ifdef SDL2_FOUND
/* Without a connection of lxa's own SDL still sets the clipboard: the Amiga's
 * clips reach the host, but not the other way round.  SDL's fault (see above) can
 * happen then; that the events until now are taken first only makes it rare. */
static bool put_by_sdl(const char *text)
{
    SDL_PumpEvents();
    if (!SDL_GetKeyboardFocus() || SDL_SetClipboardText(text) != 0)
        return false;
    clip_host_has(text);
    return true;
}
#endif

#if defined(SDL2_FOUND) && defined(HAVE_WAYLAND_CLIENT)

#include <SDL_syswm.h>
#endif

#if defined(SDL2_FOUND) && defined(HAVE_WAYLAND_CLIENT) && defined(SDL_VIDEO_DRIVER_WAYLAND)

#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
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
    x(wl_registry_interface) x(wl_seat_interface) x(wl_data_device_manager_interface) x(wl_data_device_interface) \
    x(wl_data_source_interface) x(wl_keyboard_interface) x(wl_pointer_interface) x(wl_callback_interface)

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
#define wl_data_source_interface            (*p_wl_data_source_interface)
#define wl_keyboard_interface               (*p_wl_keyboard_interface)
#define wl_pointer_interface                (*p_wl_pointer_interface)
#define wl_callback_interface               (*p_wl_callback_interface)

#include <wayland-client.h>

const struct wl_interface *p_wl_registry_interface, *p_wl_seat_interface, *p_wl_data_device_manager_interface,
                          *p_wl_data_device_interface, *p_wl_data_source_interface, *p_wl_keyboard_interface,
                          *p_wl_pointer_interface, *p_wl_callback_interface;

/* what may be asked for, the best first */
static const char *const text_types[] = {"text/plain;charset=utf-8", "UTF8_STRING", "text/plain"};
#define TEXT_TYPES      3

struct offer
{
    struct wl_data_offer *offer;
    bool has[TEXT_TYPES];
    unsigned own;               /* the number of a clip of lxa's, or 0 */
};

/* what lxa's text is offered as; the last one is in ISO 8859-1 */
static const char *const own_types[] = {"text/plain;charset=utf-8", "text/plain", "UTF8_STRING", "TEXT", "STRING"};
#define OWN_TYPES       5
#define LATIN1          4

struct text
{
    unsigned users;
    size_t size;
    char data[];
};

/* A clip of lxa's.  The compositor may refuse it without a word (another window
 * has got the focus, the event's number is too old for it): taken is what it has
 * offered to lxa then.  Only that is what the host has.  A refused one is not
 * offered again when the focus comes back: the user may have copied something
 * newer meanwhile, and lxa does not hear of that. */
struct own
{
    struct own *next;
    unsigned number;
    struct wl_data_source *source;
    struct wl_callback *sync;
    struct text *text;
    bool told;                  /* the compositor has dealt with it */
    bool taken;
};

/* a program that reads it */
struct reader
{
    struct reader *next;
    int fd;
    struct text *text;
    size_t done;
};
#define MOST_READERS    64      /* that do not read: an open file each */

static struct wl_display *s_display;
static bool s_tried;                    /* to get it */
static struct wl_event_queue *s_queue;
static struct wl_display *s_wrapper;    /* for new objects, their events go to s_queue */
static struct wl_seat *s_seat;
static uint32_t s_seat_name;            /* the registry's */
static struct wl_data_device_manager *s_manager;
static struct wl_data_device *s_device;
static struct wl_keyboard *s_keyboard;
static struct wl_pointer *s_pointer;
static bool s_focus;                    /* the keyboard's is on a window of lxa's */
static uint32_t s_serial;               /* of the last key, button or focus */

static struct offer *s_coming, *s_offer;    /* its types come first; the clipboard's */
static int  s_fd = -1;                  /* the pipe the answer comes through */
static char s_mark[60];                 /* the start of the type that tells lxa's clips */
static struct own *s_owns;              /* until another program has the clipboard, or they are refused */
static struct own *s_own;               /* the last one */
static struct reader *s_readers;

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
    for (int i = 0; i < TEXT_TYPES; i++)
        if (s_offer->has[i])
        {
            ask(text_types[i]);
            return;
        }
    hostclip_none();
}

/* -- lxa's own clip ----------------------------------------------------------------- */

static void drop_text(struct text *text)
{
    if (--text->users == 0)
        free(text);
}

static void drop_own(struct own *own)
{
    struct own **at = &s_owns;

    while (*at != own)
        at = &(*at)->next;
    *at = own->next;
    if (own == s_own)
        s_own = NULL;
    if (own->sync)
        wl_callback_destroy(own->sync);
    wl_data_source_destroy(own->source);
    drop_text(own->text);
    free(own);
}

/* write(), but a pipe that nobody reads any more does not end lxa */
static ssize_t write_quietly(int fd, const void *data, size_t size)
{
    static const struct timespec at_once;
    sigset_t pipe_only, before, waiting;
    ssize_t n;
    int error;

    sigemptyset(&pipe_only);
    sigaddset(&pipe_only, SIGPIPE);
    sigpending(&waiting);
    pthread_sigmask(SIG_BLOCK, &pipe_only, &before);
    n = write(fd, data, size);
    error = errno;
    if (n < 0 && error == EPIPE && !sigismember(&waiting, SIGPIPE))
        while (sigtimedwait(&pipe_only, NULL, &at_once) < 0 && errno == EINTR)
            ;
    pthread_sigmask(SIG_SETMASK, &before, NULL);
    errno = error;
    return n;
}

static void drop_reader(struct reader **at)
{
    struct reader *r = *at;

    *at = r->next;
    close(r->fd);
    drop_text(r->text);
    free(r);
}

/* Gives each reader what its pipe takes.  One that has stopped keeps its text:
 * the end of the pipe would tell it that a part is all. */
static void feed_readers(void)
{
    for (struct reader **at = &s_readers, *r; (r = *at); )
    {
        ssize_t n = 1;

        while (r->done < r->text->size &&
               (n = write_quietly(r->fd, r->text->data + r->done, r->text->size - r->done)) > 0)
            r->done += n;
        if (r->done < r->text->size && n < 0 && (errno == EAGAIN || errno == EINTR))
        {
            at = &r->next;
            continue;
        }
        drop_reader(at);
    }
}

static void source_target(void *data, struct wl_data_source *source, const char *type)
{
}

static void source_send(void *data, struct wl_data_source *source, const char *type, int32_t fd)
{
    struct own *own = data;
    struct reader *r = NULL;
    int i = 0, n = 0;

    while (i < OWN_TYPES && strcmp(type, own_types[i]) != 0)
        i++;
    if (i < OWN_TYPES && fcntl(fd, F_SETFL, O_NONBLOCK) == 0)
        r = calloc(1, sizeof(*r));
    if (r && i == LATIN1)
    {
        r->text = malloc(sizeof(*r->text) + own->text->size);
        if (r->text)
        {
            r->text->users = 1;
            r->text->size = hostclip_latin1(r->text->data, own->text->data, own->text->size);
        }
    }
    else if (r)
    {
        r->text = own->text;
        r->text->users++;
    }
    if (!r || !r->text)
    {
        free(r);
        close(fd);
        return;
    }
    for (struct reader **at = &s_readers; *at; at = &(*at)->next)
        if (++n == MOST_READERS)
        {
            drop_reader(at);        /* the last in the list is the oldest */
            break;
        }
    r->fd = fd;
    r->next = s_readers;
    s_readers = r;
}

/* another program has the clipboard */
static void source_cancelled(void *data, struct wl_data_source *source)
{
    drop_own(data);
}

static const struct wl_data_source_listener source_events = {source_target, source_send, source_cancelled};

static void sync_done(void *data, struct wl_callback *callback, uint32_t time)
{
    struct own *own = data;

    wl_callback_destroy(callback);
    own->sync = NULL;
    own->told = true;
    if (own->taken)
        return;
    LPRINTF(LOG_INFO, "clipboard: the compositor has not taken the clip\n");
    if (own != s_own)
        drop_own(own);
}

static const struct wl_callback_listener sync_events = {sync_done};

/* -- the compositor's events ------------------------------------------------------ */

static void offer_type(void *data, struct wl_data_offer *offer, const char *type)
{
    struct offer *o = data;

    for (int i = 0; i < TEXT_TYPES; i++)
        if (strcmp(type, text_types[i]) == 0)
            o->has[i] = true;
    if (strncmp(type, s_mark, strlen(s_mark)) == 0)
        o->own = strtoul(type + strlen(s_mark), NULL, 10);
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
    for (struct own *own = s_owns; own; own = own->next)
        if (own->number == s_offer->own && !own->taken)
        {
            own->told = own->taken = true;
            clip_host_has(own->text->data);
        }
    /* until the compositor has dealt with lxa's clip, all others are older */
    if (!s_offer->own && (!s_own || s_own->told))
        hostclip_asked();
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

/* -- the numbers of events ---------------------------------------------------------- */

static void keyboard_keymap(void *data, struct wl_keyboard *keyboard, uint32_t format, int32_t fd, uint32_t size)
{
    close(fd);
}

static void keyboard_enter(void *data, struct wl_keyboard *keyboard, uint32_t serial, struct wl_surface *surface,
                           struct wl_array *keys)
{
    s_focus = true;
    s_serial = serial;
}

static void keyboard_leave(void *data, struct wl_keyboard *keyboard, uint32_t serial, struct wl_surface *surface)
{
    s_focus = false;
}

static void keyboard_key(void *data, struct wl_keyboard *keyboard, uint32_t serial, uint32_t time, uint32_t key,
                         uint32_t state)
{
    s_serial = serial;
}

static void keyboard_modifiers(void *data, struct wl_keyboard *keyboard, uint32_t serial, uint32_t depressed,
                               uint32_t latched, uint32_t locked, uint32_t group)
{
}

static const struct wl_keyboard_listener keyboard_events = {
    keyboard_keymap, keyboard_enter, keyboard_leave, keyboard_key, keyboard_modifiers};

static void pointer_enter(void *data, struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface,
                          wl_fixed_t x, wl_fixed_t y)
{
}

static void pointer_leave(void *data, struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface)
{
}

static void pointer_motion(void *data, struct wl_pointer *pointer, uint32_t time, wl_fixed_t x, wl_fixed_t y)
{
}

static void pointer_button(void *data, struct wl_pointer *pointer, uint32_t serial, uint32_t time, uint32_t button,
                           uint32_t state)
{
    s_serial = serial;
}

static void pointer_axis(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis, wl_fixed_t value)
{
}

static const struct wl_pointer_listener pointer_events = {
    pointer_enter, pointer_leave, pointer_motion, pointer_button, pointer_axis};

static void seat_capabilities(void *data, struct wl_seat *seat, uint32_t has)
{
    if (has & WL_SEAT_CAPABILITY_KEYBOARD && !s_keyboard)
    {
        s_keyboard = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(s_keyboard, &keyboard_events, NULL);
    }
    else if (!(has & WL_SEAT_CAPABILITY_KEYBOARD) && s_keyboard)
    {
        if (wl_keyboard_get_version(s_keyboard) >= WL_KEYBOARD_RELEASE_SINCE_VERSION)
            wl_keyboard_release(s_keyboard);
        else
            wl_keyboard_destroy(s_keyboard);
        s_keyboard = NULL;
        s_focus = false;
    }
    if (has & WL_SEAT_CAPABILITY_POINTER && !s_pointer)
    {
        s_pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(s_pointer, &pointer_events, NULL);
    }
    else if (!(has & WL_SEAT_CAPABILITY_POINTER) && s_pointer)
    {
        if (wl_pointer_get_version(s_pointer) >= WL_POINTER_RELEASE_SINCE_VERSION)
            wl_pointer_release(s_pointer);
        else
            wl_pointer_destroy(s_pointer);
        s_pointer = NULL;
    }
}

static void seat_name(void *data, struct wl_seat *seat, const char *name)
{
}

static const struct wl_seat_listener seat_events = {seat_capabilities, seat_name};

/* a compositor may take the seat away and bring another one */
static void drop_seat(void)
{
    end_reading();
    hostclip_none();
    destroy_offer(&s_coming);
    destroy_offer(&s_offer);
    while (s_owns)
        drop_own(s_owns);
    seat_capabilities(NULL, s_seat, 0);
    /* an offer for a device that only lxa knows to be gone ends the connection */
    if (s_device && wl_data_device_get_version(s_device) >= WL_DATA_DEVICE_RELEASE_SINCE_VERSION)
        wl_data_device_release(s_device);
    else if (s_device)
        wl_data_device_destroy(s_device);
    s_device = NULL;
    wl_seat_destroy(s_seat);
    s_seat = NULL;
}

static void registry_global(void *data, struct wl_registry *registry, uint32_t name, const char *interface,
                            uint32_t version)
{
    if (strcmp(interface, "wl_seat") == 0 && !s_seat)
    {
        s_seat = wl_registry_bind(registry, name, &wl_seat_interface, version < 3 ? version : 3);
        s_seat_name = name;
        wl_seat_add_listener(s_seat, &seat_events, NULL);
    }
    else if (strcmp(interface, "wl_data_device_manager") == 0 && !s_manager)
        s_manager = wl_registry_bind(registry, name, &wl_data_device_manager_interface, version < 2 ? version : 2);
    if (s_seat && s_manager && !s_device)
    {
        s_device = wl_data_device_manager_get_data_device(s_manager, s_seat);
        wl_data_device_add_listener(s_device, &device_events, NULL);
    }
}

static void registry_remove(void *data, struct wl_registry *registry, uint32_t name)
{
    if (s_seat && name == s_seat_name)
        drop_seat();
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
    struct wl_registry *registry;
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
    s_wrapper = wl_proxy_create_wrapper(info.info.wl.display);
    if (!s_queue || !s_wrapper)
        return;
    wl_proxy_set_queue((struct wl_proxy *)s_wrapper, s_queue);
    registry = wl_display_get_registry(s_wrapper);
    snprintf(s_mark, sizeof(s_mark), "application/x-lxa-clip.%d.%llu.", (int)getpid(), (unsigned long long)hostclip_ms());
    wl_registry_add_listener(registry, &registry_events, NULL);
    wl_display_roundtrip_queue(info.info.wl.display, s_queue);
    if (!s_manager)
        return;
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
    feed_readers();
    if (!fetch || hostclip_state() != HOSTCLIP_ASKED)
        return;
    if (s_fd < 0)
        ask_text();
    if (s_fd >= 0)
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
    static unsigned count;
    struct own *own;
    size_t size = strlen(text);
    char mark[80];

    if (!s_display)
        return s_tried && put_by_sdl(text);
    wayland_look(false);
    if (!s_display || !s_focus)
        return false;
    own = calloc(1, sizeof(*own));
    if (!own || !(own->text = malloc(sizeof(*own->text) + size + 1)))
    {
        free(own);
        return false;
    }
    own->text->users = 1;
    own->text->size = size;
    memcpy(own->text->data, text, size + 1);
    own->number = ++count;
    snprintf(mark, sizeof(mark), "%s%u", s_mark, own->number);
    own->source = wl_data_device_manager_create_data_source(s_manager);
    wl_data_source_add_listener(own->source, &source_events, own);
    for (int i = 0; i < OWN_TYPES; i++)
        wl_data_source_offer(own->source, own_types[i]);
    wl_data_source_offer(own->source, mark);
    wl_data_device_set_selection(s_device, own->source, s_serial);
    own->sync = wl_display_sync(s_wrapper);
    wl_callback_add_listener(own->sync, &sync_events, own);
    if (s_own && s_own->told && !s_own->taken)
        drop_own(s_own);        /* refused: nobody tells of its end */
    own->next = s_owns;
    s_own = s_owns = own;
    wl_display_flush(s_display);
    return true;
}

/* also takes the keys and buttons from the queue */
static void wayland_serve(void)
{
    wayland_look(false);
}

const struct hostclip_system hostclip_wayland = {
    wayland_look, wayland_drop, wayland_put, wayland_listens, wayland_fd, wayland_window, NULL, wayland_serve};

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

const struct hostclip_system hostclip_wayland = {no_look, no_drop, no_put, no_listens, no_fd, NULL, NULL, NULL};

#endif
