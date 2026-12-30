/*
 * lxa_clip.h - the host's clipboard for clipboard.device (Phase 261).
 * See lxa_clip.c.
 */

#ifndef LXA_CLIP_H
#define LXA_CLIP_H

#include <stdbool.h>
#include <stdint.h>

/* is there a host clipboard to share? */
bool clip_enabled(void);

/* Does a program with a change hook wait for the host's next clip, and can it
 * come? */
bool clip_watched(void);

/* A clip of an Amiga program is the newest now: its text goes to the host.
 * Address 0: its data is not known yet (CBD_POST). */
void clip_put(uint32_t address, uint32_t size);

/* The host has taken this text of the Amiga's. */
void clip_host_has(const char *text);

/* Reads the host's clipboard if it has changed: the size of a new clip for
 * the Amiga, 0 if there is none. */
uint32_t clip_check(void);

/* Takes that clip to an address with room for it, or drops it (0). */
void clip_take(uint32_t address);

#endif /* LXA_CLIP_H */
