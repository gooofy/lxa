/*
 * look.h - look files: all artwork of lxa as readable text, packed into the
 * area of lxa.rom that src/rom/lxa_look.h describes.
 *
 * The format, version 1.  ASCII; lines end in LF, CR LF is read, too, and so
 * is a UTF-8 mark at the beginning.
 *
 *   LXA-LOOK 1                                         the first line
 *   source <text>                                      where it comes from; once
 *   font <8|9> <xsize>x<ysize> baseline <n> style <n> flags <n> boldsmear <n> pri <n>
 *   glyph <code|default> [loc <offset> <width>]        then ysize rows of # and .
 *   image <NAME> <med|low|hi>[-old|-two] <state> <w>x<h> at <dx>,<dy> box <bw>x<bh>
 *                                                      then bh rows of roles, or
 *                                    ... same <state>  the rows of that state
 *   menu <MENUCHECK|AMIGAKEY> <w>x<h> at <dx>,<dy> box <bw>x<bh>    then bh rows of roles
 *   rows <NAME> <med|low> <height>: <n> <n> ...        the rows of an image stretched to that height
 *   shape <CYCLE|CHECK26X13> <w>x<h> [repeat <row>]    then h rows of # and .
 *   pointer <DEFAULT|BUSY> 16 offset <x>,<y>           then 16 rows of 16 digits 0 to 3
 *   end [<8 hex digits>]                               the last line
 *
 * NAME: DEPTH ZOOM SIZE CLOSE SDEPTH LEFT UP RIGHT DOWN CHECK MX MENUCHECK
 * AMIGAKEY.  State: normal selected inactive disabled.  Roles: - not drawn,
 * B background, S shine, D shadow, F fill, K bar detail, L bar block, T text.
 *
 * Comments: a line that begins with # is one.  But right after the picture of a
 * glyph or shape, a line of nothing but # and . in exactly the picture's width
 * is a row too many, an error.
 *
 * font: size and baseline must be as on 3.1.  style, flags, boldsmear and pri
 * must be numbers, but the ROM always uses 3.1's values, so that a file from an
 * older AmigaOS is not refused.
 *
 * loc is tf_CharLoc's entry; without it a glyph gets a place behind all others,
 * or the place of an earlier glyph that looks the same.
 *
 * image: the size must be as on 3.1.  A box may stand out by one pixel.  DEPTH,
 * ZOOM, CLOSE and SDEPTH are stretched, but for -old: their box must begin at
 * the top and be as high as the image.
 *
 * rows: those of med are for med, hi, med-two and hi-two, those of low for low
 * and low-two, and only for the images of these that the file has; one of them
 * must be there.  An image in the file that has no rows for a height, or none
 * at all, is stretched evenly: its first and last row once, the others spread.
 * That is no error, not even without a base; look_install() tells it.
 *
 * end: the digits are the FNV-1a hash of all bytes before that line, with LF
 * line ends and without the UTF-8 mark.
 */
#ifndef HAVE_LOOK_H
#define HAVE_LOOK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Packs the look file text into area, size bytes that are LXA_LOOK_SIZE for
 * the ROM.  What the file leaves out (a font, an image with all its states
 * and stretched rows, a menu image in one size, a shape, a pointer) comes
 * from base, a packed area of the same size, or is an error if base is NULL.
 * base may be area itself.
 *
 * Returns false when anything is wrong with the file: then err has
 * "line <n>: <reason>" and area is as it was.
 */
bool look_pack(const char *text, size_t len, const uint8_t *base, uint8_t *area, size_t size,
               char *err, size_t errlen);

/* The area in a ROM image, and its size; NULL unless it is there exactly once. */
uint8_t *look_find_area(uint8_t *rom, size_t romsize, size_t *size);

/*
 * Reads the look file at path and puts it into the area of the ROM image; what
 * the file leaves out comes from the look that is there.  Returns true, and err
 * is empty or names a part that is missing: such a one ("font 9 is missing"), a
 * menu image in a size that the look there has, or rows that SaveLook saves.
 * Returns false when it is not possible: then err has the reason, one line
 * without control characters ("line <n>: ..." if it is in the file), and rom is
 * as it was.
 */
bool look_install(uint8_t *rom, size_t romsize, const char *path, char *err, size_t errlen);

#endif
