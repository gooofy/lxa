/*
 * lxa_hostclip.c - reads and sets the text in the host's clipboard
 * (Phase 261).
 *
 * On X11 and Wayland lxa sets and reads it by itself.  It reads it, because another
 * program has to send the text and may be busy or stopped:
 *
 *  - On X11 SDL waits a second for it, and then makes itself the owner of the
 *    clipboard, with an empty text: the user's clip is gone.
 *  - On Wayland SDL waits five seconds, and takes a part for the whole text.
 *
 * (SDL 3.4 below sdl2-compat 2.32.)  Here a request stays open: the first look
 * waits a moment, later ones only take what has come.  When another clip
 * replaces the one that was asked for, a late answer is ignored.  Nothing
 * here changes the host's clipboard except hostclip_put().
 *
 * Elsewhere (macOS) the system has the text, and SDL reads it.
 */

#include "lxa_internal.h"

#include <poll.h>

#include "lxa_clip.h"
#include "lxa_hostclip.h"

static enum hostclip_state s_state;
static bool   s_waited;
static char  *s_text;
static size_t s_size, s_room;

enum hostclip_state hostclip_state(void)
{
    return s_state;
}

void hostclip_none(void)
{
    free(s_text);
    s_text = NULL;
    s_size = s_room = 0;
    s_state = HOSTCLIP_NOTHING;
}

void hostclip_asked(void)
{
    hostclip_none();
    s_state = HOSTCLIP_ASKED;
    s_waited = false;
}

size_t hostclip_latin1(char *to, const char *utf8, size_t size)
{
    size_t n = 0;

    for (size_t i = 0; i < size; i++)
    {
        uint8_t c = utf8[i];

        to[n++] = c < 0x80 || i + 1 == size ? c : (uint8_t)(c << 6) | (utf8[++i] & 0x3f);
    }
    return n;
}

bool hostclip_add(const void *data, size_t size)
{
    if (size > HOSTCLIP_MOST || s_size > HOSTCLIP_MOST - size)
    {
        hostclip_none();
        s_state = HOSTCLIP_TOO_LARGE;
        return false;
    }
    if (s_size + size + 1 > s_room)
    {
        size_t room = 2 * (s_size + size) + 1;
        char *text = realloc(s_text, room);

        if (!text)
        {
            hostclip_none();
            return false;
        }
        s_text = text;
        s_room = room;
    }
    memcpy(s_text + s_size, data, size);
    s_size += size;
    s_text[s_size] = 0;
    return true;
}

void hostclip_complete(void)
{
    if (s_text)
        s_state = HOSTCLIP_TEXT;
    else
        hostclip_none();
}

uint64_t hostclip_ms(void)
{
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

void hostclip_wait(int fd, int ms)
{
    struct pollfd p = {.fd = fd, .events = POLLIN};

    poll(&p, 1, ms);
}

/* -- where SDL reads ------------------------------------------------------------ */

static bool s_changed = true;

#ifdef SDL2_FOUND
static void sdl_look(bool fetch)
{
    char *text;

    if (!s_changed || !fetch)
        return;
    s_changed = false;
    text = SDL_GetClipboardText();
    hostclip_none();
    if (text && *text && hostclip_add(text, strlen(text)))
        hostclip_complete();
    SDL_free(text);
}

static bool sdl_put(const char *text)
{
    if (SDL_SetClipboardText(text) != 0)
        return false;
    clip_host_has(text);
    return true;
}

static void sdl_drop(void)
{
    s_changed = false;
}

static bool sdl_listens(void)
{
    return true;
}

static int sdl_fd(void)
{
    return -1;
}

static const struct hostclip_system hostclip_sdl = {sdl_look, sdl_drop, sdl_put, sdl_listens, sdl_fd, NULL, NULL, NULL};
#endif

static const struct hostclip_system *hostclip_system(void)
{
#ifdef SDL2_FOUND
    const char *driver = SDL_GetCurrentVideoDriver();

    if (!driver)
        return NULL;
    if (strcmp(driver, "x11") == 0)
        return &hostclip_x11;
    if (strcmp(driver, "wayland") == 0)
        return &hostclip_wayland;
    return &hostclip_sdl;
#else
    return NULL;
#endif
}

/* -- for all --------------------------------------------------------------------- */

void hostclip_changed(void)
{
    s_changed = true;
}

void hostclip_window(uint32_t id)
{
    const struct hostclip_system *host = hostclip_system();

    if (host && host->window)
        host->window(id);
}

bool hostclip_listens(void)
{
    const struct hostclip_system *host = hostclip_system();

    return host && host->listens();
}

bool hostclip_tells_copies(void)
{
    const struct hostclip_system *host = hostclip_system();

    return host && host->tells_copies && host->tells_copies();
}

enum hostclip_state hostclip_look(char **text, int wait_ms)
{
    const struct hostclip_system *host = hostclip_system();
    enum hostclip_state state;
    uint64_t end;

    *text = NULL;
    if (!host)
        return HOSTCLIP_NOTHING;
    host->look(true);
    for (end = hostclip_ms() + wait_ms; s_state == HOSTCLIP_ASKED && !s_waited && hostclip_ms() < end; host->look(true))
    {
        hostclip_wait(host->fd(), 5);
    }
    s_waited = true;
    state = s_state;
    if (state == HOSTCLIP_TEXT)
    {
        *text = s_text;
        s_text = NULL;
    }
    if (state != HOSTCLIP_ASKED)
        hostclip_none();
    return state;
}

void hostclip_drop(void)
{
    const struct hostclip_system *host = hostclip_system();

    if (!host)
        return;
    host->drop();
    hostclip_none();
}

bool hostclip_put(const char *text)
{
    const struct hostclip_system *host = hostclip_system();

    return host && host->put(text);
}

void hostclip_serve(void)
{
    const struct hostclip_system *host = hostclip_system();

    if (host && host->serve)
        host->serve();
}
