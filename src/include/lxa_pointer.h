/*
 * lxa_pointer.h - Intuition's mouse pointers, for the ROM and the host.
 *
 * The host keeps what belongs to each window, finds out which pointer is shown and
 * fills in Intuition's sprite, which GfxBase->SimpleSprites[0] names
 * (src/lxa/pointer.c).  The ROM says what happens: emucalls of
 * EMU_CALL_INT_POINTER, d1 = LXA_POINTER_*.
 */
#ifndef LXA_POINTER_H
#define LXA_POINTER_H

/* d2 = struct LxaPointerBase, once at the start; with the default pointers in it */
#define LXA_POINTER_INIT    0
/* d2 = window, d3 = LXA_POINTERKIND_*, d4 = with ..._OBJECT the struct LxaPointerImage,
 * d5 = TRUE: later (WA_PointerDelay).  SetPointer()'s arguments are in the window. */
#define LXA_POINTER_SET     1
/* d2 = window that goes away */
#define LXA_POINTER_GONE    2
/* input.device's timer event */
#define LXA_POINTER_TICK    3
/* d2 = struct LxaPointerImage: read its BitMap, a default pointer has changed */
#define LXA_POINTER_READ    4

/* the same numbers as in lxa_api.h */
#define LXA_POINTERKIND_DEFAULT 0
#define LXA_POINTERKIND_WINDOW  1   /* SetPointer() */
#define LXA_POINTERKIND_BUSY    2
#define LXA_POINTERKIND_OBJECT  3   /* pointerclass */

/* offsets in the structures below, for the host */
#define LXA_PI_DATA     0
#define LXA_PI_BITMAP   4
#define LXA_PI_X        8
#define LXA_PI_Y        10
#define LXA_PI_HEIGHT   12
#define LXA_PI_WORDS    14
#define LXA_PI_XRES     15
#define LXA_PI_YRES     16
#define LXA_PI_OBJECT   17
#define LXA_PI_SIZE     18
#define LXA_PB_BUSY     LXA_PI_SIZE
#define LXA_PB_SPRITE   (2 * LXA_PI_SIZE)

#ifdef __mc68000__

#include <exec/types.h>
#include <graphics/gfx.h>
#include <graphics/sprite.h>

/* a pointer as a sprite.  Also the instance data of pointerclass */
struct LxaPointerImage
{
    UWORD *data;            /* words * 2 words for the hardware, then the rows, each plane by
                             * plane, then words * 2 more; NULL: nothing to see */
    struct BitMap *bitmap;  /* where the rows come from, or NULL */
    WORD x, y;
    UWORD height;
    UBYTE words;            /* width in 16 pixels */
    UBYTE xres, yres;       /* POINTERXRESN_*, POINTERYRESN_* */
    UBYTE object;           /* TRUE: x is exact and in pixels of the pointer; FALSE: as SetPointer() has it */
};

struct LxaPointerBase
{
    struct LxaPointerImage image[2];    /* normal, busy */
    struct ExtSprite sprite;
    struct SimpleSprite *sprites[8];    /* GfxBase->SimpleSprites */
};

#endif

#endif /* LXA_POINTER_H */
