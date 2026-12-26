/*
 * lxa_clip.c - the host's clipboard for clipboard.device (Phase 261).
 *
 * Unit 0 of clipboard.device and the host's clipboard show the same text, the
 * newest of both sides.  The device calls clip_put() for a finished clip and
 * clip_check() when a program asks for the current one; only then the text in
 * the host's clipboard is read.  Nothing of the text is ever logged.
 *
 * A clipboard manager may put lxa's clip back as its own, and on Wayland and
 * Xwayland the same clip is offered again and again: what is equal to the text
 * the host had last is no new clip.  A text that no Amiga program has asked for
 * is not known here, so it may still replace an Amiga picture when it is
 * offered again.
 *
 * Off in liblxa and on the virtual clock, whatever the settings say, and
 * without a display.
 */

#include "lxa_internal.h"

#include "lxa_clip.h"
#include "lxa_ftxt.h"
#include "lxa_hostclip.h"
#include "lxa_vclock.h"

/* A clip of the host may have this size on the Amiga (which has 10 MB of
 * memory); MAX_CLIP_SIZE of clipboard.device. */
#define MOST            (1024 * 1024)
/* so long a program waits for the owner of a new clip, once for each clip */
#define WAIT_MS         500

static uint8_t *s_new;                  /* for the Amiga */
static size_t   s_new_size;
static uint8_t *s_last;                 /* what the host had last, as FTXT */
static size_t   s_last_size;
static bool     s_covered;              /* by an Amiga clip without text */
static uint64_t s_checked;              /* when somebody has asked last */

bool clip_enabled(void)
{
#ifdef SDL2_FOUND
    return !g_library_mode && !vclock_deterministic() && display_available() && config_get_clipboard_enabled();
#else
    return false;
#endif
}

/* clipboard.device asks ten times a second for the hook */
bool clip_watched(void)
{
    return s_checked && hostclip_ms() - s_checked < 1000 && clip_enabled() && hostclip_listens();
}

static void set_last(uint8_t *ftxt, size_t size)
{
    free(s_last);
    s_last = ftxt;
    s_last_size = size;
}

void clip_put(uint32_t address, uint32_t size)
{
    char *text = NULL;
    uint8_t *ftxt;
    size_t ftxt_size;

    if (!clip_enabled())
        return;
    clip_take(0);
    hostclip_drop();
    if (address && size <= lxa_ram_avail(address))
        text = ftxt_to_utf8((const uint8_t *)_mgetstr(address), size);
    s_covered = !text;
    if (!text)
        return;
    if (hostclip_put(text))
    {
        ftxt = ftxt_from_utf8(text, SIZE_MAX / 2, &ftxt_size);
        set_last(ftxt, ftxt ? ftxt_size : 0);
    }
    else
        LPRINTF(LOG_INFO, "clipboard: the host does not take the clip\n");
    free(text);
}

uint32_t clip_check(void)
{
    static bool told;
    enum hostclip_state state;
    char *text;

    if (!clip_enabled())
        return 0;
    s_checked = hostclip_ms();
    if (s_new)
        return (uint32_t)s_new_size;
    state = hostclip_look(&text, WAIT_MS);
    if (text)
        s_new = ftxt_from_utf8(text, MOST, &s_new_size);
    free(text);
    if (state == HOSTCLIP_TOO_LARGE || (!s_new && s_new_size))
    {
        if (!told)
            lxa_error("the text in the host's clipboard is too large for Amiga programs (over 1 MB)");
        told = true;
        s_new_size = 0;
    }
    if (s_new && s_new_size == s_last_size && memcmp(s_new, s_last, s_new_size) == 0 &&
        !(s_covered && hostclip_tells_copies()))
        clip_take(0);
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
