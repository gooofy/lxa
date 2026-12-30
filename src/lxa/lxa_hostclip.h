/*
 * lxa_hostclip.h - reads and sets the text in the host's clipboard
 * (Phase 261).  See lxa_hostclip.c.
 */

#ifndef LXA_HOSTCLIP_H
#define LXA_HOSTCLIP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum hostclip_state
{
    HOSTCLIP_NOTHING,       /* no text of another program's that is new */
    HOSTCLIP_ASKED,         /* there is, but its text has not come yet */
    HOSTCLIP_TEXT,
    HOSTCLIP_TOO_LARGE,
};

/* Text of more than this is not fetched to its end.  1 MB for the Amiga may be
 * four times as much in UTF-8. */
#define HOSTCLIP_MOST   (4 * 1024 * 1024)

/* What another program has copied since the last look: text in UTF-8, to be
 * freed.  Waits for a new clip's owner for up to wait_ms, but only once. */
enum hostclip_state hostclip_look(char **text, int wait_ms);

/* What has been copied until now is older than the Amiga's clip. */
void hostclip_drop(void);

/* Puts text into the host's clipboard, and calls clip_host_has() when it is
 * there, which may be later or never.  False: the host does not take it. */
bool hostclip_put(const char *text);

/* Is a clip that hostclip_look() tells of always a new copy?  Otherwise the
 * host may also show the same one again. */
bool hostclip_tells_copies(void);

/* Can lxa see what other programs copy? */
bool hostclip_listens(void);

/* SDL: the clipboard has changed; something happened to a window */
void hostclip_changed(void);
void hostclip_window(uint32_t id);

/* Hands lxa's text to programs of the host that ask for it; does not wait. */
void hostclip_serve(void);

/* -- for the parts that know X11 and Wayland ---------------------------------- */

struct hostclip_system
{
    /* takes what has come, does not wait; asks for the text only to fetch it */
    void (*look)(bool fetch);
    void (*drop)(void);     /* forgets the request that is on its way */
    bool (*put)(const char *text);
    bool (*listens)(void);
    int  (*fd)(void);       /* readable when look() may find something, or -1 */
    void (*window)(uint32_t id);
    bool (*tells_copies)(void);     /* NULL: no */
    void (*serve)(void);    /* NULL: SDL does it */
};

extern const struct hostclip_system hostclip_x11, hostclip_wayland;

void hostclip_asked(void);                          /* there is a new clip */
/* Text of the Amiga in ISO 8859-1: no character needs more than two bytes in
 * UTF-8.  Returns the size, which is not more than that of the UTF-8. */
size_t hostclip_latin1(char *to, const char *utf8, size_t size);
bool hostclip_add(const void *data, size_t size);   /* false: that is too much */
void hostclip_complete(void);
void hostclip_none(void);
enum hostclip_state hostclip_state(void);
/* waits for up to ms until fd is readable */
void hostclip_wait(int fd, int ms);
uint64_t hostclip_ms(void);

#endif /* LXA_HOSTCLIP_H */
