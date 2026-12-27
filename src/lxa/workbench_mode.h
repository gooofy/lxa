#ifndef HAVE_WORKBENCH_MODE_H
#define HAVE_WORKBENCH_MODE_H

#include <stdbool.h>
#include <stdint.h>

/*
 * The screen mode of the Workbench (lxa --workbench, config.ini [display]
 * workbench): "WIDTHxHEIGHT" or "WIDTHxHEIGHTxCOLOURS".
 */

typedef struct workbench_mode_t
{
    uint32_t display_id;
    uint16_t width, height, depth;
} workbench_mode_t;

typedef enum
{
    WORKBENCH_MODE_OK,
    WORKBENCH_MODE_FORM,            /* not of that form */
    WORKBENCH_MODE_SIZE,            /* no such size, on the graphics board neither */
    WORKBENCH_MODE_NEEDS_BOARD,     /* a size of the graphics board, which is off */
    WORKBENCH_MODE_COLOURS          /* not with that many colours */
} workbench_mode_result_t;

/* 640x256 and 640x512 are PAL screens of the chipset, with 2 to 256 colours (8
 * if the text does not say); the others, and 640x512x256, are modes of the
 * graphics board with 256 colours.
 * @param board  the graphics board is there (--rtg) */
workbench_mode_result_t workbench_mode_parse(const char *text, bool board, workbench_mode_t *mode);

/* What applies when this run wants a mode of its own: the option, else the
 * configuration, else LXA_WORKBENCH, else 640x512 in 8 colours.  A text that
 * names no mode is reported and passed over.  A configured size of the graphics
 * board is right for other runs, so without the board it is reported only by
 * workbench_mode_report(). */
void workbench_mode_setup(void);

/* The Workbench opens: says once which of the configured modes it could not have. */
void workbench_mode_report(void);

typedef enum
{
    WORKBENCH_MODE_NONE,            /* the ROM's own: 640x256 in 4 colours (liblxa) */
    WORKBENCH_MODE_DEFAULT,         /* what ENV:Sys/screenmode.prefs says goes before it */
    WORKBENCH_MODE_CHOSEN           /* goes before that */
} workbench_mode_source_t;

workbench_mode_source_t workbench_mode_get(workbench_mode_t *mode);

#endif
