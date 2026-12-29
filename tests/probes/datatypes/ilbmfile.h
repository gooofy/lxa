/* A small ILBM of our own: 40x24, 3 planes, 8 colours, with or without
 * compression, for the probes of the picture classes. */
#ifndef PROBE_ILBMFILE_H
#define PROBE_ILBMFILE_H

#include <datatypes/datatypes.h>
#include <datatypes/datatypesclass.h>
#include <datatypes/pictureclass.h>

#define IW 40
#define IH 24
#define ID 3
#define IBPR 6

static UBYTE g_file[1200];
static LONG g_len;

static const UBYTE g_pal[8][3] = {
    { 0xaa, 0xaa, 0xaa }, { 0x00, 0x00, 0x00 }, { 0xff, 0xff, 0xff }, { 0x66, 0x88, 0xbb },
    { 0xff, 0x00, 0x00 }, { 0x00, 0xff, 0x00 }, { 0x20, 0x40, 0x60 }, { 0xf0, 0xe0, 0x10 }
};

static void put(const void *p, LONG n)
{
    const UBYTE *s = p;
    while (n--)
        g_file[g_len++] = *s++;
}

static void put_long(ULONG v)
{
    put(&v, 4);
}

static void set_long(LONG at, ULONG v)
{
    LONG i;
    for (i = 3; i >= 0; i--, v >>= 8)
        g_file[at + i] = v;
}

/* bars of 5 pixels in all colours, moved by one bar every 8 rows */
static int pixel(int x, int y)
{
    return (x / 5 + y / 8) & 7;
}

static LONG put_row(int y, int plane, int packed)
{
    UBYTE row[IBPR] = { 0 };
    LONG x, from = g_len;

    for (x = 0; x < IW; x++)
        if (pixel(x, y) >> plane & 1)
            row[x >> 3] |= 0x80 >> (x & 7);
    if (packed) {
        UBYTE n = IBPR - 1;
        put(&n, 1);
    }
    put(row, IBPR);
    return g_len - from;
}

#define F_PACKED    1
#define F_TEXTS     2       /* NAME, AUTH, ANNO, (c), CAMG, GRAB */
#define F_NOBODY    4
#define F_SHORT     8       /* the body ends early */
#define F_NOCMAP   16
#define F_BADPACK  32
#define F_PLAIN    64       /* a dark green instead of the pure one: 3.1 dithers
                             * that with two pens, by a rule lxa does not know
                             * (roadmap Phase 253) */

static void make_ilbm(const char *name, int flags)
{
    static const UBYTE bmhd[20] = { 0, IW, 0, IH, 0, 3, 0, 5, ID, 0, 0, 0, 0, 0, 10, 11, 1, 0x40, 1, 0 };
    LONG y, p, at;
    BPTR fh;

    g_len = 0;
    put("FORM", 4); put_long(0); put("ILBMBMHD", 8); put_long(20);
    put(bmhd, 20);
    if (flags & F_PACKED)
        g_file[g_len - 20 + 10] = 1;
    if (flags & F_BADPACK)
        g_file[g_len - 20 + 10] = 7;
    if (flags & F_TEXTS) {
        /* with its end: 3.1 takes what follows a name without one, too */
        put("NAME", 4); put_long(5); put("Bars\0", 6);
        put("AUTH", 4); put_long(4); put("Mine", 4);
        put("ANNO", 4); put_long(4); put("Note", 4);
        put("(c) ", 4); put_long(4); put("2026", 4);
        put("CAMG", 4); put_long(4); put_long(0x8000);
        put("GRAB", 4); put_long(4); put_long(0x00020003);
    }
    if (!(flags & F_NOCMAP)) {
        put("CMAP", 4); put_long(24); put(g_pal, 24);
        if (flags & F_PLAIN) {
            g_file[g_len - 8] = 0x10;
        }
    }
    if (!(flags & F_NOBODY)) {
        put("BODY", 4);
        at = g_len;
        put_long(0);
        for (y = 0; y < (flags & F_SHORT ? IH / 2 : IH); y++)
            for (p = 0; p < ID; p++)
                put_row(y, p, flags & F_PACKED);
        set_long(at, g_len - at - 4);
        if (g_len & 1)
            put("", 1);
    }
    set_long(4, g_len - 8);
    if ((fh = Open((STRPTR)name, MODE_NEWFILE))) {
        Write(fh, g_file, g_len);
        Close(fh);
    }
}

#endif
