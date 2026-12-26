/*
 * lxa_clip.c - the host's clipboard for clipboard.device (Phase 261).
 *
 * Unit 0 of clipboard.device and the host's clipboard show the same text, the
 * newest of both sides.  The device calls clip_put() for a finished clip and
 * clip_check() when a program asks for the current one; only then the host's
 * clipboard is read, and only after SDL has said that it changed.  Nothing of
 * the text is ever logged.
 *
 * SDL reports lxa's own clips as well, and a clipboard manager may put them
 * back: what is equal to the text both sides had last is no new clip.
 *
 * Off in liblxa and on the virtual clock, whatever the settings say, and
 * without a display.
 */

#include "lxa_internal.h"

#include "lxa_clip.h"
#include "lxa_ftxt.h"
#include "lxa_vclock.h"

/* A clip of the host may have this size on the Amiga (which has 10 MB of
 * memory); MAX_CLIP_SIZE of clipboard.device. */
#define MOST            (1024 * 1024)
/* SDL needs a moment to learn what was there before lxa */
#define FIRST_LOOK_MS   100
/* so long after a clip of lxa's, equal text is its echo */
#define ECHO_US         1000000

static bool     s_changed = true;       /* the host's, since the last look */
static bool     s_known;                /* SDL has told of a clip */
static uint8_t *s_new;                  /* for the Amiga */
static size_t   s_new_size;
static uint8_t *s_last;                 /* what both had last, as FTXT */
static size_t   s_last_size;
static bool     s_covered;              /* by an Amiga clip without text */
static uint64_t s_put_us;

bool clip_enabled(void)
{
#ifdef SDL2_FOUND
    return !g_library_mode && !vclock_deterministic() && display_available() && config_get_clipboard_enabled();
#else
    return false;
#endif
}

static void set_last(uint8_t *ftxt, size_t size)
{
    free(s_last);
    s_last = ftxt;
    s_last_size = size;
}

void clip_host_changed(void)
{
    s_changed = s_known = true;
    /* somebody has copied the same text again, after a picture on the Amiga */
    if (s_covered && vclock_now_us() - s_put_us > ECHO_US)
        set_last(NULL, 0);
}

void clip_put(uint32_t address, uint32_t size)
{
    char *text = NULL;
    uint8_t *ftxt;
    size_t ftxt_size;

    if (!clip_enabled())
        return;
    clip_take(0);
    s_changed = false;
    if (address && size <= lxa_ram_avail(address))
        text = ftxt_to_utf8((const uint8_t *)_mgetstr(address), size);
    s_covered = !text;
    if (!text)
        return;
    s_put_us = vclock_now_us();
    ftxt = ftxt_from_utf8(text, SIZE_MAX / 2, &ftxt_size);
    set_last(ftxt, ftxt ? ftxt_size : 0);
#ifdef SDL2_FOUND
    if (SDL_SetClipboardText(text) != 0)
        LPRINTF(LOG_WARNING, "clipboard: the host does not take the clip: %s\n", SDL_GetError());
#endif
    free(text);
}

uint32_t clip_check(void)
{
#ifdef SDL2_FOUND
    char *text;

    if (!clip_enabled())
        return 0;
    if (!s_changed)
        return (uint32_t)s_new_size;
    s_changed = false;
    clip_take(0);
    for (int ms = 0; !s_known && ms < FIRST_LOOK_MS; ms += 5)
    {
        SDL_PumpEvents();
        s_known = SDL_HasEvent(SDL_CLIPBOARDUPDATE);
        if (!s_known)
            SDL_Delay(5);
    }
    s_known = true;
    text = SDL_GetClipboardText();
    if (text)
        s_new = ftxt_from_utf8(text, MOST, &s_new_size);
    SDL_free(text);
    if (!s_new && s_new_size)
    {
        static bool told;

        if (!told)
            lxa_error("the text in the host's clipboard is too large for Amiga programs (over 1 MB)");
        told = true;
        s_new_size = 0;
    }
    if (s_new && s_new_size == s_last_size && memcmp(s_new, s_last, s_new_size) == 0)
        clip_take(0);
#endif
    return (uint32_t)s_new_size;
}

void clip_take(uint32_t address)
{
    if (!s_new)
        return;
    if (address && s_new_size <= lxa_ram_avail(address))
    {
        memcpy(_mgetstr(address), s_new, s_new_size);
        set_last(s_new, s_new_size);
        s_covered = false;
    }
    else
        free(s_new);
    s_new = NULL;
    s_new_size = 0;
}
