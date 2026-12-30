/*
 * lxa_look.h - the area of lxa.rom that has all artwork: the fonts topaz 8
 * and 9, the images of sysiclass, shapes of GadTools and the pointers.
 *
 * src/lxa/look.c makes it from a look file (src/look/default.look, or one of
 * the user's, which replaces the area before the machine starts).  The host
 * includes this file, too: all fields are big-endian, a place in the area is
 * its distance from the area's beginning, and nothing here is wider than 16
 * bits, so that both compilers lay the structures out alike.
 *
 * ROM code reads every value at run time through LOOK and LOOK_AT(): what the
 * build put there may not be what is there later.
 */
#ifndef LXA_LOOK_H
#define LXA_LOOK_H

/* The size is part of the ROM's layout: src/rom/CMakeLists.txt reads it here. */
#define LXA_LOOK_SIZE 22528

/* The last byte is the version of the area's layout.  No other place of the
 * ROM may have these 16 bytes. */
#define LXA_LOOK_MARK "\xa7LXA-LOOK-AREA\0\1"
#define LXA_LOOK_MARK_SIZE 16

/* the characters of both fonts; behind them comes the default glyph */
#define LOOK_LOCHAR 32
#define LOOK_HICHAR 255
#define LOOK_GLYPHS (LOOK_HICHAR - LOOK_LOCHAR + 2)

typedef unsigned char look_u8;
typedef signed char look_s8;
typedef unsigned short look_u16;

/* tf_CharLoc begins at a multiple of 4, tf_CharData at one of 2 */
struct LookFont
{
    look_u8 ysize, xsize, baseline, style, flags, boldsmear;
    look_s8 pri;
    look_u8 pad;
    look_u16 modulo, loc, data;
};

/* An image: width x height as IA_Width and IA_Height, the bitmap of dw x dh
 * pixels at (dx, dy).  A bitmap is packed by runs, (length << 3) | role with
 * lengths of 1 to 31, that go on from one row to the next. */
struct LookImage
{
    look_u8 which, size, width, height;     /* size: SYSISIZE_*, LXA_SYSI_LOOK flags */
    look_s8 dx, dy;
    look_u8 dw, dh;
    look_u16 state[4];                      /* normal, selected, inactive, disabled */
    look_u16 rows;
};

/* rows: the image stretched to other heights, as a list of bytes that ends
 * with 0: a height, then for each row of that height the bitmap's row that is
 * there.  Heights that are not in it are spread evenly. */

/* MENUCHECK and AMIGAKEY in the size of a screen font; the same in all states */
struct LookMenu
{
    look_u8 which, width, height;
    look_s8 dx, dy;
    look_u8 dw, dh, pad;
    look_u16 bitmap;
};

/* A bitmap of the roles none and text, drawn in the caller's pen.  Row
 * repeat is drawn again for every row that the height has more. */
struct LookShape
{
    look_u8 width, height, repeat, pad;
    look_u16 bitmap;
};

#define LOOK_POINTER_ROWS 16

/* data: the pointer as SetPointer() takes it and PointerMatrix has it */
struct LookPointer
{
    look_s8 xoffset, yoffset;
    look_u16 data[2 * (LOOK_POINTER_ROWS + 2)];
};

enum { LOOK_TOPAZ8, LOOK_TOPAZ9, LOOK_FONTS };
enum { LOOK_CYCLE, LOOK_CHECK26X13, LOOK_SHAPES };
enum { LOOK_DEFAULT_POINTER, LOOK_BUSY_POINTER, LOOK_POINTERS };

struct Look
{
    look_u8 mark[LXA_LOOK_MARK_SIZE];
    look_u16 size;                          /* of the area: LXA_LOOK_SIZE */
    look_u16 used;                          /* bytes of it, the rest is 0 */
    look_u16 image_count, images;
    look_u16 menu_count, menus;
    struct LookFont font[LOOK_FONTS];
    struct LookShape shape[LOOK_SHAPES];
    struct LookPointer pointer[LOOK_POINTERS];
};

/* the roles of an image's pixels, in the order of "-BSDFKLT" in a look file */
enum
{
    LOOK_ROLE_NONE, LOOK_ROLE_BACKGROUND, LOOK_ROLE_SHINE, LOOK_ROLE_SHADOW,
    LOOK_ROLE_FILL, LOOK_ROLE_BARDETAIL, LOOK_ROLE_BARBLOCK, LOOK_ROLE_TEXT
};

/* the area in the ROM (look.s in the build directory) */
extern const union { struct Look look; look_u8 bytes[LXA_LOOK_SIZE]; } g_look;

#define LOOK (&g_look.look)
#define LOOK_AT(type, place) ((const type *)(const void *)(g_look.bytes + (place)))

#endif
