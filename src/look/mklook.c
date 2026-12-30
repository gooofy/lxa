/*
 * mklook <in.look> <out.bin> <size>: packs a look file into the area of
 * lxa.rom that has the artwork (src/rom/CMakeLists.txt).
 */
#include <stdio.h>
#include <stdlib.h>

#include "look.h"

#define MAX_FILE (1 << 20)

int main(int argc, char **argv)
{
    static char text[MAX_FILE + 1];
    static uint8_t area[0x10000];
    char err[256];
    size_t len, size;
    FILE *f;

    if (argc != 4 || !(size = strtoul(argv[3], NULL, 10)) || size > sizeof(area))
    {
        fprintf(stderr, "usage: mklook <in.look> <out.bin> <size>\n");
        return 2;
    }
    f = fopen(argv[1], "rb");
    if (!f)
    {
        perror(argv[1]);
        return 1;
    }
    len = fread(text, 1, sizeof(text), f);
    if (ferror(f) || len > MAX_FILE)
    {
        fprintf(stderr, "%s: cannot be read, or larger than %d bytes\n", argv[1], MAX_FILE);
        return 1;
    }
    fclose(f);
    if (!look_pack(text, len, NULL, area, size, err, sizeof(err)))
    {
        fprintf(stderr, "%s: %s\n", argv[1], err);
        return 1;
    }
    f = fopen(argv[2], "wb");
    if (!f || fwrite(area, 1, size, f) != size || fclose(f))
    {
        perror(argv[2]);
        return 1;
    }
    return 0;
}
