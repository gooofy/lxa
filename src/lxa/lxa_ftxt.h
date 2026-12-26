/*
 * lxa_ftxt.h - text between the Amiga's clipboard and the host's (Phase 261).
 * See lxa_ftxt.c.
 */

#ifndef LXA_FTXT_H
#define LXA_FTXT_H

#include <stddef.h>
#include <stdint.h>

/* The text of an IFF FTXT clip in UTF-8, or NULL when it holds none.
 * To be freed. */
char *ftxt_to_utf8(const uint8_t *clip, size_t size);

/* An IFF FTXT clip of the text, or NULL: there is none, or the clip would be
 * larger than `most` (then *size is not 0).  To be freed. */
uint8_t *ftxt_from_utf8(const char *text, size_t most, size_t *size);

#endif /* LXA_FTXT_H */
