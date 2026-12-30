/*
 * lxa_hostclip_x11.c - the host's clipboard on X11 (Phase 261), see
 * lxa_hostclip.c.  The selection CLIPBOARD as in the Inter-Client
 * Communication Conventions Manual, chapter 2.
 *
 * On a connection of its own, opened when an Amiga program first uses the
 * clipboard.  The XFIXES extension tells of every new owner, also of one that
 * copies again; on Xwayland also of the old clip, whenever the focus changes,
 * because the compositor hands it over anew.  libxcb is loaded at run time:
 * without it, or built without its headers, Amiga programs do not see the
 * host's clips, and SDL hands over theirs.
 *
 * lxa's own text is handed over here, too, not by SDL: SDL 3 asks each new owner
 * what it has, and takes a late answer for its own clip when it has set one
 * since.  The host then got nothing of what an Amiga program had copied.
 */

#include "lxa_internal.h"

#include "lxa_hostclip.h"

#if defined(SDL2_FOUND) && defined(HAVE_XCB)

#include <dlfcn.h>
#include <xcb/xcb.h>
#include <xcb/xfixes.h>

#define ANSWERS         8       /* properties, used in turn */

/* the functions of libxcb and libxcb-xfixes used here */
#define XCB(x) \
    x(xcb_connect) x(xcb_connection_has_error) x(xcb_disconnect) x(xcb_flush) x(xcb_generate_id) \
    x(xcb_get_setup) x(xcb_setup_roots_iterator) x(xcb_get_file_descriptor) x(xcb_poll_for_event) \
    x(xcb_get_extension_data) x(xcb_query_extension) x(xcb_query_extension_reply) \
    x(xcb_intern_atom) x(xcb_intern_atom_reply) x(xcb_create_window) \
    x(xcb_get_selection_owner) x(xcb_get_selection_owner_reply) x(xcb_convert_selection) \
    x(xcb_get_property) x(xcb_get_property_reply) x(xcb_get_property_value) \
    x(xcb_get_property_value_length) x(xcb_delete_property) \
    x(xcb_change_property) x(xcb_send_event) x(xcb_set_selection_owner) x(xcb_get_maximum_request_length)
#define XFIXES(x) \
    x(xcb_xfixes_query_version) x(xcb_xfixes_query_version_reply) x(xcb_xfixes_select_selection_input)
#define DECLARE(name) static __typeof__(name) *p_##name;
XCB(DECLARE)
XFIXES(DECLARE)

/* what may be asked for, the best first */
static const char *const target_names[] = {"UTF8_STRING", "text/plain;charset=utf-8", "STRING"};
#define TARGETS         3
#define LATIN1          2

static xcb_connection_t *s_x;
static xcb_window_t s_window;
static bool s_xwayland;
static xcb_atom_t s_clipboard, s_incr, s_targets[TARGETS], s_answers[ANSWERS];
static xcb_atom_t s_what, s_when, s_any_text, s_plain;      /* TARGETS, TIMESTAMP, TEXT, text/plain */
static uint8_t s_owner_event;           /* number of XFIXES' event */

static unsigned s_answer;               /* the property the answer goes to */
static int s_target;
static xcb_timestamp_t s_time;          /* of the clip asked for */
static bool s_sent;                     /* the request for it */
static bool s_parts;                    /* the answer comes in parts */

/* what lxa has put into the clipboard, until another program has it */
static char *s_own;
static size_t s_own_size;
static xcb_timestamp_t s_own_time;      /* since when it is there */
static unsigned s_puts;                 /* the server has not told of them yet */

static bool load(void *library, void *function, const char *name)
{
    *(void **)function = library ? dlsym(library, name) : NULL;
    return *(void **)function != NULL;
}

static xcb_atom_t atom(const char *name)
{
    xcb_intern_atom_reply_t *r = p_xcb_intern_atom_reply(s_x, p_xcb_intern_atom(s_x, 0, strlen(name), name), NULL);
    xcb_atom_t a = r ? r->atom : XCB_ATOM_NONE;

    free(r);
    return a;
}

static void ask(int target)
{
    s_target = target;
    s_sent = true;
    s_parts = false;
    s_answer = (s_answer + 1) % ANSWERS;
    p_xcb_delete_property(s_x, s_window, s_answers[s_answer]);
    p_xcb_convert_selection(s_x, s_window, s_clipboard, s_targets[target], s_answers[s_answer], s_time);
    p_xcb_flush(s_x);
}

static void new_clip(xcb_timestamp_t time)
{
    hostclip_asked();
    s_time = time;
    s_sent = false;
}

/* only Xwayland has this extension, since 2022 (xwaylandproto) */
static bool is_xwayland(void)
{
    static const char name[] = "XWAYLAND";
    xcb_query_extension_reply_t *r =
        p_xcb_query_extension_reply(s_x, p_xcb_query_extension(s_x, strlen(name), name), NULL);
    bool present = r && r->present;

    free(r);
    return present;
}

static bool open_connection(void)
{
    static bool tried;
    void *xcb, *xfixes;
    xcb_extension_t *extension;
    const xcb_query_extension_reply_t *found;
    xcb_xfixes_query_version_reply_t *version;
    xcb_get_selection_owner_reply_t *owner;
    const uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_screen_t *screen;
    bool ok = true;
    char name[20];

    if (tried)
        return s_x && !p_xcb_connection_has_error(s_x);
    tried = true;
    xcb = dlopen("libxcb.so.1", RTLD_NOW);
    xfixes = dlopen("libxcb-xfixes.so.0", RTLD_NOW);
#define LOAD_XCB(name) ok = load(xcb, &p_##name, #name) && ok;
#define LOAD_XFIXES(name) ok = load(xfixes, &p_##name, #name) && ok;
    XCB(LOAD_XCB)
    XFIXES(LOAD_XFIXES)
    extension = xfixes ? dlsym(xfixes, "xcb_xfixes_id") : NULL;
    if (!ok || !extension)
    {
        LPRINTF(LOG_WARNING, "clipboard: no libxcb and libxcb-xfixes: the host's clips cannot be read\n");
        return false;
    }

    s_x = p_xcb_connect(NULL, NULL);
    if (p_xcb_connection_has_error(s_x))
        return false;
    found = p_xcb_get_extension_data(s_x, extension);
    version = p_xcb_xfixes_query_version_reply(s_x, p_xcb_xfixes_query_version(s_x, 1, 0), NULL);
    if (!found || !found->present || !version)
    {
        LPRINTF(LOG_WARNING, "clipboard: the X server has no XFIXES: the host's clips cannot be read\n");
        free(version);
        p_xcb_disconnect(s_x);
        s_x = NULL;
        return false;
    }
    free(version);
    s_owner_event = found->first_event + XCB_XFIXES_SELECTION_NOTIFY;
    s_xwayland = is_xwayland();

    s_clipboard = atom("CLIPBOARD");
    s_incr = atom("INCR");
    s_what = atom("TARGETS");
    s_when = atom("TIMESTAMP");
    s_any_text = atom("TEXT");
    s_plain = atom("text/plain");
    for (int i = 0; i < TARGETS; i++)
        s_targets[i] = atom(target_names[i]);
    for (int i = 0; i < ANSWERS; i++)
    {
        snprintf(name, sizeof(name), "LXA_CLIP_%d", i);
        s_answers[i] = atom(name);
    }
    screen = p_xcb_setup_roots_iterator(p_xcb_get_setup(s_x)).data;
    s_window = p_xcb_generate_id(s_x);
    p_xcb_create_window(s_x, 0, s_window, screen->root, -10, -10, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY,
                        XCB_COPY_FROM_PARENT, XCB_CW_EVENT_MASK, &events);
    p_xcb_xfixes_select_selection_input(s_x, s_window, s_clipboard,
                                        XCB_XFIXES_SELECTION_EVENT_MASK_SET_SELECTION_OWNER |
                                        XCB_XFIXES_SELECTION_EVENT_MASK_SELECTION_WINDOW_DESTROY |
                                        XCB_XFIXES_SELECTION_EVENT_MASK_SELECTION_CLIENT_CLOSE);
    owner = p_xcb_get_selection_owner_reply(s_x, p_xcb_get_selection_owner(s_x, s_clipboard), NULL);
    if (owner && owner->owner != XCB_WINDOW_NONE)
        new_clip(XCB_CURRENT_TIME);
    free(owner);
    return true;
}

static void add_latin1(const uint8_t *data, int size)
{
    for (int i = 0; i < size; i++)
    {
        uint8_t two[2] = {0xc0 | data[i] >> 6, 0x80 | (data[i] & 0x3f)};

        if (!(data[i] < 0x80 ? hostclip_add(data + i, 1) : hostclip_add(two, 2)))
            return;
    }
}

/* some programs answer with what nobody has asked for */
static bool is_text(const xcb_get_property_reply_t *r)
{
    for (int i = 0; i < TARGETS; i++)
        if (r->type == s_targets[i] && r->format == 8)
            return true;
    return false;
}

static void next_target(void)
{
    if (s_target + 1 < TARGETS)
        ask(s_target + 1);
    else
        hostclip_none();
}

/* the property has the answer, or a part of it */
static void take_answer(void)
{
    /* at most four bytes more than will be taken; deleted when read to its
     * end, which asks for the next part */
    xcb_get_property_reply_t *r = p_xcb_get_property_reply(
        s_x, p_xcb_get_property(s_x, 1, s_window, s_answers[s_answer], XCB_GET_PROPERTY_TYPE_ANY, 0,
                                HOSTCLIP_MOST / 4 + 1), NULL);
    int size = r ? p_xcb_get_property_value_length(r) : 0;
    const uint8_t *data = r ? p_xcb_get_property_value(r) : NULL;

    if (!r)
        hostclip_none();
    else if (r->type == XCB_ATOM_NONE && !s_parts)
        next_target();
    else if (r->type != s_incr && r->type != XCB_ATOM_NONE && !is_text(r))
        hostclip_none();
    else if (r->type == s_incr && !s_parts)
        s_parts = true;
    else if (size == 0)
        hostclip_complete();
    else
    {
        if (r->type == s_targets[LATIN1])
            add_latin1(data, size);
        else
            hostclip_add(data, size);
        if (hostclip_state() == HOSTCLIP_ASKED && !s_parts)
            hostclip_complete();
        if (r->bytes_after)
            p_xcb_delete_property(s_x, s_window, s_answers[s_answer]);
    }
    free(r);
    p_xcb_flush(s_x);
}

static void owner_changed(const xcb_xfixes_selection_notify_event_t *e)
{
    if (e->selection != s_clipboard)
        return;
    if (e->owner == s_window)
    {
        s_own_time = e->selection_timestamp;
        s_puts--;
    }
    else if (!s_puts)
    {
        free(s_own);
        s_own = NULL;
    }
    if (e->owner == XCB_WINDOW_NONE || e->owner == s_window)
        hostclip_none();
    else
        new_clip(e->timestamp);
}

static void set_property(xcb_window_t window, xcb_atom_t property, xcb_atom_t type, int bits, size_t n, const void *data)
{
    p_xcb_change_property(s_x, XCB_PROP_MODE_REPLACE, window, property, type, bits, n, data);
}

/* lxa's text in ISO 8859-1.  It is from the Amiga: no character needs more than
 * two bytes in UTF-8. */
static void set_latin1(xcb_window_t window, xcb_atom_t property)
{
    uint8_t *text = malloc(s_own_size + 1);
    size_t n = 0;

    for (size_t i = 0; text && i < s_own_size; i++)
    {
        uint8_t c = s_own[i];

        text[n++] = c < 0x80 || i + 1 == s_own_size ? c : (uint8_t)(c << 6) | (s_own[++i] & 0x3f);
    }
    set_property(window, property, s_targets[LATIN1], 8, n, text);
    free(text);
}

/* Another program wants lxa's text. */
static void hand_over(const xcb_selection_request_event_t *e)
{
    const xcb_atom_t offer[] = {s_what, s_when, s_targets[0], s_targets[1], s_plain, s_targets[LATIN1], s_any_text};
    xcb_atom_t property = e->property != XCB_ATOM_NONE ? e->property : e->target;   /* old programs */
    union
    {
        xcb_selection_notify_event_t e;
        char bytes[32];                 /* as many are sent */
    } answer = {.e = {.response_type = XCB_SELECTION_NOTIFY, .time = e->time, .requestor = e->requestor,
                      .selection = e->selection, .target = e->target, .property = property}};

    if (!s_own || e->selection != s_clipboard ||
        (e->time != XCB_CURRENT_TIME && (int32_t)(e->time - s_own_time) < 0))   /* for an older clip */
        answer.e.property = XCB_ATOM_NONE;
    else if (e->target == s_what)
        set_property(e->requestor, property, XCB_ATOM_ATOM, 32, sizeof(offer) / sizeof(offer[0]), offer);
    else if (e->target == s_when)
        set_property(e->requestor, property, XCB_ATOM_INTEGER, 32, 1, &s_own_time);
    else if (e->target == s_targets[LATIN1])
        set_latin1(e->requestor, property);
    else if (e->target == s_targets[0] || e->target == s_targets[1] || e->target == s_plain)
        set_property(e->requestor, property, e->target, 8, s_own_size, s_own);
    else if (e->target == s_any_text)
        set_property(e->requestor, property, s_targets[0], 8, s_own_size, s_own);
    else
        answer.e.property = XCB_ATOM_NONE;
    p_xcb_send_event(s_x, 0, e->requestor, XCB_EVENT_MASK_NO_EVENT, answer.bytes);
    p_xcb_flush(s_x);
}

static void x11_look(bool fetch)
{
    xcb_generic_event_t *event;

    if (!open_connection())
        return;
    while ((event = p_xcb_poll_for_event(s_x)))
    {
        uint8_t type = event->response_type & 0x7f;

        if (type == s_owner_event)
            owner_changed((xcb_xfixes_selection_notify_event_t *)event);
        else if (type == XCB_SELECTION_REQUEST)
            hand_over((xcb_selection_request_event_t *)event);
        else if (hostclip_state() != HOSTCLIP_ASKED || !s_sent)
            ;       /* the late answer for an older clip */
        else if (type == XCB_SELECTION_NOTIFY)
        {
            const xcb_selection_notify_event_t *e = (xcb_selection_notify_event_t *)event;

            /* anything else is such an answer, too */
            if (e->property == s_answers[s_answer])
                take_answer();
            else if (e->property == XCB_ATOM_NONE && e->target == s_targets[s_target] && e->time == s_time)
                next_target();
        }
        else if (type == XCB_PROPERTY_NOTIFY)
        {
            const xcb_property_notify_event_t *e = (xcb_property_notify_event_t *)event;

            if (s_parts && e->atom == s_answers[s_answer] && e->state == XCB_PROPERTY_NEW_VALUE)
                take_answer();
        }
        free(event);
    }
    if (fetch && hostclip_state() == HOSTCLIP_ASKED && !s_sent)
        ask(0);
}

static void x11_drop(void)
{
    /* the server answers when it has told of every clip until now */
    if (open_connection())
        free(p_xcb_get_selection_owner_reply(s_x, p_xcb_get_selection_owner(s_x, s_clipboard), NULL));
    x11_look(false);
}

static int x11_fd(void)
{
    return s_x ? p_xcb_get_file_descriptor(s_x) : -1;
}

static bool x11_put(const char *text)
{
    size_t size = strlen(text);
    char *own;

    if (!open_connection())
        return SDL_SetClipboardText(text) == 0;
    /* in one piece: X servers take 16 MB, an Amiga clip has 1 MB at most */
    if (size + 64 > (size_t)p_xcb_get_maximum_request_length(s_x) * 4 || !(own = strdup(text)))
        return false;
    free(s_own);
    s_own = own;
    s_own_size = size;
    s_puts++;
    /* The server puts in its own time and tells it, owner_changed().  To ask for a
     * time first, as ICCCM wants it, would give the same one, but until the answer
     * came the host would get the clip before this one. */
    p_xcb_set_selection_owner(s_x, s_window, s_clipboard, XCB_CURRENT_TIME);
    p_xcb_flush(s_x);
    return true;
}

static void x11_serve(void)
{
    if (s_own)
        x11_look(false);
}

static bool x11_tells_copies(void)
{
    return !s_xwayland;
}

const struct hostclip_system hostclip_x11 = {x11_look, x11_drop, x11_put, open_connection, x11_fd, NULL,
                                            x11_tells_copies, false, x11_serve};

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
    return SDL_SetClipboardText(text) == 0;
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

const struct hostclip_system hostclip_x11 = {no_look, no_drop, no_put, no_listens, no_fd, NULL, NULL, false};

#endif
