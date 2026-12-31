#ifndef HAVE_POINTER_H
#define HAVE_POINTER_H

#include <stdbool.h>
#include <stdint.h>

#include "lxa_api.h"

/*
 * Intuition's mouse pointers: which window has which, which one is shown, and what
 * it looks like (pointer.c).  Nothing here calls SDL.
 */

/* EMU_CALL_INT_POINTER; see src/include/lxa_pointer.h */
void pointer_emucall(uint32_t op, uint32_t d2, uint32_t d3, uint32_t d4, uint32_t d5);

/* once a frame: Intuition's sprite follows the mouse and the active window */
void pointer_frame(void);

/* a new machine: nothing of the one before is left */
void pointer_reset(void);

/* The pointer that is shown now; false if there is no screen. */
bool pointer_shown(lxa_pointer_t *out);

/* Is `pointer`, the one shown now, invisible for good? */
bool pointer_abandoned(const lxa_pointer_t *pointer);

#endif
