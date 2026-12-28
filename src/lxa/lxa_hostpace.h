/*
 * lxa_hostpace.h - may a picture be handed to the host without waiting for it?
 * See lxa_hostpace.c.
 */

#ifndef LXA_HOSTPACE_H
#define LXA_HOSTPACE_H

#include <stdbool.h>
#include <stdint.h>

struct SDL_Window;

/* The host is not known to be busy or stopped, so drawing into this window and
 * SDL_RenderPresent() do not wait for it.  False: leave the picture out and ask
 * again with the next frame.
 * @param last  what hostpace_shown() returned for the window's last picture, 0: none */
bool hostpace_ready(struct SDL_Window *window, uint32_t last);

/* right after SDL_RenderPresent() */
uint32_t hostpace_shown(struct SDL_Window *window);

/* once in each frame, after its pictures */
void hostpace_frame(void);

/* no Amiga task is ready to run */
void hostpace_idle(void);

/* before SDL_Quit() closes the connection */
void hostpace_end(void);

#endif /* LXA_HOSTPACE_H */
