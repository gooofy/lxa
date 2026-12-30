/*
 * look.h - look files: all artwork of lxa as readable text, packed into the
 * area of lxa.rom that src/rom/lxa_look.h describes.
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

#endif
